// main.cpp – integrates Usaed's M5/M6/M7 (uses the existing stubs for M2/M3)
#include "stub_net.h"
#include "reliable.h"
#include "membership.h"
#include "file_store.h"
#include "downloader.h"
#include "rereplication.h"
#include "loss_sim.h"
#include "log.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

static void print_help() {
    std::cout <<
        "Commands:\n"
        "  share <path>              share a file (at least 2 MB recommended)\n"
        "  list                      list all known files\n"
        "  download <file_id> [out]  download file (default out = downloads/<id>)\n"
        "  chunks                    show which chunks this peer currently holds\n"
        "  peers                     show alive peers\n"
        "  sleep <ms>                pause (useful in scripts)\n"
        "  help                      this help\n"
        "  quit / leave              exit\n";
}

int main(int argc, char* argv[]) {
    // ---------- argument parsing ----------
    PeerId   my_id   = 0;
    uint16_t port    = 0;
    std::string peers_str;
    std::string store_root = "store";
    int      delay_ms = 0;
    double   loss    = 0.0;
    std::string name;

    for (int i = 1; i + 1 < argc; i += 2) {
        std::string k = argv[i];
        std::string v = argv[i + 1];
        if      (k == "--id")     my_id   = static_cast<PeerId>(std::atoi(v.c_str()));
        else if (k == "--port")   port    = static_cast<uint16_t>(std::atoi(v.c_str()));
        else if (k == "--peers")  peers_str = v;                 // "2:6002,3:6003,..."
        else if (k == "--store")  store_root = v;
        else if (k == "--delay")  delay_ms = std::atoi(v.c_str());
        else if (k == "--loss")   loss    = std::atof(v.c_str());
        else if (k == "--name")   name    = v;
    }

    if (my_id == 0 || port == 0) {
        std::cerr << "Usage: " << argv[0]
                  << " --id <id> --port <port> [--peers id:port,...] "
                  << "[--store dir] [--delay ms] [--loss 0.0-1.0] [--name name]\n";
        return 1;
    }
    if (name.empty()) name = "peer" + std::to_string(my_id);

    sim_set_loss(loss);

    // ---------- static peer list for the stub membership ----------
    {
        std::stringstream ss(peers_str);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            auto colon = tok.find(':');
            if (colon == std::string::npos) continue;
            PeerId pid = static_cast<PeerId>(std::atoi(tok.substr(0, colon).c_str()));
            uint16_t p = static_cast<uint16_t>(std::atoi(tok.substr(colon + 1).c_str()));
            stub_mem_add_static(pid, make_addr("127.0.0.1", p));
        }
    }

    // ---------- start layers (order is important) ----------
    if (!rel_start(my_id, port)) {
        std::cerr << "rel_start failed\n";
        return 1;
    }
    if (!mem_start(my_id, port, nullptr, name)) {
        std::cerr << "mem_start failed\n";
        return 1;
    }

    // === YOUR MODULES ===
    if (!fs_start(store_root)) {
        std::cerr << "fs_start failed\n";
        return 1;
    }
    fs_set_serve_delay_ms(delay_ms);   // useful for demos / tests
    dl_start();
    rr_start();                        // optional bonus

    ULOG("[main] peer " << my_id << " (" << name << ") ready on port " << port
         << "  loss=" << loss << "  delay=" << delay_ms << " ms");

    // ---------- interactive command loop ----------
    print_help();
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;

        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;

        if (cmd == "share") {
            std::string path;
            iss >> path;
            if (path.empty()) {
                std::cout << "usage: share <path>\n";
                continue;
            }
            FileId fid = 0;
            if (fs_share(path, &fid))
                ULOG("SHARED id=" << fid << "  " << path);
            else
                ULOG("share failed for " << path);
        }
        else if (cmd == "list") {
            auto files = fs_list();
            if (files.empty()) {
                std::cout << "(no files yet)\n";
            } else {
                for (const auto& m : files)
                    std::cout << "FILE " << m.id << "  " << m.name
                              << "  " << m.size << " bytes  "
                              << m.chunk_count << " chunks\n";
            }
        }
        else if (cmd == "download") {
            FileId fid = 0;
            std::string out;
            iss >> fid >> out;
            if (fid == 0) {
                std::cout << "usage: download <file_id> [out_path]\n";
                continue;
            }
            if (out.empty()) out = "downloads/" + std::to_string(fid);
            bool ok = dl_download(fid, out);
            ULOG(ok ? "DL_OK" : "DL_FAIL");
        }
        else if (cmd == "chunks") {
            // print in the format that check_chunks.py expects
            std::map<FileId, std::vector<uint32_t>> by_file;
            for (const auto& pr : fs_local_chunks())
                by_file[pr.first].push_back(pr.second);

            for (auto& kv : by_file) {
                std::sort(kv.second.begin(), kv.second.end());
                Manifest m;
                if (!fs_get_manifest(kv.first, m)) continue;
                std::ostringstream oss;
                for (uint32_t c : kv.second) oss << c << ",";
                ULOG("HAVE peer=" << my_id
                     << " file=" << kv.first
                     << " n=" << kv.second.size()
                     << " of=" << m.chunk_count
                     << " : " << oss.str());
            }
            if (by_file.empty())
                std::cout << "(no local chunks)\n";
        }
        else if (cmd == "peers") {
            for (PeerId p : mem_alive_peers())
                std::cout << "  peer " << p
                          << (p == mem_self() ? " (me)" : "")
                          << "  " << mem_name(p) << "\n";
        }
        else if (cmd == "sleep") {
            int ms = 0;
            iss >> ms;
            if (ms > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        }
        else if (cmd == "help") {
            print_help();
        }
        else if (cmd == "quit" || cmd == "leave") {
            break;
        }
        else {
            std::cout << "unknown command – type 'help'\n";
        }
    }

    ULOG("[main] shutting down");
    mem_leave();
    rel_stop();
    return 0;
}