#ifndef A_QUEUE_HPP
#define A_QUEUE_HPP

#include <spinlock.hpp>
#include <condition_variable>
#include <atomic>

/**
 * Description: Asynchronous queue
 * Version:     1.0
 * Author:      E-protocol
 */

template <typename T, size_t CAPACITY>
class AQueue
{
private:
    T buf[CAPACITY];
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
    ASpinLock sp;
    std::condition_variable_any cv_pop; //pop queue
    std::condition_variable_any cv_push; //push queue
    std::atomic<bool> stop = { false };

public:
    AQueue() = default;
    ~AQueue()
    {
        Stop();
    }

    template <typename U>   //universal reference, supports move and copy semantics
    bool Push(U&& task) 
    {
        std::unique_lock<ASpinLock> lock(sp);
        if(count == CAPACITY) return false;
        if(stop.load(std::memory_order_relaxed)) return false;
        cv_push.wait(lock, [this]{ return count < CAPACITY || stop.load(); });
        if(stop.load(std::memory_order_relaxed)) return false;
        
        buf[tail] = std::forward<U>(task);
        tail = (tail + 1) % CAPACITY;
        count++;

        cv_pop.notify_one(); //pop sleeping thread
        return true;
    }

    T Pop(bool& ok) 
    {
        std::unique_lock<ASpinLock> lock(sp);
        if(count == 0 || stop.load(std::memory_order_relaxed))
        {
            ok = false;
            return T();
        } 
        
        T task = std::move(buf[head]);
        head = (head + 1) % CAPACITY;
        count--;

        cv_push.notify_one(); 
        ok = true;
        return task;
    }

    void Clear()
    {
        {
            std::unique_lock<ASpinLock>lock(sp);
            while(count > 0)
            {
                buf[head] = T();
                head = (head + 1) % CAPACITY;
                count--;
            }
            tail = 0;
            head = 0;
        }
        cv_push.notify_all();
    }

    size_t Size() 
    {
        std::unique_lock<ASpinLock>lock(sp);
        return count; 
    }

private:
    void Stop()
    {
        {
            std::unique_lock<ASpinLock> lock(sp);
            stop.store(true, std::memory_order::release);
        }
        cv_push.notify_all();
        cv_pop.notify_all();
    }
};

#endif /*A_QUEUE_HPP*/