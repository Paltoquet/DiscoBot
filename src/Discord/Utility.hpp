#pragma once

#include <dpp/dpp.h>
#include <vector>

dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channelId, dpp::snowflake beforeId = 0);
dpp::task<std::vector<dpp::message>> fetchAllMessagesSince(dpp::cluster& bot, dpp::snowflake channelId, std::time_t since);