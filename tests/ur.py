# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Encodes a PSBT as the QR codes of a wallet: a UR (BCR-2020-005) of the type crypto-psbt.
test_ur.py checks it against BlueWallet's encoder and the vectors of Sparrow's."""

import hashlib
import struct
import zlib

BLUEWALLET = 175  # bytes of the message in a code, at most
SPARROW_LOW, SPARROW_MEDIUM = 80, 400
SIGU = 138  # what our panel shows, ur_encode.c

# The first and the last letter of each Byteword.
WORDS = (
    "aeadaoaxaaahamatayasbkbdbnbtbabsbebybgbwbbbzcmchcscfcycwcecackct"
    "cxclcpcndkdadsdidedtdrdndwdpdmdldyeheyeoeeecenemetesftfrfnfsfmfh"
    "fzfpfwfxfyfefgflfdgagegrgsgtglgwgdgygmgughgohfhghdhkhthphhhlhyhe"
    "hnhsidiaieihiyioisinimjejzjnjtjljojsjpjkjykpkoktkskkknkgkekikblb"
    "lalylflslrlplnltloldlelulklgmnmymhmemomumwmdmtmsmknlnyndnsntnnne"
    "nboyoeotoxonolospdptpkpypspmplpepfpaprqdqzrerprlrorhrdrkrfryrnrs"
    "rtsesasrssskswstspsosgsbsfsntotktitttdtetytltbtstptatnuyuoutueur"
    "vtvyvovlvevwvavdvswlwdwmwpwewywswtwnwzwfwkykynylyaytzszoztzczezm"
)


def words(data: bytes) -> str:
    data += struct.pack(">I", zlib.crc32(data))
    return "".join(WORDS[2 * b : 2 * b + 2] for b in data)


def head(major: int, n: int) -> bytes:
    """A CBOR head, as short as it can be."""
    if n < 24:
        return bytes([major << 5 | n])
    if n < 0x100:
        return bytes([major << 5 | 24, n])
    if n < 0x10000:
        return struct.pack(">BH", major << 5 | 25, n)
    return struct.pack(">BI", major << 5 | 26, n)


class Random:
    """xoshiro256**, from the SHA-256 of the seed."""

    def __init__(self, seed: bytes):
        self.s = list(struct.unpack(">4Q", hashlib.sha256(seed).digest()))

    def double(self) -> float:
        def rotl(x, k):
            return (x << k | x >> 64 - k) & 2**64 - 1

        s = self.s
        r = rotl(s[1] * 5 & 2**64 - 1, 7) * 9 & 2**64 - 1
        t = s[1] << 17 & 2**64 - 1
        s[2] ^= s[0]
        s[3] ^= s[1]
        s[1] ^= s[2]
        s[0] ^= s[3]
        s[2] ^= t
        s[3] = rotl(s[3], 45)
        return r / 2**64

    def below(self, n: int) -> int:
        return int(self.double() * n)


def degree(count: int, rng: Random) -> int:
    total = sum(1 / k for k in range(1, count + 1))
    p = [1 / k * count / total for k in range(1, count + 1)]
    alias = [0] * count
    small = [i for i in reversed(range(count)) if p[i] < 1]
    large = [i for i in reversed(range(count)) if p[i] >= 1]
    while small and large:
        a, g = small.pop(), large.pop()
        alias[a] = g
        p[g] += p[a] - 1
        (small if p[g] < 1 else large).append(g)
    for i in small + large:
        p[i] = 1
    r1, r2 = rng.double(), rng.double()
    i = int(count * r1)
    return (i if r2 < p[i] else alias[i]) + 1


def fragments(seq: int, count: int, checksum: int) -> list[int]:
    """The fragments that part `seq` is the XOR of."""
    if seq <= count:
        return [seq - 1]
    rng = Random(struct.pack(">II", seq, checksum))
    n = degree(count, rng)
    left = list(range(count))
    return [left.pop(rng.below(len(left))) for _ in range(n)]


class Encoder:
    def __init__(self, psbt: bytes, most: int = BLUEWALLET):
        self.message = head(2, len(psbt)) + psbt
        self.checksum = zlib.crc32(self.message)
        size = len(self.message)
        count = -(-size // most)
        self.length = -(-size // count)
        self.pieces = [self.message[i : i + self.length].ljust(self.length, b"\0")
                       for i in range(0, size, self.length)]
        self.count = len(self.pieces)

    def part(self, seq: int) -> str:
        """Part `seq`, from 1 on. The first `count` parts are one fragment each."""
        if self.count == 1:
            return "ur:crypto-psbt/" + words(self.message)
        data = 0
        for i in fragments(seq, self.count, self.checksum):
            data ^= int.from_bytes(self.pieces[i], "big")
        body = b"\x85" + b"".join(
            head(0, n) for n in (seq, self.count, len(self.message), self.checksum))
        body += head(2, self.length) + data.to_bytes(self.length, "big")
        return f"ur:crypto-psbt/{seq}-{self.count}/" + words(body)

    def parts(self, first: int, last: int) -> list[str]:
        return [self.part(seq) for seq in range(first, last + 1)]
