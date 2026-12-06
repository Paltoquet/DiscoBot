#pragma once

#include <dpp/dpp.h>
#include <vector>

std::string replaceMention(std::string content, dpp::snowflake userId, const std::string& userName);
std::vector<std::string> splitForDiscord(const std::vector<std::string>& lines);
dpp::job sendChunks(dpp::cluster* bot, dpp::snowflake channelId, std::vector<std::string> chunks);
dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channelId, dpp::snowflake beforeId = 0);
dpp::task<std::vector<dpp::message>> fetchAllMessagesSince(dpp::cluster& bot, dpp::snowflake channelId, std::time_t since);