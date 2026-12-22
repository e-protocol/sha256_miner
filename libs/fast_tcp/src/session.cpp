#include "session.h"
#include "server.h"
using namespace fast_tcp;

//BaseSession
//------------------------------------------------------------------------------

template<typename Derived>
void BaseSession<Derived>::Stop()
{
    State st = tcp_state_.load(std::memory_order_acquire);
    static_cast<Derived*>(this)->DoStop();
}

template<typename Derived>
bool BaseSession<Derived>::Connected()
{
    return tcp_state_.load(std::memory_order_acquire) == CONNECTED;
}

template class BaseSession<Session>;
template class BaseSession<Server>;

//Session
//------------------------------------------------------------------------------

void Session::Attach(int sock, int epoll_fd)
{
    sock_ = sock;
    epoll_fd_ = epoll_fd;
    last_err_ = 0;
    rx.size = 0;
    tx.size = 0;
    rx_pos = 0;
    is_rx_full_ = false;
    txq->Clear();
    tcp_state_.store(CONNECTED, std::memory_order_release);
}

bool Session::DoRead()
{
    bool is_overflow = false;
    auto compact_rx = [&]() 
    {
        if(rx_pos > 0) 
        {
            size_t remain = rx.size - rx_pos;
            if (remain > 0) memmove(rx.data, rx.data + rx_pos, remain);
            rx.size = remain;
            rx_pos = 0;
        }
    };

    auto parse_rx = [&](size_t start_search) -> bool 
    {
        size_t end = start_search;
        rx_pos = 0;

        while(end < rx.size) 
        {
            if(rx.data[end] == '\n')
            {
                size_t msg_len = end - rx_pos;

                if(msg_len < TCP_PACKAGE_SIZE - 1) 
                {
                    auto msg_buf = rx_pool->Get();

                    if(!msg_buf) 
                    {
                        if(!is_rx_full_) Log::Write("Warning client %s:%u: rx_pool exhausted", host_, port_);
                        compact_rx();
                        return false; 
                    }

                    memcpy(msg_buf->data, rx.data + rx_pos, msg_len);
                    msg_buf->data[msg_len] = '\0';
                    msg_buf->size = msg_len;
                    // Log::Write("Recv: %s", msg_buf->data);

                    if(!ev_sender_.Push(SessionEvent{EventType::PACKAGE, unique_id_, std::move(msg_buf)}))
                    {
                        if(!is_rx_full_) Log::Write("Warning client %s:%u: event queue is full (bound=%d)", host_, port_, (bool)ev_sender_);
                        compact_rx();
                        return false;
                    }
                }
                else
                {
                    Log::Write("Error client %s:%u: Incoming message too long (%zu bytes), disconnecting", host_, port_, msg_len);
                    is_overflow = true;
                    return false;
                }

                rx_pos = end + 1;
            }
            end++;            
        }

        if(rx_pos > 0) compact_rx();
        return true;
    };

    if(rx.size > 0 && !parse_rx(0)) 
    {
        if(is_overflow) return false;       //disconnect!
        return is_rx_full_ = true;
    }
    is_rx_full_ = false;

    while(true) 
    {
        size_t available = TCP_PACKAGE_SIZE - 1 - rx.size;

        if(available == 0)
        {
            Log::Write("Error client %s:%u: rx buffer overflow (no newline), disconnecting", host_, port_);
            return false;
        }

        ssize_t n = recv(sock_, rx.data + rx.size, available, MSG_DONTWAIT);

        if(n > 0) 
        {
            size_t search_from = rx.size;
            rx.size += n;

            if(!parse_rx(search_from)) 
            {
                if(is_overflow) return false; //disconnect!
                return is_rx_full_ = true;    
            }
        } 
        else if(n == 0)
        {
            //EOF peer closed connection
            return false;
        }
        else
        {
            if(errno == EAGAIN || errno == EWOULDBLOCK) return true;
            last_err_ = errno;
            Log::Write("Error client %s:%u: recv error %d", host_, port_, errno);
            return false;
        }
    }
    return true;
}

bool Session::DoWrite()
{
    while(txq->Size() || tx.size > 0)
    {
        if(tx.size == 0)
        {
            bool ok;
            tx = txq->Pop(ok);

            if(!ok) break;
            tx_pos = 0;
        }

        while(tx.size > 0)
        {
            ssize_t res = send(sock_, tx.data + tx_pos, tx.size, MSG_NOSIGNAL);
            // Log::Write("Send: %s", tx.data);
            
            if(res > 0)
            {
                tx.size -= res;
                tx_pos += res;
            }
            else if(res < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            {
                return true;
            }
            else
            {
                last_err_ = (res < 0) ? errno : ECONNRESET;
                return false;
            }
        }
    }
    ModifyEpoll(EPOLLIN | EPOLLRDHUP);
    return true;
}

void Session::DoStop()
{
    std::lock_guard<std::mutex> lock(lifecycle_mtx_);

    State st = tcp_state_.load(std::memory_order_acquire);
    if(st != DISCONNECTED && st != DISCONNECTING && st != CLEANING)
    {
        tcp_state_.store(DISCONNECTING, std::memory_order_release);
        Wake();
    }

    if(work_thread_.joinable() && work_thread_.get_id() != std::this_thread::get_id())
        work_thread_.join();
    else if(id_ >= 0 && st != DISCONNECTED && st != CLEANING)
        Cleanup();
}

void Session::Wake()
{
    int fd = stop_fd_.load(std::memory_order_acquire);
    if(fd >= 0)
    {
        uint64_t val = 1;
        ssize_t ignored = write(fd, &val, sizeof(val));
        (void)ignored;
    }
}

bool Session::Write(uint8_t* data, uint32_t size)
{
    if(size == 0 || size > TCP_PACKAGE_SIZE - 1)
    {
        Log::Write("Error client %s:%u: invalid send message size", host_, port_);
        return false;
    }

    if(tcp_state_.load(std::memory_order_acquire) != CONNECTED)
    {
        Log::Write("Error client %s:%u: invalid write to closed socket", host_, port_);
        return false;
    }

    TCPBuffer b;
    bool ok;
    b.size = size;
    memcpy(b.data, data, size);
    ok = txq->Push(std::move(b));
    if(ok) ModifyEpoll(EPOLLIN | EPOLLOUT | EPOLLRDHUP);
    return ok;
}

void Session::ModifyEpoll(int e)
{
    if(sock_ < 0 || epoll_fd_ < 0) return;
    epoll_event ev{};
    ev.events = e;

    if(id_ >= 0) ev.data.u64 = (static_cast<uint64_t>(gen_) << 32) | static_cast<uint32_t>(id_);
    else ev.data.fd = sock_;

    epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, sock_, &ev);
}

void Session::Cleanup()
{
    tcp_state_.store(CLEANING, std::memory_order_release);

    int sfd = stop_fd_.exchange(-1, std::memory_order_acq_rel);
    if(sfd >= 0)
    {
        if(epoll_fd_ >= 0) epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, sfd, nullptr);
        close(sfd);
    }

    if(sock_ >= 0)
    {
        if(epoll_fd_ >= 0) epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, sock_, nullptr);
        close(sock_);
        sock_ = -1;
    }

    if(id_ < 0 && epoll_fd_ >= 0) close(epoll_fd_);

    tx_pos = 0;
    rx_pos = 0;
    is_rx_full_ = false;
    rx.size = 0;
    tx.size = 0;
    epoll_fd_ = -1;
    tcp_state_.store(DISCONNECTED, std::memory_order_release);
}