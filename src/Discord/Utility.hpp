#pragma once

#include <dpp/dpp.h>
#include <vector>


std::vector<std::string> splitForDiscord(const std::vector<std::string>& lines);
dpp::job sendChunks(dpp::cluster* bot, dpp::snowflake channelId, std::vector<std::string> chunks);
dpp::job sendPrivateChunks(dpp::cluster* bot, dpp::user targetUser, std::vector<std::string> chunks);
dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channelId, dpp::snowflake beforeId = 0);
dpp::task<std::vector<dpp::message>> fetchAllMessagesSince(dpp::cluster& bot, dpp::snowflake channelId, std::time_t since);
void removeThinkingFromDiscordMessages(std::vector<dpp::message>& messages);
void formatThinkingTokens(std::string& answer);
void removeThinking(std::string& answer);
void stripMessagingTokens(std::string& answer, const std::string& botName);
bool isGuildAdmin(dpp::snowflake guildId, const dpp::user& user);
dpp::message createAdminMesssage(const dpp::user& user, const std::string& message);
void replaceAll(std::string& msg, const std::string& search, const std::string& replace);
std::string replaceMention(std::string content, dpp::snowflake userId, const std::string& userName);
