#include "client.h"
using namespace fast_tcp;

Client::Client(const char* host, uint16_t port)
{
    Setup(host, port);
}

void Client::Setup(const char* host, uint16_t port)
{
    if(host) snprintf(host_, sizeof(host_), "%s", host);
    port_ = port;
    BindEventQueue(evq_);
}

Client::~Client()
{
    evq_.Stop();
    Stop();
}

void Client::Start()
{
    if(port_ == 0) return;

    std::lock_guard<std::mutex> lock(lifecycle_mtx_);

    State st = tcp_state_.load(std::memory_order_acquire);
    if(st != DISCONNECTED) return;

    if(work_thread_.joinable())
        work_thread_.join();

    last_err_ = 0;
    tcp_state_.store(CONNECTING, std::memory_order_release);
    evq_.Reset();
    Log::Write("Client %s:%u: start", host_, port_);
    work_thread_ = std::thread(&Client::Run, this);
}

bool Client::DoStart()
{
    last_err_ = 0;

    auto err_to_str = [](int code) -> const char*
    {
        switch(code)
        {
            case ECONNREFUSED:  return "connection refused";
            case ETIMEDOUT:     return "connection timeout";
            case ENETUNREACH:   return "network unreachable";
            case EHOSTUNREACH:  return "host unreachable";
            case ECONNRESET:    return "connection dropped";
            case EADDRNOTAVAIL: return "address not available";
            default:            return std::system_category().message(code).c_str();
        }
    };

    auto fail = [&](const char* reason, struct addrinfo* res, int err) -> bool
    {
        last_err_ = err;
        Log::Write("Error client %s:%u: %s", host_, port_, reason);
        if(res) freeaddrinfo(res);
        Cleanup();
        return false;
    };

    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    int gai_rc = getaddrinfo(host_, std::to_string(port_).c_str(), &hints, &res);
    if(gai_rc != 0)
    {
        Log::Write("Error client %s:%u: DNS resolution failed (%s)", host_, port_, gai_strerror(gai_rc));
        last_err_ = gai_rc;
        Cleanup();
        return false;
    }

    if(tcp_state_.load(std::memory_order_acquire) != CONNECTING)
        return fail("connection aborted", res, 0);

    sock_ = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if(sock_ < 0)
        return fail("socket creation failed", res, errno);

    int one = 1;
    setsockopt(sock_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    int optval = 1;
    setsockopt(sock_, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof(optval));
    int keepidle = 20, keepintvl = 10, keepcnt = 5;
    setsockopt(sock_, IPPROTO_TCP, TCP_KEEPIDLE, &keepidle, sizeof(keepidle));
    setsockopt(sock_, IPPROTO_TCP, TCP_KEEPINTVL, &keepintvl, sizeof(keepintvl));
    setsockopt(sock_, IPPROTO_TCP, TCP_KEEPCNT, &keepcnt, sizeof(keepcnt));
    setsockopt(sock_, IPPROTO_TCP, TCP_USER_TIMEOUT, &RESP_REQ_TIMEOUT, sizeof(RESP_REQ_TIMEOUT));

    int flags = fcntl(sock_, F_GETFL, 0);
    if(fcntl(sock_, F_SETFL, flags | O_NONBLOCK) < 0)
        return fail("fcntl failed", res, errno);

    epoll_fd_ = epoll_create1(0);
    if(epoll_fd_ < 0) return fail("epoll_create1 failed", res, errno);

    int sfd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if(sfd < 0) return fail("eventfd failed", res, errno);
    stop_fd_.store(sfd, std::memory_order_release);

    epoll_event wake_ev{};
    wake_ev.events = EPOLLIN;
    wake_ev.data.fd = sfd;
    if(epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, sfd, &wake_ev) < 0)
        return fail("epoll_ctl_add wake_fd failed", res, errno);

    if(tcp_state_.load(std::memory_order_acquire) != CONNECTING)
        return fail("connection aborted", res, 0);

    int rc = connect(sock_, res->ai_addr, res->ai_addrlen);
    int conn_err = (rc < 0) ? errno : 0;
    freeaddrinfo(res);

    epoll_event ev{};
    ev.data.fd = sock_;

    if(rc == 0)
    {
        ev.events = EPOLLIN | EPOLLRDHUP;
        if(epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, sock_, &ev) < 0)
            return fail("epoll_ctl_add failed", nullptr, errno);

        txq->Clear();
        State expected = CONNECTING;
        if(!tcp_state_.compare_exchange_strong(expected, CONNECTED, std::memory_order_acq_rel))
            return fail("connection aborted", nullptr, 0);

        evq_.Push({EventType::CONNECTED, unique_id_, {}});
        return true;
    }

    if(conn_err != EINPROGRESS)
        return fail(err_to_str(conn_err), nullptr, conn_err);

    ev.events = EPOLLOUT | EPOLLERR | EPOLLHUP;
    if(epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, sock_, &ev) < 0)
        return fail("epoll_ctl_add failed", nullptr, errno);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
    epoll_event out_ev{};
    int n = 0;

    while(true)
    {
        auto now = std::chrono::steady_clock::now();
        if(now >= deadline) { n = 0; break; }

        int rem_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()
        );
        n = epoll_wait(epoll_fd_, &out_ev, 1, rem_ms);
        if(n < 0 && errno == EINTR) continue;
        break;
    }

    if(tcp_state_.load(std::memory_order_acquire) != CONNECTING || (n > 0 && out_ev.data.fd == sfd))
        return fail("connection aborted", nullptr, 0);
    if(n == 0)
        return fail("connection timeout", nullptr, ETIMEDOUT);
    if(n < 0)
        return fail(std::strerror(errno), nullptr, errno);

    int err = 0;
    socklen_t len = sizeof(err);
    if(getsockopt(sock_, SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0)
    {
        int code = err ? err : errno;
        return fail(err_to_str(code), nullptr, code);
    }

    ev.events = EPOLLIN | EPOLLRDHUP;
    if(epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, sock_, &ev) < 0)
        return fail("epoll_ctl_mod failed", nullptr, errno);

    txq->Clear();
    State expected = CONNECTING;
    if(!tcp_state_.compare_exchange_strong(expected, CONNECTED, std::memory_order_acq_rel))
        return fail("connection aborted", nullptr, 0);

    evq_.Push({EventType::CONNECTED, unique_id_, {}});
    return true;
}

void Client::Run()
{
    if(!DoStart()) 
    {
        evq_.Push({EventType::DISCONNECTED, unique_id_, {}, last_err_});
        return;
    }

    int sfd = stop_fd_.load(std::memory_order_acquire);

    while(tcp_state_.load(std::memory_order_acquire) == CONNECTED)
    {
        int n = epoll_wait(epoll_fd_, events, TCP_MAX_EVENTS, is_rx_full_ ? 1 : -1);

        if(n < 0)
        {
            if(errno == EINTR) continue;
            last_err_ = errno;
            break;
        }

        if(is_rx_full_ && !DoRead()) break;
        bool ok = true;

        for(int i = 0; i < n; i++)
        {
            if(events[i].data.fd == sfd)
            {
                ok = false;
                break;
            }

            if(events[i].events & EPOLLERR)
            {
                int err = 0;
                socklen_t len = sizeof(err);
                getsockopt(sock_, SOL_SOCKET, SO_ERROR, &err, &len);
                last_err_ = err ? err : ECONNRESET;
                Log::Write("Error client %s:%u: Socket error (%d: %s)", 
                           host_, port_, last_err_, std::strerror(last_err_));
                ok = false;
                break;
            }
            else if(events[i].events & (EPOLLHUP | EPOLLRDHUP))
            {
                if(last_err_ == 0) last_err_ = ECONNRESET;
                ok = false;
                break;
            }

            if(events[i].data.fd == sock_)
            {
                if((events[i].events & EPOLLIN) && !DoRead())
                {
                    Log::Write("Error client %s:%u: socket read", host_, port_);
                    ok = false;
                    break;
                }

                if((events[i].events & EPOLLOUT) && !DoWrite())
                {
                    Log::Write("Error client %s:%u: socket write", host_, port_);
                    ok = false;
                    break;
                }
            }
        }
        if(!ok) break;
    }

    tcp_state_.store(DISCONNECTING, std::memory_order_release);
    Cleanup();
    evq_.Push({EventType::DISCONNECTED, unique_id_, {}, last_err_});
}

bool Client::Wait(Event& ev, size_t ms) { return evq_.WaitAndPop(ev, ms); }