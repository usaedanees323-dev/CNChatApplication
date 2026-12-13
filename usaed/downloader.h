// downloader.h - M6: multi-source download with fault tolerance (Usaed)
// Asks several peers for different chunks at the same time. If a peer dies or sends bad data,
// the chunk goes back to the queue and another holder is asked. Dead peers are detected by membership.
// dl_start() also makes a newly joined peer fetch its share of the chunks.
#pragma once
#include <string>
#include "file_store.h"

void dl_start();
bool dl_download(FileId id, const std::string& out_path);          // blocks; true if the whole-file hash matches
