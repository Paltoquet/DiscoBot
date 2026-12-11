#pragma once

#include <cstdint>
#include <ctime>
#include <string>

#include <json_fwd.hpp>

namespace dpp
{
    struct message;
}

enum class ReasoningEffort : uint8_t
{
    LOW = 0,
    MEDIUM = 1,
    HIGH = 2
};

class LLMFormat
{
private:
    LLMFormat() {};

public:
    static LLMFormat fromJSON(const nlohmann::json& json);
    static LLMFormat fromDiscordMessage(const dpp::message& msg);
    static LLMFormat systemInstruction(const std::string& inst);

    // "opens the user's turn before appending messages
    static LLMFormat userHeader();
    // "terminate user's turn
    static LLMFormat userEnd();
    // "opens the system's turn before appending messages
    static LLMFormat systemHeader();
    // "terminate system's turn
    static LLMFormat systemEnd();
    // "opens the assistant's turn before appending messages, no thinking
    static LLMFormat assistantNoThinkingHeader();
    // "opens the assistant's turn before appending messages, thinking on
    static LLMFormat assistantThinkingHeader();
    // "terminate assistant's turn
    static LLMFormat assistantEnd();

    // start the answer as a user turn "[date] author:"
    static LLMFormat startAnswer(const std::string& author, std::time_t sent);
    // terminates a message line, every history entry ends with it
    static LLMFormat answerEnd();
    // "# Memory of #channel" block decoded before the history, closed by a "---" separator, we use the system role
    static LLMFormat formatMemory(const std::string& channelName, const std::string& memory);
    // Chat template system block (reasoning effort)
    static LLMFormat systemHeader(ReasoningEffort effort);

public:
    const char* data() const;
    size_t size() const;

public:
    std::string content;
};
