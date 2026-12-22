# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The status screen: tiles without a wallet, and only unlock when it is locked."""

import unittest

from case import ABANDON, DEVICE_TILES, PIN, WalletTest, device_keys, status_keys, wallet_keys
from sim import LEFT, MIDDLE, RIGHT, Sim


class StatusTest(WalletTest):
    def locked(self) -> Sim:
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok("wait 1200")
        return sim

    def test_first_use_shows_the_tiles(self):
        text = self.start().text()
        self.assertTrue(text.startswith("sigu |"))
        for tile in ("New wallet | create", "Restore | from words", "Temp wallet | not stored",
                     "Device | 0.1.0"):
            self.assertIn(tile, text)
        self.assertNotIn("Verify", text)  # in the Device tiles
        self.assertTrue(text.endswith("| next | open"))

    def test_new_wallet_starts_at_the_word_count(self):
        sim = self.start()
        sim.keys(*status_keys("New wallet", "empty"))
        self.assertTrue(sim.text().startswith("New wallet | How many words? | cancel | 12 | 24"))
        sim.keys(LEFT)  # cancel
        self.assertIn("New wallet | create", sim.text())

    def test_restore_starts_at_the_words(self):
        sim = self.start()
        sim.keys(*status_keys("Restore", "empty"))
        self.assertTrue(sim.text().startswith("Restore |"))

    # A temp wallet is never stored, so it needs no setup first.
    def test_temp_wallet_needs_no_setup(self):
        sim = self.start()
        sim.keys(*status_keys("Temp wallet", "empty"))
        self.assertTrue(sim.text().startswith("Temp wallet |"))
        sim.keys(LEFT)  # cancel, back on the same tile
        sim.keys(RIGHT)
        self.assertTrue(sim.text().startswith("Temp wallet |"))
        self.assertIn("state=0", sim.ok("ns status"))

    def test_device_back_lands_on_the_device_tile(self):
        sim = self.start()
        sim.keys(*device_keys("Theme", "empty")[:-1])
        self.assertTrue(sim.text().startswith("Device |"))
        sim.keys(LEFT)  # back
        text = sim.text()
        self.assertIn("Device | 0.1.0", text)  # on the first screen, no scroll
        sim.keys(RIGHT)
        self.assertTrue(sim.text().startswith("Device |"))

    # If the stored wallet is locked, there is only one thing to do.
    def test_locked_offers_only_unlock(self):
        sim = self.locked()
        text = sim.text()
        self.assertEqual(text, "sigu | Locked | PIN to open | unlock")
        sim.keys(MIDDLE, LEFT)
        self.assertEqual(sim.text(), text)
        sim.keys(RIGHT)
        self.assertTrue(sim.text().startswith("Unlock |"))

    def test_locked_shows_the_file_that_waits(self):
        (self.card / "pay.psbt").write_text("x\n")
        text = self.locked().text()
        self.assertIn("Locked | PIN to open | pay.psbt | waits on the card", text)

    def test_no_wipe_wallet_without_a_wallet(self):
        sim = self.start()
        sim.keys(*device_keys("Theme", "empty")[:-1])
        self.assertNotIn("Wipe wallet", sim.text())
        sim.keys(MIDDLE, MIDDLE, MIDDLE, MIDDLE)  # Firmware, Verify, Camera, and around
        self.assertNotIn("Wipe wallet", sim.text())

    def test_a_new_state_starts_on_the_first_tile(self):
        sim = self.start()
        sim.keys(MIDDLE, MIDDLE, MIDDLE)  # on Device
        sim.ok(f"wallet temp {ABANDON}")
        sim.ok("wait 1200")
        sim.keys(*wallet_keys("Close"))  # no wallet again
        sim.ok("wait 100")
        sim.keys(RIGHT)
        self.assertTrue(sim.text().startswith("New wallet |"))

    # The word count needs no list: NEXT is 12 words, OK is 24.
    # The word page shows the name of the flow.
    def test_word_count_keys(self):
        sim = self.start()
        sim.keys(*status_keys("Restore", "empty"))
        self.assertTrue(sim.text().startswith("Restore | How many words? | cancel | 12 | 24"))
        sim.keys(MIDDLE)
        self.assertTrue(sim.text().startswith("Restore | word 1 of 12 |"))
        self.assertIn("| prev | next |", sim.text())  # DEL steps the letters back
        sim.keys(LEFT)
        self.assertTrue(sim.text().startswith("Restore | word 1 of 12 |"))
        sim = self.start()
        sim.keys(*status_keys("Temp wallet", "empty"), RIGHT)
        self.assertTrue(sim.text().startswith("Temp wallet | word 1 of 24 |"))

    # Pressing back once too often must not lock the wallet.
    # So home has no back key, and Close locks.
    def test_home_has_no_back_key(self):
        sim = self.open_abandon(self.start())
        text = sim.text()
        self.assertTrue(text.startswith("sigu | 73c5 da0a | Sign"))
        self.assertTrue(text.endswith("| next | open"))
        sim.keys(LEFT)
        self.assertIn("state=3", sim.ok("ns status"))
        self.assertEqual(sim.text(), text)

    def test_device_tiles(self):
        sim = self.open_abandon(self.start())
        sim.keys(*device_keys("Theme")[:-1])
        text = sim.text()
        self.assertTrue(text.startswith("Device | 73c5 da0a |"))
        for tile in ("Theme | Dark", "Firmware | no files", "Verify | check device",
                     "Camera | viewfinder"):
            self.assertIn(tile, text)
        self.assertNotIn("Wipe config", text)
        sim.keys(*[MIDDLE] * DEVICE_TILES.index("Wipe wallet"))  # the grid scrolls by one row
        self.assertIn("Wipe wallet | with PIN", sim.text())


if __name__ == "__main__":
    unittest.main()
