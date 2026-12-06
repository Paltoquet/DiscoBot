#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class PromptCommand : public ICommand
{
public:
    explicit PromptCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const std::string& message);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
    std::string m_message;
};