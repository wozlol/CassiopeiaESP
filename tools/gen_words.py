#!/usr/bin/env python3
"""Packs a word list (one lowercase word per line) into words.bin for the Scrabtris game.
Format: six little endian uint32 counts for word lengths 3 to 8, then for each length its words sorted,
each word 5 bytes big endian, 5 bits per letter (a=1 to z=26), first letter in the highest bits."""
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
by_len = {n: set() for n in range(3, 9)}
for line in open(src):
    w = line.strip().lower()
    if w.isascii() and w.isalpha() and 3 <= len(w) <= 8:
        by_len[len(w)].add(w)
def key(w):
    k = 0
    for ch in w: k = (k << 5) | (ord(ch) - 96)
    return k
out = bytearray()
for n in range(3, 9): out += struct.pack("<I", len(by_len[n]))
for n in range(3, 9):
    for k in sorted(key(w) for w in by_len[n]): out += k.to_bytes(5, "big")
open(dst, "wb").write(out)
print({n: len(by_len[n]) for n in by_len}, len(out), "bytes")
