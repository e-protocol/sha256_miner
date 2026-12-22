#include "cpu_miner.h"
#include "sha256.h"

void CPUMiner::sha256_cpu(TaskMiner* task, uint32_t total_nonce, uint32_t id, uint32_t* share_target)
{
    uint32_t gid = id + total_nonce; //current nonce in LE
    uint32_t h1[8]; //no need to init with 0
    uint32_t w[16] = {0};

    //---- First Round ----
    
    uint32_t nonce_be = __builtin_bswap32(gid);
    #pragma unroll(8)                               //Prepare state from Midstate
    for(int i = 0; i < 8; ++i) h1[i] = task->midstate[i];

    //Prepare array W for second block of first hash 64 bytes
    //holds ntime, nbits, nonce + padding SHA-256, all data in BE
    w[0] = task->tail[0];     //merkle root (in BE from CPU)
    w[1] = task->tail[1];     //ntime (in BE from CPU)
    w[2] = task->tail[2];     //nbits (in BE from CPU)
    w[3] = nonce_be;    //nonce in BE
    w[4] = 0x80000000;  //stop byte SHA-256
    w[15] = 0x00000280; //80 bytes * 8 = 640 bits (0x280)
    sha256_transform_fast(h1, w);
    #pragma unroll(16)
    for(int i = 0; i < 16; ++i) w[i] = 0;

    //---- Second Round ----

    //SHA256 const
    uint h2[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 
                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    //Prepare array w for second hash (32 bytes + padding)   
    //copy first round result to w
    #pragma unroll(8)
    for(int i = 0; i < 8; i++) w[i] = h1[i];
    w[8] = 0x80000000; //stop byte after 32 bytes data
    w[15] = 0x00000100;    //data length 32 bytes * 8 = 256 bits
    sha256_transform_fast(h2, w);

    //---- Check result ----

    bool fs = false;    //found_share
    //A = 0x12345678; in memory 78 56 34 12
    //B = 0x12345679; in memory 79 56 34 12
    //Where 12 is MSB and 79 is LSB
    //Logic: if MSB A < MSB B => A < B in descend order
    
    //check share
    //h2 - BE!!!!!!!!!!!!!!!!!!!!! 

    #pragma unroll(8)
    for(int i = 0; i < 8; i++) 
        h2[i] = __builtin_bswap32(h2[i]);

    uint8_t* h = (uint8_t*)h2;
    uint8_t* sh = (uint8_t*)share_target;

    for(int i = 31; i >= 0; --i) 
    {
        if(h[i] < sh[i]) { fs = true; break; }
        if(h[i] > sh[i]) break;
        if(i == 0) fs = true; 
    }

    //save nonce
    if(fs)
    {
        Block block;
        memcpy(&block, task->header, 76);   //LE
        block.en2 = task->en2;
        block.nonce = gid;
        g_blocks.Push(std::move(block));
    }
}

/**
 * @brief empty because of override
 */
void CPUMiner::Init()
{

}

/**
 * @brief cpu run cycle
 */
void CPUMiner::Run()
{
    uint32_t total_nonce = 0;

    //get data from task queue
    bool ok;
    task = g_task_stack.Pop(ok);
    if(!ok)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return;
    }

    if(is_st.load(std::memory_order_acquire)) UpdateST();
    MiningTask mining_task{this, total_nonce};

    for(size_t i = 0; i < GPU_ITERATIONS * c_batch;)
    {
        size_t start_i = i;
        uint32_t start_nonce = total_nonce;
        task_timer.UpdateStartTime();
        uint32_t hash_cnt = 0;

        for(int j = 0; j < CPU_THREADS && i < GPU_ITERATIONS * c_batch; ++j, ++i) 
        {
            mining_task.total_nonce = total_nonce;

            while(GetRunStatus())
            {
                th_pool.addTask(+[](CPUMiner::MiningTask t) { t(); }, std::move(mining_task));
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
            total_nonce += c_batch;
            hash_cnt += c_batch;
        }

        th_pool.wait();
        task_timer.UpdateEndTime();
        AddHashCount(hash_cnt);

        //on new share target recalc previous pack
        if(is_st.load(std::memory_order_acquire)) 
        {
            UpdateST();
            i = start_i;
            total_nonce = start_nonce;
            continue;
        }
    }
}

/**
 * @brief Updates share target - set flag
 */
void CPUMiner::UpdateShareTarget()
{
    is_st.store(true, std::memory_order_release);
}

/**
 * @brief private func. Updates share target
 */
void CPUMiner::UpdateST()
{
    is_st.store(false, std::memory_order_release);
    g_share_target.Get(share_target);
}