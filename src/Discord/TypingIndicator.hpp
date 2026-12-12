#pragma once

#include <dpp/dpp.h>
#include <vector>

class Server;
class LLMEngine;

class TypingIndicator {

public:
    TypingIndicator(dpp::cluster* bot, const dpp::snowflake channelId);
    ~TypingIndicator();

public:
    void startTyping();
    void stopTyping();

public:
    dpp::cluster* m_bot;
    dpp::timer m_timer;
    dpp::snowflake m_channelId;
};