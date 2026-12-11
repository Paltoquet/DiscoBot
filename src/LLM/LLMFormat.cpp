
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

LLMFormat LLMFormat::systemInstruction(const std::string& inst)
{
    LLMFormat result;
    result.content = inst;
    return result;
}

LLMFormat LLMFormat::userHeader()
{
    LLMFormat result;
    result.content = "<|im_start|>user\n";
    return result;
}

LLMFormat LLMFormat::userEnd()
{
    LLMFormat result;
    result.content = "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::systemHeader()
{
    LLMFormat result;
    result.content = "<|im_start|>system\n";
    return result;
}

LLMFormat LLMFormat::systemEnd()
{
    LLMFormat result;
    result.content = "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::assistantNoThinkingHeader()
{
    LLMFormat result;
    result.content = "<|im_start|>assistant\n";
    // from the jinja template
    result.content += "<think>\n</think>\n";
    return result;
}

LLMFormat LLMFormat::assistantThinkingHeader()
{
    LLMFormat result;
    result.content = "<|im_start|>assistant\n";
    // from the jinja template
    result.content += "<think>\n";
    return result;
}

LLMFormat LLMFormat::assistantEnd()
{
    LLMFormat result;
    result.content = "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::startAnswer(const std::string& author, std::time_t sent)
{
    LLMFormat result;
    auto utc_sec = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::from_time_t(sent));

    result.content = "<|im_start|>user\n";
    result.content += std::format("[{:%Y-%m-%d %H:%M:%S}] {}:\n", utc_sec, author);
    result.content += "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::answerEnd()
{
    LLMFormat result;
    result.content = "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::formatMemory(const std::string& channelName, const std::string& memory)
{
    LLMFormat result;
    result.content = "<|im_start|>system\n";
    result.content += std::format("This is your memory to remember, across all messages, very important: {}\n", memory);
    result.content += "<|im_end|>\n";
    return result;
}

LLMFormat LLMFormat::systemHeader(ReasoningEffort effort)
{
    // Word for word what Qwen3.8's chat template renders for each reasoning_effort with no system content
    LLMFormat result;
    if (effort == ReasoningEffort::LOW)
    {
        result.content =
            "<|im_start|>system\n"
            "Reasoning effort is set to low. Keep your thinking brief and focused, moving directly to the conclusion without unnecessary elaboration.\n"
            "<|im_end|>\n";
    }
    else if (effort == ReasoningEffort::MEDIUM)
    {
        // The template has no medium instruction
        result.content =
            "<|im_start|>system\n"
            "Reasoning effort is set to medium.\n"
            "<|im_end|>\n";
    }
    else
    {
        result.content =
            "<|im_start|>system\n"
            "Reasoning effort is set to xhigh. Please think carefully through the task, validate key assumptions, consider plausible alternatives, and prioritize correctness, consistency, and clarity in the final answer.\n"
            "<|im_end|>\n";
    }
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