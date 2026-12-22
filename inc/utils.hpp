#ifndef UTILS_HPP
#define UTILS_HPP

#include "sha256.h"
#include <stdint.h>
#include <termios.h>
#include <unistd.h>
#include <poll.h>
#include <csignal>
#include <string.h>

inline void PrintLogo()
{
    printf("   _____   _    _       _       ___    _____    __         __  __   _                       \n");
    printf("  / ____| | |  | |     / \\     |__ \\  | ____|  / /        |  \\/  | (_)                      \n");
    printf(" | (___   | |__| |    / _ \\       ) | | |__   / /_        | \\  / |  _   _ __     ___   _ __ \n");
    printf("  \\___ \\  |  __  |   / /_\\ \\     / /  |___ \\ | '_ \\       | |\\/| | | | | '_ \\   / _ \\ | '__|\n");
    printf("  ____) | | |  | |  / /   \\ \\   / /_   ___) || (_) |      | |  | | | | | | | | |  __/ | |   \n");
    printf(" |_____/  |_|  |_| /_/     \\_\\ |____| |____/  \\___/       |_|  |_| |_| |_| |_|  \\___| |_|   \n");
    printf("\n");
    printf("  ================================================================================\n");
    printf("  SHA256 Miner v%.1f\n", VERSION);
    printf("  ================================================================================\n\n");
}

inline void RevertBytes(uint8_t* data, int size)
{
    for(int i = 0; i < size / 2; ++i)
    {
        uint8_t tmp = data[i];
        data[i] = data[size - 1 - i];
        data[size - 1 - i] = tmp;
    }
}

inline void SwapBytes(uint32_t* arr, uint32_t size)
{
    for(int i = 0; i < size / 2; i++) 
    {
        uint32_t temp = __builtin_bswap32(arr[i]);
        arr[i] = __builtin_bswap32(arr[size - 1 - i]);
        arr[size - 1 - i] = temp;
    }
}

inline void uint32_to_hex(uint32_t n, char *out) 
{
    const char *digits = "0123456789ABCDEF";

    for (int i = 7; i >= 0; i--) 
    {
        out[i] = digits[n & 0xF];
        n >>= 4;
    }
    out[8] = '\0';
}

inline void BytesToHex(const uint8_t* data, char* hex_out, size_t len) 
{
    static const char hex_chars[] = "0123456789abcdef";
    for(size_t i = 0; i < len; ++i) 
    {
        hex_out[i * 2]     = hex_chars[(data[i] >> 4) & 0x0F];
        hex_out[i * 2 + 1] = hex_chars[data[i] & 0x0F];
    }
    // hex_out[len * 2] = '\0'; //doesn't need for template func
}

inline const char* GetHashUnit(double& speed)
{
    static const char* units[] = {"H/s", "KH/s", "MH/s", "GH/s", "TH/s", "PH/s"};
    int i = 0;
    while (speed >= 1000.0 && i < 5) 
    {
        speed *= 0.001;
        i++;
    }
    return units[i];
}

inline void CalcTime(int64_t time_now, int& h, int& m, int& s)
{
    h = time_now  / 3600;
    m = (time_now  % 3600) / 60;
    s = time_now  % 60;
}

inline void PrintFoundShares(uint8_t* res, uint8_t* nt, uint32_t& shares, uint32_t& blocks, int& best_share)
{
    uint32_t nz = 0;
    char out[256];
    char hex[65];
    hex[64] = 0;
    bool found = false;

    for(int i = 31; i >= 0; --i)
    {
        if(res[i] < nt[i]) { found = true; break; }
        if(res[i] > nt[i]) break;
        if(i == 0) found = true;
    }

    RevertBytes(res, 32);

    for(int i = 0; i < 32; ++i) 
    {
        if(res[i] == 0) //count zero bits if byte 0
            nz += 8; 
        else 
        {
            nz += (__builtin_clz(res[i]) - 24);  //count zero bits if byte non 0
            break; 
        }
    }

    if(nz > best_share) best_share = nz;

    if(found)
    {
        BytesToHex(res, hex, 32);
        const char* msg = "Found block! ";
        Terminal::Print("%s %s - %u", msg, hex, nz);
        Log::Write("%s %s - %u", msg, hex, nz);
        blocks++;
    }
    else
    {
        BytesToHex(res, hex, 32);
        Terminal::Print("%s - %u", hex, nz);
        Log::Write("%s - %u", hex, nz);
        shares++;
    }
}

inline void PrintFoundBlock(const Block& b)
{
    char fh_str[200];
    char res_str[80];
    printf("\nFinal Header (80 bytes) LE: ");
    Terminal::PrintHexData((uint8_t*)&b, 80, fh_str);

    uint8_t result_hash[32] = {0};
    double_sha256((uint8_t*)&b, 80, result_hash);

    printf("Result Hash BE: ");
    Terminal::PrintHexData(result_hash, 32, res_str);
    //logging
    Log::Write("Final Header (80 bytes) LE: ", fh_str, "\n", "Result Hash BE: ", res_str);
}

inline bool GetJsonVal(const char* data, const char* str, char* res, size_t res_size)
{
    char* start = (char*)strstr(data, str);

    if(start)
    {
        start += strlen(str);
        while (*start != '\0' && (*start == '\\' || *start == '"' || *start == ':' || *start == ' ' || *start == ',' || *start == '=')) 
            start++;
        const char* delimiters = ",} ]\n\r\"";
        size_t len = strcspn(start, delimiters);

        if (len < res_size) 
        {
            strncpy(res, start, len);
            res[len] = '\0';
            return true;
        }
    }
    return false;
}

inline float NbitsToFloat(uint32_t nbits) 
{
    uint32_t exponent = nbits >> 24;
    uint32_t mantissa = nbits & 0x00FFFFFF;

    if (mantissa == 0) return 0;


    float f_mantissa = static_cast<float>(mantissa);
    

    uint32_t f_bits;
    std::memcpy(&f_bits, &f_mantissa, sizeof(float));
    int32_t exp_shift = (8 * static_cast<int32_t>(exponent)) - 280;
    int32_t current_exp = static_cast<int32_t>((f_bits >> 23) & 0xFF);
    int32_t new_exp = current_exp + exp_shift;

    if (new_exp <= 0) return 0;
    uint32_t result_hex = (f_bits & 0x807FFFFF) | (static_cast<uint32_t>(new_exp) << 23);

    return result_hex;
}

inline void PrintMsg(const char* msg)
{
    Terminal::Print(msg);
    Log::Write(msg);
}

//Keyboard
//---------------------------------------------
inline struct termios g_old_termios;

inline void RestoreKeyboard() 
{
    tcsetattr(STDIN_FILENO, TCSANOW, &g_old_termios);
    //return cursor
    printf("\33[?25h\n");
    fflush(stdout);
}

inline void SetKeyboardListener()
{
    struct termios newt;
    tcgetattr(STDIN_FILENO, &g_old_termios);
    
    //register restore func, works on main return or exit()
    std::atexit(RestoreKeyboard);

    newt = g_old_termios;
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);
}

inline void signal_handler(int sig) 
{
    RestoreKeyboard();
    if (sig == SIGSEGV) 
    {
        //create core dump
        signal(SIGSEGV, SIG_DFL);
        raise(SIGSEGV);
    }
    exit(sig);
}

inline bool Key_X_Pressed()
{
    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;

    if (poll(&pfd, 1, 0) > 0) 
    {
        char c;
        if (read(STDIN_FILENO, &c, 1) > 0) 
            return (c == 'x' || c == 'X');
    }
    return false;
}

//---------------------------------------------

#endif /*UTILS_HPP*/