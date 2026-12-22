#ifndef CLIENT_H
#define CLIENT_H

#include "session.h"

class fast_tcp::Client : public Session
{
    struct epoll_event events[TCP_MAX_EVENTS];

public:
    using Event = fast_tcp::Event<ZCPtr<TCPBuffer>>;
    using QueueType = EventQueue<Event, TCP_STACK_SIZE>;

    Client() = default;
    Client(const char* host, uint16_t port);
    ~Client();

    void Start();                                               ///< assync start
    void Setup(const char* host, uint16_t port);                ///< setup client settings
    bool Wait(Event& ev, size_t ms = 0);                        ///< wait for event

private:
    QueueType evq_;

    void Run();                                                 ///< Listen to server msg
    bool DoStart();                                             ///< assync start logic
};

#endif /*CLIENT_H*/