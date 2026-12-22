#include "json_parser.h"
#include "task_processor.h"
#include "gpu_miner.h"
#include "timer.hpp"
#include "utils.hpp"
#include "client_ctrl.h"

using namespace fast_tcp;
uint32_t blocks = 0;
uint32_t shares = 0;
constexpr uint64_t c_total = (uint64_t)GPU_ITERATIONS * (uint64_t)GPU_BATCH_SIZE;
int best_share = 0;
int ind = 0;
const int max_ind = 5;

void PrintStats(TaskProcessor& task_processor, Timer* timer)
{
        static int64_t prev_time;
        static double hashes[max_ind];
        int temp = 0, load = 0;
        int h, m ,s;
        double hash_s;

        task_processor.GetTempLoad(temp, load);
        char hex_en2[10];
        uint32_t en2 = task_processor.GetEn2();
        uint32_to_hex(en2, hex_en2);
        uint32_t en2_cnt = task_processor.GetEn2Count();
        
        CalcTime(timer->GetTimeSeconds(), h, m ,s);
        hash_s = task_processor.GetHashCount();
        task_processor.DropHashCount();

        if(std::isnan(hash_s) || std::isinf(hash_s)) hash_s = 0.0;
        int64_t t = timer->GetTimeMillis();
        hash_s = hash_s / (t - prev_time) * 1000.0;
        const char* unit = GetHashUnit(hash_s);
        prev_time = t;

        hashes[ind++] = hash_s;
        hash_s = 0.0;
        if(ind == max_ind) ind = 0;

        for(int i = 0; i < max_ind; ++i)
            hash_s += hashes[i];
        hash_s /= max_ind;

        Terminal::UpdateStatusLine("[%02d:%02d:%02d] Speed: %4.2f %-4s | EN2 val: 0x%s | EN2 cnt: %llu | Blocks: %llu "
                         "| Shares: %llu | Best: %d | Load: %d% | Temp: %d°C", 
                          h, m, s, hash_s, unit, hex_en2, en2_cnt, blocks, shares, best_share, load, temp);
}

int main()
{
    PrintLogo();
    //restore terminal
    signal(SIGINT, signal_handler);  //Ctrl+C
    signal(SIGTERM, signal_handler); //process kill
    signal(SIGSEGV, signal_handler); //segfault
    signal(SIGPIPE, SIG_IGN);        //prevent segfault if closed socket processed

    //keyboard set listener
    //------------------------------------------
    SetKeyboardListener();
    //------------------------------------------

    // Log::SetDir(LOG_PATH);
    JsonParser parser;
    parser.Init();
    TaskProcessor task_processor(g_settings.en2_start, g_settings.en2_end);
    ClientCtrl client_ctrl(&parser, &task_processor);

    printf("GPU max load: %d%%\nCPU threads: %d\nServer: %s\nPort: %d\nen2_start: %u\nen2_end: %u\n\n", 
            g_settings.gpu_load, CPU_THREADS, g_settings.pool_addr.c_str(), g_settings.port, 
            g_settings.en2_start, g_settings.en2_end);
    printf("----------------------------------\n");
    printf("----         Logging          ----\n");
    std::fflush(stdout);

    #ifdef TEST
        printf("TEST MODE\n");
        parser.InitTest();  //init test block data
        cpu_pool.SetRange();
        cpu_pool.SetJob(g_job_data);
        cpu_pool.Init();
        start_job();
        printf("Start mining...\n");
    #else
        //Connect to pool
        //------------------------------------------
        // if(!client_ctrl.Connect()) { Terminal::Print("connection failure...exit"); return 0; }
        // Terminal::Print("wait for notify...");
        client_ctrl.Connect();
    #endif
    
    //Start Minig
    //------------------------------------------
    
    Timer app_timer;
    Timer print_timer;
    Timer keep_alive_timer;
    app_timer.UpdateStartTime();
    print_timer.UpdateStartTime();
    keep_alive_timer.UpdateStartTime();
    
    while(true)
    {
        if(Key_X_Pressed()) break;  //close app on x pressed

        #ifdef TEST
            if(m == 10) { SafePrint("NOT FOUND!"); stop_job(); break; } 
        #endif

        if(!client_ctrl.Send())
        {
            Terminal::Print("out of recconect limit - shutdown");
            Log::Write("out of recconect limit - shutdown");
            break;
        }

        while(g_blocks.Size())
        {
            bool ok;
            Block block = g_blocks.Pop(ok);
            if(!ok) continue;

            #ifdef TEST
            #else
                client_ctrl.Submit(block);
            #endif

            //print found shares
            uint8_t res[32] = {0};
            double_sha256((uint8_t*)&block, 80, res);
            PrintFoundShares(res, (uint8_t*)g_network_target, shares, blocks, best_share);
        }
        
        //print to terminal every second
        print_timer.UpdateEndTime();

        if(print_timer.GetTimeMillis() >= 1000)
        {
            print_timer.UpdateStartTime();
            app_timer.UpdateEndTime();
            PrintStats(task_processor, &app_timer);
        }

        //update keep alive
        keep_alive_timer.UpdateEndTime();
        if(keep_alive_timer.GetTimeMillis() >= KEEP_ALIVE_TIMEOUT)
        {
            keep_alive_timer.UpdateStartTime();
            client_ctrl.KeepAlive();
        }
            
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    task_processor.Stop();
    uint32_t en2 = task_processor.GetEn2();
    if(en2 < MAX_TASK + CPU_THREADS + 1) en2 = MAX_TASK + CPU_THREADS + 1;
    parser.SaveStartVal(en2 - MAX_TASK - CPU_THREADS - 1);
    return 0;
}



//----------------------------------
// [11.05.26][04:23:10]  new job, 69fadc1e000036b0, true
// [11.05.26][04:23:10]  00000000000002b67a479775dfb15d2bd7fc16d8c6aec0ba73a6d85818aec26f - 54


//public-pool.io
//solo.ckpool.org
//pool.nerdminers.org
//pool.nerdminer.io
