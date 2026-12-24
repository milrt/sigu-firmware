# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The qr key after signing: the signed PSBT as animated QR codes on the panel."""

import base64
import dataclasses
import struct
import unittest

from btclib.psbt.psbt import Psbt
from btclib.tx.tx import Tx

from case import WalletTest, png_rgb
from pictures import qrcodegen
from sim import (FILES_POLL, FILES_RESULT, FILES_SET, LEFT, MIDDLE, RIGHT, SHOW_CODE, TX_ABORT,
                 TX_POLL, TX_SIGN_INPUT, Sim)
from test_signing import stream_tx
import txlab  # after sim, which puts sim/ on sys.path
from ur import SIGU, Encoder

DIM_TICKS = 500  # 10 s of 20 ms ticks, display.c
PSA_ERROR_INVALID_ARGUMENT = -135
JOB_SHOW_QR = 6
VERSION, MODULES, SCALE, EDGE = 9, 53, 4, 14  # of the QR code on the panel, in panel pixels
SCHEME = b"UR:CRYPTO-PSBT/"
CODE = SCHEME + b"1-2/LPADAO"
CODE_MAX = 335
WAITING = "Sign | making QR codes... | back"


def trimmed(b64: str) -> bytes:
    """The transaction and the signatures of a signed PSBT."""
    psbt = base64.b64decode(b64)
    maps = txlab.split_maps(psbt)
    inputs = len(Psbt.b64decode(b64).tx.vin)
    out = [[(k, v) for k, v in maps[0] if k == b"\x00"]]
    out += [[(k, v) for k, v in m if k[0] == 2] for m in maps[1 : 1 + inputs]]
    out += [[] for _ in maps[1 + inputs :]]
    if len(txlab.join_maps(out)) % 3 == 0:  # its base64 has no "=", see psbt.c
        out[1].insert(1, (b"\x03", struct.pack("<I", 1)))
    return txlab.join_maps(out)


def qr_modules(text: str) -> bytes:
    qr = qrcodegen.QrCode.encode_segments(
        [qrcodegen.QrSegment.make_alphanumeric(text)], qrcodegen.QrCode.Ecc.LOW, VERSION, VERSION,
        0)
    return bytes(qr.get_module(x, y) for y in range(MODULES) for x in range(MODULES))


class SignedQrTest(WalletTest):
    def sign_card_psbt(self, b64: str) -> Sim:
        (self.card / "test.psbt").write_text(b64)
        sim = self.open_test_wallet()
        sim.keys(RIGHT, RIGHT)
        sim.ok("wait 1000")
        self.to_sign_line(sim)
        sim.ok("wait 1200")  # ARM_TICKS
        sim.keys(RIGHT)
        sim.ok("wait 1500")
        self.assertEqual(sim.text(),
                         "Sign | signed | test.psbt | saved to card | back | qr | done")
        return sim

    def panel_modules(self, sim: Sim) -> bytes:
        width, _, raw = png_rgb(self.shot_bytes(sim, "qr.png"))

        def dark(x: int, y: int) -> bool:
            return raw[y * (1 + width * 3) + 1 + x * 3] < 128

        self.assertFalse(any(dark(x, y) for x in range(240) for y in (0, EDGE - 1, 240 - EDGE)))
        mid = EDGE + SCALE // 2
        return bytes(dark(mid + x * SCALE, mid + y * SCALE)
                     for y in range(MODULES) for x in range(MODULES))

    def seen_codes(self, sim: Sim, texts: list[str]) -> list[int]:
        """Which of `texts` the panel shows, for as long as two rounds take."""
        known = {qr_modules(t): i for i, t in enumerate(texts)}
        seen = []
        for _ in range(8 * len(texts) + 4):
            i = known[self.panel_modules(sim)]
            if not seen or seen[-1] != i:
                seen.append(i)
            sim.ok("wait 100")
        return seen

    def assert_shows(self, sim: Sim) -> None:
        signed = (self.card / "test-signed.psbt").read_text()
        psbt = trimmed(signed)
        self.assertLess(len(psbt), len(base64.b64decode(signed)) / 2)
        self.assertNotEqual(len(psbt) % 3, 0)
        enc = Encoder(psbt, SIGU)
        self.assertGreater(enc.count, 1)
        sim.keys(MIDDLE)
        sim.ok("wait 1000")
        seen = self.seen_codes(sim, [p.upper() for p in enc.parts(1, enc.count)])
        self.assertEqual(set(seen), set(range(enc.count)))
        for a, b in zip(seen, seen[1:]):  # in order, in a loop
            self.assertEqual(b, (a + 1) % enc.count)

    def test_codes_give_the_signed_psbt(self):
        self.assert_shows(self.sign_card_psbt(txlab.EXAMPLE_PSBT))

    def test_two_inputs(self):
        prev = Tx.parse(txlab.PREV_TX)
        other = dataclasses.replace(prev, lock_time=prev.lock_time + 1)
        other = other.serialize(include_witness=False, check_validity=False).hex()
        spec = [txlab.Input(tx, 1, "m/84h/1h/0h/0/0") for tx in (txlab.PREV_TX, other)]
        b64 = txlab.build_psbt(
            txlab.wallet(), inputs=spec,
            outputs=[txlab.Output("mrCDrCybB6J1vRfbwM5hemdJz73FwDBC8r", 17000),
                     txlab.Output("m/84h/1h/0h/1/0", 18000)]).b64encode()
        self.assert_shows(self.sign_card_psbt(b64))

    def test_any_key_goes_back_and_the_codes_come_again(self):
        sim = self.sign_card_psbt(txlab.EXAMPLE_PSBT)
        result = sim.text()
        for key in (LEFT, MIDDLE, RIGHT):
            sim.keys(MIDDLE)
            sim.ok("wait 1000")
            self.assertEqual(sim.text(), "")
            sim.keys(key)
            self.assertEqual(sim.text(), result)
        sim.keys(RIGHT)
        self.assertTrue(sim.text().startswith("Sign | test.psbt"))

    def test_card_can_go_while_the_codes_show(self):
        sim = self.sign_card_psbt(txlab.EXAMPLE_PSBT)
        sim.keys(MIDDLE)
        sim.ok("wait 1000")
        sim.ok("card out")
        sim.ok("wait 1500")
        self.assertEqual(sim.text(), "")
        self.panel_modules(sim)
        sim.keys(LEFT, LEFT)
        self.assertEqual(sim.text(), "Sign | insert SD card | back")

    def test_light_stays_on_and_the_lock_comes(self):
        sim = self.sign_card_psbt(txlab.EXAMPLE_PSBT)
        sim.keys(MIDDLE)
        sim.ok("wait 1000")
        sim.ok(f"ticks {DIM_TICKS + 2}")
        self.assertEqual(sim.ok("light"), "100")
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=1", sim.ok("ns status"))
        self.assertNotEqual(sim.text(), "")

    # The test is NS from here on.

    def show(self, sim: Sim, code: bytes) -> tuple[int, int]:
        """The status and go_on."""
        st, outs = sim.ipc(SHOW_CODE, [code], [4])
        sim.ok("ticks 3")
        return st, struct.unpack("<I", outs[0])[0] if st == 0 else 0

    def poll(self, sim: Sim) -> tuple[bytes, int]:
        st, (name, kind) = sim.ipc(FILES_POLL, [], [32, 4])
        self.assertEqual(st, 0)
        self.assertEqual(name.find(b"\0"), len(name) - 1)  # nothing comes after the name
        return name.split(b"\0")[0], struct.unpack("<I", kind)[0]

    def take_job(self) -> Sim:
        sim = self.open_test_wallet()
        sim.ok("ns freeze")
        sim.ipc(FILES_SET, [b"a.psbt".ljust(32, b"\0"), struct.pack("<I", 1),
                            struct.pack("<IB", 0, 0)])
        sim.keys(RIGHT, RIGHT)
        self.assertEqual(self.poll(sim), (b"a.psbt", 0))
        return sim

    def signed_as_ns(self) -> Sim:
        sim = self.take_job()
        self.assertEqual(stream_tx(sim, b"\x00\x14" + bytes(20)), 0)
        sim.ok("wait 450")
        self.to_sign_line(sim)
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        self.assertEqual(sim.ipc(TX_POLL, [], [4])[0], 0)
        st, _ = sim.ipc(TX_SIGN_INPUT, [struct.pack("<I", 0), b"m/84'/1'/0'/0/0\0"], [72, 33])
        self.assertEqual(st, 0)
        self.assertEqual(sim.ipc(TX_ABORT)[0], 0)  # as psbt_sign() ends
        self.assertEqual(self.show(sim, CODE), (0, 0))  # the job is not done
        self.assertEqual(sim.ipc(FILES_RESULT, [struct.pack("<I", 0)])[0], 0)
        sim.ok("wait 300")
        self.assertTrue(sim.text().startswith("Sign | signed | a.psbt |"), sim.text())
        return sim

    def test_no_codes_without_a_signature(self):
        sim = self.take_job()
        self.assertEqual(sim.ipc(FILES_RESULT, [struct.pack("<I", 0)])[0], 0)
        sim.ok("ticks 3")
        text = sim.text()
        self.assertTrue(text.startswith("Sign | not signed |") and text.endswith("| back | done"))
        sim.keys(MIDDLE)
        self.assertEqual(sim.text(), text)
        self.assertNotEqual(self.poll(sim)[1], JOB_SHOW_QR)
        self.assertEqual(self.show(sim, CODE), (0, 0))
        self.assertEqual(sim.text(), text)

    def test_codes_only_while_the_user_wants_them(self):
        sim = self.signed_as_ns()
        text = sim.text()
        self.assertEqual(self.show(sim, CODE), (0, 0))
        self.assertEqual(sim.text(), text)
        sim.keys(MIDDLE)
        self.assertEqual(self.show(sim, CODE), (0, 0))  # NS did not take the job
        self.assertEqual(self.poll(sim), (b"", JOB_SHOW_QR))
        self.assertEqual(self.poll(sim), (b"", 0))  # once
        self.assertEqual(self.show(sim, CODE), (0, 1))
        self.assertEqual(self.panel_modules(sim), qr_modules(CODE.decode()))
        longest = SCHEME.ljust(CODE_MAX, b"Z")
        self.assertEqual(self.show(sim, longest), (0, 1))
        self.assertEqual(self.panel_modules(sim), qr_modules(longest.decode()))
        sim.keys(LEFT)
        self.assertEqual(self.show(sim, CODE), (0, 0))
        self.assertEqual(sim.text(), text)

    def test_other_text_is_refused(self):
        sim = self.signed_as_ns()
        sim.keys(MIDDLE)
        self.poll(sim)
        for code in (b"", b"HTTPS://EXAMPLE.COM", b"BITCOIN:BC1QEXAMPLE", SCHEME,
                     SCHEME.lower() + b"AE", SCHEME + b"AE AE", SCHEME + b"ae",
                     SCHEME + b"AE\0AE", SCHEME + b"A.B", SCHEME + b"A:B",
                     SCHEME.ljust(CODE_MAX + 1, b"A")):
            self.assertEqual(self.show(sim, code)[0], PSA_ERROR_INVALID_ARGUMENT, code)
        self.assertNotEqual(sim.ipc(SHOW_CODE, [CODE], [2])[0], 0)
        self.assertEqual(sim.text(), WAITING)


if __name__ == "__main__":
    unittest.main()
