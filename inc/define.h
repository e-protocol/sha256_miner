#ifndef PRJ_DEFINE
#define PRJ_DEFINE

#include "a_queue.hpp"
#include "terminal.hpp"
#include "log.hpp"
#include <cstdint>
#include <cstring>
#include <vector>

/**
 * Project:     sha256_miner
 * OS:          Debian x64
 * Version:     1.8
 * Description:
 * Protocol Stratum v1
 * Header
 * 1) Coinbase: in BE, out BE
 * 2) Merkle Root: in BE, переворачиваем, out LE
 * 3) Midstate: in LE, переворачиваем, out BE
 * 4) build header in BE and send to gpu
 *
 * Targets
 * 1) share_target, in diff, out BE
 * 2) network_target, in LE, out BE
 * 3) send to gpu in BE, as inside h2 comparsion in BE, the comparsion starts from 0 index
 *
 * Stratum data is in BE:
 * - if copy byte by byte out is BE
 * - if copy as digit, out is LE
 *
 * Pool waits data as BE
 * 
 * Theory:
 * 1) The paradox of statistics
 * The probability of the event occurring for each participant is not equal to 
 * the overall statistical probability of the event occurring.
 * 2) The statistical displacement paradox
 * As the object's position changes at each iteration, the probability of the event occurring increases.
 * 
 */

/**
 * Stratum holds data in BE, so received data is BE,
 * BUT, to operate them need to convert to LE -> version, nbits, ntime
 * Coinbase, branches, prevhash and extranonce should be in BE before build header,
 * BUT en2 need increment, so it is held in LE
 * Submit to pool en2, nonce, ntime in BE
 */

// #define TEST                1
#define VERSION             1.9
#define REQ_TIMEOUT         2000                         //milliseconds
#define RESP_TIMEOUT        10000 
#define FIRST_NOTIFY_TIMEOUT 45000
#define KEEP_ALIVE_TIMEOUT  30000                         //milliseconds
#define CB_SIZE             512
#define BRANCH_SIZE         (32 * 32)                     //32 branches of 32 bytes each
#define RESET_VAL           0xFFFFFFFF
#define GPU_BATCH_SIZE      (1024 * 1024)
#define GPU_ITERATIONS      4096
#define MAX_TASK            4
#define CPU_THREADS         4
#define NONCE_ARR           64
#define PACK_SIZE           8
#define TIMEOUT             60                              //seconds
#define DEFAULT_ID          3
#define MAX_RETRY           10
#define MAX_EN2             sizeof(uint32_t)                //4 bytes
#define SUBSCRIBE_FILE      "mining.subscribe.json"
#define DIFFICULTY_FILE     "mining.set_difficulty.json"
#define NOTIFY_FILE         "mining.notify.json"
#define SETTINGS_FILE       "settings.json"
#define GPU_BASE_PATH       "/sys/class/drm/card0/device/"
#define LOG_PATH            "/var/log/sha256_miner"

//json fields
#define DIF_JSON            "difficulty"
#define CPU_MINERS_JSON     "cpu_miners"
#define EN2_START_JSON      "en2_start"
#define EN2_END_JSON        "en2_end"
#define PORT_JSON           "port"
#define SERVER_JSON         "server"
#define PASSWD_JSON         "password"
#define WALLET_JSON         "wallet"
#define GPU_THREADS_JSON    "gpu_threads"
#define GPU_LOAD_JSON       "gpu_load"
#define VENDORS_JSON        "vendors"


#pragma pack (push, 1)
//pool data job
//all data in LE
struct JobData 
{
    char job_id[64] = {0};
    uint32_t version;
    uint32_t prev_hash[8];
    uint32_t n_time;
    uint32_t n_bits;
    
    //Merkle Root Data
    uint8_t cb1[CB_SIZE]; 
    size_t cb1_len;
    uint8_t cb2[CB_SIZE]; 
    size_t cb2_len;
    uint8_t en1[8];  
    size_t en1_len;
    size_t en2_len;
    size_t en2_max_size;
    uint8_t branches[BRANCH_SIZE];
    int branch_count;
    double difficulty;
};

struct TaskMiner
{
    uint8_t header[80];         //LE
    uint32_t merkle_root[8];    //LE
    uint64_t en2;               //LE - for submit
    uint32_t midstate[8];       //BE - for gpu
    uint32_t tail[16];          //BE - for gpu
};

//LE
struct Block
{
    uint32_t version;
    uint8_t  prev_hash[32];
    uint8_t  merkle_root[32];
    uint32_t n_time;
    uint32_t n_bits;
    uint32_t nonce;
    uint64_t en2;
};
#pragma pack (pop)

class ShareTarget
{
    uint32_t target[8];   //BE - for gpu
    SpinLock lock;

public:
    void Get(uint32_t* t)
    {
        std::lock_guard<SpinLock> lg(lock);
        memcpy(t, target, 32);
    }
    void Set(uint32_t* t)
    {
        std::lock_guard<SpinLock> lg(lock);
        memcpy(target, t, 32);
    }
};

struct Settings
{
    std::string pool_addr;
    uint16_t port;
    std::string wallet;
    std::string password;
    size_t gpu_load = 100;         //gpu load time in percent, read from settings.json
    size_t gpu_threads = 256;      //gpu thread count, read from settings.json
    // size_t cpu_miners = 1;
    std::vector<std::string> vendors;
    uint32_t en2_start = 0;
    uint32_t en2_end = 0;
    uint32_t difficulty = 1;
};

inline Settings g_settings;
inline JobData g_job_data;
inline AQueue<TaskMiner, MAX_TASK> g_task_stack;
inline AQueue<Block, MAX_TASK * 2> g_blocks;
inline ShareTarget g_share_target;                  //updates on notify and on set_difficulty
inline uint32_t g_network_target[8];                //updates on notify
inline uint64_t g_id = DEFAULT_ID;
inline uint64_t g_total_cnt = 0;

#endif /*PRJ_DEFINE*/