#ifndef CPU_MINER_H
#define CPU_MINER_H

#include "sha256.h"
#include "miner.h"
#include "define.h"
#include "timer.hpp"
#include "thread_pool.hpp"

/**
 * @brief cpu miner
 */
class CPUMiner : public Miner
{   
    void sha256_cpu(TaskMiner* task, uint32_t total_nonce, uint32_t id, uint32_t* share_target);
    
    struct MiningTask 
    {
        CPUMiner* parent;
        uint64_t total_nonce;

        void operator()() const 
        {
            for(int k = 0; k < parent->c_batch; ++k) 
            {
                if(!parent->GetRunStatus()) break;
                parent->sha256_cpu(&parent->task, total_nonce, k, parent->share_target);
            }
        }
    };

    TaskMiner task;
    Timer task_timer;
    uint32_t share_target[8];
    std::atomic<bool> is_st = {false};
    ThreadPool<MiningTask> th_pool{CPU_THREADS, [](size_t) {}};
    const size_t c_batch = 1024;

public:   
    void UpdateShareTarget();
    void Init() override;
    
private:
    void Run() override;
    void UpdateST();
};

#endif /*CPU_MINER_H*/