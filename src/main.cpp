// DiscoBot - a minimal D++ (DPP) Discord bot showcase.
//
// Set the DISCORD_TOKEN environment variable to your bot token before running.
// Optionally set DISCORD_GUILD_ID to register commands instantly on one server
// (global commands can take a while to show up).
// 
// Bots can be configured on:
// https://discord.com/developers/applications/
// Don't forged the content message permission

#include <dpp/dpp.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Discord/Server.hpp"
#include "LLM/LLMEngine.hpp"

// callbacks are ran inside a threadpool, need to sync access
std::mutex gServerListLock;
std::unique_ptr<LLMEngine> gLLMEngine;


std::string getEnv(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    size_t len = 0;
    if (_dupenv_s(&value, &len, name) != 0 || value == nullptr) {
        return {};
    }
    std::string result(value);
    free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

std::vector<dpp::slashcommand> buildCommands(dpp::snowflake app_id) {
    dpp::slashcommand ping("ping", "Check that the bot is alive", app_id);

    dpp::slashcommand hello("hello", "Say hello to someone", app_id);
    hello.add_option(dpp::command_option(dpp::co_user, "user", "Who to greet", false));

    dpp::slashcommand info("info", "Show an embed with some bot info", app_id);

    dpp::slashcommand button("button", "Send a message with a clickable button", app_id);

    dpp::slashcommand ask("ask", "Ask the local LLM", app_id);
    ask.add_option(dpp::command_option(dpp::co_string, "prompt", "Your question", true));

    return { ping, hello, info, button, ask };
}

int main() {
    const std::string token = getEnv("DISCO_BOT_TOKEN");
    if (token.empty()) {
        std::cerr << "Please set the DISCO_BOT_TOKEN environment variable to your bot token.\n";
        return 1;
    }
    const std::string guild_id = getEnv("DISCO_GUILD_ID");

    // Slash commands don't need privileged intents.
    dpp::cluster bot(token, dpp::i_default_intents | dpp::i_message_content);

    bot.on_log(dpp::utility::cout_logger());

    // Create the engine before connecting: guild_create events can fire as soon
    // as bot.start() is called and they queue work on it.
    gLLMEngine = std::make_unique<LLMEngine>(&bot);
    gLLMEngine->initialize();

    bot.on_slashcommand([&bot](const dpp::slashcommand_t& event) {
        const std::string name = event.command.get_command_name();

        if (name == "ping") {
            event.reply("Pong! Websocket latency: " +
                        std::to_string(static_cast<int>(bot.get_shard(0)->websocket_ping * 1000)) + " ms");
        } else if (name == "hello") {
            dpp::snowflake target = event.command.get_issuing_user().id;
            const auto param = event.get_parameter("user");
            if (std::holds_alternative<dpp::snowflake>(param)) {
                target = std::get<dpp::snowflake>(param);
            }
            event.reply("Hello, " + dpp::user::get_mention(target) + "! :wave:");
        } else if (name == "info") {
            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("DiscoBot")
                .set_description("A tiny bot written in C++ with D++.")
                .add_field("Library", DPP_VERSION_TEXT, true)
                .add_field("Servers", std::to_string(dpp::get_guild_count()), true)
                .set_footer(dpp::embed_footer().set_text("Requested by " + event.command.get_issuing_user().username))
                .set_timestamp(time(nullptr));
            event.reply(dpp::message(event.command.channel_id, embed));
        } else if (name == "button") {
            dpp::message msg(event.command.channel_id, "Click the button!");
            msg.add_component(
                dpp::component().add_component(
                    dpp::component()
                        .set_type(dpp::cot_button)
                        .set_label("Click me")
                        .set_style(dpp::cos_primary)
                        .set_id("discobot_click")));
            event.reply(msg);
        } else if (name == "ask") {
            std::string prompt = std::get<std::string>(event.get_parameter("prompt"));
            // Acknowledge now (Discord's 3 s limit); the LLM thread edits the reply later.
            event.thinking();
            gLLMEngine->requestResponse(event, std::move(prompt));
        }
    });

    bot.on_button_click([](const dpp::button_click_t& event) {
        if (event.custom_id == "discobot_click") {
            event.reply(dpp::message("You clicked the button, " + event.command.get_issuing_user().get_mention() + "!")
                            .set_flags(dpp::m_ephemeral));
        }
    });

    bot.on_ready([&bot, guild_id](const dpp::ready_t&) {
        // Only register commands once, not on every reconnect.
        if (dpp::run_once<struct register_bot_commands>()) {
            auto commands = buildCommands(bot.me.id);
            if (!guild_id.empty()) {
                bot.guild_bulk_command_create(commands, dpp::snowflake(guild_id));
            } else {
                bot.global_bulk_command_create(commands);
            }
        }
        std::cout << "Logged in as " << bot.me.format_username() << "\n";
    });

    // Fired on connect to server
    bot.on_guild_create([](const dpp::guild_create_t& event) {
        std::lock_guard<std::mutex> lock(gServerListLock);
        Server* serverPtr = findOrCreateServer(event.created);
        if (serverPtr)
        {
            serverPtr->print();
            gLLMEngine->requestInitServer(serverPtr);
        }
    });

    bot.on_guild_delete([](const dpp::guild_delete_t& event) {
        std::lock_guard<std::mutex> lock(gServerListLock);
        // does nothing for now
        findAndEraseServer(event.deleted.id);
    });

    // Connect in the background (DPP threads), then use the main thread as the
    // LLM thread: run() blocks until gLLMEngine->stop() is called.
    bot.start(dpp::st_return);
    gLLMEngine->run();

    bot.shutdown();
    gLLMEngine.reset();
    return 0;
}
