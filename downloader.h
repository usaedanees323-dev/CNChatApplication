// downloader.h - M6 multi-source download + fault tolerance (owner: Usaed)
//  * Consumes CHUNK_DATA with purpose CD_REPLY / CD_NOT_FOUND only; ignores other purposes.
//  * Failure handling relies on membership: "peer unreachable" from M2 is turned into a left-callback /
//    mem_is_alive()==false by M3, so the downloader does NOT register rel_set_unreachable_handler
//    (that setter has a single slot, and M3 owns it).
//  * dl_start() also makes a newly joined peer fetch its share of the chunks (takeover).
//  * Chunks fetched for a download are NOT stored, so downloading never makes a peer hold a whole file.
#pragma once
#include <string>
#include "file_store.h"

void dl_start();                                                    // registers handlers
bool dl_download(FileId id, const std::string& out_path);          // blocking; true if file hash verified
