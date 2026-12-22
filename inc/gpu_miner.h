#ifndef GPU_MINER_H
#define GPU_MINER_H

#include "define.h"
#include "miner.h"
#include "timer.hpp"
#include <fstream>
#include <sstream>
#include <CL/cl.h>
#include <CL/cl_ext.h> //Important for AMD

struct GPUContext 
{
    cl_platform_id platform;
    cl_device_id device;
    cl_context context;
    cl_command_queue queue;
    cl_program program;
    cl_kernel kernel;

    //buffers
    cl_mem mem_midstate;
    cl_mem mem_tail;
    cl_mem mem_share_target;
    cl_mem mem_nonce_count;
    cl_mem mem_nonces;
};

class GPUMiner : public Miner
{
    GPUContext gpu;
    Timer task_timer;
    std::string gpu_busy_path;
    std::string gpu_temp_path;
    TaskMiner task;
    double sleep_coef;
    uint32_t total_nonce;
    uint32_t nonces[NONCE_ARR];
    uint32_t nonce_count = 0;
    const size_t c_batch = GPU_BATCH_SIZE;
    const uint32_t c_max_nonce = NONCE_ARR;
    uint32_t share_target[8];
    std::atomic<bool> is_st = {false};
    int64_t prev_time = 0;
    int64_t delay_time = 0;

public:
    void Init() override;
    int GetTemp();
    int GetLoad();
    void UpdateShareTarget();
    
private:
    void Run() override;
    bool FindVendor(const std::string& vendor);
    void FindDriver();
    void CompileKernel();
    void CreateBuffer();
    void PrintErr(cl_int err, const char* str);
    void SetMem(cl_mem mem, size_t size, uint32_t* data);
    void PrintPlatformInfo();
    int GetGPUData(const std::string& path);
    void SetTaskArgs();
    void SetIterationArgs();
    void UpdateST();
};



#endif /*GPU_MINER_H*/