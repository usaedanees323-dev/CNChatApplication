// chat.cpp - M4: group chat (owner: Ayaan). See chat.h.
//
// CHAT payload: [kind u8: 0 = group, 1 = private] [msg_id u32 big-endian] [text bytes ...]
#include "chat.h"
#include <atomic>
#include <cstring>
#include <ctime>
#include <iostream>
#include <map>
#include <mutex>

using namespace std;

namespace {

mutex                 g_m;
vector<ChatEntry>     g_history;
map<uint32_t, uint32_t> g_last_id;      // per sender: highest msg_id seen
ChatCallback          g_cb;
atomic<uint32_t>      g_next_id{0};     // starts at the clock, so it stays growing after a restart

void remember(const ChatEntry& e) {
    g_history.push_back(e);
    if (g_history.size() > 1000) g_history.erase(g_history.begin());
}

vector<uint8_t> encode(uint8_t kind, const string& text) {
    string t = text.substr(0, CHAT_MAX_TEXT);
    vector<uint8_t> pl(5 + t.size());
    pl[0] = kind;
    uint32_t id = htonl(++g_next_id);
    memcpy(&pl[1], &id, 4);
    memcpy(&pl[5], t.data(), t.size());
    return pl;
}

void on_chat(const Header& h, const uint8_t* pl, const sockaddr_in&) {
    if (h.payload_len < 5) return;
    bool priv = pl[0] == 1;
    uint32_t id; memcpy(&id, pl + 1, 4); id = ntohl(id);
    string text((const char*)pl + 5, h.payload_len - 5);
    ChatCallback cb;
    {
        lock_guard<mutex> lk(g_m);
        auto it = g_last_id.find(h.sender_id);
        if (it != g_last_id.end() && id <= it->second) return;   // old or repeated message
        g_last_id[h.sender_id] = id;
        remember({h.sender_id, text, priv, false});
        cb = g_cb;
    }
    if (cb) cb(h.sender_id, text, priv);
}

}  // namespace

bool chat_start() {
    g_next_id = (uint32_t)time(nullptr);
    {
        lock_guard<mutex> lk(g_m);
        g_history.clear(); g_last_id.clear();
        if (!g_cb) g_cb = [](uint32_t from, const string& text, bool priv) {
            cout << (priv ? "[private from peer " : "[peer ") << from << "] " << text << endl;
        };
    }
    rel_set_handler(MSG_CHAT, on_chat);
    return true;
}

void chat_set_callback(ChatCallback cb) {
    lock_guard<mutex> lk(g_m);
    g_cb = move(cb);
}

int chat_send(const string& text) {
    vector<uint8_t> pl = encode(0, text);
    int n = 0;
    for (auto& p : mem_alive_peers())
        if (rel_send(p.id, MSG_CHAT, pl.data(), pl.size(), true)) n++;
    lock_guard<mutex> lk(g_m);
    remember({rel_my_id(), text, false, true});
    return n;
}

bool chat_send_private(uint32_t peer_id, const string& text) {
    PeerInfo info;
    if (!mem_get_peer(peer_id, info)) return false;
    vector<uint8_t> pl = encode(1, text);
    if (!rel_send(peer_id, MSG_CHAT, pl.data(), pl.size(), true)) return false;
    lock_guard<mutex> lk(g_m);
    remember({rel_my_id(), text, true, true});
    return true;
}

vector<ChatEntry> chat_history() {
    lock_guard<mutex> lk(g_m);
    return g_history;
}
