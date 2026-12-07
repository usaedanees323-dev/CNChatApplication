# Protocol Specification (draft)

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
| 7 | CHUNK_REQUEST | yes | TODO (M5/M6: Usaed) |
| 8 | CHUNK_DATA | yes | TODO (M5/M6: Usaed) |
| 9 | FILE_LIST | yes | TODO (M5/M6: Usaed) |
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
TODO: write from Usaed's final code (chunk size, SHA-256 check, which peer holds which chunk, retry/failover).

## Packet-loss simulation
`--loss p`: each received packet is dropped with probability p before processing (so DATA and ACKs are lost).
