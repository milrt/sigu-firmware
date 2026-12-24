# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The UR decoder and encoder (nonsecure/camera/src/ur.c, ur_encode.c) on the codes of an animated
PSBT, which sim/src/ur_host.c runs. No sim."""

import hashlib
import random
import subprocess
import unittest

import ur
from sim import SIM, WEB

HOST = SIM.parent / "ur-host"
PSBT_MAX = 4096  # BITCOIN_PSBT_FILE_MAX
CODE_MAX = 335  # BITCOIN_UR_CODE_MAX

# SHA-256 of the first 500 parts, a line each, of pattern(4096), by the encoder that BlueWallet
# uses (@ngraveio/bc-ur 1.1.13 and @keystonehq/bc-ur-registry 0.8.1), by the bytes in a code.
BLUEWALLET_ENCODER = {
    175: "ff78d175f5e4a54ad71924a12c206e90f216671952cec76b70848464bdddc650",
    80: "dec71e4e9ef20c01fda6e4a0d19174d4b035cf0912df8362bd1a81c84447e8bb",
    65: "975c02107c6b0ebc09791fd29c818609c8053b9a889bd99d3404112bfcadcebb",
}
# The same for the 20 parts in the tests of Sparrow's encoder (hummingbird, URTest.java), with the
# type crypto-psbt in place of bytes. They are the vectors of the UR specification too.
SPARROW_VECTORS = "d1f5f5bea3b4312de31def3253e7dd68aacea85be6afbc618c56631e4b79c413"


def pattern(size: int) -> bytes:
    return bytes((i * 7 + (i >> 8)) & 0xFF for i in range(size))


def digest(parts: list[str]) -> str:
    return hashlib.sha256("".join(p + "\n" for p in parts).encode()).hexdigest()


class EncoderTest(unittest.TestCase):
    """Our test encoder gives the same codes as the wallets do."""

    def test_same_as_bluewallet(self):
        for most, expected in BLUEWALLET_ENCODER.items():
            self.assertEqual(digest(ur.Encoder(pattern(4096), most).parts(1, 500)), expected)

    def test_same_as_sparrow(self):
        rng = ur.Random(b"Wolf")
        psbt = bytes(rng.below(256) for _ in range(256))
        self.assertEqual(digest(ur.Encoder(psbt, 30).parts(1, 20)), SPARROW_VECTORS)


@unittest.skipIf(WEB, "it is a host program")
class PanelEncoderTest(unittest.TestCase):
    """The codes for our panel are those of the encoder above, in upper case."""

    def encode(self, psbt: bytes) -> subprocess.CompletedProcess:
        return subprocess.run([str(HOST), "encode"], input=psbt, capture_output=True)

    def test_same_as_the_wallets(self):
        # One code, the CBOR heads of each length, and numbers of one and two digits.
        for size in (1, 23, 24, 136, 137, 255, 256, 273, 274, 606, 1239, 1240, 3170, 3500, PSBT_MAX):
            enc = ur.Encoder(pattern(size), ur.SIGU)
            codes = self.encode(pattern(size)).stdout.decode().split()
            self.assertEqual(codes, [p.upper() for p in enc.parts(1, enc.count)], size)
            self.assertLessEqual(max(map(len, codes)), CODE_MAX)

    def test_limits(self):
        for size in (0, PSBT_MAX + 1):
            self.assertEqual(self.encode(pattern(size)).returncode, 1)


@unittest.skipIf(WEB, "it is a host program")
class DecoderTest(unittest.TestCase):
    def decode(self, codes: list[str]) -> list[str]:
        out = subprocess.run([str(HOST)], input="".join(c + "\n" for c in codes), text=True,
                             capture_output=True, check=True).stdout.splitlines()
        self.assertEqual(len(out), len(codes))
        return out

    def assert_reads(self, codes: list[str], psbt: bytes) -> int:
        """The codes give the PSBT. Returns how many it took."""
        out = self.decode(codes)
        self.assertIn("psbt " + psbt.hex(), out)
        done = out.index("psbt " + psbt.hex())
        self.assertFalse([line for line in out[:done] if not line.startswith("part ")])
        return done + 1

    def test_one_code(self):
        for size in (5, 23, 24, 100, 172):
            psbt = pattern(size)
            self.assert_reads([ur.Encoder(psbt).part(1)], psbt)

    def test_bluewallet_loop(self):
        for size in (173, 468, 1500, PSBT_MAX):
            psbt = pattern(size)
            enc = ur.Encoder(psbt)
            parts = [p.upper() for p in enc.parts(1, enc.count)]
            self.assertEqual(self.assert_reads(parts, psbt), enc.count)
            # The camera starts in the middle, and sees each code more than once.
            parts = [p for p in parts[enc.count // 2 :] + parts for _ in range(3)]
            self.assert_reads(parts, psbt)

    def test_progress(self):
        enc = ur.Encoder(pattern(468))
        one, two, three = enc.parts(1, 3)
        self.assertEqual(self.decode([two, two, one, two]), ["part 1 3"] * 2 + ["part 2 3"] * 2)
        self.assertTrue(self.decode([three, two, one])[2].startswith("psbt "))

    def test_lost_codes(self):
        """Start anywhere in an endless stream and lose a third of the codes."""
        for size, most in ((468, 80), (1500, 175), (PSBT_MAX, 80), (PSBT_MAX, 400), (4000, 63)):
            psbt = pattern(size)
            enc = ur.Encoder(psbt, most)
            for seed in range(20):
                rnd = random.Random(seed)
                first = rnd.randrange(1, 3 * enc.count)
                seen = [p for p in enc.parts(first, first + 4 * enc.count + 20) if rnd.random() < 0.66]
                # A decoder that needs the parts one by one would take many more.
                self.assertLess(self.assert_reads(seen, psbt), 1.5 * enc.count + 15)

    def test_mixed_parts_only(self):
        psbt = pattern(2000)
        enc = ur.Encoder(psbt)
        self.assert_reads(enc.parts(enc.count + 1, 4 * enc.count), psbt)
        # A wallet that was open for days.
        self.assert_reads(enc.parts(2**32 - 60, 2**32 - 1), psbt)

    def test_another_psbt_starts_again(self):
        old, new = ur.Encoder(pattern(1000)), ur.Encoder(pattern(1001))
        out = self.decode(old.parts(1, 5) + new.parts(1, new.count))
        self.assertEqual(out[4:6], ["part 5 6", "part 1 6"])
        self.assertEqual(out[-1], "psbt " + pattern(1001).hex())

    def test_more_codes_after_the_end(self):
        psbt = pattern(1000)
        out = self.decode(ur.Encoder(psbt).parts(1, 30))
        self.assertEqual(set(out[5:]), {"psbt " + psbt.hex()})

    def test_damaged_codes_change_nothing(self):
        psbt = pattern(468)
        one, two, three = ur.Encoder(psbt).parts(1, 3)
        wrong = "ae" if two[60:62] != "ae" else "ad"
        bad = [
            two[:60] + wrong + two[62:],  # a word
            two[:-2],
            two[:-1],
            two + "ae",
            two.replace("2-3", "3-3"),  # not what is in the part
            two.replace("2-3", "2-4"),
            two.replace("2-3", "2"),
            two.replace("2-3", "2-3-"),
            two.replace("2-3", "4294967298-3"),
            two.replace("crypto-psbt", "bytes"),
            "ur:crypto-psbt/",
            "ur:crypto-psbt//",
            "bitcoin:bc1qexample",
            "",
        ]
        out = self.decode([one, *bad, three, two])
        self.assertEqual(out, ["part 1 3", *["ignored"] * len(bad), "part 2 3", "psbt " + psbt.hex()])

    def test_wrong_checksum_of_the_message(self):
        """Good parts that do not give the message they name."""
        enc = ur.Encoder(pattern(468))
        enc.checksum ^= 1
        good = ur.Encoder(pattern(468))
        out = self.decode(enc.parts(1, 3) + good.parts(1, 3))
        self.assertEqual(out[2:4], ["ignored", "part 1 3"])
        self.assertTrue(out[-1].startswith("psbt "))

    def test_limits(self):
        psbt = pattern(PSBT_MAX)
        self.assertEqual(ur.Encoder(psbt, 65).count, 64)
        self.assert_reads(ur.Encoder(psbt, 65).parts(1, 64), psbt)
        self.assertEqual(self.decode([ur.Encoder(psbt, 63).part(1)]), ["big"])  # 66 parts
        for most in (175, 2000, 5000):
            self.assertEqual(self.decode([ur.Encoder(pattern(PSBT_MAX + 1), most).part(1)]), ["big"])

    def test_not_a_byte_string(self):
        self.assertEqual(self.decode(["ur:crypto-psbt/" + ur.words(b"\x85\x01\x02")]), ["psbt none"])
