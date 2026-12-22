#include "task_processor.h"
#include "utils.hpp"
#include <cmath>

TaskProcessor::TaskProcessor(uint64_t start, uint64_t end)
{
    gpu_miner.Init(); 
    start_= start;
    end_ = end; 
    en2_ = start_;
}

TaskProcessor::~TaskProcessor()
{
    Stop();
}

/**
 * @brief Construct coinbase from job data, before merkle root.
 * Target should be precalculated before this func.
 */
void TaskProcessor::BuildCoinbaseHash()
{
    uint8_t en2_bytes[8] = {0};       //tmp buffer for reverse

    if(job.en2_len == 4) 
    {
        uint32_t tmp = __builtin_bswap32(en2_); //LE->BE
        memcpy(en2_bytes, &tmp, 4);
    }
    else 
    {
        uint64_t tmp = __builtin_bswap64(en2_); //LE->BE
        memcpy(en2_bytes, &tmp, 8);
    }

    //Concat Coinbase: cb1 + en1 + en2 + cb2
    size_t offset = 0;
    memcpy(cb_buffer + offset, job.cb1, job.cb1_len);
    offset += job.cb1_len;
    
    memcpy(cb_buffer + offset, job.en1, job.en1_len);
    offset += job.en1_len;
    
    memcpy(cb_buffer + offset, en2_bytes, job.en2_len);
    offset += job.en2_len;
    
    memcpy(cb_buffer + offset, job.cb2, job.cb2_len);
    offset += job.cb2_len;

    double_sha256(cb_buffer, (int)offset, cb_hash);
}

/**
 * @brief Calc Merkle root and save it in merkle_root before build header
 */
void TaskProcessor::MerkleRoot()
{
    uint8_t hash[32];
    uint8_t step_input[64];
    memcpy(hash, cb_hash, 32);
    uint8_t temp_branch[32];

    //iterate branches
    for (int i = 0; i < job.branch_count; ++i) 
    {
        //[L: hash] + [R: branch]
        memcpy(step_input, hash, 32);
        memcpy(step_input + 32, job.branches + (i * 32), 32);
        double_sha256(step_input, 64, hash);
    }

    for(int i = 0; i < 8; ++i)
        task.merkle_root[i] = __builtin_bswap32(task.merkle_root[i]);
    memcpy((uint8_t*)task.merkle_root, hash, 32);
}

/**
 * @brief prepare header block, all data in BE before GPU process it
 * calc midstate every time when: 
 * 1) pool notify new task
 * 2) when update n_time 
 * 3) on every extra_nonce2 change
 */
void TaskProcessor::BuildHeader()
{
    task.en2 = en2_;
    //header in LE
    memset(task.header, 0, 80);
    memcpy(task.header, (uint8_t*)&job.version, 4);
    memcpy(task.header + 4, (uint8_t*)job.prev_hash, 32);
    memcpy(task.header + 36, (uint8_t*)task.merkle_root, 32);
    memcpy(task.header + 68,  (uint8_t*)&job.n_time, 4);
    memcpy(task.header + 72,  (uint8_t*)&job.n_bits, 4);        
    sha256_midstate((uint32_t*)task.header, task.midstate);    //LE->LE
    
    //prepair tail, input LE, BUT for sha256_transform in kernel reverse to BE
    memset(task.tail, 0, 64);  
    memcpy(task.tail, task.header + 64, 16);  //copy leftover: Merkle(4) + nTime(4) + nBits(4) + Nonce(4)
    task.tail[0] = __builtin_bswap32(task.tail[0]);     //Merkle(4)
    task.tail[1] = __builtin_bswap32(task.tail[1]);     //nTime(4)
    task.tail[2] = __builtin_bswap32(task.tail[2]);     //nBits(4)
    task.tail[4]  = 0x80000000;   //Add Padding to tail BE at position 64
    task.tail[15] = 0x00000280;   //640 bits (80 bytes) BE
}

/**
 * @brief init all miners
 */
void TaskProcessor::Init()
{
    PrepareShareTarget();
    PrepareNetworkTarget();
    if(en2_ >= start_ + MAX_TASK + 3) en2_ -= MAX_TASK + 3; //3 = 2 tasks in progress + 1 increment in run
}

/**
 * @brief start miners
 */
void TaskProcessor::Start()
{
    Miner::Start();
    cpu_miner.Start();
    gpu_miner.Start();
}

/**
 * @brief stop miners
 */
void TaskProcessor::Stop()
{
    Miner::Stop();
    cpu_miner.Stop();
    gpu_miner.Stop();
    
    cpu_miner.Wait();
    gpu_miner.Wait();
    Miner::Wait();
    g_task_stack.Clear();
}

/**
 * @brief set job data fron pool
 * @param j pool job data
 */
void TaskProcessor::SetJob(const JobData& j)
{
    job = j;
}

/**
 * @brief Precalc target and nonce once for pool task. Output LE
 */
void TaskProcessor::PrepareNetworkTarget()
{
    #ifdef TEST
        //0x00000000 0x00000000 0x0000FFFF real dif BE
        //0x0000000000000000000000000000000000000000000000000000FFFF00000000    LE
        //0x00000000FFFF0000000000000000000000000000000000000000000000000000    BE
        // memset(g_network_target, 0, 32); 
        // g_network_target[7] = 0x00000000;    //LE, MSB - 0
        // g_network_target[6] = 0x00FF0000;
        // g_network_target[5] = 0x00020680;    
        // uint32_t nbits_le = TargetToNbits(g_network_target);
        // memcpy(&g_job_data.n_bits, &nbits_le, 4);
        g_job_data.n_bits = 0x1b00ffff; //0x1d00ffff diff 1
    #endif
    NbitsToTarget();
}

void TaskProcessor::PrepareShareTarget()
{
    uint32_t res[8] = {0};
    uint32_t std_target[8] = {0};
    double diff = g_job_data.difficulty;
    std_target[6] = 0xFFFF0000;
    if(diff < g_settings.difficulty) diff = g_settings.difficulty;
    
    for(int i = 7; i >= 0; --i) 
    {
        double carry = (double)std_target[i] / diff;
        res[i] = static_cast<uint32_t>(fmod(carry, 4294967296.0));
        carry = floor(carry / 4294967296.0);
    }

    g_share_target.Set(res);
    cpu_miner.UpdateShareTarget();
    gpu_miner.UpdateShareTarget();
    // PrintHexData((uint8_t*)res, 32);
}

/**
 * @brief private func. Call this func only on first task and when new nbits mismatch old
 * NOTE! Only for solo mining
 */
void TaskProcessor::NbitsToTarget() 
{
    memset(g_network_target, 0, 32);
    uint32_t n = g_job_data.n_bits;//__builtin_bswap32(g_job_data.n_bits); //swap if in notify copied as is
    uint32_t exponent = n >> 24;
    uint32_t mantissa = n & 0x00FFFFFF;
    uint8_t* target = (uint8_t*)g_network_target;

    if(exponent >= 3 && exponent <= 32) 
    {
        int pos = 32 - exponent;
        target[pos]     = (mantissa >> 16) & 0xFF;
        target[pos + 1] = (mantissa >> 8) & 0xFF;
        target[pos + 2] = mantissa & 0xFF;
    }
    SwapBytes(g_network_target, 8);
    // PrintHexData((uint8_t*)g_network_target, 32);
}

/**
 * @brief private func. This function is used to create nBits from custom target 
 * NOTE! g_network_target should be set before this func
 * @param target in LE
 * @return nBits in LE
 */
uint32_t TaskProcessor::TargetToNbits(uint32_t* target) 
{
    int i;
    for(i = 0; i < 8 && target[i] == 0; i++);
    
    if(i == 8) return 0;

    uint32_t val = target[i];
    uint32_t next_val = (i < 7) ? target[i + 1] : 0;
    uint32_t mantissa = 0;
    uint32_t exponent = (8 - i) * 4;

    if (val & 0xFF000000)
        mantissa = (val >> 8);
    else if(val & 0x00FF0000) 
    {
        mantissa = val;
        exponent--;
    } 
    else if (val & 0x0000FF00) 
    {
        mantissa = (val << 8) | (next_val >> 24);
        exponent -= 2;
    }
    else 
    {
        mantissa = (val << 16) | (next_val >> 16);
        exponent -= 3;
    }

    if (mantissa & 0x00800000) 
    {
        mantissa >>= 8;
        exponent++;
    }

    return (exponent << 24) | (mantissa & 0x00FFFFFF);
}

bool TaskProcessor::GetIsRun()
{
    return GetRunStatus();
}

/**
 * @brief private func.
 */
void TaskProcessor::Run()
{
    BuildCoinbaseHash();
    MerkleRoot(); 
    BuildHeader();
    TaskMiner new_task(task);

    while(GetRunStatus())
    {
        if(g_task_stack.Push(std::move(new_task))) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    
    en2_cnt.fetch_add(1);
    if(en2_ > end_) en2_ = 0;
    else en2_++;
}

/**
 * @brief return total hash count to calc hashrate
 */
uint64_t TaskProcessor::GetHashCount()
{
    return cpu_miner.GetHashCount() + gpu_miner.GetHashCount();
}

/**
 * @brief drop hash count for miners to calc hashrate
 */
void TaskProcessor::DropHashCount()
{
    cpu_miner.DropHashCount();
    gpu_miner.DropHashCount();
}

/**
 * @brief get gpu temp and load
 */
void TaskProcessor::GetTempLoad(int& temp, int& load)
{
    temp = gpu_miner.GetTemp();
    load = gpu_miner.GetLoad();
}

/**
 * @brief return en2 count
 */
uint32_t TaskProcessor::GetEn2Count()
{
    return en2_cnt.load(std::memory_order_acquire);
}

/**
 * @brief return en2 count
 */
uint32_t TaskProcessor::GetEn2()
{
    return en2_;
}