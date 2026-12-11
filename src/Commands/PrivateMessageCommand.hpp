#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class PrivateMessageCommand : public ICommand
{
public:
    explicit PrivateMessageCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const dpp::user& targetUser, const std::string& message);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
    dpp::user m_targetUser;
    std::string m_message;
};