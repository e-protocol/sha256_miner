#include "gpu_miner.h"
#include "json_parser.h"
#include <thread>
#include <filesystem>

/**
 * @brief Init gpu
 */
void GPUMiner::Init()
{
    FindDriver();
    CompileKernel();
    CreateBuffer();
    sleep_coef = (100.0 - (double)g_settings.gpu_load) / (double)g_settings.gpu_load;

    //prepare path for gpu data read
    std::string gpu_base_path = std::string(GPU_BASE_PATH);
    gpu_busy_path = gpu_base_path + "gpu_busy_percent";

    for (const auto& entry : std::filesystem::directory_iterator(gpu_base_path + "hwmon/")) 
    {
        gpu_temp_path = entry.path().string() + "/temp1_input";
        break; 
    } 
}

/**
 * @brief Run gpu in separate thread
 */
void GPUMiner::Run()
{
    //delay to cooldown gpu
    if(delay_time > 0)
    {
        task_timer.UpdateEndTime();
        
        if(task_timer.GetTimeMicros() < delay_time) 
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return;
        }
        delay_time = 0;
    }

    //get data from task queue
    bool ok;
    task = g_task_stack.Pop(ok);
    if(!ok)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return;
    }

    if(is_st.load(std::memory_order_acquire)) UpdateST();
    SetTaskArgs(); //Update buffers
    Timer batch_timer;
    task_timer.UpdateStartTime();
    
    for(size_t i = 0; i < GPU_ITERATIONS;)
    {
        if(!GetRunStatus()) break;
        size_t start_i = i;
        uint32_t start_nonce = total_nonce;
        nonce_count = 0;
        clEnqueueWriteBuffer(gpu.queue, gpu.mem_nonce_count, CL_FALSE, 0, 4, &nonce_count, 0, NULL, NULL);
        batch_timer.UpdateStartTime();
        uint32_t hash_cnt = 0;

        for(int j = 0; j < PACK_SIZE && i < GPU_ITERATIONS; ++j, ++i) 
        {
            SetIterationArgs();
            clEnqueueNDRangeKernel(gpu.queue, gpu.kernel, 1, NULL, &c_batch, &g_settings.gpu_threads, 0, NULL, NULL);
            total_nonce += c_batch;
            hash_cnt += c_batch;
        }

        uint32_t count = 0;
        clEnqueueReadBuffer(gpu.queue, gpu.mem_nonce_count, CL_TRUE, 0, 4, &count, 0, NULL, NULL);
        batch_timer.UpdateEndTime();
        if(count > NONCE_ARR) count = NONCE_ARR;
        int64_t t = batch_timer.GetTimeMillis();
        AddHashCount(hash_cnt);
        if(!GetRunStatus()) break;

        //on new share target recalc previous pack
        if(is_st.load(std::memory_order_acquire)) 
        {
            UpdateST();
            i = start_i;
            total_nonce = start_nonce;
            continue;
        }

        if(count)
        {
            clEnqueueReadBuffer(gpu.queue, gpu.mem_nonces, CL_TRUE, 0, count * 4, nonces, 0, NULL, NULL);
            int j = 0;

            while(count)
            {
                Block block;
                memcpy(&block, &task.header, 76);   //LE
                block.en2 = task.en2;
                block.nonce = nonces[j++];
                g_blocks.Push(std::move(block));
                count--;
            }
        }
    }

    //Ctrl gpu load time, Less GPU_LOAD - more delay time
    task_timer.UpdateEndTime();

    if(g_settings.gpu_load < 100) 
    {
        delay_time = (double)task_timer.GetTimeMicros() * sleep_coef;
        task_timer.UpdateStartTime();
    }
}

/**
 * @brief private func. Find vendor from list, defined in prj_define.h
 */
bool GPUMiner::FindVendor(const std::string& vendor)
{
    for(auto & v : g_settings.vendors)
        if(vendor.find(v.c_str()) != std::string::npos)
            return true;
    return false;
}

/**
 * @brief private func. Find GPU driver and create context.
 */
void GPUMiner::FindDriver()
{
    cl_uint num_platforms = 0;
    cl_platform_id platforms[10];
    clGetPlatformIDs(10, platforms, &num_platforms);
    cl_int err = 1;
    size_t actual_size = 0;

    for (int i = 0; i < num_platforms; i++) 
    {
        char vendor[128];
        clGetPlatformInfo(platforms[i], CL_PLATFORM_VENDOR, sizeof(vendor), vendor, &actual_size);
        
        if(actual_size > 0)
        {
            size_t string_len = (vendor[actual_size - 1] == '\0') ? actual_size - 1 : actual_size;
            std::string vendor_str(vendor, string_len);
            if(!FindVendor(vendor_str)) continue;
            err = clGetDeviceIDs(platforms[i], CL_DEVICE_TYPE_GPU, 1, &gpu.device, NULL);
        }
        
        if (err == CL_SUCCESS) 
        {
            gpu.platform = platforms[i];
            break; 
        }
        err = CL_DEVICE_NOT_FOUND;
    }

    PrintErr(err, "AMD Platform not found OpenCL!");

    //Create context
    gpu.context = clCreateContext(NULL, 1, &gpu.device, NULL, NULL, &err);
    PrintErr(err, "Could not create OpenCL context!");
    PrintPlatformInfo();
}

/**
 * @brief private func. Create kernel, queue.
 */
void GPUMiner::CompileKernel()
{
    cl_int err;

    //Create cmd queue
    //For RX580 use 1.2 clCreateCommandQueue - stable
    gpu.queue = clCreateCommandQueue(gpu.context, gpu.device, 0, &err);
    PrintErr(err, "Could not create command queue!");

    //---- Compile kernel ----
    //read kernel.cl
    std::string source_code = JsonParser::ReadFile("kernel.cl");

    if(source_code.empty())
    {
        printf("Error: kernel.cl is empty or not found!\n");
        exit(1);
    }

    const char* src_ptr = source_code.c_str();
    size_t src_len = source_code.length();

    //Create program
    gpu.program = clCreateProgramWithSource(gpu.context, 1, &src_ptr, &src_len, &err);

    //Compile with optimization flags
    const char* options = "-cl-mad-enable -cl-fast-relaxed-math";
    err = clBuildProgram(gpu.program, 1, &gpu.device, options, NULL, NULL);

    if (err != CL_SUCCESS) 
    {
        //Print compilation log
        size_t log_size;
        clGetProgramBuildInfo(gpu.program, gpu.device, CL_PROGRAM_BUILD_LOG, 0, NULL, &log_size);
        std::vector<char> build_log(log_size);
        clGetProgramBuildInfo(gpu.program, gpu.device, CL_PROGRAM_BUILD_LOG, log_size, build_log.data(), NULL);
        printf("Kernel Build Error:\n%s\n", build_log.data());
        exit(1);
    }

    //Crate kernel object (func name in kernel.cl must be "search_nonce")
    gpu.kernel = clCreateKernel(gpu.program, "SHA256_GPU", &err);
    PrintErr(err, "Could not create kernel!");
}

/**
 * @brief private func. Create gpu buffers.
 */
void GPUMiner::CreateBuffer()
{
    cl_int err;    
    //init buffers
    gpu.mem_midstate = clCreateBuffer(gpu.context, CL_MEM_READ_ONLY, 32, NULL, &err);
    PrintErr(err, "Could not create GPU buffer mem_midstate");
    gpu.mem_tail = clCreateBuffer(gpu.context, CL_MEM_READ_ONLY, 64, NULL, &err);
    PrintErr(err, "Could not create GPU buffer mem_tail");
    gpu.mem_share_target = clCreateBuffer(gpu.context, CL_MEM_READ_ONLY, 32, NULL, &err);
    PrintErr(err, "Could not create GPU buffer mem_share_target");
    gpu.mem_nonce_count = clCreateBuffer(gpu.context, CL_MEM_READ_WRITE, sizeof(uint32_t), NULL, &err);
    PrintErr(err, "Could not create GPU buffer mem_nonce_count");
    gpu.mem_nonces = clCreateBuffer(gpu.context, CL_MEM_READ_WRITE, sizeof(uint32_t) * NONCE_ARR, NULL, &err);
    PrintErr(err, "Could not create GPU buffer mem_nonces");
}

/**
 * @brief private func. Print error message and exit app
 */
void GPUMiner::PrintErr(cl_int err, const char* str)
{
    if(err != CL_SUCCESS) 
    {
        printf("Error: %d\nError msg: %s\n", err, str);
        exit(1);
    }
}

/**
 * @brief private func. Set memory data
 */
void GPUMiner::SetMem(cl_mem mem, size_t size, uint32_t* data)
{
    cl_int err = clEnqueueWriteBuffer(
    gpu.queue,        //Cmd queue
    mem,              //Buffer to modify
    CL_TRUE,          //Blocking modify
    0,                //Shift, 0 - buffer begin
    size,             //Size
    data,             //Pointer to memory
    0, NULL, NULL
    );
    PrintErr(err, "Could not reset mem_buffer");
}

/**
 * @brief private func. Print GPU info
 */
void GPUMiner::PrintPlatformInfo()
{
    char buffer[1024];
    cl_platform_id platform = gpu.platform;
    cl_uint cu_count;
    cl_uint clock_freq;
    cl_ulong global_mem;
    size_t local_mem;
    size_t max_work_group;
    cl_uint addr_bits;

    //Print 
    printf("\n---- OpenCL GPU Platform Info ----\n");
    clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof(buffer), buffer, NULL);
    printf("Name:       %s\n", buffer);

    clGetPlatformInfo(platform, CL_PLATFORM_VENDOR, sizeof(buffer), buffer, NULL);
    printf("Vendor:     %s\n", buffer);

    clGetPlatformInfo(platform, CL_PLATFORM_VERSION, sizeof(buffer), buffer, NULL);
    printf("Version:    %s\n", buffer);

    clGetPlatformInfo(platform, CL_PLATFORM_PROFILE, sizeof(buffer), buffer, NULL);
    printf("Profile:    %s\n", buffer);
    printf("----------------------------------\n");

    //Print Hardware
    printf("---- AMD GPU Hardware Details ----\n");
    clGetDeviceInfo(gpu.device, CL_DEVICE_NAME, sizeof(buffer), buffer, NULL);
    printf("Device Name:         %s\n", buffer);

    clGetDeviceInfo(gpu.device, CL_DEVICE_MAX_COMPUTE_UNITS, sizeof(cu_count), &cu_count, NULL);
    printf("Compute Units:       %u (CU)\n", cu_count);

    clGetDeviceInfo(gpu.device, CL_DEVICE_MAX_CLOCK_FREQUENCY, sizeof(clock_freq), &clock_freq, NULL);
    printf("Max Clock Freq:      %u MHz\n", clock_freq);

    clGetDeviceInfo(gpu.device, CL_DEVICE_GLOBAL_MEM_SIZE, sizeof(global_mem), &global_mem, NULL);
    printf("Global Memory:       %llu MB\n", global_mem / (1024 * 1024));

    clGetDeviceInfo(gpu.device, CL_DEVICE_LOCAL_MEM_SIZE, sizeof(local_mem), &local_mem, NULL);
    printf("Local Memory Size:   %zu KB\n", local_mem / 1024);

    clGetDeviceInfo(gpu.device, CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof(max_work_group), &max_work_group, NULL);
    printf("Max Work Group Size: %zu\n", max_work_group);

    clGetDeviceInfo(gpu.device, CL_DRIVER_VERSION, sizeof(buffer), buffer, NULL);
    printf("Driver Version:      %s\n", buffer);

    printf("----------------------------------\n");
}

/**
 * @brief Read gpu data from system dir
 */
int GPUMiner::GetGPUData(const std::string& path) 
{
    std::ifstream file(path);
    std::string str;
    int val;
    if(file.is_open()) 
    {
        std::getline(file, str);
        file.close();
        sscanf(str.c_str(), "%d", &val);
        return val;
    }
    return 0;
}

/**
 * @brief get gpu temperature
 */
int GPUMiner::GetTemp()
{
    return GetGPUData(gpu_temp_path) / 1000;
}

/**
 * @brief get gpu load in %
 */
int GPUMiner::GetLoad()
{
    return GetGPUData(gpu_busy_path);
}

/**
 * @brief private func. Set arguments for kernel.cl func. On new task.
 */
void GPUMiner::SetTaskArgs()
{
    total_nonce = 0;
    clSetKernelArg(gpu.kernel, 0, sizeof(cl_mem), &gpu.mem_midstate);
    clSetKernelArg(gpu.kernel, 1, sizeof(cl_mem), &gpu.mem_tail);
    clSetKernelArg(gpu.kernel, 2, sizeof(cl_mem), &gpu.mem_share_target);
    clSetKernelArg(gpu.kernel, 3, sizeof(cl_mem), &gpu.mem_nonces);
    clSetKernelArg(gpu.kernel, 4, sizeof(cl_mem), &gpu.mem_nonce_count);
    clSetKernelArg(gpu.kernel, 5, sizeof(uint32_t), &c_max_nonce); 
    
    SetMem(gpu.mem_midstate, 32, task.midstate);
    SetMem(gpu.mem_tail, 64, task.tail);
    g_share_target.Get(share_target);
    SetMem(gpu.mem_share_target, 32, share_target);
}

/**
 * @brief private func. Set arguments for kernel.cl func. On new iteration.
 */
void GPUMiner::SetIterationArgs()
{
    clSetKernelArg(gpu.kernel, 6, sizeof(uint32_t), &total_nonce);
}

/**
 * @brief Updates share target - set flag
 */
void GPUMiner::UpdateShareTarget()
{
    is_st.store(true, std::memory_order_release);
}

/**
 * @brief private func. Updates share target
 */
void GPUMiner::UpdateST()
{
    is_st.store(false, std::memory_order_release);
    g_share_target.Get(share_target);
    clSetKernelArg(gpu.kernel, 2, sizeof(cl_mem), &gpu.mem_share_target);
    SetMem(gpu.mem_share_target, 32, share_target);
}