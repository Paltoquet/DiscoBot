#pragma once

#include <dpp/dpp.h>
#include <vector>

dpp::task<std::vector<dpp::message>> fetchAllMessages(dpp::cluster& bot, dpp::snowflake channel_id);