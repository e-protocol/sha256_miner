#include "miner.h"

Miner::~Miner()
{
    Stop();
    Wait();
}

/**
 * @brief Start miner
 */
void Miner::Start()
{
    is_run.store(true, std::memory_order_acquire);

    work_thread = std::thread([this]()
    { 
        while(is_run.load(std::memory_order_acquire))
            Run();
    });
}

/**
 * @brief Stop miner
 */
void Miner::Stop()
{
    is_run.store(false, std::memory_order_release);
}

void Miner::Wait()
{
    if(work_thread.joinable()) work_thread.join();
}

/**
 * @brief get run status
 */
bool Miner::GetRunStatus()
{
    return is_run.load(std::memory_order_acquire);
}

/**
 * @brief return miner's hash count
 */
uint64_t Miner::GetHashCount()
{
    uint64_t c = count_.load(std::memory_order_acquire);
    return c;
}

/**
 * @brief set count and time
 */
void Miner::AddHashCount(uint64_t count)
{
    count_.fetch_add(count);
}

/**
 * @brief drop hash count
 */
void Miner::DropHashCount()
{
    count_.store(0, std::memory_order_release);
}