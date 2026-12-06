// chat.h - M4 group chat (owner: Ayaan)
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "membership.h"

struct ChatMsg { PeerId from; uint32_t msg_id; std::string text; bool is_private; };

void chat_start();                                         // registers the CHAT handler
bool chat_send(const std::string& text);                   // to every alive peer except self; text <= 1020 bytes
bool chat_send_private(PeerId to, const std::string& text);
std::vector<ChatMsg> chat_history();
void chat_set_output(std::function<void(const ChatMsg&)> cb);   // default: print "[name] text" to stdout
