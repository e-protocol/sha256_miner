#ifndef TIMER_HPP
#define TIMER_HPP

#include <cstdint>
#include <chrono>
#include <thread>

class Timer
{
    std::chrono::_V2::system_clock::time_point start;
    std::chrono::_V2::system_clock::time_point end;
public:
    void UpdateStartTime()
    {
        start = std::chrono::high_resolution_clock::now();
    }

    void UpdateEndTime()
    {
        end = std::chrono::high_resolution_clock::now();
    }

    int64_t GetTimeMicros()
    {
        return std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
    }

    int64_t GetTimeMillis()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    }

    int64_t GetTimeSeconds()
    {
        return std::chrono::duration_cast<std::chrono::seconds>(end - start).count();
    }

    static void DelayMicros(uint64_t time)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(time));
    }

    static void DelayMillis(uint64_t time)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(time));
    }
};

#endif /*TIMER_HPP*/