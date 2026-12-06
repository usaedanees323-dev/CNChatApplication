// chat.h - M4: group chat (owner: Ayaan)
//
// chat_send() sends a message to every alive peer. The reliable layer (M2) already gives
// "in order, exactly once" for each sender; a message id is added as a second safety check.
// Call rel_start() and mem_start() first, then chat_start().
#pragma once
#include "membership.h"
#include <string>
#include <vector>

struct ChatEntry {
    uint32_t    from_id;
    std::string text;
    bool        is_private;
    bool        mine;         // true if we sent it
};

// from_id, text, is_private. Called on the receive thread.
using ChatCallback = std::function<void(uint32_t from_id, const std::string& text, bool is_private)>;

bool chat_start();
// Default callback prints "[peer N] text". Pass your own to change that.
void chat_set_callback(ChatCallback cb);

// Send to the whole group. Returns how many peers it was sent to. Text longer than
// CHAT_MAX_TEXT bytes is cut.
constexpr size_t CHAT_MAX_TEXT = MAX_PAYLOAD - 5;
int  chat_send(const std::string& text);
// Private message to one peer. Returns false if that peer is not alive.
bool chat_send_private(uint32_t peer_id, const std::string& text);

std::vector<ChatEntry> chat_history();     // last 1000 messages, sent and received
