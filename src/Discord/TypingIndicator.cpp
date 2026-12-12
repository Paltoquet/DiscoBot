
#include "TypingIndicator.hpp"

const uint64_t kTimerFrequency = 8;

// ---------------------- Constructor ----------------------

TypingIndicator::TypingIndicator(dpp::cluster* bot, const dpp::snowflake channelId) :
    m_bot(bot),
    m_timer(),
    m_channelId(channelId)
{

}

TypingIndicator::~TypingIndicator()
{
    stopTyping();
}

// ---------------------- Methods ----------------------

void TypingIndicator::startTyping()
{
    // Discord drops the indicator after ~10 s: show it now, then refresh it every 8 s
    m_bot->channel_typing(m_channelId);

    dpp::cluster* bot = m_bot;
    dpp::snowflake channelId = m_channelId;
    m_timer = m_bot->start_timer([bot, channelId](dpp::timer) {
        bot->channel_typing(channelId);
    }, kTimerFrequency);
}

void TypingIndicator::stopTyping()
{
    if (m_timer != 0)
    {
        m_bot->stop_timer(m_timer);
        m_timer = 0;
    }
}
