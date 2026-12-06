#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class WipeServerCommand : public ICommand
{
public:
    explicit WipeServerCommand(const dpp::snowflake& guildId);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
};