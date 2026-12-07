
#include "LLMFormat.hpp"

#include <chrono>
#include <format>

#include <json.hpp>
#include <dpp/dpp.h>

LLMFormat LLMFormat::fromJSON(const nlohmann::json& json)
{
    LLMFormat result;
    result.content = std::format("[{}] {}: {}\n",
        json.value("dateUTC", std::string()), json.value("author", std::string()), json.value("content", std::string()));
    return result;
}

LLMFormat LLMFormat::fromDiscordMessage(const dpp::message& msg)
{
    LLMFormat result;
    auto utc_sec = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::from_time_t(msg.sent));

    result.content = std::format("[{:%Y-%m-%d %H:%M:%S}] {}: {}\n",
        utc_sec,
        msg.author.global_name.empty() ? msg.author.username : msg.author.global_name, 
        msg.content);
    return result;
}

LLMFormat LLMFormat::answerHeader(const std::string& author, std::time_t sent)
{
    LLMFormat result;
    auto utc_sec = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::from_time_t(sent));

    result.content = std::format("[{:%Y-%m-%d %H:%M:%S}] {}: ", utc_sec, author);
    return result;
}

LLMFormat LLMFormat::fromMemory(const std::string& channelName, const std::string& memory)
{
    LLMFormat result;
    result.content = std::format("This is your memory to remember, accross all messages, very important: {}\n", channelName, memory);
    return result;
}

LLMFormat LLMFormat::endOfMessage()
{
    LLMFormat result;
    result.content = "\n";
    return result;
}

const char* LLMFormat::data() const
{
    return content.data();
}

size_t LLMFormat::size() const
{
    return content.size();
}