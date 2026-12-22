#ifndef UTILITY_FAST_TCP_H
#define UTILITY_FAST_TCP_H

#include "defines.h"
#include "event.hpp"
#include "zc_pool.hpp"
#include "thread_pool.hpp"
#include <cstring>
#include <thread>
#include <sys/epoll.h>

#include "log.hpp"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/eventfd.h>

namespace fast_tcp
{
    struct TCPBuffer
    {
        ssize_t size = 0;
        char data[TCP_PACKAGE_SIZE] = {0};

        TCPBuffer() = default;

        TCPBuffer(const TCPBuffer& other)       //copy constructor
        {
            if(this == &other) return;
            size = other.size;
            memcpy(data, other.data, size);
        }

        TCPBuffer& operator=(const TCPBuffer& other)    //copy operator
        {
            if(this == &other) return *this;
            size = other.size;
            memcpy(data, other.data, size);
            return *this;
        }
    };

    enum State
    {
        DISCONNECTED,
        CONNECTED,
        DISCONNECTING,
        CONNECTING,
        CLEANING
    };

    struct SessionUniqueId
    {
        uint32_t gen = 0;       // increments on new connection
        uint16_t worker_id = 0; // worker index
        uint16_t slot_id = 0;   // slot index

        constexpr uint64_t Pack() const noexcept
        {
            return (uint64_t(gen) << 32) | (uint64_t(worker_id) << 16) | uint64_t(slot_id);
        }

        static constexpr SessionUniqueId Unpack(uint64_t h) noexcept
        {
            return {
                static_cast<uint32_t>(h >> 32),
                static_cast<uint16_t>((h >> 16) & 0xFFFF),
                static_cast<uint16_t>(h & 0xFFFF)
            };
        }

        constexpr bool IsValid() const noexcept { return gen != 0; }
    };
}



#endif /*UTILITY_FAST_H*/