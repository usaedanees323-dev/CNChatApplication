// file_store.h - M5 distributed file storage (owner: Usaed)
//  * Chunk c of a file is assigned ONCE at share time (c mod N, (c+1) mod N over the sorted alive
//    peers) and the result is kept in a location table that is sent in FILE_LIST (FL_LOCATIONS).
//    Never recompute placement later: N changes when peers join or leave.
//  * fs_holders() returns only holders that membership currently reports alive.
//  * file_store also answers CHUNK_REQUEST (reads the chunk, sends CHUNK_DATA pieces, FIN on the last,
//    or CD_NOT_FOUND) and consumes CHUNK_DATA with purpose CD_STORE / CD_REPLICATE.
//  * Needs -pthread and C++17 <filesystem>.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "membership.h"

struct Manifest {
    FileId id = 0;
    std::string name;
    uint64_t size = 0;
    uint32_t chunk_count = 0;
    Sha256Digest file_hash{};
    std::vector<Sha256Digest> chunk_hashes;
};

// Call after rel_start() and mem_start(). Wipes <store_root>/<peer_id>/ and starts the serving threads.
bool                  fs_start(const std::string& store_root);
void                  fs_set_serve_delay_ms(int ms);               // demo/testing: pause before serving each chunk request

bool                  fs_share(const std::string& path, FileId* out_id = nullptr);
std::vector<Manifest> fs_list();                                   // only files whose manifest is complete
bool                  fs_get_manifest(FileId id, Manifest& out);   // false until the manifest is complete
std::vector<PeerId>   fs_holders(FileId id, uint32_t chunk);       // alive holders, sorted, may include self
bool                  fs_has_chunk(FileId id, uint32_t chunk);     // held locally
bool                  fs_read_chunk(FileId id, uint32_t chunk, std::vector<uint8_t>& out);
bool                  fs_write_chunk(FileId id, uint32_t chunk, const std::vector<uint8_t>& data);
                      // verifies the chunk SHA-256 against the manifest, stores it, records self as holder
void                  fs_add_holder(FileId id, uint32_t chunk, PeerId peer);
void                  fs_set_holders(FileId id, uint32_t chunk, const std::vector<PeerId>& holders);
std::vector<std::pair<FileId, uint32_t>> fs_local_chunks();        // chunks this peer holds

// ---- helpers shared by M5/M6/M7 ----
uint32_t              fs_chunk_len(const Manifest& m, uint32_t chunk);
std::vector<PeerId>   fs_place(uint32_t chunk, const std::vector<PeerId>& sorted_peers);   // the 2-copy rule
bool                  fs_send_chunk(PeerId to, FileId id, uint32_t chunk, ChunkPurpose purpose);  // blocking
void                  fs_announce_holders(FileId id, uint32_t chunk);   // tell all peers who holds this chunk
void                  fs_on_file_ready(std::function<void(FileId)> cb); // fired once when a file learned from
                                                                        // others is complete (manifest+hashes+locations)
