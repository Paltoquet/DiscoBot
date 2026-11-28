
#include "Utility.hpp"

#include <memory>
#include <filesystem>

dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channel_id)
{
    std::vector<dpp::message> all_messages;
    dpp::snowflake before_id = 0;

    while (true) {
        dpp::confirmation_callback_t cb = co_await bot.co_messages_get(channel_id, 0, before_id, 0, 100);
        if (cb.is_error()) {
            break;
        }

        const auto& page = cb.get<dpp::message_map>();
        if (page.empty()) {
            break;
        }

        dpp::snowflake oldest_id = UINT64_MAX;
        for (const auto& [id, msg] : page) {
            if (id < oldest_id) {
                oldest_id = id;
            }
            all_messages.push_back(msg);
        }

        if (page.size() < 100) {
            break;
        }
        before_id = oldest_id;
    }

    std::sort(all_messages.begin(), all_messages.end(), [](const dpp::message& a, const dpp::message& b) {
        return a.id < b.id;
    });

    co_return all_messages;
}
