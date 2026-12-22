#ifndef LOG_HPP
#define LOG_HPP

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>
#include <algorithm>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <thread>
#include <filesystem>

/**
 * Description: High-performance lock-free logger with a rotating file queue.
 *              Rotates log files when the active file reaches its size limit.
 *              Always rotates logs on startup regardless of the active file's size.
 * Version:     1.0
 * Author:      E-protocol
 */

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    #include <immintrin.h>
    inline void cpu_pause() {
        _mm_pause();
    }
#elif defined(__aarch64__) || defined(__arm__)
    inline void cpu_pause() {
        asm volatile("yield" ::: "memory");
    }
#else
    #include <thread>
    inline void cpu_pause() {
        std::this_thread::yield();
    }
#endif


template <size_t CAPACITY = (1 << 20)>
class SPSCQueue
{
    static_assert((CAPACITY & (CAPACITY - 1)) == 0, "SPSCQueue: CAPACITY must be power of 2!");
    static_assert(CAPACITY >= 1024, "SPSCQueue: CAPACITY is too small!");
    static constexpr size_t Mask = CAPACITY - 1;
    static constexpr uint32_t SKIP_MARKER = 0xFFFFFFFFu;
    static constexpr size_t align8(size_t n) noexcept { return (n + 7) & ~size_t(7); }
    static constexpr size_t HEADER_SIZE = sizeof(uint32_t);

public:
    SPSCQueue() noexcept = default;
    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;

    /**
     * @brief Allocate continious block with payload_size - Producer Call
     * @return Ptr to write data or nullptr on buffer overflow
     */
    [[nodiscard]] std::byte* PrepareWrite(uint32_t payload_size) noexcept
    {
        const size_t total_block = align8(HEADER_SIZE + payload_size);
        if(total_block > CAPACITY / 2) return nullptr;

        size_t w = write_idx_.load(std::memory_order_relaxed);
        size_t free_space = CAPACITY - (w - read_idx_cache_);

        if(free_space < total_block) 
        {
            read_idx_cache_ = read_idx_.load(std::memory_order_acquire);
            free_space = CAPACITY - (w - read_idx_cache_);
            if(free_space < total_block) return nullptr; //no free space
        }

        const size_t offset = w & Mask;
        const size_t tail_space = CAPACITY - offset;

        //if block cannot be insert - miss tail and write 0
        if(tail_space < total_block)
        {
            if(free_space < tail_space + total_block) 
            {
                read_idx_cache_ = read_idx_.load(std::memory_order_acquire);
                free_space = CAPACITY - (w - read_idx_cache_);
                if(free_space < tail_space + total_block) return nullptr;
            }

            //write miss marker in tail (if tail has at least 4 bytes)
            if(tail_space >= HEADER_SIZE)
                *reinterpret_cast<uint32_t*>(&buffer_[offset]) = SKIP_MARKER;

            w += tail_space;
            pending_write_idx_ = w;
            //write payload length at buffer beginning (index 0)
            *reinterpret_cast<uint32_t*>(&buffer_[0]) = payload_size;
            return &buffer_[HEADER_SIZE];
        }

        pending_write_idx_ = w;
        *reinterpret_cast<uint32_t*>(&buffer_[offset]) = payload_size;
        return &buffer_[offset + HEADER_SIZE];
    }

    /**
     * @brief Public written data for back thread - Producer Call
     */
    void CommitWrite(uint32_t payload_size) noexcept 
    {
        const size_t total_block = align8(HEADER_SIZE + payload_size);
        write_idx_.store(pending_write_idx_ + total_block, std::memory_order_release);
    }

    /**
     * @brief Check next message exists - Consumer Call
     * @param[out] out_size payload size
     * @return Ptr to payload or nullptr if queue empty
     */
    [[nodiscard]] const std::byte* PrepareRead(uint32_t& out_size) noexcept 
    {
        size_t r = read_idx_.load(std::memory_order_relaxed);
        if(r == write_idx_cache_) 
        {
            write_idx_cache_ = write_idx_.load(std::memory_order_acquire);
            if(r == write_idx_cache_) return nullptr;
        }

        const size_t offset = r & Mask;
        const size_t tail_space = CAPACITY - offset;

        //if tail has less than 4 bytes or SKIP_MARKER - jump to 0
        if(tail_space < HEADER_SIZE || *reinterpret_cast<const uint32_t*>(&buffer_[offset]) == SKIP_MARKER) 
        {
            r += tail_space;
            read_idx_.store(r, std::memory_order_release);
            
            // Re-check that producer already committed the block at index 0!
            write_idx_cache_ = write_idx_.load(std::memory_order_acquire);
            if(r == write_idx_cache_) return nullptr;

            out_size = *reinterpret_cast<const uint32_t*>(&buffer_);
            pending_read_idx_ = r;
            return &buffer_[HEADER_SIZE];
        }

        out_size = *reinterpret_cast<const uint32_t*>(&buffer_[offset]);
        pending_read_idx_ = r;
        return &buffer_[offset + HEADER_SIZE];
    }

    /**
     * @brief Free block in buffer after read - Consumer Call
     */
    void CommitRead(uint32_t payload_size) noexcept 
    {
        const size_t total_block = align8(HEADER_SIZE + payload_size);
        read_idx_.store(pending_read_idx_ + total_block, std::memory_order_release);
    }

    void Reset() noexcept
    {
        write_idx_.store(0, std::memory_order_relaxed);
        read_idx_cache_ = 0;
        pending_write_idx_ = 0;
        read_idx_.store(0, std::memory_order_relaxed);
        write_idx_cache_ = 0;
        pending_read_idx_ = 0;
        producer_done.store(false, std::memory_order_relaxed);
    }

    std::atomic<bool> producer_done{false}; //flag for safe queue clearing on work thread stop

private:
    //Producer's Cash line
    alignas(64) std::atomic<size_t> write_idx_{0};
    size_t read_idx_cache_{0};
    size_t pending_write_idx_{0};

    //Consumer's Cash line
    alignas(64) std::atomic<size_t> read_idx_{0};
    size_t write_idx_cache_{0};
    size_t pending_read_idx_{0};

    alignas(64) std::byte buffer_[CAPACITY]; //Ring buffer
};

//Log
//------------------------------------------------------------------------------------------------


#if defined(_MSC_VER)
    #include <intrin.h>
#elif defined(__x86_64__) || defined(__i386__)
    #include <x86intrin.h>
#endif

class Log
{
    // =========================================================================
    // Configuration Block
    // =========================================================================
    using Queue = SPSCQueue<(1 << 20)>; // 1 MB per thread
    static constexpr size_t MAX_FILE_SIZE = 10 * 1024 * 1024;
    static constexpr size_t MAX_FILES = 10;
    static constexpr size_t MAX_THREADS = 32;
    static constexpr size_t WRITE_INTERVAL = 200;      //mcs
    static constexpr const char* DIR       = "logs";   //directory path + directory name (i.e.: "logs" will create dir log near app binary)
    static constexpr const char* FILE_BASE = "log";    //filename without extension (i.e.: "logs/server")
    static constexpr const char* FILE_EXT  = "txt";    //file extension
    // =========================================================================
    using DecodeFn = size_t(*)(FILE* file, const char* fmt, const std::byte* args_buf);

    struct RecordHeader
    {
        uint64_t tsc;
        const char* fmt;
        DecodeFn decode;
    };

    struct QueueSlot
    {
        std::atomic<bool> active;
        Queue queue;

        QueueSlot() noexcept : active(false) {}
    };

    inline static QueueSlot slots_[MAX_THREADS];

    static Queue* AcquireSlot() noexcept
    {
        for(size_t i = 0; i < MAX_THREADS; ++i)
        {
            bool expected = false;
            if(slots_[i].active.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
            {
                slots_[i].queue.Reset();
                return &slots_[i].queue;
            }
        }
        return nullptr;
    }

    struct ThreadQueueHolder
    {
        Queue* queue = nullptr;

        ThreadQueueHolder() noexcept
        {
            queue = Log::AcquireSlot();
        }

        ~ThreadQueueHolder() noexcept
        {
            if(queue) queue->producer_done.store(true, std::memory_order_release);
        }
    };

public:
    template <typename... Args>
    static void Write(const char* fmt, const Args&... args) noexcept
    {
        thread_local ThreadQueueHolder holder;

        if(!holder.queue) return;
        const uint32_t args_size = static_cast<uint32_t>((0 + ... + ArgSize(args)));
        const uint32_t total_payload = sizeof(RecordHeader) + args_size;

        std::byte* dst = nullptr;
        while((dst = holder.queue->PrepareWrite(total_payload)) == nullptr) cpu_pause();

        RecordHeader header{ ReadTSC(), fmt, &DecodeAndPrint<std::decay_t<Args>...> };
        std::memcpy(dst, &header, sizeof(RecordHeader));

        std::byte* arg_ptr = dst + sizeof(RecordHeader);
        (EncodeArg(arg_ptr, args), ...);
        holder.queue->CommitWrite(total_payload);
    }

private:
    // --- Fast CPU timestamp ---
    static uint64_t ReadTSC() noexcept
    {
    #if defined(_MSC_VER) || defined(__x86_64__) || defined(__i386__)
        return __rdtsc();
    #else
        return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    #endif
    }

    // --- Argument size calculation ---
    template <typename T>
    static constexpr size_t ArgSize(const T& val) noexcept
    {
        using D = std::decay_t<T>;
        if constexpr(std::is_same_v<D, const char*> || std::is_same_v<D, char*>)
            return val ? (std::strlen(val) + 1) : 7; // "(null)\0" = 7 bytes
        else if constexpr(std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view>)
            return val.size() + 1;
        else
            return sizeof(D);
    }

    // --- Argument serialization (Frontend) ---
    template <typename T>
    static void EncodeArg(std::byte*& dst, const T& val) noexcept
    {
        using D = std::decay_t<T>;
        if constexpr(std::is_same_v<D, const char*> || std::is_same_v<D, char*>)
        {
            if(val)
            {
                const size_t len = std::strlen(val) + 1;
                std::memcpy(dst, val, len);
                dst += len;
            }
            else
            {
                std::memcpy(dst, "(null)", 7);
                dst += 7;
            }
        }
        else if constexpr(std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view>)
        {
            std::memcpy(dst, val.data(), val.size());
            dst[val.size()] = std::byte{0};
            dst += val.size() + 1;
        }
        else
        {
            std::memcpy(dst, &val, sizeof(D));
            dst += sizeof(D);
        }
    }

    // --- Argument deserialization (Backend) ---
    template <typename T>
    static auto DecodeArg(const std::byte*& src) noexcept
    {
        if constexpr(std::is_same_v<T, const char*> || std::is_same_v<T, char*> ||
                      std::is_same_v<T, std::string> || std::is_same_v<T, std::string_view>)
        {
            const char* str = reinterpret_cast<const char*>(src);
            src += std::strlen(str) + 1;
            return str; // Returns const char* directly for printf %s!
        }
        else
        {
            T val;
            std::memcpy(&val, src, sizeof(T));
            src += sizeof(T);
            return val;
        }
    }

   template <typename... Args>
    static size_t DecodeAndPrint(FILE* file, const char* fmt, const std::byte* args_buf)
    {
        size_t written = 0;
        if constexpr (sizeof...(Args) == 0)
        {
            if(std::fputs(fmt, file) >= 0) written += std::strlen(fmt);
        }
        else
        {
            auto args_tuple = std::tuple<decltype(DecodeArg<Args>(args_buf))...>{ DecodeArg<Args>(args_buf)... };
            int res = std::apply([file, fmt](const auto&... unpacked)
            {
                return std::fprintf(file, fmt, unpacked...);
            }, args_tuple);
            if(res > 0) written += static_cast<size_t>(res);
        }
        if(std::fputc('\n', file) != EOF) written += 1;
        return written;
    }

    class BackendWorker
    {
        FILE* file_ = nullptr;
        std::atomic<bool> stop_{false};
        std::thread thread_;
        std::filesystem::path log_dir_;

        // TSC calibration variables
        uint64_t base_tsc_ = 0;
        std::time_t base_time_ = 0;
        double tsc_freq_ = 1.0;

        // Timestamp cache (re-formats string only once per second!)
        std::time_t cached_sec_ = 0;
        char cached_time_str_[32] = {0};
        size_t cached_time_len_ = 0;
        size_t current_bytes_ = 0;

    public:
        BackendWorker()
        {
            InitLogDir();
            RotateFiles();
            CalibrateTSC();
            thread_ = std::thread(&BackendWorker::Loop, this);
        }

        ~BackendWorker()
        {
            stop_.store(true, std::memory_order_release);
            if(thread_.joinable()) thread_.join();
            DrainAll(); // Flush remaining messages on exit

            if(file_)
            {
                std::fflush(file_);
                std::fclose(file_);
                file_ = nullptr;
            }
        }

    private:

    static std::filesystem::path GetExeDir()
        {
            std::error_code ec;
        #ifdef _WIN32
            wchar_t path[MAX_PATH];
            if(GetModuleFileNameW(nullptr, path, MAX_PATH) > 0)
                return std::filesystem::path(path).parent_path();
        #elif defined(__APPLE__)
            char path[PATH_MAX];
            uint32_t size = sizeof(path);
            if(_NSGetExecutablePath(path, &size) == 0)
                return std::filesystem::weakly_canonical(path, ec).parent_path();
        #else
            auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
            if(!ec) return exe.parent_path();
        #endif
            return std::filesystem::current_path(ec);
        }

        void InitLogDir()
        {
            std::error_code ec;
            std::filesystem::path target(DIR);

            if(!target.empty())
            {
                if(std::filesystem::exists(target, ec) && std::filesystem::is_directory(target, ec))
                {
                    log_dir_ = target;
                    return;
                }
                if(std::filesystem::create_directories(target, ec))
                {
                    log_dir_ = target;
                    return;
                }
            }

            std::filesystem::path fallback_name = target.filename().empty() ? "logs" : target.filename();
            std::filesystem::path fallback_dir = GetExeDir() / fallback_name;

            std::filesystem::create_directories(fallback_dir, ec);
            if(!ec) log_dir_ = fallback_dir;
            else log_dir_ = GetExeDir();
        }

        void MakeFileName(char* buf, size_t buf_size, size_t index) const noexcept
        {
            char file_name[64];
            if(index == 0)
                std::snprintf(file_name, sizeof(file_name), "%s.%s", FILE_BASE, FILE_EXT);
            else
                std::snprintf(file_name, sizeof(file_name), "%s.%zu.%s", FILE_BASE, index, FILE_EXT);

            std::string full_path = (log_dir_ / file_name).string();
            std::snprintf(buf, buf_size, "%s", full_path.c_str());
        }

        void CalibrateTSC()
        {
            using namespace std::chrono;
            auto t0 = steady_clock::now();
            uint64_t c0 = Log::ReadTSC();
            base_time_ = std::time(nullptr);
            std::this_thread::sleep_for(milliseconds(10));

            auto t1 = steady_clock::now();
            uint64_t c1 = Log::ReadTSC();
            double elapsed_sec = duration<double>(t1 - t0).count();

            base_tsc_ = c0;
            tsc_freq_ = (elapsed_sec > 0.0) ? (static_cast<double>(c1 - c0) / elapsed_sec) : 1.0;
        }

        size_t WriteTimestamp(uint64_t tsc)
        {
            std::time_t msg_sec = base_time_ + static_cast<std::time_t>((tsc - base_tsc_) / tsc_freq_);
            if(msg_sec != cached_sec_)
            {
                cached_sec_ = msg_sec;
                std::tm timeinfo;
            #ifdef _WIN32
                localtime_s(&timeinfo, &msg_sec);
            #else
                localtime_r(&msg_sec, &timeinfo);
            #endif
                cached_time_len_ = std::strftime(cached_time_str_, sizeof(cached_time_str_), "[%d.%m.%y][%H:%M:%S]  ", &timeinfo);
            }
            std::fputs(cached_time_str_, file_);
            return cached_time_len_;
        }

        void RotateFiles()
        {
            if(file_)
            {
                std::fflush(file_);
                std::fclose(file_);
                file_ = nullptr;
            }

            char old_name[512];
            char new_name[512];

            //remove the oldest file if exists
            MakeFileName(old_name, sizeof(old_name), MAX_FILES - 1);
            std::remove(old_name);

            //move chain files log.8 -> log.9, ..., log.txt -> log.1.txt
            for(size_t i = MAX_FILES - 1; i > 0; --i)
            {
                MakeFileName(old_name, sizeof(old_name), i - 1);
                MakeFileName(new_name, sizeof(new_name), i);
                std::remove(new_name);
                std::rename(old_name, new_name);
            }

            //create clean log.txt
            MakeFileName(new_name, sizeof(new_name), 0);
            file_ = std::fopen(new_name, "w");
            if (file_) std::setvbuf(file_, nullptr, _IOFBF, 65536);
            current_bytes_ = 0;
        }

        void RotateIfNeeded()
        {
            if(current_bytes_ < MAX_FILE_SIZE || !file_) return;
            RotateFiles();
        }

        bool DrainAll()
        {
            if(!file_) return false;
            bool had_data = false;

            const std::byte* heads[MAX_THREADS] = { nullptr };
            uint32_t sizes[MAX_THREADS] = { 0 };

            //Look for head in every active queue
            for(size_t i = 0; i < MAX_THREADS; ++i)
                if(slots_[i].active.load(std::memory_order_acquire))
                    heads[i] = slots_[i].queue.PrepareRead(sizes[i]);

            //Always print message with the smallest tsc
            while(true)
            {
                size_t best_idx = MAX_THREADS;
                uint64_t min_tsc = UINT64_MAX;

                for(size_t i = 0; i < MAX_THREADS; ++i)
                    if(heads[i])
                    {
                        const uint64_t tsc = reinterpret_cast<const RecordHeader*>(heads[i])->tsc;
                        if(tsc < min_tsc)
                        {
                            min_tsc = tsc;
                            best_idx = i;
                        }
                    }

                if(best_idx == MAX_THREADS) break;

                had_data = true;
                const auto* header = reinterpret_cast<const RecordHeader*>(heads[best_idx]);
                const std::byte* args_buf = heads[best_idx] + sizeof(RecordHeader);

                current_bytes_ += WriteTimestamp(header->tsc);
                current_bytes_ += header->decode(file_, header->fmt, args_buf);

                slots_[best_idx].queue.CommitRead(sizes[best_idx]);
                RotateIfNeeded();

                heads[best_idx] = slots_[best_idx].queue.PrepareRead(sizes[best_idx]);
            }

            //return slot to pool, if thread finished and queue is empty
            for(size_t i = 0; i < MAX_THREADS; ++i)
            {
                if(slots_[i].active.load(std::memory_order_acquire) &&
                   slots_[i].queue.producer_done.load(std::memory_order_acquire))
                {
                    uint32_t dummy = 0;
                    if(slots_[i].queue.PrepareRead(dummy) == nullptr &&
                       slots_[i].queue.PrepareRead(dummy) == nullptr)
                    {
                        slots_[i].active.store(false, std::memory_order_release);
                    }
                }
            }

            return had_data;
        }

        void Loop()
        {
            bool is_flush = false;

            while(!stop_.load(std::memory_order_acquire))
            {
                if(DrainAll()) is_flush = true;
                else
                {
                    if(is_flush && file_)
                    {
                        std::fflush(file_);
                        is_flush = false;
                    }
                    std::this_thread::sleep_for(std::chrono::microseconds(WRITE_INTERVAL));
                }
            }
        }
    };

    inline static BackendWorker worker; // Starts background thread once
};

#endif /*LOG_HPP*/