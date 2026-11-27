#pragma once

#include <dpp/dpp.h>
#include <string>
#include <vector>

struct Channel {
    dpp::snowflake id;
    std::string name;
    dpp::channel_type type = dpp::CHANNEL_TEXT;
    // CHANNEL_CATEGORY, Salons vocaux, Salons textuels, 0 if none
    dpp::snowflake parentId;
    uint16_t sorting_priority = 0;
};

struct Server {
    dpp::snowflake id;
    std::string name;
    std::vector<Channel> channels;
};

Server makeServer(const dpp::guild& guild);
const char* channelTypeName(dpp::channel_type type);
void printServer(const Server& server);