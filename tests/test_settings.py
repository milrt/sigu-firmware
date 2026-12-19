# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Settings: the theme, stored in the config record of the SP."""

import unittest
from pathlib import Path

from case import WalletTest, config_path, device_keys, config_record, read_config, write_config
from sim import LEFT, RIGHT, WEB, Sim


class SettingsTest(WalletTest):
    def theme_boot(self, ps: Path, *keys: str) -> str:
        """One boot on `ps` that goes to the Theme tile and presses `keys` there.
        Returns the text on the screen after that.
        """
        sim = Sim(self.card, ps)
        sim.ok("wait 200")
        sim.keys(*device_keys("Theme", "empty")[:-1])  # on the tile, not opened
        sim.keys(*keys)
        sim.ok("wait 200")
        text = sim.text()
        sim.close()
        return text

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_theme_tile_changes_and_keeps_the_theme(self):
        ps = self.ps_dir()
        self.assertIn("Theme | Light", self.theme_boot(ps, RIGHT))  # change
        self.assertEqual(read_config(ps), config_record(theme=1))
        # The next boot starts with the theme from the record. After the last theme comes the first.
        text = self.theme_boot(ps)
        self.assertIn("Theme | Light", text)
        self.assertTrue(text.endswith("| change"))
        self.assertIn("Theme | Dark", self.theme_boot(ps, RIGHT))
        self.assertEqual(read_config(ps), config_record(theme=0))

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_no_change_writes_nothing(self):
        ps = self.ps_dir()
        self.theme_boot(ps, LEFT)  # on the tile, then back
        self.assertFalse(config_path(ps).exists())

    LIGHT_BG = (0xF7, 0xF7, 0xF7)  # the background of theme 1

    def first_frame(self, record: bytes) -> tuple[int, int, int]:
        """Boots on a PS folder with `record` as the config and returns the first background."""
        ps = self.ps_dir()
        write_config(ps, record)
        self.sim = Sim(self.card, ps)
        self.sim.ok("wait 100")  # less than the 1 s until the status screen repaints
        return self.bg_pixel(self.sim)

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_stored_theme_is_the_first_frame(self):
        self.assertEqual(self.first_frame(config_record(theme=1)), self.LIGHT_BG)

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_bad_config_record_gives_the_defaults(self):
        bad = [
            config_record(theme=1)[:-1],  # too short
            config_record(theme=1) + b"\0",  # too long
            config_record(theme=1, version=2),
            config_record(theme=99),
        ]
        for record in bad:
            with self.subTest(record=record.hex()):
                self.assertEqual(self.first_frame(record), self.DARK_BG)
                self.sim.close()
                self.sim = None
