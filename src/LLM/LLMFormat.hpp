#pragma once

#include <ctime>
#include <string>

#include <json_fwd.hpp>

namespace dpp
{
    struct message;
}

class LLMFormat
{
private:
    LLMFormat() {};

public:
    static LLMFormat fromJSON(const nlohmann::json& json);
    static LLMFormat fromDiscordMessage(const dpp::message& msg);
    // "[date] author: " without content, opens the bot's turn before generation
    static LLMFormat answerHeader(const std::string& author, std::time_t sent);
    // terminates a message line, every history entry ends with it
    static LLMFormat endOfMessage();

public:
    const char* data() const;
    size_t size() const;

public:
    std::string content;
};
