#ifndef EVENT_HPP
#define EVENT_HPP

#include "a_queue.hpp"
#include <mutex>
#include <condition_variable>
#include <cstdint>
#include <chrono>

/**
 * Description: Event queue class to store events, EventT is external struct wich holds EventType
 * Version:     1.0
 * Author:      E-protocol
 */

template<typename EventT, size_t SIZE>
class EventQueue
{
    std::mutex mutex;
    std::condition_variable cv;
    bool is_stop = false;

public:
    ~EventQueue()
    {
        Stop();
        std::lock_guard<std::mutex> lock(mutex);
        q.Clear();
    }

    /**
     * @brief add event to queue
     * @return true on success
     */
    bool Push(EventT ev)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(q.Size() == SIZE || is_stop) return false;
            q.Push(std::move(ev));
        }
        cv.notify_one();
        return true;
    }

    /**
     * @brief wait for new event
     * @param ms wait time in milliseconds, 0 for wait eternaly 
     * @return true on success, and ev will hold event
     */
    bool WaitAndPop(EventT& ev, size_t ms = 0)
    {
        std::unique_lock<std::mutex> lock(mutex);
        bool is_item;
        if(ms > 0) is_item = cv.wait_for(lock, std::chrono::milliseconds(ms), [this] { return q.Size() || is_stop; });
        else       cv.wait(lock, [this] { return q.Size() || is_stop; });        

        if(is_stop && q.Size() == 0)    return false;
        if(ms > 0 && !is_item)          return false;

        bool ok;
        ev = std::move(q.Pop(ok));
        return ok;
    }

    /**
     * @brief stop event queue
     */
    void Stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            is_stop = true;
        }
        cv.notify_all();
    }

    /**
     * @brief allow event queue re-use after Stop()
     */
    void Reset()
    {
        std::lock_guard<std::mutex> lock(mutex);
        q.Clear();
        is_stop = false;
    }

private:
    AQueue<EventT, SIZE> q;
};

//EventSender
//----------------------------------------------------------------------------
template<typename EventT>
class EventSender
{
    using PushFn = bool(*)(void* queue_ptr, EventT&& ev);
    void* queue_ptr_ = nullptr;
    PushFn push_fn_ = nullptr;
public:
    EventSender() = default;

    template<size_t SIZE>
    void Bind(EventQueue<EventT, SIZE>& q)
    {
        queue_ptr_ = &q;
        push_fn_ = [](void* ptr, EventT&& ev) -> bool
        {
            return static_cast<EventQueue<EventT, SIZE>*>(ptr)->Push(std::move(ev));
        };
    }

    bool Push(EventT&& ev) const
    {
        if(!push_fn_) return false;
        return push_fn_(queue_ptr_, std::move(ev));
    }

    bool Push(const EventT& ev) const
    {
        if(!push_fn_) return false;
        EventT copy = ev;
        return push_fn_(queue_ptr_, std::move(copy));
    }

    explicit operator bool() const { return push_fn_ != nullptr; }
};

#endif /*EVENT_HPP*/