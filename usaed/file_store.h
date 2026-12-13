// file_store.h - M5: distributed file storage (Usaed)
// A shared file is cut into 256 KB chunks. Chunk c goes to peers (c mod N) and (c+1) mod N of the sorted
// alive peers, once, at share time. The placement is kept in a table and sent to everybody (FL_LOCATIONS),
// because N changes when peers come and go. This module also answers CHUNK_REQUESTs.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "membership.h"
#include "payloads.h"

struct Manifest {
    FileId id = 0;
    std::string name;
    uint64_t size = 0;
    uint32_t chunk_count = 0;
    Sha256Digest file_hash{};
    std::vector<Sha256Digest> chunk_hashes;
};

// call after rel_start() and mem_start(); empties <store_root>/<peer_id>/
bool                  fs_start(const std::string& store_root);
void                  fs_set_serve_delay_ms(int ms);               // demo: slow down serving chunks

bool                  fs_share(const std::string& path, FileId* out_id = nullptr);
std::vector<Manifest> fs_list();                                   // only files whose manifest is complete
bool                  fs_get_manifest(FileId id, Manifest& out);   // false until the manifest is complete
std::vector<PeerId>   fs_holders(FileId id, uint32_t chunk);       // alive holders, sorted, may include self
bool                  fs_has_chunk(FileId id, uint32_t chunk);     // held locally
bool                  fs_read_chunk(FileId id, uint32_t chunk, std::vector<uint8_t>& out);
bool                  fs_write_chunk(FileId id, uint32_t chunk, const std::vector<uint8_t>& data);
                      // checks the chunk's SHA-256 against the manifest, then stores it
void                  fs_add_holder(FileId id, uint32_t chunk, PeerId peer);
void                  fs_set_holders(FileId id, uint32_t chunk, const std::vector<PeerId>& holders);
std::vector<std::pair<FileId, uint32_t>> fs_local_chunks();        // chunks this peer holds

// helpers used by the downloader and re-replication
uint32_t              fs_chunk_len(const Manifest& m, uint32_t chunk);
std::vector<PeerId>   fs_place(uint32_t chunk, const std::vector<PeerId>& sorted_peers);   // the 2-copy rule
bool                  fs_send_chunk(PeerId to, FileId id, uint32_t chunk, ChunkPurpose purpose);  // blocking
void                  fs_announce_holders(FileId id, uint32_t chunk);   // tell all peers who holds this chunk
void                  fs_on_file_ready(std::function<void(FileId)> cb); // a file learned from others is complete
