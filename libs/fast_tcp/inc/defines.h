#ifndef DEFINES_FAST_TCP_H
#define DEFINES_FAST_TCP_H

/**
 * Description: FAST TCP created for easy working with tcp clients and servers.
 *              Assuming to control client or server from one thread at a time.
 * Version:     1.0
 * Author:      E-protocol
 * 
 * NOTE! You need to identify sessions somehow on connection for correct validation on reconnection,
 * because client can reconnect at any time and occupy any session.
 * 
 * Features:
 * 1) Auto-disconnect session if an incoming message exceeds TCP_PACKAGE_SIZE without a '\n' delimiter
 * 2) Auto-disconnect session on rx buffer overflow when no '\n' delimiter is found
 */

namespace fast_tcp
{
    constexpr int RESP_REQ_TIMEOUT           = 5000;    //ms
    //Session
    constexpr int TCP_MAX_EVENTS             = 10;
    constexpr int TCP_STACK_SIZE             = 128;
    constexpr int TCP_PACKAGE_SIZE           = 4096;
    //Server
    constexpr int MAX_SESSIONS               = 1000;
    constexpr int MAX_WORKERS                = 16;

    template<typename Derived> class BaseSession;
    class Session;
    class Client;
    class Server;
    struct TCPBuffer;

    enum class EventType
    {
        DISCONNECTED,
        CONNECTED,
        PACKAGE
    };

    template<typename T>
    struct Event
    {
        EventType ev;
        unsigned long long id = 0;
        T obj;
        int err_code = 0;
    };
}

#endif /*DEFINES_FAST_TCP_H*/
