# Protocol Specification (v1)

Transport: UDP only. Every datagram = 20-byte header + payload (0..1024 bytes). All numbers big-endian.

## Header
| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 1 | version | always 1 |
| 1 | 1 | type | message type (below) |
| 2 | 1 | flags | 0x01 reliable, 0x02 retransmission, 0x04 last piece |
| 3 | 1 | session | random 1-255 chosen at program start; a new value means the peer restarted |
| 4 | 4 | sender_id | peer id |
| 8 | 4 | seq | per-receiver sequence number (reliable packets start at 1, unreliable use 0) |
| 12 | 4 | ack | in ACK packets: the seq being acknowledged |
| 16 | 2 | payload_len | bytes after the header |
| 18 | 2 | checksum | Internet checksum (RFC 1071) over header (checksum = 0) + payload |

A packet is dropped if it is shorter than 20 bytes, has the wrong version, the length does not match
payload_len, or the checksum is wrong.

## Message types
| Type | Name | Reliable | Payload |
|---|---|---|---|
| 1 | JOIN | no (repeated every 1 s) | empty |
| 2 | JOIN_ACK | yes | peer list |
| 3 | LEAVE | yes | empty |
| 4 | HEARTBEAT | no, every 1 s | empty |
| 5 | CHAT | yes | kind u8 (0 group, 1 private), msg_id u32, text (max 1019 bytes) |
| 6 | ACK | - | empty (header ack = acknowledged seq) |
| 7 | CHUNK_REQUEST | yes | file_id u32, chunk_id u32 |
| 8 | CHUNK_DATA | yes | purpose u8, file_id u32, chunk_id u32, piece_index u16, piece_count u16, data (max 1000 bytes) |
| 9 | FILE_LIST | yes | kind u8, then a manifest, hashes or locations body (see File sharing) |
| 10 | PEER_LIST | no, every 2 s | peer list |

Peer list payload: count u8, then count x (id u32, IPv4 4 bytes, port u16).

## Reliability (selective repeat)
- Every reliable packet gets its own ACK. The receiver buffers out-of-order packets (window 128) and hands
  them to the application in order, exactly once; repeated packets are dropped.
- Sender window 32. Timeout = smoothed RTT estimate (RFC 6298 style), min 40 ms, max 300 ms, x1.5 each retry;
  retransmitted packets are not used for RTT (Karn). 3 later ACKs skipping a packet trigger fast retransmit.
- After 8 tries and 4 s of silence the peer is reported unreachable.

## Membership
- Join: send JOIN to a bootstrap address (or broadcast); get JOIN_ACK with the peer list; JOIN every unknown peer in it.
- Alive: any packet from a peer resets its silence timer; HEARTBEAT keeps quiet peers alive.
- Crash: 5 s of silence removes the peer. LEAVE removes it at once; its stray packets are ignored for 3 s.
- PEER_LIST gossip every 2 s repairs missed joins.

## Chat
Group message = one reliable CHAT to each alive peer. Receiver ignores msg_id <= last seen from that sender.

## File sharing
All numbers big-endian. Chunk size 256 KB. A chunk travels as pieces of up to 1000 bytes (one CHUNK_DATA each, FLAG_FIN on the last).
file_id = first 4 bytes of the file's SHA-256.

**Sharing.** The owner hashes every chunk (SHA-256) and the whole file, then places chunk c on the peers at index
c mod N and (c+1) mod N of the sorted list of alive peers (N peers, 2 copies). It sends the file info (FILE_LIST) to everybody first,
then pushes every chunk to its two holders (CHUNK_DATA, purpose STORE). The placement is stored in a table and never recomputed
(N changes when peers come and go).

**FILE_LIST kinds** (first byte):
| Kind | Body |
| --- | --- |
| 1 MANIFEST | file_id u32, size u64, chunk_count u32, file_hash 32 bytes, name_len u8, name |
| 2 HASHES | file_id u32, first_chunk u32, count u16 (max 30), count x 32-byte chunk hash |
| 3 LOCATIONS | file_id u32, first_chunk u32, count u16, per chunk: n u8, n x peer_id u32 (merged into the receiver's table) |
| 4 REQUEST | nothing: "send me everything you know"; a peer sends it when its store starts, so a late joiner learns the files |

**CHUNK_DATA purpose:** 0 REPLY (answer to a request), 1 STORE (owner pushes at share time), 2 REPLICATE (repair copy),
3 NOT_FOUND (no data, piece_count 0).

**Download.** The downloader checks the manifest is complete, copies the chunks it already holds, then starts one worker per source peer.
Each worker takes a chunk that its peer holds, sends CHUNK_REQUEST, collects the pieces and checks the chunk's SHA-256.
Bad hash, NOT_FOUND or 6 s without a new piece: the chunk goes back to the queue and another holder is tried.
A peer that membership reports dead is dropped at once. If chunks are still missing, up to 4 attempts, 3 s apart.
At the end the whole file hash is checked; only then is the file renamed to its final name.

**Repair (re-replication).** When a peer leaves or crashes, the lowest-numbered alive holder of every chunk with fewer than 2 alive holders
copies it to another alive peer (CHUNK_DATA purpose REPLICATE) and announces the new holder (FILE_LIST LOCATIONS).
A peer that joins later fetches its share of the chunks (takeover).

## Packet-loss simulation
`--loss p`: each received packet is dropped with probability p before processing (so DATA and ACKs are lost).
