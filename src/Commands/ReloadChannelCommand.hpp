#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class ReloadChannelCommand : public ICommand
{
public:
    explicit ReloadChannelCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
};