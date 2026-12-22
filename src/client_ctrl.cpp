#include "client_ctrl.h"
using namespace fast_tcp;

ClientCtrl::ClientCtrl(JsonParser* p, TaskProcessor* pr) : parser(p), task_processor(pr)
{
    client.Setup(g_settings.pool_addr.c_str(), g_settings.port);
    p->SetClient(&client);
}

ClientCtrl::~ClientCtrl()
{
    client.Stop();
}

/**
 * @brief connect to pool
 */
void ClientCtrl::Connect()
{
    Terminal::Print("connecting...");
    client.Start();
    timer.UpdateStartTime();
    wait_response = true;
}

/**
 * @brief disconnect from pool
 */
void ClientCtrl::Disconnect()
{
    client.Stop();
    state = ClientState::UNCONNECTED;
}

/**
 * @brief send block or share to pool
 * @param block nonce-block or share
 * @param id message id
 */
void ClientCtrl::Submit(Block& block)
{
    parser->PoolSubmit(block);
    wait_response = true;
    timer.UpdateStartTime();
}

/**
 * @brief call this func every 30 seconds
 */
void ClientCtrl::KeepAlive()
{
    // parser->Ping();
}

bool ClientCtrl::Send()
{
    bool has_event = client.Wait(event, 100);
    timer.UpdateEndTime();
    bool is_timeout = (wait_response && timer.GetTimeMillis() > RESP_TIMEOUT) ||
                    (wait_first_notify && timer.GetTimeMillis() > FIRST_NOTIFY_TIMEOUT);

    if(is_timeout)
    {
        wait_response = false;
        wait_first_notify = false;
        client.Stop();
        task_processor->Stop();
        is_run = false;
        state = ClientState::UNCONNECTED;

        if(++retry >= MAX_RETRY)
        {
            PrintMsg("Error: pool timeout, max retries reached - shutdown");
            return false;
        }

        Terminal::Print("Error: pool timeout, reconnect %d/%d...", retry, MAX_RETRY);
        Log::Write("Error: pool timeout, reconnect %d/%d...", retry, MAX_RETRY);
        Connect();
        return true;
    }

    if(!has_event) return true;

    switch(event.ev)
    {
        case EventType::CONNECTED:
        {
            state = ClientState::SUBSCRIBE;
            parser->PoolSubscribe();
            wait_response = true;
            timer.UpdateStartTime();
            break;
        }
        case EventType::PACKAGE:
        {
            if(state != ClientState::NOTIFY)
            {
                if(!DoConnect(event.obj)) return false;
            }
            else
            {
                Parse(event.obj);
            }
            break;
        }
        case EventType::DISCONNECTED:
        {
            wait_response = false;
            wait_first_notify = false;
            state = ClientState::UNCONNECTED;

            if(is_run || event.err_code != 0)
            {
                if(is_run)
                {
                    Terminal::Print("connection lost");
                    Log::Write("connection lost");
                    is_run = false;
                    task_processor->Stop();
                }

                if(++retry >= MAX_RETRY)
                {
                    PrintMsg("Error: max reconnect retries reached - shutdown");
                    return false;
                }
                Terminal::Print("Reconnect %d/%d...", retry, MAX_RETRY);
                Log::Write("Reconnect %d/%d...", retry, MAX_RETRY);
                
                uint64_t elapsed = timer.GetTimeMillis();
                if(elapsed < 1000)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1000 - elapsed));
                }
                Connect();
            }
            break;
        }
        default: break;
    }
    return true;
}

/**
 * @brief private func.
 */
bool ClientCtrl::DoConnect(ZCPtr<TCPBuffer> ptr)
{
    const char* id_ptr = nullptr;

    if(strstr(ptr->data, "set_difficulty"))
    {
        parser->ParseDifficulty(ptr->data, ptr->size);
        Terminal::Print("difficulty: %f", g_job_data.difficulty);
        Log::Write("difficulty: %f", g_job_data.difficulty);
        return true;
    }
    else if(strstr(ptr->data, "\"result\":"))
            id_ptr = strstr(ptr->data, "\"id\":");

    if(!id_ptr) return true;
    int id = atoi(id_ptr + 5);

    switch(state)
    {
        case(ClientState::SUBSCRIBE): 
        {
            if(id == JsonParser::Subscribe && parser->ParseSubscribeResponse(ptr->data, ptr->size))
            {
                PrintMsg("subscribe ok");
                parser->PoolAuthorize();
                wait_response = true;
                timer.UpdateStartTime();
                state = ClientState::AUTHORIZE;
            }
            else
            {
                Terminal::Print("subscribe FAILED! %s", ptr->data);
                Log::Write("subscribe FAILED! %s", ptr->data);
                return false;
            }
            break;
        }
        case(ClientState::AUTHORIZE):
        {
            if(id == JsonParser::Authorize && parser->ParseAuthorizeResponse(ptr->data, ptr->size))
            {
                PrintMsg("authorization ok");
                wait_response = false;
                wait_first_notify = true;
                g_id = DEFAULT_ID;
                parser->SuggestDifficulty(g_settings.difficulty);
                is_run = true;
                retry = 0;
                state = ClientState::NOTIFY;
            }
            else
            {
                Terminal::Print("authorization FAILED! %s", ptr->data);
                Log::Write("authorization FAILED! %s", ptr->data);
                return false;
            }
            break;
        }
    }
    return true;
}

void ClientCtrl::Parse(ZCPtr<TCPBuffer> ptr)
{
    if(strstr(ptr->data, "mining.notify"))
    {
        bool is_clean_job;
        if(parser->ParseNotify(ptr->data, ptr->size, is_clean_job))
        {
            wait_first_notify = false;
            task_processor->Stop();
            task_processor->SetJob(g_job_data);
            task_processor->Init();
            if(is_clean_job) g_blocks.Clear();
            task_processor->Start();
            const char* clean_jobs;

            if(is_clean_job) clean_jobs = "true";
            else clean_jobs = "false";

            Terminal::Print("new job, %s, %s", g_job_data.job_id, clean_jobs);
            Log::Write("new job, %s, %s", g_job_data.job_id, clean_jobs);
        }
        else
        {
            Terminal::Print("Error: parsing mining.notify. %s", ptr->data);
            Log::Write("Error: parsing mining.notify. %s", ptr->data);
        }
    }
    else if(strstr(ptr->data, "set_difficulty"))
    {
        if(parser->ParseDifficulty(ptr->data, ptr->size))
        {
            task_processor->PrepareShareTarget();
            Terminal::Print("difficulty: %f", g_job_data.difficulty);
            Log::Write("difficulty: %f", g_job_data.difficulty);
        }
        else
        {
            Terminal::Print("Error: parsing set_difficulty. %s", ptr->data);
            Log::Write("Error: parsing set_difficulty. %s", ptr->data);
        }
    }
    else if(strstr(ptr->data, "\"result\":") || strstr(ptr->data, "\"error\":")) 
    {
        wait_response = false;
        const char* id_ptr = strstr(ptr->data, "\"id\":");
        const char* msg_str = "result";

        if(id_ptr) 
        {
            int id = atoi(id_ptr + 5);

            if(id >= DEFAULT_ID)
            {
                if(strstr(ptr->data, "true"))
                    msg_str = "share accepted";
                else
                    msg_str = "share denied";
            }
        }

        Terminal::Print("%s, %s", msg_str, ptr->data); 
        Log::Write("%s, %s", msg_str, ptr->data);
    }
    else
    {
        Terminal::Print(ptr->data); 
        Log::Write(ptr->data);
    }
}