# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The life of a wallet on the panel: PIN, lock, idle time and wipe."""

import struct
import time
import unittest

from case import ABANDON, PIN, WalletTest, device_keys, wallet_keys
from sim import GET_XPUB, LEFT, MIDDLE, PROD_FIRST, PROD_LAST, RIGHT, WEB, Sim


class WalletLifecycleTest(WalletTest):
    def open_reset(self, sim: Sim, tile: str, *keys: str) -> None:
        """From home with a wallet open, opens the wipe `tile` and presses `keys` on its page."""
        sim.keys(*device_keys(tile), *keys)

    def test_wipe_wallet(self):
        sim = self.open_abandon(self.start())
        self.open_reset(sim, "Wipe wallet", RIGHT)  # wipe
        self.enter_pin(sim, PIN)
        sim.ok("wait 200")  # the wipe runs one tick after "wiping..."
        self.assertIn("state=0", sim.ok("ns status"))
        self.assertTrue(sim.cmd(f"wallet open {PIN}").startswith("err"))

    def test_wipe_wallet_without_stored_wallet(self):
        sim = self.start()
        sim.ok(f"wallet temp {ABANDON}")
        sim.ok("wait 1200")
        sim.keys(*device_keys("Wipe wallet")[:-1])  # home -> Device, on Wipe wallet
        sim.ok("wait 100")
        tiles = self.shot_bytes(sim, "tiles.png")
        sim.keys(RIGHT)  # Wipe wallet: "no stored wallet"
        sim.ok("wait 100")
        self.assertNotEqual(self.shot_bytes(sim, "msg.png"), tiles)
        sim.keys(RIGHT)  # ok goes back to the tiles. The confirm page would ask for a PIN.
        sim.ok("wait 100")
        self.assertEqual(self.shot_bytes(sim, "back.png"), tiles)
        self.assertIn("state=3", sim.ok("ns status"))  # the temporary wallet stays open

    def test_wipe_wallet_wrong_pin(self):
        sim = self.open_abandon(self.start())
        self.open_reset(sim, "Wipe wallet", RIGHT)
        self.enter_pin(sim, "99999999")
        sim.ok("wait 200")
        self.assertIn("state=3", sim.ok("ns status"))  # still open
        # The screen asks again, and the right PIN still works, because the record is still there.
        self.enter_pin(sim, PIN)
        sim.ok("wait 200")
        self.assertIn("state=0", sim.ok("ns status"))

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_unreadable_wallet_is_kept_until_wiped(self):
        ps = self.ps_dir()
        record = ps / "0000000010010010.ps"  # key_storage_uids_production
        blob = struct.pack("<I", 0) + struct.pack("<I", 2) + bytes(range(96))  # flags, format 2
        record.write_bytes(blob)
        sim = self.sim = Sim(self.card, ps)
        sim.ok("wait 1200")
        status = sim.ok("ns status")
        self.assertIn("state=4", status)
        self.assertTrue(sim.cmd(f"wallet setup {PIN} {ABANDON}").startswith("err"))
        self.assertEqual(record.read_bytes(), blob)

        # OK opens the Device tiles, not setup. The wipe doesn't ask for a PIN.
        sim.keys(*device_keys("Wipe wallet", "word"), RIGHT)  # wipe
        sim.ok("wait 200")  # the wipe runs one tick after "wiping..."
        self.assertFalse(record.exists())
        self.assertIn("state=0", sim.ok("ns status"))
        sim.ok(f"wallet setup {PIN} {ABANDON}")

    def unlock_to_phrase(self) -> Sim:
        """A stored wallet, unlocked on the panel up to the passphrase editor.
        The editor starts on its mode cell, and done is two cells to the left.
        """
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok("wait 1200")
        sim.keys(RIGHT)  # unlock
        self.type_digits(sim, PIN)
        sim.keys(MIDDLE)  # phrase
        self.assertTrue(sim.text().startswith("Passphrase"))
        return sim

    def home_after_open(self, sim: Sim) -> str:
        sim.ok("wait 1500")  # the wallet opens, then the status screen sees it and goes to home
        self.assertIn("state=3", sim.ok("ns status"))
        return sim.text()

    def test_unlock_opens_with_no_passphrase(self):
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok("wait 1200")
        sim.keys(RIGHT)  # unlock
        self.enter_pin(sim, PIN)  # open
        text = self.home_after_open(sim)
        self.assertTrue(text.startswith("sigu | 73c5 da0a |"))  # BIP84's fingerprint
        self.assertIn("Wallet | no phrase", text)

    def test_empty_passphrase_is_no_passphrase(self):
        sim = self.unlock_to_phrase()
        sim.keys(LEFT, RIGHT)  # to done, done with nothing typed
        text = self.home_after_open(sim)
        self.assertTrue(text.startswith("sigu | 73c5 da0a |"))
        self.assertIn("Wallet | no phrase", text)

    def test_unlock_with_a_passphrase(self):
        sim = self.unlock_to_phrase()
        sim.keys(MIDDLE, RIGHT)  # to "a", add
        sim.keys(LEFT, LEFT, RIGHT)  # to done, done
        text = self.home_after_open(sim)
        self.assertTrue(text.startswith("sigu | "))
        self.assertFalse(text.startswith("sigu | 73c5 da0a |"))  # another wallet
        self.assertIn("Wallet | with phrase", text)

    def test_cancel_in_the_editor_keeps_the_pin(self):
        sim = self.unlock_to_phrase()
        sim.keys(LEFT, LEFT, RIGHT)  # to cancel, cancel
        text = sim.text()
        self.assertTrue(text.startswith("Unlock |"))
        self.assertTrue(text.endswith("| retry | phrase | open"))
        sim.keys(RIGHT)  # open with the same PIN
        self.assertIn("Wallet | no phrase", self.home_after_open(sim))

    def test_wrong_pin_costs_a_try(self):
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        self.assertTrue(sim.cmd("wallet open 999999").startswith("err"))
        self.assertIn("attempts=9", sim.ok("ns status"))

    def test_idle_closes_wallet(self):
        sim = self.open_test_wallet()
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=1", sim.ok("ns status"))

    def test_key_restarts_idle_time(self):
        sim = self.open_test_wallet()
        sim.ok(f"ticks {self.LOCK_TICKS - 1000}")
        sim.keys(MIDDLE)  # next only moves the focus at home
        sim.ok(f"ticks {self.LOCK_TICKS - 1000}")
        self.assertIn("state=3", sim.ok("ns status"))

    def test_idle_closes_temp_wallet(self):
        sim = self.start()
        sim.ok(f"wallet temp {ABANDON}")
        sim.ok("wait 1200")
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=0", sim.ok("ns status"))

    def test_close_tile_locks(self):
        sim = self.open_test_wallet()
        sim.ok("wait 100")
        status = self.shot_bytes(sim, "open.png")
        sim.keys(*wallet_keys("Close"))
        self.assertIn("state=1", sim.ok("ns status"))
        sim.ok("wait 1200")  # the status screen polls the state once a second
        self.assertNotEqual(self.shot_bytes(sim, "locked.png"), status)

    def test_busy_ns_does_not_stretch_idle_time(self):
        # Each call keeps the SP thread busy for 200 ms (`ipc cost`),
        # like a call that derives keys on the device.
        # The idle time must follow the clock, not the number of ticks that the SP could handle.
        sim = self.open_test_wallet()
        sim.ok("ns freeze")  # the test is NS
        # Up to 10 s before the lock.
        # The tick thread also runs during a burst (a slow build adds hundreds of ticks).
        # So the second burst only adds what is missing in the count of the SP.
        # Nobody pressed a key, so every tick since the start is idle time.
        sim.ok(f"ticks {self.LOCK_TICKS - 2000}")
        sim.ok(f"ticks {self.LOCK_TICKS - 500 - int(sim.ok('tickcount'))}")
        self.assertIn("state=3", sim.ok("ns status"))
        sim.ok("ipc cost 200")
        end = time.monotonic() + 15
        while time.monotonic() < end:
            sim.ipc(GET_XPUB, [b"m/84'/0'/0'/0/0\0"], [113])
        sim.ok("ipc cost 0")
        self.assertIn("state=1", sim.ok("ns status"))

    def test_ns_cannot_close_the_wallet(self):
        # A temporary wallet is gone when it is closed.
        # Only the panel can close the wallet of the user.
        sim = self.start()
        sim.ok(f"wallet temp {ABANDON}")
        sim.ok("wait 1200")
        before = sim.ok("ns status")
        for op in range(PROD_FIRST, PROD_LAST + 1):  # every production opcode, without arguments
            sim.ipc(op)
        sim.ok("wait 1200")
        self.assertEqual(sim.ok("ns status"), before)
