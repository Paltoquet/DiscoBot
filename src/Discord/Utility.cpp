
#include "Utility.hpp"

#include <memory>
#include <filesystem>

const uint64_t kDiscordEpochMs = 1420070400000ull;

// Discord's snowflake is a 64 bit identifier where:
// 63..22	42 bits	Milliseconds elapsed since Discord epoch (2015-01-01T00:00:00.000Z, i.e., 1420070400000 Unix ms)
// 21..17	5 bits	Internal worker ID
// 16..12	5 bits	Internal process ID
// 11..0	12 bits	Per - process increment sequence(0–4095 per millisecond)
dpp::snowflake time_t_to_snowflake(std::time_t t) {
    if (t <= 0) {
        return dpp::snowflake{ 0 };
    }
    uint64_t unix_ms = static_cast<uint64_t>(t) * 1000ULL;
    if (unix_ms <= kDiscordEpochMs) {
        return dpp::snowflake{ 0 };
    }
    return dpp::snowflake{ (unix_ms - kDiscordEpochMs) << 22 };
}

dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channelId, dpp::snowflake beforeId)
{
    std::vector<dpp::message> all_messages;

    while (true) {
        dpp::confirmation_callback_t cb = co_await bot.co_messages_get(channelId, 0, beforeId, 0, 100);
        if (cb.is_error()) {
            break;
        }

        const auto& page = cb.get<dpp::message_map>();
        if (page.empty()) {
            break;
        }

        dpp::snowflake oldestId = UINT64_MAX;
        for (const auto& [id, msg] : page) {
            if (id < oldestId) {
                oldestId = id;
            }
            all_messages.push_back(msg);
        }

        if (page.size() < 100) {
            break;
        }
        beforeId = oldestId;
    }

    std::sort(all_messages.begin(), all_messages.end(), [](const dpp::message& a, const dpp::message& b) {
        return a.id < b.id;
    });

    co_return all_messages;
}

dpp::task<std::vector<dpp::message>> fetchAllMessagesSince(dpp::cluster& bot, dpp::snowflake channelId, std::time_t since)
{
    std::vector<dpp::message> all_messages;
    dpp::snowflake after_id = time_t_to_snowflake(since);

    while (true) {
        dpp::confirmation_callback_t cb = co_await bot.co_messages_get(channelId, 0, 0, after_id, 100);
        if (cb.is_error()) {
            break;
        }

        const auto& page = cb.get<dpp::message_map>();
        if (page.empty()) {
            break;
        }

        dpp::snowflake newestId = 0;
        for (const auto& [id, msg] : page) {
            if (id > newestId) {
                newestId = id;
            }
            all_messages.push_back(msg);
        }

        if (page.size() < 100) {
            break;
        }
        after_id = newestId;
    }

    std::sort(all_messages.begin(), all_messages.end(), [](const dpp::message& a, const dpp::message& b) {
        return a.id < b.id;
    });

    co_return all_messages;
}