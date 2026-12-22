#include "json_parser.h"
using namespace fast_tcp;

/**
 * @brief read test files to init JobData
 */
void JsonParser::InitTest()
{
    ParseSubscribe();
    ParseDifficulty();
    ParseNotify();
}

/**
 * @brief read settings before pool connection
 */
void JsonParser::Init()
{
    try
    {
        js = json::parse(ReadFile(SETTINGS_FILE));
        json& j = js;

        //read vendors
        if(j.contains(VENDORS_JSON) && j[VENDORS_JSON].is_array() && !j[VENDORS_JSON].empty())
        {
            for(auto& v :j[VENDORS_JSON])
            {
                if(v.is_string())
                    g_settings.vendors.push_back(v.get<std::string>());
                else
                    throw std::runtime_error("invalid vendor");
            }
        }
        else
            throw std::runtime_error("couldn't find vendors");

        //read gpu_load
        if(j.contains(GPU_LOAD_JSON) && j[GPU_LOAD_JSON].is_number())
        {
            size_t load = j[GPU_LOAD_JSON].get<size_t>();
            if(load > 100) throw std::runtime_error("gpu load is value between 0 and 100");
            g_settings.gpu_load = load;
        }
            
        else
            throw std::runtime_error("invalid gpu_load");

        //gpu_threads
        if(j.contains(GPU_THREADS_JSON) && j[GPU_THREADS_JSON].is_number())
            g_settings.gpu_threads = j[GPU_THREADS_JSON].get<size_t>();
        else
            throw std::runtime_error("invalid gpu_threads");

        //wallet
        if(j.contains(WALLET_JSON) && j[WALLET_JSON].is_string())
            g_settings.wallet = j[WALLET_JSON].get<std::string>();
        else
            throw std::runtime_error("invalid wallet");

        //password
        if(j.contains(PASSWD_JSON) && j[PASSWD_JSON].is_string())
            g_settings.password = j[PASSWD_JSON].get<std::string>();
        else
            throw std::runtime_error("invalid password");

        //server
        if(j.contains(SERVER_JSON) && j[SERVER_JSON].is_string())
            g_settings.pool_addr = j[SERVER_JSON].get<std::string>();
        else
            throw std::runtime_error("invalid server");

        //port
        if(j.contains(PORT_JSON) && j[PORT_JSON].is_number())
            g_settings.port = j[PORT_JSON].get<uint16_t>();
        else
            throw std::runtime_error("invalid port");

        //en2_start
        if(j.contains(EN2_START_JSON) && j[EN2_START_JSON].is_string())
        {
            uint8_t en2[4];
            HexToBytes(j[EN2_START_JSON].get<std::string>().c_str(), en2, 4, true);
            g_settings.en2_start = __builtin_bswap32(*(uint32_t*)en2);
        }
        else
            throw std::runtime_error("invalid en2_start");

        //en2_end
        if(j.contains(EN2_END_JSON) && j[EN2_END_JSON].is_string())
        {
            uint8_t en2[4];
            HexToBytes(j[EN2_END_JSON].get<std::string>().c_str(), en2, 4, true);
            g_settings.en2_end = __builtin_bswap32(*(uint32_t*)en2);
            if(g_settings.en2_start >= g_settings.en2_end)  g_settings.en2_start = 0;
            if(g_settings.en2_end == 0)                     g_settings.en2_end = 0xFFFFFFFF;
        }
        else
            throw std::runtime_error("invalid en2_end");

        // //cpu_miners
        // if(j.contains(CPU_MINERS_JSON) && j[CPU_MINERS_JSON].is_number())
        //     g_settings.cpu_miners = j[CPU_MINERS_JSON].get<size_t>();
        // else
        //     throw std::runtime_error("invalid cpu_miners");

        //difficulty
        if(j.contains(DIF_JSON) && j[DIF_JSON].is_number())
            g_settings.difficulty = j[DIF_JSON].get<size_t>();
        else
            throw std::runtime_error("invalid difficulty");
    }
    catch(const std::exception& e)
    {
        printf("Error: JSON settings: %s\n", e.what());
        exit(1);
    }
}

std::string JsonParser::ReadFile(const char* file_name)
{
    std::ifstream file(file_name);
    if (!file.is_open()) throw std::runtime_error("can't open: " + std::string(file_name));
    std::string str((std::istreambuf_iterator<char>(file)),
                         std::istreambuf_iterator<char>());
    file.close();   
    if (str.empty()) throw std::runtime_error("file: " + std::string(file_name) + " is empty");        
    return str;
}

void JsonParser::ParseDifficulty() 
{
    try 
    {
        auto j = json::parse(ReadFile(DIFFICULTY_FILE));
        
        //check params
        if (j.contains("params") && j["params"].is_array() && !j["params"].empty()) 
        {
            const auto& p = j["params"][0];

            //convert to number, if double or string
            if (p.is_number()) 
                g_job_data.difficulty = p.get<double>();
            else if (p.is_string())
                g_job_data.difficulty = std::stod(p.get<std::string>());
            
            printf("Pool Difficulty: %f", g_job_data.difficulty);
        } 
        else 
        {
            printf("Warning: Difficulty params missing or empty\n");
            g_job_data.difficulty = 1.0; //default
        }

    } catch (const std::exception& e) 
    {
        printf("Error: JSON difficulty: %s\n", e.what());
        exit(1);
    }
}

/**
 * @brief all data saved in BE
 */
void JsonParser::ParseNotify() 
{
    try 
    {
        auto j = json::parse(ReadFile(NOTIFY_FILE));
        if (!j.contains("params") || !j["params"].is_array()) throw("invalid params");
        const auto& params = j["params"];
        size_t p_size = params.size();

        //Job ID - bf
        if (p_size > 0 && params[0].is_string()) 
        {
            std::string id = params[0].get<std::string>();
            memcpy(g_job_data.job_id, id.c_str(), id.size());
        }

        GetHex(params, 1, (uint8_t*)g_job_data.prev_hash, 32, true); //Prev Hash
        GetHex(params, 2, g_job_data.cb1, 32, true);       //Coinbase 1
        g_job_data.cb1_len = params[2].get<std::string>().size() / 2;
        GetHex(params, 3, g_job_data.cb2, 32, true);       //Coinbase 2
        g_job_data.cb2_len = params[3].get<std::string>().size() / 2;

        //Merkle Branches - array
        if (p_size > 4 && params[4].is_array()) 
        {
            const auto& branches = params[4];
            g_job_data.branch_count = (int)branches.size();

            for (int i = 0; i < g_job_data.branch_count && i < 15; ++i) 
            {
                if (branches[i].is_string()) 
                {
                    std::string b_hex = branches[i].get<std::string>();
                    HexToBytes(b_hex.c_str(), &g_job_data.branches[i * 32], 32, true); //branches
                }
            }
        }

        GetHex(params, 5, (uint8_t*)&g_job_data.version, 4, true);     //version
        GetHex(params, 6, (uint8_t*)&g_job_data.n_bits, 4, true);      //difficulty - nBits
        GetHex(params, 7, (uint8_t*)&g_job_data.n_time, 4, true);      //timestamp - nTime
    } catch (const std::exception& e) 
    {
        printf("Error: JSON: %s\n", e.what());
        exit(1);
    }
}

void JsonParser::ParseSubscribe() 
{
    try 
    {
        auto j = json::parse(ReadFile(SUBSCRIBE_FILE));
        
        //check result field
        if (!j.contains("result") || !j["result"].is_array()) 
            throw std::runtime_error("invliad result");

        const auto& res = j["result"];
        bool ok = GetHex(res, 1, g_job_data.en1, 32, true);  //ExtraNonce1, no reverse

        if(ok)
        {
            std::string en1_hex = res[1].get<std::string>();
            g_job_data.en1_len = en1_hex.size() / 2;
            printf("ExtraNonce1: %s", en1_hex.c_str());
        }
        else
            printf("Warning: ExtraNonce1 not found or not a string");
            

        //ExtraNonce2 Size (index 2: 4)
        if (res.size() > 2 && res[2].is_number()) 
        {
            g_job_data.en2_len = res[2].get<size_t>();
            if(g_job_data.en2_len == 4)
                g_job_data.en2_max_size = 0xFFFFFFFF;
            else if(g_job_data.en2_len == 8)
                g_job_data.en2_max_size = 0xFFFFFFFFFFFFFFFF;
            else
                throw std::runtime_error("invalid size of extra_nonce2");

            printf("EN2 Size: %zu", g_job_data.en2_len);
        } 
        else 
        {
            printf("EN2 Size: missing");
            g_job_data.en2_len = 4; //default
        }

    } catch (const std::exception& e) 
    {
        printf("Error: JSON subscribe: %s\n", e.what());
        exit(1);
    }
}

/**
 * @brief private func. Convert hex to byte array
 * NOTE! Input data is in LE, output - BE
 * @param hex input hex array
 * @param bytes output bytes array
 * @param num_bytes bytes array length
 * @param direct_order true - if input data is BE, otherwise converts input data from LE to BE order
 */
void JsonParser::HexToBytes(const char* hex, uint8_t* bytes, int num_bytes, bool direct_order) 
{
    for (int i = 0; i < num_bytes; i++) 
    {
        char c1 = hex[i * 2];
        char c2 = hex[i * 2 + 1];
        
        auto hexCharToInt = [](char c) -> uint8_t
        {
            if(c >= '0' && c <= '9') return c - '0';
            if(c >= 'a' && c <= 'f') return c - 'a' + 10;
            if(c >= 'A' && c <= 'F') return c - 'A' + 10;
            return 0;
        };

        uint8_t byte = (hexCharToInt(c1) << 4) | hexCharToInt(c2);
        if(direct_order) bytes[i] = byte;
        else             bytes[num_bytes - 1 - i] = byte;
    }
}

/**
 * @brief private func. Help-func to avoid "construction from null"
 * @param j_str json_string
 * @param index of json array
 * @param target ptr to output byte-array (job section)
 * @param max_len length of output byte-array
 * @param direct_order true - if input data is BE, otherwise converts input data from LE to BE order
 */
bool JsonParser::GetHex(const json& j_str, size_t index, uint8_t* target, size_t max_len, bool direct_order)
{
    if (index < j_str.size() && j_str[index].is_string()) 
    {
        std::string hex = j_str[index].get<std::string>();
        HexToBytes(hex.c_str(), target, std::min(max_len, hex.length() / 2), direct_order);
        return true;
    }
    return false;
}

/**
 * @brief prepare fast template for further pool submitting
 */
void JsonParser::UpdateSubmitTemplate() 
{
    memset(submit_buffer, 0, sizeof(submit_buffer));
    submit_body = ",\"method\":\"mining.submit\",\"params\":[\"";
    //wallet + job_id
    submit_body += g_settings.wallet + "\",\"" + std::string(g_job_data.job_id) + "\",\"";

    //Extranonce2
    en2_pos = submit_body.length();
    for(size_t i = 0; i < g_job_data.en2_len * 2; ++i) submit_body += "0"; 

    //nTime
    submit_body += "\",\""; 
    ntime_pos = submit_body.length();
    submit_body += "00000000";

    //Nonce
    submit_body += "\",\"";
    nonce_pos = submit_body.length();
    submit_body += "00000000";

    submit_body += "\"]}\n";
}

/**
 * @brief submit message for pool to send shares or blocks
 * @param client tcp client connected to pool
 * @param block data from gpu to submit, share or block
 */
void JsonParser::PoolSubmit(Block& block)
{
    char* ptr = (char*)submit_body.c_str();
    // 1. Extranonce2
    if(g_job_data.en2_len == 4) 
    {
        uint32_t en2_be = __builtin_bswap32((uint32_t)block.en2);
        BytesToHex((uint8_t*)&en2_be, &ptr[en2_pos], 4);
    } 
    else 
    {
        uint64_t en2_be = __builtin_bswap64(block.en2);
        BytesToHex((uint8_t*)&en2_be, &ptr[en2_pos], 8);
    }

    uint32_t ntime_be = __builtin_bswap32(block.n_time);     
    BytesToHex((uint8_t*)&ntime_be, &ptr[ntime_pos], 4);

    uint32_t nonce_be = __builtin_bswap32(block.nonce);
    BytesToHex((uint8_t*)&nonce_be, &ptr[nonce_pos], 4);

    //concat strings and send
    int head_len = sprintf(submit_buffer, "{\"id\":%u", g_id++);
    memcpy(submit_buffer + head_len, submit_body.c_str(), submit_body.length());
    int total_len = head_len + submit_body.length();
    client_->Write((uint8_t*)submit_buffer, total_len);
}

/**
 * @brief parse notify from pool
 * @param buf msg from pool
 */
bool JsonParser::ParseNotify(char* data, size_t size, bool& is_clean_job)
{
    char* ptr = strstr(data, "\"params\":[");
    if (!ptr) return false;
    ptr += 10;

    auto get_next = [&ptr]() -> char* 
    {
        char* start = strchr(ptr, '\"');
        if (!start) return nullptr;
        start++;
        
        char* end = strchr(start, '\"');
        if (!end) return nullptr;
        
        *end = '\0';      
        ptr = end + 1;    
        return start; 
    };

    char* id = get_next();
    if(!id) return false;
    memset(g_job_data.job_id, 0, 64);
    memcpy(g_job_data.job_id, id, strlen(id));

    char* prev_h = get_next();
    if(prev_h) HexToBytes(prev_h, (uint8_t*)g_job_data.prev_hash, 32, true); //nerdminer copy as is

    for(int i = 0; i < 8; ++i)
        g_job_data.prev_hash[i] = __builtin_bswap32(g_job_data.prev_hash[i]);

    char* c1 = get_next();
    if(c1) 
    {
        g_job_data.cb1_len = strlen(c1) / 2;
        HexToBytes(c1, g_job_data.cb1, (int)g_job_data.cb1_len, true);
    }

    char* c2 = get_next();
    if(c2) 
    {
        g_job_data.cb2_len = strlen(c2) / 2;
        HexToBytes(c2, g_job_data.cb2, (int)g_job_data.cb2_len, true);
    }

    g_job_data.branch_count = 0;
    char* array_end = strchr(ptr, ']');

    if(array_end)
    {
        while(ptr < array_end) 
        {
            char* next_quote = strchr(ptr, '\"');
            if(!next_quote || next_quote > array_end) break; 

            char* branch = get_next();
            if(!branch) break;

            if(g_job_data.branch_count < 32) //nerdminer copy as is
            {
                HexToBytes(branch, &g_job_data.branches[g_job_data.branch_count * 32], 32, true);
                g_job_data.branch_count++;
            }
        }
        ptr = array_end + 1;
    }

    //nerdminer reverse these 3 numbers
    char* v_str = get_next(); 
    int s = strlen(v_str);
    if(!v_str || s < 4) return false;
    HexToBytes(v_str, (uint8_t*)&g_job_data.version, 4, false);  

    char* b_str = get_next(); 
    s = strlen(b_str);
    if(!b_str || s < 4) return false;
    HexToBytes(b_str, (uint8_t*)&g_job_data.n_bits, 4, false);

    char* t_str = get_next(); 
    s = strlen(t_str);
    if(!t_str || s < 4)return false;
    HexToBytes(t_str, (uint8_t*)&g_job_data.n_time, 4, false);

    //get clean_job
    char* search_start = ptr; 
    while (*search_start != 't' && *search_start != 'f' && *search_start != '\0')
        search_start++;

    is_clean_job = (strncmp(search_start, "true", 4) == 0);
    UpdateSubmitTemplate();
    return true; 
}

/**
 * @brief parse difficulty from pool
 * @param buf msg from pool
 */
bool JsonParser::ParseDifficulty(char* data, size_t size)
{
    const char* pattern = "\"params\":[";
    const char* start_ptr = std::strstr(data, pattern);

    if(!start_ptr) return false;
    start_ptr += 10;

    if(start_ptr >= (data + size)) return false;
    char* end_ptr = nullptr;
    double diff = std::strtod(start_ptr, &end_ptr);

    if(start_ptr == end_ptr) return false;
    g_job_data.difficulty = diff;
    return true;
}

/**
 * @brief this is first msg to pool on startup
 */
void JsonParser::PoolSubscribe()
{
    // const char* sub = "{\"id\": 1, \"method\": \"mining.subscribe\", \"params\": [\"WorkMiner\"]}\n";
    const char* sub = "{\"id\": 1, \"method\": \"mining.subscribe\", \"params\": [\"NerdMinerV2\", \"1.6.3\"]}\n";
    client_->Write((uint8_t*)sub, strlen(sub));
}

/**
 * @brief this is second msg to pool on startup
 */
void JsonParser::PoolAuthorize()
{
    char buffer[256];
    int len = snprintf(buffer, sizeof(buffer), 
        "{\"id\": 2, \"method\": \"mining.authorize\", \"params\": [\"%s\", \"%s\"]}\n",
        g_settings.wallet.c_str(), g_settings.password.c_str());
    client_->Write((uint8_t*)buffer, len);
}

/**
 * @brief parse response on subscribe
 */
bool JsonParser::ParseSubscribeResponse(char* data, size_t size) 
{   
    char* ptr = strstr(data, "],\"");
    if (!ptr) return false;

    char* en1Start = strstr(ptr, "],\""); 
    if (!en1Start) return false;
    en1Start += 3;

    char* en1End = strchr(en1Start, '\"');
    if (!en1End) return false;

    *en1End = '\0';
    g_job_data.en1_len = strlen(en1Start) / 2;
    HexToBytes(en1Start, g_job_data.en1, (int)g_job_data.en1_len, true);
    *en1End = '\"';

    // ExtraNonce2 len : ","EN1",8]
    char* en2Start = en1End + 2;
    g_job_data.en2_len = (size_t)strtoul(en2Start, nullptr, 10);
    Terminal::Print("ExtraNonce1 HEX: %.*s, EN2 Size: %d", (int)(g_job_data.en1_len*2), en1Start, (int)g_job_data.en2_len);
    return true;
}

/**
 * @brief parse responce on authorize
 */
bool JsonParser::ParseAuthorizeResponse(char* line, size_t size)
{
    const char* result_ptr = strstr(line, "\"result\":");
    
    if (!result_ptr) return false;
    result_ptr += 9;

    while (*result_ptr == ' ') result_ptr++;

    if (*result_ptr == 't') return true;
    return false;
}

/**
 * @brief Send set_difficulty request to pool(Optional)
 */
void JsonParser::SuggestDifficulty(uint32_t diff)
{
    char payload[128];
    int size = sprintf(payload, "Request: {\"id\":%u,\"method\":\"mining.suggest_difficulty\",\"params\":[%u]}\n", g_id++, diff);
    payload[size] = '\0';
    client_->Write((uint8_t*)payload + 9, size - 9);
    Log::Write(payload);
    payload[size - 1] = '\0';
    Terminal::Print(payload);
}

/**
 * @brief setup client before operations
 */
void JsonParser::SetClient(Client* client)
{
    client_ = client;
}

void JsonParser::Ping()
{
    char payload[128];
    int size = sprintf(payload, "Request: {\"id\":%u,\"method\":\"mining.ping\",\"params\":[]}\n", g_id++);
    payload[size] = '\0';
    client_->Write((uint8_t*)payload + 9, size - 9);
    Log::Write(payload);
    payload[size - 1] = '\0';
    Terminal::Print(payload);
}

/**
 * @brief Save en2_start
 */
void JsonParser::SaveStartVal(uint32_t en2)
{
    if(js.contains(EN2_START_JSON) && js[EN2_START_JSON].is_string())
    {
        std::string hex_str;
        hex_str.resize(8);
        en2 = __builtin_bswap32(en2);
        BytesToHex(reinterpret_cast<const uint8_t*>(&en2), &hex_str[0], 4); 
        js[EN2_START_JSON] = hex_str;
        WriteFile(SETTINGS_FILE, js.dump(4));
    }
}

/**
 * @brief Write string to file
 */
void JsonParser::WriteFile(const char* filename, const std::string& str)
{
    std::ofstream file(filename);
    if(!file.is_open()) 
        throw std::runtime_error("can't open for writing: " + std::string(filename));

    file << str;

    if(!file) throw std::runtime_error("failed to write data to: " + std::string(filename));
    file.close();
}