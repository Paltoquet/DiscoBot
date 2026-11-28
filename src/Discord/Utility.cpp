
#include "Utility.hpp"

#include <memory>
#include <filesystem>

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
