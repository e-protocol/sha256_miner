#ifndef TERMINAL_HPP
#define TERMINAL_HPP

#include "spinlock.hpp"
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <mutex>
#include <sys/ioctl.h>
#include <unistd.h>

class Terminal
{
    constexpr static int MAX_OUTPUT = 10;
    constexpr static int STR_SIZE   = 1024;
    inline static ASpinLock sp;
    inline static std::string status_line;
    inline static char output[MAX_OUTPUT][STR_SIZE];
    inline static int size;
    inline static int end;
    inline static int last_printed_lines = 0;

    Terminal()
    {
        for(int i = 0; i < MAX_OUTPUT; ++i)
            memset(output[i], 0, STR_SIZE);

        status_line.reserve(STR_SIZE);
        size = 0;
        end = 0;
    }
    ~Terminal(){}
    
public:
    static void Print(const char* format, ...)
    {
        static Terminal terminal;
        std::lock_guard<ASpinLock> lock(sp);

        //prepare timestamp
        std::time_t rawtime;
        std::time(&rawtime);
        std::tm timeinfo;

        #ifdef _WIN32
            localtime_s(&timeinfo, &rawtime);
        #else
            localtime_r(&rawtime, &timeinfo);
        #endif

        char time_str[80];
        std::strftime(time_str, sizeof(time_str), "[%d.%m.%y][%H:%M:%S]  ", &timeinfo);
        int written = snprintf(output[end], STR_SIZE, "%s", time_str);
        
        if (written > 0 && written < STR_SIZE)
        {
            va_list args;
            va_start(args, format);
            vsnprintf(output[end] + written, STR_SIZE - written, format, args);
            va_end(args);
        }

        //remove printed lines
        if(last_printed_lines > 0) 
        {
            ClearLinesUp(last_printed_lines);
        }
        else 
        {
            printf("\r\033[K");
        }

        end++;
        if(size < MAX_OUTPUT) size++;
        if(end == MAX_OUTPUT) end = 0;

        int j = (size == MAX_OUTPUT) ? end : 0;
        int current_printed_lines = 0;

        for(int i = 0; i < size; ++i)
        {
            printf("%s\033[K\n", output[j]);
            current_printed_lines++;
            j = (j + 1) % MAX_OUTPUT;
        }

        if(!status_line.empty()) 
            printf("%s\033[K", status_line.c_str());
            
        last_printed_lines = current_printed_lines;
        fflush(stdout);
    }

    /**
     * @brief synchronous print status line, always at bottom
     */
    static void UpdateStatusLine(const char* format, ...)
    {
        std::lock_guard<ASpinLock> lock(sp);
        //get terminal width
        struct winsize w;
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
        int max_w = (w.ws_col > 1) ? w.ws_col - 1 : 79;

        char buffer[256];
        va_list args;
        va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);

        char cut_buffer[256];
        snprintf(cut_buffer, sizeof(cut_buffer), "%.*s", max_w, buffer);
        status_line = cut_buffer;

        printf("\r%s\033[K", status_line.c_str());
        fflush(stdout);
    }

    /**
     * @brief Print byte array as hex
     */
    static void PrintHexData(uint8_t* data, int size, char* out = nullptr)
    {
        char str[size * 2 + 2] = {0};
        for(int i = 0; i < size; ++i) 
            sprintf(str + (i * 2), "%02x", data[i]);

        printf("%s\n", str);
        if(out) memcpy(out, str, size * 2 + 2);
    }

private:
    static void ClearLinesUp(int n) 
    {
        if (n <= 0) return;
        printf("\r\033[2K"); 
        
        for(int i = 0; i < n; ++i) 
            printf("\033[1A\033[2K");
        
        std::fflush(stdout); 
    }
};

#endif /*TERMINAL_HPP*/