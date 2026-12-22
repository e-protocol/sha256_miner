#ifndef SERVER_H
#define SERVER_H

#include "session.h"
#include <mutex>

/**
 * @brief Server. 
 * listen_thread operate with connections attach/detach, WorkerPack operates with each session (read/write) from MAX_SESSIONS 
 * size in worker_thread, which lives in thread_pool
 */
class fast_tcp::Server : public fast_tcp::BaseSession<Server>
{
    struct WorkerPack
    {
        int epoll_fd = -1;
        int stop_fd = -1;                               //descriptor to stop all workers
        uint16_t worker_id = 0;
        std::atomic<size_t> active_count{0};
        std::mutex mtx;
        std::unique_ptr<ZCPtr<Session>[]> active_sessions;                //holds active sessions by index
        std::unique_ptr<ZCPool<Session, MAX_SESSIONS>> session_pool;     //holds free sessions by index

        WorkerPack() = default;
        WorkerPack(const WorkerPack&) = delete;
        WorkerPack& operator=(const WorkerPack&) = delete;
    };

    friend class BaseSession<Server>;     
    //Thread pool and workerpacks
    std::vector<std::unique_ptr<WorkerPack>> workers_;
    std::unique_ptr<ThreadPool<Server*, WorkerPack*>> thread_pool_;
    std::atomic<uint32_t> next_gen_{1};
    size_t max_sessions_ = 0;
    size_t max_workers_ = 0;
    std::atomic<int> wake_fd_{-1};

public:
    using Event = fast_tcp::Event<ZCPtr<TCPBuffer>>;
    using QueueType = EventQueue<Event, MAX_SESSIONS * MAX_WORKERS>;

    Server() = default;
    Server(const char* ip, uint16_t port, size_t max_workers = MAX_WORKERS,
            size_t max_sessions = MAX_SESSIONS);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    Server(Server&&) = delete;
    Server& operator=(Server&&) = delete;

    void Setup(const char* ip, uint16_t port, size_t max_workers = MAX_WORKERS, 
            size_t max_sessions = MAX_SESSIONS);
    void Start();
    bool Wait(Event& ev, size_t ms = 0);                                                    ///< wait for event

private:
    QueueType evq_;

    bool DoStart();
    void DoStop();
    void Listen();                                                                          ///< Accepts new connection !!!need timeout to shutdown incative sessions or keep alive forever
    void Cleanup();                                                                         ///< Close socket and all epoll for each WorkerPack
    static void WorkerRoutine(Server* srv, WorkerPack* pack);
    void GetPack(WorkerPack*& target_pack, ZCPtr<Session>& session, size_t& ii);            ///< Get free session
    ZCPtr<Session> GetSession(uint64_t session_id);                                         ///< Get session ptr fast for 0(1).
    void StopWorkersAndCleanup();
};

#endif /*SERVER_H*/