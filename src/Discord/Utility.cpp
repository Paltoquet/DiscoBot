
#include "Utility.hpp"

#include <algorithm>
#include <memory>
#include <filesystem>
#include <regex>
#include <string_view>

// timestamp message are done relative to discord creation, January 1, 2015
const uint64_t kDiscordEpochMs = 1420070400000ull;
// Discord rejects messages longer than 2000 characters.
static constexpr size_t kMaxMessageLength = 2000;
// Replace thinking <think> tokens with formated discord prefix, "-# " is Discord's subtext
static constexpr std::string_view kThinkingPrefix = "-# 💭 ";
static constexpr std::string_view kSpaces = " \t\r\n";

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

// Split the catch-up text into chunks Discord accepts, cutting between lines when possible.
std::vector<std::string> splitForDiscord(const std::vector<std::string>& lines)
{
    std::vector<std::string> chunks;
    std::string current;

    for (std::string line : lines)
    {
        // A single line too long for one message: cut it, without splitting a UTF-8 character
        while (line.size() > kMaxMessageLength)
        {
            size_t cut = kMaxMessageLength;
            // the 2 first byte of a character can mark a continuous character used for emoji
            byte utfContinuationMask = 0x80;
            while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == utfContinuationMask)
            {
                cut--; // continuation byte, move back to the start of the character
            }
            if (!current.empty())
            {
                chunks.push_back(std::move(current));
                current.clear();
            }
            chunks.push_back(line.substr(0, cut));
            line.erase(0, cut);
        }

        // +1 for the '\n' separator
        if (!current.empty() && current.size() + 1 + line.size() > kMaxMessageLength)
        {
            chunks.push_back(std::move(current));
            current.clear();
        }
        if (!current.empty())
        {
            current += '\n';
        }
        current += line;
    }

    if (!current.empty())
    {
        chunks.push_back(std::move(current));
    }
    return chunks;
}

// Parameters are taken by value: the coroutine outlives process().
dpp::job sendChunks(dpp::cluster* bot, dpp::snowflake channelId, std::vector<std::string> chunks)
{
    for (const std::string& chunk : chunks)
    {
        dpp::message msg(channelId, chunk);
        // Never ping anyone: avoid notifications on @everyone, @user, @role
        msg.set_allowed_mentions(false, false, false, false);

        dpp::confirmation_callback_t cb = co_await bot->co_message_create(msg);
        if (cb.is_error())
        {
            std::cerr << "Failed to send catch up to channel " << channelId << ": " << cb.get_error().message << "\n";
            co_return;
        }
    }
}

dpp::job sendPrivateChunks(dpp::cluster* bot, dpp::user targetUser, std::vector<std::string> chunks)
{
    for (const std::string& chunk : chunks)
    {
        dpp::message msg(chunk);
        // Never ping anyone: avoid notifications on @everyone, @user, @role
        msg.set_allowed_mentions(false, false, false, false);

        dpp::confirmation_callback_t cb = co_await bot->co_direct_message_create(targetUser.id, msg);
        if (cb.is_error())
        {
            std::cerr << "Failed to send a private message to " << targetUser.global_name << ": " << cb.get_error().message << "\n";
            co_return;
        }
    }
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

// Remove the "-# 💭 " reasoning lines posted by bots (see stripThinkingTokens)
// the model only see the replies.
void removeThinkingFromDiscordMessages(std::vector<dpp::message>& messages)
{
    // Kept messages are moved toward the front, the dropped ones are cut once at the end
    size_t kept = 0;
    for (size_t i = 0; i < messages.size();)
    {
        dpp::message& msg = messages[i];

        // A human writing "-# 💭 " keeps their message
        if (msg.author.is_bot())
        {
            std::string& content = msg.content;
            size_t thinkingPos = msg.content.find(kThinkingPrefix);
            while (thinkingPos != std::string::npos)
            {
                size_t lineEnd = content.find('\n', thinkingPos);
                lineEnd = lineEnd == std::string::npos ? content.size() : lineEnd + 1;
                content.erase(thinkingPos, lineEnd - thinkingPos);
                thinkingPos = msg.content.find(kThinkingPrefix, thinkingPos);
            }

            // remove message entirely
            if (content.empty())
            {
                messages.erase(messages.begin() + i);
                continue;
            }
        }

        i++;
    }
}

// Turns "<think> reasoning </think> reply" into Discord subtext lines followed by the reply.
// Every reasoning line gets the "-# 💭 " prefix
void formatThinkingTokens(std::string& answer)
{
    static constexpr std::string_view kOpenTag = "<think>";
    static constexpr std::string_view kCloseTag = "</think>";

    const size_t closePos = answer.find(kCloseTag);
    if (closePos == std::string::npos)
    {
        // No reasoning block, still never post a stray <think>
        for (size_t pos = answer.find(kOpenTag); pos != std::string::npos; pos = answer.find(kOpenTag, pos))
        {
            answer.erase(pos, kOpenTag.size());
        }
        return;
    }

    // <think> is a control token, it only shows up when rendered with special = true
    const size_t openPos = answer.rfind(kOpenTag, closePos);
    const size_t thinkingStart = openPos == std::string::npos ? 0 : openPos + kOpenTag.size();

    const std::string_view text = answer;
    const std::string_view thinking = text.substr(thinkingStart, closePos - thinkingStart);
    std::string_view reply = text.substr(closePos + kCloseTag.size());
    const size_t replyStart = reply.find_first_not_of(kSpaces);
    reply = replyStart == std::string_view::npos ? std::string_view() : reply.substr(replyStart);

    // The prefixes make the text grow: in place inserts would move the tail once per line,
    // a single buffer sized up front is built in one pass instead
    const size_t lineCount = std::count(thinking.begin(), thinking.end(), '\n') + 1;
    std::string result;
    result.reserve(thinking.size() + lineCount * kThinkingPrefix.size() + 1 + reply.size());

    size_t lineStart = 0;
    while (lineStart < thinking.size())
    {
        size_t lineEnd = thinking.find('\n', lineStart);
        if (lineEnd == std::string_view::npos)
        {
            lineEnd = thinking.size();
        }
        std::string_view line = thinking.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;

        // Discord shows a bare "-# " as is, empty lines are dropped
        const size_t first = line.find_first_not_of(kSpaces);
        if (first == std::string_view::npos)
        {
            continue;
        }
        line = line.substr(first, line.find_last_not_of(kSpaces) - first + 1);

        result += kThinkingPrefix;
        result += line;
        result += '\n';
    }

    // Blank line between the reasoning and the reply
    if (!result.empty() && !reply.empty())
    {
        result += '\n';
    }
    result += reply;

    answer = std::move(result);
}

void removeThinking(std::string& answer)
{
    const std::string kOpenTag = "<think>";
    const std::string kCloseTag = "</think>";

    for (size_t pos = answer.rfind(kCloseTag); pos != std::string::npos; pos = answer.rfind(kCloseTag))
    {
        size_t start = answer.rfind(kOpenTag, pos);
        start = start != std::string::npos ? start : 0;
        answer.erase(answer.begin() + start, answer.begin() + pos + kCloseTag.size());
    }
}

// Removes the "[date] Author: " prefixes the model might add from the history log
void stripMessagingTokens(std::string& answer, const std::string& botName)
{
    // "[anything] botName:" at the start of the answer or of any line, $1 puts the line break back
    // [^\\]\\n]* everything except ] and \n, followed by ]
    // :[ \\t]*\\n? the model either continues on the same line or on the next one
    const std::regex prefix("(^|\\n)\\[[^\\]\\n]*\\] " + botName + ":[ \\t]*\\n?", std::regex::ECMAScript);
    answer = std::regex_replace(answer, prefix, "$1");
}

bool isGuildAdmin(dpp::snowflake guildId, const dpp::user& user)
{
    dpp::guild* g = dpp::find_guild(guildId);
    uint64_t perms = g->base_permissions(&user);
    return (perms & dpp::p_administrator) != 0;
}

dpp::message createAdminMesssage(const dpp::user& user, const std::string& message)
{
    dpp::message msg;
    msg.author = user;
    // now
    msg.sent = std::time(nullptr);
    msg.content = message;
    return msg;
}

// Replaces every tag of userId ("<@id>" and legacy "<@!id>") with userName
std::string replaceMention(std::string content, dpp::snowflake userId, const std::string& userName)
{
    const std::string id = std::to_string(static_cast<uint64_t>(userId));
    for (const std::string& tag : { "<@" + id + ">", "<@!" + id + ">" })
    {
        for (size_t pos = content.find(tag); pos != std::string::npos; pos = content.find(tag, pos))
        {
            content.replace(pos, tag.size(), userName);
            pos += userName.size();
        }
    }
    return content;
}

void replaceAll(std::string& msg, const std::string& search, const std::string& replace)
{
    size_t pos = 0;
    while ((pos = msg.find(search, pos)) != std::string::npos) {
        msg.replace(pos, search.length(), replace);
        pos += replace.length();
    }
}