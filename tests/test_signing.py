# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Signing: the review on the panel, card jobs, and an NS that lies about the tx."""

import base64
import dataclasses
import hashlib
import struct
import unittest
from pathlib import Path

from btclib.psbt.psbt import Psbt
from btclib.tx.tx import Tx

from case import PIN, WalletTest
from sim import (FILES_POLL, FILES_RESULT, FILES_SET, LEFT, MIDDLE, RIGHT, TX_BEGIN, TX_CONFIRM,
                  TX_INPUT, TX_OUTPUT, TX_SIGN_INPUT, WEB, Sim)
import txlab  # after sim, which puts sim/ on sys.path

PSBT_IN_NON_WITNESS_UTXO = b"\x00"
PSBT_IN_WITNESS_UTXO = b"\x01"
PSBT_IN_SIGHASH_TYPE = b"\x03"


def edit_prev_tx(b64: str, edit) -> str:
    """Return the PSBT with the NON_WITNESS_UTXO of input 0 replaced by edit(bytes),
    or without it if edit returns None. All other records keep their bytes and their place.
    """
    maps = txlab.split_maps(base64.b64decode(b64))
    records = []
    for key, value in maps[1]:
        if key == PSBT_IN_NON_WITNESS_UTXO:
            value = edit(value)
            if value is None:
                continue
        records.append((key, value))
    maps[1] = records
    return base64.b64encode(txlab.join_maps(maps)).decode()


def lower_prev_amount(b64: str, by: int) -> str:
    """The fee attack: the prev tx claims a smaller amount for the output that we spend.
    The txid stays.
    """
    vout = Psbt.b64decode(b64).tx.vin[0].prev_out.vout

    def edit(raw: bytes) -> bytes:
        tx = Tx.parse(raw)
        assert tx.serialize(include_witness=True, check_validity=False) == raw
        tx.vout[vout] = dataclasses.replace(tx.vout[vout], value=tx.vout[vout].value - by)
        return tx.serialize(include_witness=True, check_validity=False)

    return edit_prev_tx(b64, edit)


CLAIMED = "Fee not verified"  # the caption for several inputs with no previous tx


def claim_amounts(b64: str, lies: dict[int, int] | None = None) -> str:
    """The PSBT like BlueWallet makes it: no previous txs, only the amounts and scripts.
    `lies` maps an input to a false amount."""
    maps = txlab.split_maps(base64.b64decode(b64))
    for i in range(len(Psbt.b64decode(b64).tx.vin)):
        records = []
        for key, value in maps[1 + i]:
            if key == PSBT_IN_WITNESS_UTXO and i in (lies or {}):
                value = struct.pack("<Q", lies[i]) + value[8:]
            if key not in (PSBT_IN_NON_WITNESS_UTXO, PSBT_IN_SIGHASH_TYPE):
                records.append((key, value))
        maps[1 + i] = records
    return base64.b64encode(txlab.join_maps(maps)).decode()


def compact_size(n: int) -> bytes:
    return bytes([n]) if n < 0xFD else b"\xfd" + struct.pack("<H", n)


def prev_tx(amount: int, script: bytes) -> bytes:
    """A legacy-serialized tx with one made-up input that pays `amount` to `script`.
    The SP can't see the chain, so it accepts any well-formed tx with the right txid.
    """
    tx = struct.pack("<IB", 2, 1) + b"\x11" * 32 + struct.pack("<IBI", 0, 0, 0xFFFFFFFF)
    tx += b"\x01" + struct.pack("<Q", amount) + compact_size(len(script)) + script
    return tx + struct.pack("<I", 0)


def stream_tx(sim: "Sim", dest: bytes, send=10000, fee=500, funds=50000, pause_ms=0) -> int:
    """Sends BEGIN, a payment to `dest`, change, our input and CONFIRM like NS does,
    with `pause_ms` after BEGIN. Returns the first status that is not 0, or 0.
    """
    w = txlab.wallet()
    ours = txlab.p2wpkh_script(txlab.pub_key(w, "m/84h/1h/0h/0/0"))
    change = txlab.p2wpkh_script(txlab.pub_key(w, "m/84h/1h/0h/1/0"))
    prev = prev_tx(funds, ours)
    txid = hashlib.sha256(hashlib.sha256(prev).digest()).digest()

    def out_rec(amount: int, script: bytes) -> bytes:
        return struct.pack("<QB", amount, len(script)) + script.ljust(34, b"\0")

    calls = [
        (TX_BEGIN, [struct.pack("<5I", 2, 0, 1, 2, 1)]),
        (TX_OUTPUT, [out_rec(send, dest), b""]),
        (TX_OUTPUT, [out_rec(funds - send - fee, change), b"m/84'/1'/0'/1/0\0"]),
        (TX_INPUT, [txid + struct.pack("<II", 0, 0xFFFFFFFD), b"m/84'/1'/0'/0/0\0", prev]),
        (TX_CONFIRM, []),
    ]
    for op, ins in calls:
        st, _ = sim.ipc(op, ins)
        if st:
            return st
        if op == TX_BEGIN and pause_ms:
            sim.ok(f"wait {pause_ms}")
    return 0


class SigningTest(WalletTest):
    def review_card_psbt(self, b64: str) -> Sim:
        """Puts the PSBT on the card and opens it from the Sign tile, up to the review."""
        (self.card / "test.psbt").write_text(b64 + "\n")
        sim = self.open_test_wallet()
        sim.keys(RIGHT, RIGHT)  # home -> Sign -> test.psbt
        sim.ok("wait 1000")  # NS polls for the job every 200 ms
        return sim

    MERCHANT_SCRIPT = b"\x00\x14" + bytes(range(101, 121))
    ATTACKER_SCRIPT = b"\x00\x14" + bytes(range(1, 21))

    def review_from_ns(self) -> Sim:
        """NS sends a payment to the merchant.
        The user reads it down to the last line, and OK works.
        """
        sim = self.open_test_wallet()
        sim.ok("ns freeze")  # the test is NS
        self.assertEqual(stream_tx(sim, self.MERCHANT_SCRIPT), 0)
        sim.ok("wait 450")  # home polls for a tx every 200 ms
        self.assertTrue(sim.text().startswith("Review"))
        self.to_sign_line(sim)
        sim.ok("wait 1200")
        return sim

    def sign_first_input(self, sim: Sim) -> int:
        st, _ = sim.ipc(TX_SIGN_INPUT, [struct.pack("<I", 0), b"m/84'/1'/0'/0/0\0"], [72, 33])
        return st

    def test_swap_under_review_ends_it(self):
        # The same amounts to another address.
        # If the review just started again with it, its last line would look the same,
        # and the same keys would sign it. There is no tick between the calls, like with a fast NS.
        # The next test has a slow one.
        sim = self.review_from_ns()
        sim.ok("tick hold")
        self.assertEqual(stream_tx(sim, self.ATTACKER_SCRIPT), 0)
        sim.ok("tick go")
        sim.ok("wait 450")
        self.assertFalse(sim.text().startswith("Review"))
        sim.keys(MIDDLE)
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        self.assertNotEqual(self.sign_first_input(sim), 0)

    def test_slow_swap_under_review_ends_it(self):
        # A pause after BEGIN: the review sees no tx_id, and it must not come back for the next one.
        sim = self.review_from_ns()
        self.assertNotEqual(stream_tx(sim, self.ATTACKER_SCRIPT, pause_ms=450), 0)
        self.assertFalse(sim.text().startswith("Review"))
        sim.keys(RIGHT)
        self.assertNotEqual(self.sign_first_input(sim), 0)

    def test_idle_on_review_signs_nothing(self):
        sim = self.review_card_psbt(txlab.EXAMPLE_PSBT)
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=1", sim.ok("ns status"))
        sim.ok("wait 1500")
        self.assertFalse((self.card / "test-signed.psbt").exists())

    def test_card_sign_matches_device(self):
        sim = self.review_card_psbt(txlab.EXAMPLE_PSBT)
        self.to_sign_line(sim)
        sim.ok("wait 1200")  # ARM_TICKS
        sim.keys(RIGHT)
        sim.ok("wait 1500")

        signed = (self.card / "test-signed.psbt").read_text()
        self.assertEqual(signed, txlab.EXAMPLE_SIGNED_PSBT)
        self.assertTrue(sim.text().startswith("Sign | signed |"))
        self.assertEqual(signed, txlab.sign_raw(txlab.wallet(), txlab.EXAMPLE_PSBT))

    def test_card_sign_pays_p2pkh(self):
        # A legacy destination shows as base58 and can be approved.
        w = txlab.wallet()
        b64 = txlab.build_psbt(
            w,
            inputs=[txlab.Input(txlab.PREV_TX, 1, "m/84h/1h/0h/0/0")],
            outputs=[
                txlab.Output("mrCDrCybB6J1vRfbwM5hemdJz73FwDBC8r", 5000),
                txlab.Output("m/84h/1h/0h/1/0", 13000),
            ],
        ).b64encode()
        sim = self.review_card_psbt(b64)
        self.to_sign_line(sim)
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        sim.ok("wait 1500")

        self.assertEqual((self.card / "test-signed.psbt").read_text(), txlab.sign_raw(w, b64))

    def test_reinsert_reads_new_files(self):
        # NS reads the card when it goes in.
        # To see a file that was added later, take the card out and put it back in.
        sim = self.open_test_wallet()
        (self.card / "test.psbt").write_text(txlab.EXAMPLE_PSBT + "\n")
        sim.ok("card out")
        sim.ok("wait 1200")  # NS checks the card once a second
        sim.ok("card in")
        sim.ok("wait 1200")
        sim.keys(RIGHT, RIGHT)  # home -> Sign -> test.psbt
        sim.ok("wait 1000")
        self.to_sign_line(sim)
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        sim.ok("wait 1500")
        self.assertEqual((self.card / "test-signed.psbt").read_text(), txlab.EXAMPLE_SIGNED_PSBT)

    def test_card_ok_without_a_signature_is_not_signed(self):
        # NS takes the sign job and ends it with OK right away: no tx, no review, no signature.
        sim = self.open_test_wallet()
        sim.ok("ns freeze")  # the test is NS
        sim.ipc(FILES_SET, [b"ok.psbt".ljust(32, b"\0"), struct.pack("<I", 1), struct.pack("<IB", 0, 0)])
        sim.keys(RIGHT, RIGHT)  # home -> Sign -> ok.psbt
        self.assertEqual(sim.ipc(FILES_POLL, [], [32, 4])[0], 0)
        self.assertEqual(sim.ipc(FILES_RESULT, [struct.pack("<I", 0)])[0], 0)  # BITCOIN_FILES_OK
        sim.ok("wait 300")
        self.assertTrue(sim.text().startswith("Sign | not signed |"))

    def test_ok_before_arm_does_not_sign(self):
        sim = self.review_card_psbt(txlab.EXAMPLE_PSBT)
        self.to_sign_line(sim)
        sim.keys(RIGHT)
        sim.ok("wait 1500")
        self.assertFalse((self.card / "test-signed.psbt").exists())

    def test_reject_writes_nothing(self):
        sim = self.review_card_psbt(txlab.EXAMPLE_PSBT)
        sim.keys(LEFT)  # reject
        sim.ok("wait 1500")
        self.assertFalse((self.card / "test-signed.psbt").exists())
        self.assertEqual(sorted(p.name for p in self.card.iterdir()), ["test.psbt"])

    def assert_refused(self, b64: str, why: str):
        """The card job fails before any review, so the keys that would sign do nothing."""
        sim = self.review_card_psbt(b64)
        sim.keys(MIDDLE)
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        sim.ok("wait 1500")
        log = sim.close()
        self.sim = None
        self.assertFalse((self.card / "test-signed.psbt").exists())
        self.assertIn(why, log)

    def test_lying_prev_tx_is_refused(self):
        self.assert_refused(
            lower_prev_amount(txlab.EXAMPLE_PSBT, 100), "rejected by secure partition"
        )

    def test_no_amount_at_all_is_refused(self):
        maps = txlab.split_maps(base64.b64decode(claim_amounts(txlab.EXAMPLE_PSBT)))
        maps[1] = [(k, v) for k, v in maps[1] if k != PSBT_IN_WITNESS_UTXO]
        self.assert_refused(
            base64.b64encode(txlab.join_maps(maps)).decode(), "no previous tx and no amount"
        )

    def approve_card(self, b64: str, ps: Path, fee="Fee") -> str:
        """Signs the PSBT from the card in a new boot. The signed one, or "" if it was refused.
        `fee` is the caption the review must show."""
        signed = self.card / "test-signed.psbt"
        signed.unlink(missing_ok=True)
        (self.card / "test.psbt").write_text(b64)
        sim = self.sim = Sim(self.card, ps)
        sim.ok("wait 200")
        if not list(ps.glob("*.ps")):
            sim.ok(f"wallet setup {PIN} {txlab.MNEMONIC}")
        sim.ok(f"wallet open {PIN} {txlab.PASSPHRASE}")
        sim.ok("wait 1200")
        sim.keys(RIGHT, RIGHT)
        sim.ok("wait 1000")
        self.assertIn(f"| {fee} |", self.to_sign_line(sim))
        sim.ok("wait 1200")
        sim.keys(RIGHT)
        sim.ok("wait 1500")
        done = signed.exists()
        text = sim.text()
        wrapped = text.replace(" | ", " ")
        self.assertIn("Sign | signed |" if done else "Sign | not signed |", text)
        self.assertEqual("signed before with other amounts" in wrapped, not done)
        sim.close()
        self.sim = None
        return signed.read_text() if done else ""

    def two_inputs(self) -> str:
        prev = Tx.parse(txlab.PREV_TX)
        other = dataclasses.replace(prev, lock_time=prev.lock_time + 1)
        other = other.serialize(include_witness=False, check_validity=False).hex()
        return txlab.build_psbt(
            txlab.wallet(),
            inputs=[txlab.Input(tx, 1, "m/84h/1h/0h/0/0") for tx in (txlab.PREV_TX, other)],
            outputs=[txlab.Output("mrCDrCybB6J1vRfbwM5hemdJz73FwDBC8r", 5000),
                     txlab.Output("m/84h/1h/0h/1/0", 11000)]).b64encode()

    @unittest.skipIf(WEB, "no --ps on the web")
    def test_claimed_amount_of_one_input_signs(self):
        ps = self.ps_dir()
        b64 = claim_amounts(txlab.EXAMPLE_PSBT)
        signed = self.approve_card(b64, ps)
        self.assertEqual(signed, txlab.sign_raw(txlab.wallet(), b64))
        self.assertEqual(Psbt.b64decode(signed).inputs[0].partial_sigs,
                         Psbt.b64decode(txlab.EXAMPLE_SIGNED_PSBT).inputs[0].partial_sigs)
        # With one input, a false amount only makes the signature invalid, so we still sign.
        amount = txlab.prevouts(Psbt.b64decode(b64))[0].value
        self.assertNotEqual(self.approve_card(claim_amounts(b64, {0: amount + 1}), ps), "")

    @unittest.skipIf(WEB, "no --ps on the web")
    def test_claimed_amounts_cannot_change(self):
        # The fee attack, see amount_log.h.
        ps = self.ps_dir()
        b64 = self.two_inputs()
        first = claim_amounts(b64, {1: 1})
        second = claim_amounts(b64, {0: 1})
        self.assertNotEqual(self.approve_card(first, ps, CLAIMED), "")
        self.assertEqual(self.approve_card(second, ps, CLAIMED), "")
        self.assertEqual(self.approve_card(claim_amounts(b64), ps, CLAIMED), "")
        self.assertNotEqual(self.approve_card(first, ps, CLAIMED), "")  # the same one again
        # With the previous txs the amounts are proven, so we sign again.
        self.assertEqual(self.approve_card(b64, ps), txlab.sign_raw(txlab.wallet(), b64))

    @unittest.skipIf(WEB, "no --ps on the web")
    def test_claimed_amounts_of_two_inputs_sign(self):
        b64 = claim_amounts(self.two_inputs())
        signed = self.approve_card(b64, self.ps_dir(), CLAIMED)
        self.assertEqual(signed, txlab.sign_raw(txlab.wallet(), b64))
