#ifndef JSON_PARSER_H
#define JSON_PARSER_H

#include "json.hpp"
#include "define.h"
#include "client.h"
#include "utils.hpp"
#include <fstream>
#include <iterator>

class JsonParser
{
    using json = nlohmann::json;
    uint32_t en2_pos;
    uint32_t ntime_pos;
    uint32_t nonce_pos;
    uint32_t id_pos;
    char submit_buffer[1024];
    std::string submit_body;
    fast_tcp::Client* client_;
    json js;

public:
    enum MsgId
    {
        Subscribe  = 1,
        Authorize  = 2
    };

    void InitTest();
    void Init();
    static std::string ReadFile(const char* filename);
    static void WriteFile(const char* filename, const std::string& str);
    void UpdateSubmitTemplate();
    void PoolSubmit(Block& block);
    void PoolSubscribe();
    void PoolAuthorize();
    bool ParseNotify(char* data, size_t size, bool& is_clean_job);
    bool ParseDifficulty(char* data, size_t size);
    bool ParseSubscribeResponse(char* line, size_t size);
    bool ParseAuthorizeResponse(char* line, size_t size);
    void SuggestDifficulty(uint32_t diff);
    void Ping();
    void SetClient(fast_tcp::Client* client);
    void SaveStartVal(uint32_t en2);
    
private:
    void ParseDifficulty();
    void ParseNotify(); 
    void ParseSubscribe();
    void ReadSettings(); 
    void HexToBytes(const char* hex, uint8_t* bytes, int num_bytes, bool direct_order);
    bool GetHex(const json& j_str, size_t index, uint8_t* target, size_t max_len, bool direct_order);
};

#endif /*JSON_PARSER_H*/