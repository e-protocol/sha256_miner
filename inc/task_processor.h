#ifndef TASK_PROCESSOR_H
#define TASK_PROCESSOR_H

#include "cpu_miner.h"
#include "gpu_miner.h"

/**
 * @brief class for operating cpu miner pool
 * @param size number of miners, recommended to set number for 100% gpu load
 */
class TaskProcessor : public Miner
{
    TaskMiner task;
    uint64_t grade = 0;
    CPUMiner cpu_miner;
    GPUMiner gpu_miner;
    uint8_t cb_hash[32];
    uint8_t cb_buffer[512];
    JobData job;
    uint32_t en2_ = 0;
    uint32_t start_ = 0;
    uint32_t end_ = start_ + 1000;
    std::atomic<uint64_t> en2_cnt = {0};

public:
    TaskProcessor(uint64_t start, uint64_t end);
    ~TaskProcessor();

    void Start();
    void Stop();
    void Init() override;
    void SetJob(const JobData& j);
    void PrepareShareTarget();
    bool GetIsRun();
    uint64_t GetHashCount();
    void DropHashCount();
    void GetTempLoad(int& temp, int& load);
    uint32_t GetEn2Count();
    uint32_t GetEn2();

private:
    void PrepareNetworkTarget();
    void NbitsToTarget();
    void BuildCoinbaseHash();
    void MerkleRoot();
    void BuildHeader();
    void Run() override;
    uint32_t TargetToNbits(uint32_t* target);
};

#endif /*TASK_PROCESSOR_H*/