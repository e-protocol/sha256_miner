#ifndef CLIENT_CTRL_H
#define CLIENT_CTRL_H

#include "define.h"
#include "client.h"
#include "json_parser.h"
#include "task_processor.h"
#include "timer.hpp"
#include <functional>

enum class ClientState
{
    UNCONNECTED,
    SUBSCRIBE,
    AUTHORIZE,
    NOTIFY
};

class ClientCtrl
{
    ClientState state = ClientState::UNCONNECTED;
    JsonParser* parser = nullptr;
    TaskProcessor* task_processor = nullptr;
    fast_tcp::Client client;
    bool is_run = false;
    Timer timer;
    const int max_disconnect = 10;
    int retry = 0;
    fast_tcp::Client::Event event;
    bool wait_response = false;
    bool wait_first_notify = false;

public:
    ClientCtrl(JsonParser* p, TaskProcessor* pr);
    ~ClientCtrl();

    void Connect();
    void Disconnect();
    void Submit(Block& block);
    void KeepAlive();
    bool Send();

private:
    bool DoConnect(ZCPtr<fast_tcp::TCPBuffer> ptr);
    void Parse(ZCPtr<fast_tcp::TCPBuffer> ptr);
};

#endif /*CLIENT_CTRL_H*/