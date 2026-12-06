// fs_demo.cpp - TEST ONLY driver for M5-M7 on top of the stubs.
// ./fsdemo --id 1 --port 6001 --peers 2:6002,3:6003 [--store store] [--delay ms] [--loss p]
// stdin commands: share <path> | list | download <file_id> <out> | chunks | sleep <ms> | quit
#include "stub_net.h"
#include "downloader.h"
#include "rereplication.h"
#include "loss_sim.h"
#include "log.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <thread>

int main(int argc, char** argv) {
    PeerId id = 0; int port = 0; std::string peers, store = "store"; int delay = 0; double loss = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        std::string k = argv[i], v = argv[i + 1];
        if (k == "--id") id = atoi(v.c_str()); else if (k == "--port") port = atoi(v.c_str());
        else if (k == "--peers") peers = v; else if (k == "--store") store = v;
        else if (k == "--delay") delay = atoi(v.c_str()); else if (k == "--loss") loss = atof(v.c_str());
    }
    sim_set_loss(loss);
    std::stringstream ss(peers); std::string tok;
    while (std::getline(ss, tok, ',')) { auto c = tok.find(':'); if (c == std::string::npos) continue;
        stub_mem_add_static(atoi(tok.substr(0, c).c_str()), make_addr("127.0.0.1", atoi(tok.substr(c + 1).c_str()))); }
    if (!rel_start(id, port)) return 1;
    mem_start(id, port, nullptr, "peer" + std::to_string(id));
    fs_start(store); fs_set_serve_delay_ms(delay); dl_start(); rr_start();
    ULOG("[demo] peer " << id << " ready on port " << port);

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line); std::string cmd; is >> cmd;
        if (cmd == "share") { std::string p; is >> p; FileId f = 0; if (fs_share(p, &f)) ULOG("SHARED id=" << f << " " << p); }
        else if (cmd == "list") for (auto& m : fs_list()) ULOG("FILE " << m.id << " " << m.name << " " << m.size << " " << m.chunk_count);
        else if (cmd == "download") { FileId f; std::string o; is >> f >> o; bool ok = dl_download(f, o); ULOG((ok ? "DL_OK" : "DL_FAIL")); }
        else if (cmd == "chunks") {
            std::map<FileId, std::vector<uint32_t>> by;
            for (auto& pr : fs_local_chunks()) by[pr.first].push_back(pr.second);
            for (auto& kv : by) { std::sort(kv.second.begin(), kv.second.end()); Manifest m; fs_get_manifest(kv.first, m);
                std::ostringstream o; for (auto c : kv.second) o << c << ","; 
                ULOG("HAVE peer=" << id << " file=" << kv.first << " n=" << kv.second.size() << " of=" << m.chunk_count << " : " << o.str()); }
        }
        else if (cmd == "sleep") { int ms; is >> ms; std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
        else if (cmd == "quit") break;
    }
    return 0;
}
