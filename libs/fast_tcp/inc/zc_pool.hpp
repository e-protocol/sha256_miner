#ifndef ZC_POOL_HPP
#define ZC_POOL_HPP

#include <cassert>
#include <atomic>
#include <cstddef>

/**
 * Description: For arrays use std::array<T, SIZE>. Ex: ZCPool<std::array<int, 4096>, 10> pool;
 * Version:     1.0
 * Author:      E-protocol
 * NOTE!
 * 1) For 1 Writer - MultiReaders use Queue to store block pointers
 * 2) Don't modify data in Readers
 * 3) Don't use T types, which not support overwrite state (ex: const)
 * 4) Use only local ZCPtr ptr, to garantee Release() call on exit func()
 * 5) Destructor ZCPool must be called only after all threads.join()
 */

/**
 * @brief Zero-copy intrusive pointer
 */
template<typename T>
class ZCPtr
{
    template<typename U, size_t CAPACITY> friend class ZCPool;
    struct CtrlBlock
    {
        int index;
        std::atomic<int> counter = {0};
        T obj;
    };
    CtrlBlock* block = nullptr;

    /**
     * @brief Decrement copy counter or free memory
     */
    void Release() noexcept
    {
        if(!block) return;
        if(block->counter.fetch_sub(1, std::memory_order_acq_rel) == 1)
            delete block;
    }

    /**
     * @brief Add copy counter
     */
    void AddRef() const noexcept { if(block) block->counter.fetch_add(1, std::memory_order_relaxed); } 

    /**
     * @brief allocate memory to block
     */
    template<typename...Args>
    static ZCPtr Make(int i, Args&&...args)
    {
        ZCPtr p;
        p.block = new CtrlBlock{i, 1, T(std::forward<Args>(args)...)};
        return p;
    }

public:
    ZCPtr() noexcept = default;
    ~ZCPtr() { Release(); } 
    
    ZCPtr(const ZCPtr& other) noexcept : block(other.block) { AddRef(); }   //copy constructor
    ZCPtr& operator=(const ZCPtr& other) noexcept                           //copy operator
    {
        if(block != other.block)
        {
            Release();
            block = other.block;
            AddRef();
        }
        return *this;
    }

    ZCPtr(ZCPtr&& other) noexcept : block(other.block) { other.block = nullptr; }   //move constructor
    ZCPtr& operator=(ZCPtr&& other) noexcept                                        //move operator
    {
        if(this != &other)
        {
            Release();
            block = other.block;
            other.block = nullptr;
        }
        return *this;
    }

    /**
     * @brief Check if ptr to block is valid
     */
    explicit operator bool() const noexcept { return block != nullptr; }

    /**
     * @brief get count of pointer copies
     */
    int Count() { return !block ? 0 : block->counter.load(std::memory_order_acquire); } 

    decltype(auto) operator[](int i)
    {
        assert(block && "block is nullptr!");
        return block->obj[i];
    }
    decltype(auto) operator[](int i) const 
    {
        assert(block && "block is nullptr!");
        return block->obj[i];
    }

    T* operator->() noexcept
    {
        assert(block && "block is nullptr!");
        return &block->obj;
    }
    const T* operator->() const noexcept  
    {
        assert(block && "block is nullptr!");
        return &block->obj;
    }
};


/**
 * @brief Memory pool of zero-copy blocks
 */
template<typename T, size_t CAPACITY>
class ZCPool
{
    ZCPtr<T> pool[CAPACITY];
    std::atomic<size_t> pos{0};

public:
    template<typename...Args>
    explicit ZCPool(Args&&...args)
    {
        static_assert(CAPACITY > 0, "CAPACITY must be > 0");
        
        for(size_t i = 0; i < CAPACITY; ++i)
            pool[i] = ZCPtr<T>::Make(i, std::forward<Args>(args)...);
    }
    ~ZCPool() = default;
    ZCPool(const ZCPool&) = delete;
    ZCPool& operator=(const ZCPool&) = delete;

    /**
     * @brief Lock-free get intrusive pointer to memory block
     */
    ZCPtr<T> Get() noexcept
    {
        size_t start = pos.fetch_add(1, std::memory_order_relaxed);

        for (size_t i = 0; i < CAPACITY; ++i)
        {
            size_t j = (start + i) % CAPACITY;
            int expected = 1;

            if (pool[j].block->counter.compare_exchange_strong(
                expected, 2, std::memory_order_acquire, std::memory_order_relaxed))
            {
                ZCPtr<T> res;
                res.block = pool[j].block;
                return res;
            }
        }
        return ZCPtr<T>();
    }
};

#endif /*ZC_POOL_HPP*/