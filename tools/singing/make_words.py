#!/usr/bin/env python3
"""Packs the word list of the singing voice: native/singing/words.bin (read by native/singing/words.cpp).

  make_words.py cmudict.dict large_en.msgpack.gz out.bin     (pip install msgpack)

cmudict.dict: github.com/cmusphinx/cmudict (BSD). large_en.msgpack.gz: the English list of the Python package wordfreq 3.1.1; only
"is this word common" is taken from it, so that rhymes list common words first. Both are named in NOTICE.md.

The file: "FWB1", number of words, number of blocks (u32), where each block of 32 words begins (u32), then the words, sorted by bytes:
letters shared with the word before (0 at a block's start), number of new letters, the letters, number of sounds (+128: a common
word), the sounds. A sound is its place in PHONES; a vowel takes three places, one for each stress 0, 1, 2.
"""
import gzip
import re
import struct
import sys

import msgpack

VOWELS = "AA AE AH AO AW AY EH ER EY IH IY OW OY UH UW".split()
REST = "B CH D DH F G HH JH K L M N NG P R S SH T TH V W Y Z ZH".split()
PHONES = [v + s for v in VOWELS for s in "012"] + REST
BLOCK, COMMON = 32, 30000


def main():
    code = {p: i for i, p in enumerate(PHONES)}
    words = {}
    for line in open(sys.argv[1], encoding="utf-8"):
        part = line.split("#")[0].split()
        if len(part) < 2 or not re.fullmatch(r"[a-z']+", part[0]) or len(part) > 60:
            continue
        words.setdefault(part[0].encode(), bytes(code[p] for p in part[1:]))
    common = set()
    for bucket in msgpack.unpackb(gzip.open(sys.argv[2]).read(), raw=False)[1:]:
        for w in bucket:
            if len(common) < COMMON and w.encode() in words:
                common.add(w.encode())
    out, at, prev = bytearray(), [], b""
    for i, w in enumerate(sorted(words)):
        if i % BLOCK == 0:
            at.append(len(out))
            prev = b""
        same = 0
        while same < min(len(prev), len(w)) and prev[same] == w[same]:
            same += 1
        ph = words[w]
        out += bytes([same, len(w) - same]) + w[same:] + bytes([len(ph) | (128 if w in common else 0)]) + ph
        prev = w
    head = b"FWB1" + struct.pack("<II", len(words), len(at)) + struct.pack("<%dI" % len(at), *at)
    data = head + bytes(out)
    data += b"\0" * (-len(data) % 4)
    open(sys.argv[3], "wb").write(data)
    print(len(words), "words,", len(common), "common,", len(data), "bytes")


main()
