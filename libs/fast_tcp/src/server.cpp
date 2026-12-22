#include "server.h"
#include <cassert>
using namespace fast_tcp;

Server::Server(const char* ip, uint16_t port, size_t max_workers, size_t max_sessions) 
{
    Setup(ip, port, max_workers, max_sessions);
}

Server::~Server()
{
    evq_.Stop();
    Stop();
}

void Server::Setup(const char* ip, uint16_t port, size_t max_workers, size_t max_sessions)
{
    assert(workers_.empty() && !thread_pool_);
    assert(max_workers > 0 && max_workers <= MAX_WORKERS && "Invalid max_threads count!");
    assert(max_sessions > 0 && max_sessions <= MAX_SESSIONS && "Invalid max_sessions count!");
    
    port_ = port;
    max_workers_ = max_workers;
    max_sessions_ = max_sessions;
    thread_pool_ = std::make_unique<ThreadPool<Server*, WorkerPack*>>(max_workers, [](size_t) {});
    
    if(ip) std::snprintf(host_, sizeof(host_), "%s", ip);
    workers_.reserve(max_workers);

    for(size_t i = 0; i < max_workers; ++i) 
    {
        auto pack = std::make_unique<WorkerPack>();
        pack->worker_id = static_cast<uint16_t>(i);
        pack->session_pool = std::make_unique<ZCPool<Session, MAX_SESSIONS>>();
        pack->active_sessions = std::make_unique<ZCPtr<Session>[]>(MAX_SESSIONS);
        std::vector<ZCPtr<Session>> temp(max_sessions_);

        for(size_t j = 0; j < max_sessions_; ++j)
        {
            temp[j] = pack->session_pool->Get();

            if(!temp[j])    break;
            else            temp[j]->id_ = j;     
        }
        workers_.push_back(std::move(pack));
    }
}

void Server::Start()
{
    if(port_ == 0) return;

    std::lock_guard<std::mutex> lock(lifecycle_mtx_);

    State st = tcp_state_.load(std::memory_order_acquire);
    if(st == CONNECTED || st == CONNECTING) return;

    if(work_thread_.joinable())
        work_thread_.join();

    last_err_ = 0;
    tcp_state_.store(CONNECTING, std::memory_order_release);
    evq_.Reset();
    Log::Write("Server %s:%u: start", host_, port_);
    work_thread_ = std::thread(&Server::Listen, this);
}

bool Server::DoStart()
{
    auto fail = [&](const char* reason, int err) -> bool
    {
        last_err_ = err;
        Log::Write("Error Server %s:%u: %s (%s)", host_, port_, reason, err ? std::strerror(err) : "aborted");

        State prev = tcp_state_.load(std::memory_order_acquire);
        while(prev == CONNECTING || prev == CONNECTED || prev == DISCONNECTING)
        {
            if(tcp_state_.compare_exchange_weak(prev, CLEANING, std::memory_order_acq_rel))
            {
                Cleanup();
                evq_.Push({EventType::DISCONNECTED, 0, {}, last_err_});
                break;
            }
        }
        return false;
    };

    for(auto& pack : workers_) 
    {
        pack->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
        if(pack->epoll_fd < 0)
            return fail("couldn't create epoll", errno);

        pack->stop_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if(pack->stop_fd < 0)
            return fail("couldn't create eventfd", errno);

        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.ptr = nullptr;

        if(epoll_ctl(pack->epoll_fd, EPOLL_CTL_ADD, pack->stop_fd, &ev) < 0)
            return fail("couldn't add eventfd to epoll", errno);
    }

    int listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(listen_fd < 0) 
        return fail("couldn't create socket", errno);

    epoll_fd_ = listen_fd;

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(listen_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
    setsockopt(listen_fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
    int keepidle = 20, keepintvl = 10, keepcnt = 5;
    setsockopt(listen_fd, IPPROTO_TCP, TCP_KEEPIDLE, &keepidle, sizeof(keepidle));
    setsockopt(listen_fd, IPPROTO_TCP, TCP_KEEPINTVL, &keepintvl, sizeof(keepintvl));
    setsockopt(listen_fd, IPPROTO_TCP, TCP_KEEPCNT, &keepcnt, sizeof(keepcnt));
    setsockopt(listen_fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &RESP_REQ_TIMEOUT, sizeof(RESP_REQ_TIMEOUT));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);

    if(host_[0] == '\0' || std::strncmp(host_, "0.0.0.0", 15) == 0) 
        addr.sin_addr.s_addr = INADDR_ANY;
    else if(inet_pton(AF_INET, host_, &addr.sin_addr) <= 0)
        return fail("couldn't set socket addr", EINVAL);

    if(bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) 
        return fail("couldn't bind socket", errno);

    if(listen(listen_fd, SOMAXCONN) < 0) 
        return fail("couldn't start socket listen", errno);

    int wfd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if(wfd < 0)
        return fail("couldn't create wake eventfd", errno);
    wake_fd_.store(wfd, std::memory_order_release);

    State expected = CONNECTING;
    if(!tcp_state_.compare_exchange_strong(expected, CONNECTED, std::memory_order_acq_rel))
        return fail("server start aborted", 0);

    for(auto& pack : workers_)
        thread_pool_->addTask(&Server::WorkerRoutine, this, pack.get());

    evq_.Push({EventType::CONNECTED, 0, {}});
    return true;
}

void Server::DoStop()
{
    std::lock_guard<std::mutex> lock(lifecycle_mtx_);

    State st = tcp_state_.load(std::memory_order_acquire);
    if(st != DISCONNECTED && st != DISCONNECTING && st != CLEANING)
    {
        tcp_state_.store(DISCONNECTING, std::memory_order_release);

        int wfd = wake_fd_.load(std::memory_order_acquire);
        if(wfd >= 0)
        {
            uint64_t one = 1;
            ssize_t ignored = ::write(wfd, &one, sizeof(one));
            (void)ignored;
        }
    }

    if(work_thread_.joinable() && work_thread_.get_id() != std::this_thread::get_id())
        work_thread_.join();
}

void Server::GetPack(WorkerPack*& target_pack, ZCPtr<Session>& session, size_t& ii)
{
    target_pack = nullptr;

    for(size_t i = 0; i < workers_.size(); ++i)
    {
        size_t idx = (ii + i) % workers_.size();
        auto& pack = workers_[idx];

        session = pack->session_pool->Get();

        if(session)
        {
            target_pack = pack.get();
            ii = (idx + 1) % workers_.size();
            break;
        }
    }
}

void Server::Listen()
{
    if(!DoStart()) return;

    int accept_epoll = epoll_create1(EPOLL_CLOEXEC);

    if(accept_epoll < 0)
    {
        last_err_ = errno;
        Log::Write("Error Server %s:%u: accept epoll_create1 failed (%s)", host_, port_, std::strerror(last_err_));
        State expected = CONNECTED;
        if(tcp_state_.compare_exchange_strong(expected, CLEANING, std::memory_order_acq_rel))
        {
            Cleanup();
            evq_.Push({EventType::DISCONNECTED, 0, {}, last_err_});
        } 
        return;
    }

    int wfd = wake_fd_.load(std::memory_order_acquire);
    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = epoll_fd_;
    epoll_ctl(accept_epoll, EPOLL_CTL_ADD, epoll_fd_, &ev);

    ev.data.fd = wfd;
    epoll_ctl(accept_epoll, EPOLL_CTL_ADD, wfd, &ev);

    size_t ii = 0;
    epoll_event events[2];

    while(tcp_state_.load(std::memory_order_acquire) == CONNECTED)
    {
        int n = epoll_wait(accept_epoll, events, 2, -1);
        if(n < 0)
        {
            if(errno == EINTR) continue;
            last_err_ = errno;
            break;
        }

        bool stop_requested = false;
        for(int i = 0; i < n; ++i)
        {
            if(events[i].data.fd == wfd)
            {
                stop_requested = true;
                break;
            }
        }
        if(stop_requested) break;

        while(tcp_state_.load(std::memory_order_acquire) == CONNECTED)
        {
            sockaddr_in client_addr{};
            socklen_t len = sizeof(client_addr);
            int sock = accept4(epoll_fd_, (sockaddr*)&client_addr, &len, SOCK_NONBLOCK);

            if(sock < 0)
            {
                if(errno == EAGAIN || errno == EWOULDBLOCK) break;
                if(errno == EINTR || errno == ECONNABORTED) continue;
                if(errno == EMFILE || errno == ENFILE)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    break;
                }
                last_err_ = errno;
                stop_requested = true;
                break;
            }

            char ip_str[INET_ADDRSTRLEN]{};
            inet_ntop(AF_INET, &client_addr.sin_addr, ip_str, sizeof(ip_str));
            uint16_t client_port = ntohs(client_addr.sin_port);

            ZCPtr<Session> session;
            WorkerPack* target_pack = nullptr;
            GetPack(target_pack, session, ii);

            if(!session || !target_pack)
            {
                ::close(sock);
                Log::Write("Error server: no free session for %s:%u", ip_str, client_port);
                continue;
            }

            uint32_t gen = next_gen_.fetch_add(1, std::memory_order_relaxed);
            if(gen == 0) gen = next_gen_.fetch_add(1, std::memory_order_relaxed);

            {
                std::lock_guard<std::mutex> lock(target_pack->mtx);
                int free_slot = -1;
                for(size_t s = 0; s < max_sessions_; ++s)
                {
                    if(!target_pack->active_sessions[s])
                    {
                        free_slot = static_cast<int>(s);
                        break;
                    }
                }

                if(free_slot < 0)
                {
                    ::close(sock);
                    Log::Write("Error server: no free slot for %s:%u", ip_str, client_port);
                    continue;
                }

                session->id_ = free_slot;
                session->gen_ = gen;
                SessionUniqueId su{gen, target_pack->worker_id, static_cast<uint16_t>(free_slot)};
                session->unique_id_ = su.Pack();
                session->port_ = client_port;
                memcpy(session->host_, ip_str, INET_ADDRSTRLEN);
                session->BindEventQueue(evq_);
                session->Attach(sock, target_pack->epoll_fd);

                epoll_event cev{};
                cev.events = EPOLLIN | EPOLLRDHUP;
                cev.data.u64 = (static_cast<uint64_t>(gen) << 32) | static_cast<uint32_t>(free_slot);

                if(epoll_ctl(target_pack->epoll_fd, EPOLL_CTL_ADD, sock, &cev) < 0)
                {
                    session->Stop();
                    continue;
                }

                target_pack->active_sessions[free_slot] = session;
            }

            target_pack->active_count.fetch_add(1, std::memory_order_relaxed);
            evq_.Push({EventType::CONNECTED, session->unique_id_, {}});

            Log::Write("Client connected: %s:%u", ip_str, client_port);
        }

        if(stop_requested) break;
    }

    close(accept_epoll);
    tcp_state_.store(DISCONNECTING, std::memory_order_release);
    StopWorkersAndCleanup();
}

void Server::Cleanup()
{
    int wfd = wake_fd_.exchange(-1, std::memory_order_acq_rel);
    if(wfd >= 0) close(wfd);

    if(epoll_fd_ >= 0)
    {
        close(epoll_fd_);
        epoll_fd_ = -1;
    }

    for(auto& pack : workers_)
    {
        if(pack)
        {
            if(pack->epoll_fd >= 0)
            {
                close(pack->epoll_fd);
                pack->epoll_fd = -1;
            }
            if(pack->stop_fd >= 0)
            {
                close(pack->stop_fd);
                pack->stop_fd = -1;
            }
        }
    }

    tcp_state_.store(DISCONNECTED, std::memory_order_release);
    Log::Write("Server %s:%u: stop", host_, port_);
}

void Server::WorkerRoutine(Server* srv, WorkerPack* pack)
{
    epoll_event events[TCP_MAX_EVENTS];
    bool is_rx = false;
    
    while(srv->tcp_state_.load(std::memory_order_acquire) == CONNECTED) 
    {
        int n = epoll_wait(pack->epoll_fd, events, TCP_MAX_EVENTS, is_rx ? 1 : -1); //wait eternally

        if(n < 0) 
        {
            if(errno == EINTR) continue; //System interrupt
            srv->last_err_ = errno;
            break;
        }

         if(is_rx)
        {
            is_rx = false;

            for(int id = 0; id < srv->max_sessions_; id++)
            {
                ZCPtr<Session> session;
                {
                    std::lock_guard<std::mutex> lock(pack->mtx);
                    session = pack->active_sessions[id];
                }

                if(session && session->is_rx_full_)
                {
                    if(!session->DoRead())
                    {
                        uint32_t closed_gen = session->gen_;
                        uint64_t closed_uid = session->unique_id_;
                        int closed_err = session->last_err_;
                        session->Stop();
                        {
                            std::lock_guard<std::mutex> lock(pack->mtx);
                            Log::Write("Client disconnected: %s:%u", session->host_, session->port_);
                            if(pack->active_sessions[id] && pack->active_sessions[id]->gen_ == closed_gen)
                                pack->active_sessions[id] = ZCPtr<Session>{};
                        }
                        pack->active_count.fetch_sub(1, std::memory_order_relaxed);
                        srv->evq_.Push({EventType::DISCONNECTED, closed_uid, {}, closed_err});
                    }
                    else if(session->is_rx_full_) is_rx = true;
                }
            }
        }
 
        for(int i = 0; i < n; i++) 
        {
            uint64_t tag = events[i].data.u64;
            if(tag == 0) continue;

            uint32_t ev_gen = static_cast<uint32_t>(tag >> 32);
            int id = static_cast<int>(static_cast<uint32_t>(tag & 0xFFFFFFFF));

            if(id < 0 || id >= srv->max_sessions_) continue;

            ZCPtr<Session> session;
            {
                std::lock_guard<std::mutex> lock(pack->mtx);
                session = pack->active_sessions[id];
            }

            if(!session || session->gen_ != ev_gen || session->tcp_state_.load(std::memory_order_acquire) != CONNECTED)
                continue;

            uint32_t ev = events[i].events;
            bool ok = true;

            if(ev & EPOLLERR) 
            {
                int err = 0;
                socklen_t len = sizeof(err);
                getsockopt(session->sock_, SOL_SOCKET, SO_ERROR, &err, &len);
                session->last_err_ = err ? err : ECONNRESET;
                Log::Write("Server %s:%u: session %d error (%d: %s)", 
                           srv->host_, srv->port_, id, session->last_err_, std::system_category().message(session->last_err_).c_str());
                ok = false;
            }
            else 
            {
                if((ev & EPOLLIN) && !session->is_rx_full_)
                {
                    if(!session->DoRead())          ok = false;
                    else if(session->is_rx_full_)   is_rx = true;
                }
                    
                if(ok && (ev & EPOLLOUT) && !session->DoWrite())
                {
                    Log::Write("Error Server %s:%u: session %d write (%s)", 
                               srv->host_, srv->port_, id, std::system_category().message(session->last_err_).c_str());
                    ok = false;
                }

                if(ok && (ev & (EPOLLHUP | EPOLLRDHUP)) && !session->is_rx_full_)
                {
                    if(session->last_err_ == 0) session->last_err_ = ECONNRESET;
                    ok = false;
                }
            }

            if(!ok)
            {
                uint64_t closed_uid = session->unique_id_;
                int closed_err = session->last_err_;
                session->Stop();
                {
                    std::lock_guard<std::mutex> lock(pack->mtx);
                    Log::Write("Client disconnected: %s:%u", session->host_, session->port_);

                    if(pack->active_sessions[id] && pack->active_sessions[id]->gen_ == ev_gen)
                        pack->active_sessions[id] = ZCPtr<Session>{};
                }
                pack->active_count.fetch_sub(1, std::memory_order_relaxed);
                srv->evq_.Push({EventType::DISCONNECTED, closed_uid, {}, closed_err});
            }
        }
    }
}

ZCPtr<Session> Server::GetSession(uint64_t session_id)
{
    if(session_id == 0) return ZCPtr<Session>{}; //invalid handle
    SessionUniqueId su = SessionUniqueId::Unpack(session_id);

    if(su.worker_id >= workers_.size() || su.slot_id >= max_sessions_)
        return ZCPtr<Session>{};

    WorkerPack* pack = workers_[su.worker_id].get();
    std::lock_guard<std::mutex> lock(pack->mtx);
    auto& session = pack->active_sessions[su.slot_id];

    if(session && session->unique_id_ == session_id) return session;
    return ZCPtr<Session>{}; //session is closed or slot is ocсupied by another client
}

bool Server::Wait(Event& ev, size_t ms) { return evq_.WaitAndPop(ev, ms); }

void Server::StopWorkersAndCleanup()
{
    tcp_state_.store(DISCONNECTING, std::memory_order_release);
    uint64_t one = 1;

    for(auto& pack : workers_)
    {
        if(pack && pack->stop_fd >= 0)
        {
            ssize_t ignored = ::write(pack->stop_fd, &one, sizeof(one));
            (void)ignored;
        }
    }

    thread_pool_->clear();
    thread_pool_->wait();

    for(auto& pack : workers_) 
    {
        std::lock_guard<std::mutex> lock(pack->mtx);
        for(size_t i = 0; i < max_sessions_; ++i) 
        {
            if(pack->active_sessions[i]) 
            {
                pack->active_sessions[i]->Stop();
                pack->active_sessions[i] = ZCPtr<Session>();
            }
        }
        pack->active_count.store(0, std::memory_order_release);
    }

    Cleanup();
    evq_.Push({EventType::DISCONNECTED, 0, {}, last_err_});
}