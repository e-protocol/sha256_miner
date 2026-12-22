#ifndef SESSION_H
#define SESSION_H

#include "utility.h"

template<typename Derived>
class fast_tcp::BaseSession
{
public:
    char host_[256] = {0};
    uint16_t port_ = 0;
    int epoll_fd_ = -1;      //client - own descrptor, server - pointer to server's descriptor 
    uint64_t unique_id_ = 0;
    std::atomic<State> tcp_state_ = DISCONNECTED;
    std::thread work_thread_;
    std::mutex lifecycle_mtx_;
    std::atomic<int> stop_fd_{-1};
    int last_err_ = 0;

    BaseSession() = default;
    BaseSession(const BaseSession&) = delete;
    BaseSession& operator=(const BaseSession&) = delete;
    BaseSession(BaseSession&&) = delete;
    BaseSession& operator=(BaseSession&&) = delete;

    bool Connected();                                           ///< get connection status
    void Stop();

protected:
    ~BaseSession() = default; 
};

class fast_tcp::Session : public fast_tcp::BaseSession<Session>
{
    friend class Server;
    friend class Client;
    friend class BaseSession<Session>;
    using SessionEvent = fast_tcp::Event<ZCPtr<TCPBuffer>>;
    EventSender<SessionEvent> ev_sender_;

    void Attach(int sock, int epoll_fd);                        ///< Use only for server to attach session to server
    template<size_t SIZE> void BindEventQueue(EventQueue<SessionEvent, SIZE>& q) { ev_sender_.Bind(q); }
public:
    uint32_t gen_ = 0;
    int id_ = -1;
    bool is_rx_full_ = false;
    bool Write(uint8_t* data, uint32_t size);                   ///< Put msg in write stack to send.

protected:
    int sock_ = -1;
    
    TCPBuffer tx;
    TCPBuffer rx;
    ssize_t tx_pos = 0;
    ssize_t rx_pos = 0;

    std::unique_ptr<AQueue<TCPBuffer, TCP_STACK_SIZE>> txq = std::make_unique<AQueue<TCPBuffer, TCP_STACK_SIZE>>();
    std::unique_ptr<ZCPool<TCPBuffer, TCP_STACK_SIZE>> rx_pool = std::make_unique<ZCPool<TCPBuffer, TCP_STACK_SIZE>>();

    void Wake();
    bool DoRead();                          ///< Read sequence. Store only package with end char '\n'
    bool DoWrite();                         ///< Write sequence.
    void DoStop();                          ///< Stop thread then close socket
    void ModifyEpoll(int e);                ///< Modify epoll with EPOLLIN | EPOLLOUT or EPOLLIN
    void Cleanup();                         ///< Close socket and epoll
};

#endif /*SESSION_H*/