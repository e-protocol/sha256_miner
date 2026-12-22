#ifndef MINER_H
#define MINER_H

#include <atomic>
#include <thread>

/**
 * @brief virtial class to ctrl specific miner
 */
class Miner
{
    std::atomic<bool> is_run = false;
    std::thread work_thread;
    std::atomic<uint64_t> count_ = {0};

public:
    virtual ~Miner();
    void Start();
    void Stop();
    void Wait();
    uint64_t GetHashCount();
    void DropHashCount();

protected:
    virtual void Init() = 0;
    virtual void Run() = 0;
    bool GetRunStatus();
    void AddHashCount(uint64_t count);
};

#endif /*MINER_H*/