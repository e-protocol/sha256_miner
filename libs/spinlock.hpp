#ifndef SPINLOCK_HPP
#define SPINLOCK_HPP

#include <atomic>
#include <thread>

#if defined(_MSC_VER)
    #include <intrin.h>
    #define CPU_RELAX() _mm_pause()
#elif defined(__GNUC__) || defined(__clang__)
    #if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
        #define CPU_RELAX() __builtin_ia32_pause()
    #elif defined(__arm__) || defined(__aarch64__)
        #define CPU_RELAX() __asm__ __volatile__("yield")
    #else
        #define CPU_RELAX() ((void)0)
    #endif
#else
    #define CPU_RELAX() ((void)0)
#endif

/**
 * @brief Synchronization primitive, supports std::lock_guard, std::unique_lock
 * Better for High Load systems.
 */
class SpinLock
{
protected:
	std::atomic<bool> latch_ = false;
public:
	void lock()
	{
		bool expected = false;

		while (!latch_.compare_exchange_weak(expected, true, std::memory_order_acquire)) 
		{
			 expected = false; 
			 CPU_RELAX();
		}
	}

	void unlock()
	{
		latch_.store(false, std::memory_order_release);
	}
};

/**
 * @brief Adaptive synchronization primitive, supports std::lock_guard, std::unique_lock.
 * Better for I/O, Priority Inversion, Oversubscription threads (virtual threads > core threads)
 */
class ASpinLock : public SpinLock
{
public:
	void lock()
	{
		bool expected = false;
		uint32_t counter = 0;

		while (!latch_.compare_exchange_weak(expected, true, std::memory_order_acquire)) 
		{
			 expected = false; 

			 if(counter < 3000)
			 {
				CPU_RELAX();
				counter++;
			 }
			 else
			 	std::this_thread::yield();
		}
	}
};

#endif /*SPINLOCK_HPP*/