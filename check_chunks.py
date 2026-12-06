#!/usr/bin/env python3
"""Reads run/log<peer> files, takes the LAST 'HAVE' line per (peer,file) and checks chunk distribution.
usage: check_chunks.py <label> <exact|atleast> <peer> <peer> ..."""
import re, sys, collections
label, mode, peers = sys.argv[1], sys.argv[2], [int(x) for x in sys.argv[3:]]
have = {}            # (peer,file) -> (set(chunks), total)
for p in peers:
    for line in open(f"run/log{p}", errors="ignore"):
        m = re.match(r"HAVE peer=(\d+) file=(\d+) n=(\d+) of=(\d+) : (.*)", line)
        if m:
            have[(p, int(m.group(2)))] = (set(int(x) for x in m.group(5).split(",") if x), int(m.group(4)))
files = sorted({f for (_, f) in have})
ok = True
print(f"--- {label}: peers {peers}")
for f in files:
    total = max(t for (p, ff), (_, t) in have.items() if ff == f)
    copies = collections.Counter()
    for p in peers:
        for c in have.get((p, f), (set(), 0))[0]: copies[c] += 1
    lo = min(copies.get(c, 0) for c in range(total)); hi = max(copies.get(c, 0) for c in range(total))
    per = {p: len(have.get((p, f), (set(), 0))[0]) for p in peers}
    whole = [p for p, n in per.items() if n == total]
    good = (lo == 2 and hi == 2) if mode == "exact" else lo >= 2
    good = good and not whole
    ok &= good
    print(f"file {f}: {total} chunks, copies per chunk min={lo} max={hi}, chunks per peer={per}, peers with whole file={whole} -> {'PASS' if good else 'FAIL'}")
sys.exit(0 if ok else 1)
