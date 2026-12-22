#ifndef THREAD_POOL_HPP
#define THREAD_POOL_HPP

#include <iostream>
#include <queue>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <functional>

/**
 * Description: Threadpool. Takes any wrapped function and doing callback after task finished.
 * Version:     1.0
 * Author:      E-protocol
 */

template<typename ...Args>
class Task
{
	void(*func)(Args...) = nullptr;
	std::tuple<Args...> args_;
public:
	Task() {}
	Task(void(*f)(Args...), Args&&...args) : func(f)
	{
		args_ = std::make_tuple(std::forward<Args>(args)...);
	}

	Task(Task&& other) noexcept
	{
		func = other.func;
		args_ = other.args_;
	}

	void doTask()
	{
		if(func)
			std::apply(func, args_);
	}

	Task& operator=(Task&& other) noexcept
	{
		if (this != &other)
		{
			func = other.func;
			args_ = other.args_;
		}
		return *this;
	}
};

template<typename ...Args>
class ThreadPool
{
	std::queue<Task<Args...>> tasks; //store tasks
	std::vector<std::thread> pool;
	std::mutex m;
	std::condition_variable cv;
	std::atomic<bool> quit = false;
	std::atomic<int> count = {0};
	std::function<void(size_t)> callback;

public:
	ThreadPool(size_t num, std::function<void(size_t)> c) : callback(c)
	{
		pool.reserve(num);

		for (size_t k = 0; k < num; ++k)
			pool.emplace_back(&ThreadPool::run, this, k);
	}
	~ThreadPool()
	{
		quit = true;
		cv.notify_all();
		clear();

		for (size_t k = 0; k < pool.size(); ++k)
			pool[k].join();

		pool.clear();
	}

	ThreadPool(const ThreadPool& other) = delete;
	ThreadPool& operator=(const ThreadPool& other) = delete;
	ThreadPool(ThreadPool&& other) = delete;
	ThreadPool& operator=(ThreadPool&& other) = delete;

	void addTask(const auto& func, Args&&...args)
	{
		if(quit) return;

		{
			std::lock_guard lock(m);
			tasks.push(Task(func, std::forward<Args>(args)...));
			count.fetch_add(1, std::memory_order_release);
		}
		
		cv.notify_one();
	}

	void clear()
	{
		std::lock_guard lock(m);
		count.fetch_sub(tasks.size(), std::memory_order_release);
		tasks = {};
		cv.notify_all();
	}

	void wait() { while(count.load(std::memory_order_acquire) > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1)); }

private:
	void run(size_t i)
	{
		while(!quit)
		{
			Task<Args...> task;

			{
				std::unique_lock lock(m);
				cv.wait(lock, [this]() { return !tasks.empty() || quit; });

				if(quit) return;
				task = std::move(tasks.front());
				tasks.pop();
			}

			task.doTask();
			callback(i);
			count.fetch_sub(1, std::memory_order_release);
		}
	}
};

#endif /*THREAD_POOL_HPP*/