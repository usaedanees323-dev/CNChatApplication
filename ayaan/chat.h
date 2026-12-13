// chat.h - M4: group chat (Ayaan)
// A group message is sent as one reliable CHAT packet to every alive peer.
// Call rel_start() and mem_start() first, then chat_start().
#pragma once
#include "membership.h"
#include <string>
#include <vector>

struct ChatEntry {
    uint32_t    from_id;
    std::string text;
    bool        is_private;
    bool        mine;
};

using ChatCallback = std::function<void(uint32_t from_id, const std::string& text, bool is_private)>;

bool chat_start();
// the default callback prints "[peer N] text"
void chat_set_callback(ChatCallback cb);

// returns how many peers got the message; text longer than CHAT_MAX_TEXT is cut
constexpr size_t CHAT_MAX_TEXT = MAX_PAYLOAD - 5;
int  chat_send(const std::string& text);
// false if that peer is not alive
bool chat_send_private(uint32_t peer_id, const std::string& text);

std::vector<ChatEntry> chat_history();     // last 1000 messages, sent and received
