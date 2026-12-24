# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Sign -> Scan QR code: a PSBT from an animated QR code, up to the signed file on the card."""

import base64
import hashlib
import struct
import unittest

from pictures import CameraCase, qr_picture
from sim import (CAMERA_VIEW, FILES_POLL, FILES_RESULT, FILES_SET, LEFT, MIDDLE, RIGHT,
                 SCAN_PROGRESS, WEB, Sim)
import txlab  # after sim, which puts sim/ on sys.path
from ur import SPARROW_MEDIUM, Encoder

DIM_TICKS = 500  # 10 s of 20 ms ticks, display.c
PSA_ERROR_INVALID_ARGUMENT = -135
PSA_ERROR_BAD_STATE = -137
JOB_SIGN_SCAN = 5
FILES_OK, FILES_NO_CAMERA, FILES_REJECTED = 0, 7, 8
PSBT = base64.b64decode(txlab.EXAMPLE_PSBT)
AIM = "Point at the QR code | cancel"
OK_CODE = struct.pack("<I", FILES_OK)


def signed_name(psbt: bytes) -> str:
    """scan-<the first 8 chars of the txid>-signed.psbt"""
    tx = dict(txlab.split_maps(psbt)[0])[b"\x00"]
    txid = hashlib.sha256(hashlib.sha256(tx).digest()).digest()[::-1].hex()
    return f"scan-{txid[:8]}-signed.psbt"


def small_psbt() -> bytes:
    """A PSBT small enough for a single QR code."""
    return base64.b64decode(txlab.build_psbt(
        txlab.wallet(),
        inputs=[txlab.Input(txlab.PREV_TX, 1, "m/84h/1h/0h/0/0")],
        outputs=[txlab.Output("mrCDrCybB6J1vRfbwM5hemdJz73FwDBC8r", 17000)],
    ).b64encode())


class ScanTest(CameraCase):
    def open_scan(self) -> Sim:
        """From home with no file on the card, where the scan is the only row."""
        sim = self.open_test_wallet()
        sim.keys(RIGHT)
        self.assertEqual(sim.text(), "Sign | Scan QR code | back | scan")
        sim.keys(RIGHT)
        sim.ok("wait 700")  # NS polls for the job every 200 ms
        return sim

    def show_code(self, sim: Sim, text: str) -> None:
        """Like show_slowly(), but the camera may go off: the scan ends with its last code."""
        gray = qr_picture(text.upper())
        for _ in range(5):
            if not self.show_once(sim, gray):
                break
            sim.ok("wait 100")

    def show_once(self, sim: Sim, gray: bytes) -> bool:
        """False when the camera is off."""
        path = self.card / "picture.gray"
        path.write_bytes(gray)
        reply = sim.cmd(f"camera {'/sigu/card/picture.gray' if WEB else path}")
        if reply != "err the camera is off":
            self.assertEqual(reply, "ok")
        return reply == "ok"

    def assert_camera_off(self, sim: Sim) -> None:
        sim.ok("wait 300")
        self.assertFalse(self.show_once(sim, qr_picture("any")))

    def saved(self) -> list[str]:
        return sorted(p.name for p in self.card.glob("*.psbt"))

    def assert_result(self, sim: Sim, *lines: str) -> None:
        sim.ok("wait 700")
        self.assertEqual(sim.text(), " | ".join(["Sign", *lines, "back", "done"]))

    def wait_review(self, sim: Sim) -> None:
        sim.ok("wait 700")
        self.assertTrue(sim.text().startswith("Review"), sim.text())

    def approve(self, sim: Sim) -> None:
        self.wait_review(sim)
        self.to_sign_line(sim)
        sim.ok("wait 1200")  # ARM_TICKS
        sim.keys(RIGHT)
        sim.ok("wait 1500")

    def test_scan_review_and_save(self):
        sim = self.open_scan()
        self.assertEqual(sim.text(), AIM)
        enc = Encoder(PSBT, SPARROW_MEDIUM)
        self.assertGreater(enc.count, 1)
        for i in range(1, enc.count):
            self.show_code(sim, enc.part(i))
            self.assertEqual(sim.text(), f"{i} of {enc.count} | cancel")
            self.assertGreater(self.dark_pixels(sim), 500)
        self.show_code(sim, enc.part(enc.count))
        self.approve(sim)
        name = signed_name(PSBT)
        shown = name.replace("signed.psbt", "signed. | psbt")  # it wraps
        self.assertEqual(sim.text(), f"Sign | signed | {shown} | saved to card | back | qr | done")
        self.assertEqual((self.card / name).read_text(), txlab.EXAMPLE_SIGNED_PSBT)
        self.assertEqual(self.saved(), [name])
        sim.keys(RIGHT)  # the signed file is not in the list
        self.assertEqual(sim.text(), "Sign | Scan QR code | back | scan")

    def test_one_static_code(self):
        psbt = small_psbt()
        sim = self.open_scan()
        self.show_code(sim, Encoder(psbt, 4096).part(1))
        self.approve(sim)
        signed = (self.card / signed_name(psbt)).read_text()
        self.assertEqual(signed, txlab.sign_raw(txlab.wallet(), base64.b64encode(psbt).decode()))

    def test_two_scans_the_first_one_rejected(self):
        psbt = small_psbt()
        one = Encoder(psbt, 4096).part(1)
        sim = self.open_scan()
        self.show_code(sim, one)
        self.wait_review(sim)
        sim.keys(LEFT)  # reject
        self.assert_result(sim, "not signed", "rejected")
        self.assertEqual(self.saved(), [])
        sim.keys(RIGHT, RIGHT)
        sim.ok("wait 700")
        self.assertEqual(sim.text(), AIM)
        self.show_code(sim, one)
        self.approve(sim)
        self.assertEqual(self.saved(), [signed_name(psbt)])

    def test_scan_row_is_after_the_files(self):
        for name in ("a.psbt", "b.psbt"):
            (self.card / name).write_text(txlab.EXAMPLE_PSBT)
        sim = self.open_test_wallet()
        sim.keys(RIGHT)
        self.assertEqual(sim.text(), "Sign | a.psbt | b.psbt | Scan QR code | back | next | open")
        sim.keys(MIDDLE, MIDDLE)
        self.assertTrue(sim.text().endswith("| back | next | scan"))
        sim.keys(MIDDLE)
        self.assertTrue(sim.text().endswith("| open"))
        sim.keys(MIDDLE, MIDDLE, RIGHT)
        sim.ok("wait 700")
        self.assertEqual(sim.text(), AIM)

    def test_cancel_stops_the_camera(self):
        sim = self.open_scan()
        enc = Encoder(PSBT, SPARROW_MEDIUM)
        self.show_code(sim, enc.part(1))
        sim.keys(LEFT)
        self.assertTrue(sim.text().startswith("Sign | Scan QR code"))
        self.wait_log(sim, "scan ended on the panel")
        self.assert_camera_off(sim)
        sim.keys(RIGHT)  # and the next scan starts from the beginning
        sim.ok("wait 700")
        self.assertEqual(sim.text(), AIM)

    def test_light_stays_on_and_the_lock_ends_the_scan(self):
        sim = self.open_scan()
        sim.ok(f"ticks {DIM_TICKS + 2}")
        self.assertEqual(sim.ok("light"), "100")
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=1", sim.ok("ns status"))
        self.wait_log(sim, "scan ended on the panel")
        self.assert_camera_off(sim)

    def test_no_camera(self):
        sim = self.start()
        sim.ok("camera unplug")
        sim = self.open_wallet_here(sim)
        sim.keys(RIGHT, RIGHT)
        self.assert_result(sim, "not signed", "no camera")

    def open_wallet_here(self, sim: Sim) -> Sim:
        sim.ok(f"wallet setup 12345678 {txlab.MNEMONIC}")
        sim.ok(f"wallet open 12345678 {txlab.PASSPHRASE}")
        sim.ok("wait 1200")
        return sim

    def test_card_pulled_in_a_scan(self):
        sim = self.open_scan()
        sim.ok("card out")
        self.assert_result(sim, "not signed", "no card")
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        self.assertEqual(sim.text(), "Sign | insert SD card | back")

    def test_too_big(self):
        sim = self.open_scan()
        self.show_code(sim, Encoder(bytes(4097), SPARROW_MEDIUM).part(1))
        self.assert_result(sim, "not signed", "PSBT too big")

    def test_not_a_psbt(self):
        sim = self.open_scan()
        self.show_code(sim, Encoder(b"no psbt in here").part(1))
        self.assert_result(sim, "not signed", "not a valid PSBT")

    def test_other_codes_change_nothing(self):
        sim = self.open_scan()
        self.show_code(sim, "bitcoin:bc1qexample")
        self.assertEqual(sim.text(), AIM)

    # The test is NS from here on.

    def open_scan_as_ns(self) -> Sim:
        sim = self.open_test_wallet()
        sim.ok("ns freeze")
        sim.ipc(FILES_SET, [b"", struct.pack("<I", 1), struct.pack("<IB", 0, 0)])
        sim.keys(RIGHT, RIGHT)
        self.assertEqual(sim.text(), "Sign | starting camera... | cancel")
        return sim

    def take(self, sim: Sim) -> None:
        st, (name, kind) = sim.ipc(FILES_POLL, [], [32, 4])
        self.assertEqual((st, name[:1], kind), (0, b"\0", struct.pack("<I", JOB_SIGN_SCAN)))

    def progress(self, sim: Sim, have: int, count: int) -> int:
        """go_on"""
        st, (go_on,) = sim.ipc(SCAN_PROGRESS, [bytes([have, count])], [4])
        self.assertEqual(st, 0)
        sim.ok("ticks 3")
        return struct.unpack("<I", go_on)[0]

    def view_open(self, sim: Sim) -> int:
        st, (open_,) = sim.ipc(CAMERA_VIEW, [b"", b""], [4])
        self.assertEqual(st, 0)
        return struct.unpack("<I", open_)[0]

    def test_progress_as_ns_says(self):
        sim = self.open_scan_as_ns()
        self.assertEqual(self.progress(sim, 0, 0), 0)  # NS did not take the job
        self.assertEqual(self.view_open(sim), 0)
        self.take(sim)
        self.assertEqual(self.view_open(sim), 0)
        self.assertEqual(self.progress(sim, 0, 0), 1)
        self.assertEqual(self.view_open(sim), 1)
        self.assertEqual(sim.text(), AIM)
        for have, count in ((0, 64), (63, 64), (1, 2)):
            self.assertEqual(self.progress(sim, have, count), 1)
            self.assertEqual(sim.text(), f"{have} of {count} | cancel")
        self.assertEqual(self.progress(sim, 2, 2), 1)
        self.assertEqual(self.view_open(sim), 0)
        self.assertEqual(sim.text(), "Sign | reading PSBT... | keep the card in | cancel")
        self.assertEqual(self.progress(sim, 0, 2), 0)  # a scan with all parts is over

    def test_bad_progress_is_refused(self):
        sim = self.open_scan_as_ns()
        self.take(sim)
        self.assertEqual(self.progress(sim, 1, 3), 1)
        for rec in (b"", b"\x01", b"\x01\x02\x03", b"\x03\x02", b"\x01\x00", b"\x01\x41", b"\xff\xff"):
            self.assertEqual(sim.ipc(SCAN_PROGRESS, [rec], [4])[0], PSA_ERROR_INVALID_ARGUMENT)
        self.assertNotEqual(sim.ipc(SCAN_PROGRESS, [b"\x02\x03"], [2])[0], 0)
        sim.ok("ticks 3")
        self.assertEqual(sim.text(), "1 of 3 | cancel")

    def test_nothing_goes_on_after_a_cancel(self):
        sim = self.open_scan_as_ns()
        self.take(sim)
        self.assertEqual(self.progress(sim, 1, 3), 1)
        sim.keys(LEFT)
        self.assertEqual(self.progress(sim, 2, 3), 0)
        self.assertEqual(self.view_open(sim), 0)
        self.assertEqual(sim.ipc(FILES_RESULT, [OK_CODE])[0], PSA_ERROR_BAD_STATE)

    def test_scan_ok_without_a_signature_is_not_signed(self):
        sim = self.open_scan_as_ns()
        self.take(sim)
        rejected = struct.pack("<I", FILES_REJECTED)
        self.assertEqual(sim.ipc(FILES_RESULT, [rejected])[0], PSA_ERROR_BAD_STATE)
        self.assertEqual(sim.ipc(FILES_RESULT, [OK_CODE, b"x" * 32])[0], PSA_ERROR_INVALID_ARGUMENT)
        self.assertEqual(sim.ipc(FILES_RESULT, [OK_CODE, b"a\x01\xff.psbt"])[0], 0)
        sim.ok("ticks 3")
        self.assertTrue(sim.text().startswith("Sign | not signed | a??.psbt | "), sim.text())

    def test_a_file_job_takes_no_scan_calls(self):
        (self.card / "a.psbt").write_text("x")
        sim = self.open_test_wallet()
        sim.ok("ns freeze")
        sim.keys(RIGHT, RIGHT)
        self.assertEqual(sim.ipc(FILES_POLL, [], [32, 4])[0], 0)
        self.assertEqual(self.progress(sim, 0, 0), 0)
        self.assertEqual(self.view_open(sim), 0)
        self.assertEqual(sim.ipc(FILES_RESULT, [struct.pack("<I", 2), b"other.psbt"])[0], 0)
        sim.ok("ticks 3")
        self.assertTrue(sim.text().startswith("Sign | not signed | a.psbt |"))


if __name__ == "__main__":
    unittest.main()
