// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The checks of the verify page, without the page, so node runs the same code in tests/.
// The device signs "sigu-attest-1" and the code with its identity key (app/secure/attest).
// Its QR is: version 1, the uncompressed P-256 public key (65 bytes), then r || s (64 bytes).
// A device is genuine when the signature is good and its key is in units.js.

export const PREFIX = "sigu-attest-1";
export const CODE_LEN = 6;
const SIZE = 1 + 65 + 64;
const ECDSA = { name: "ECDSA", hash: "SHA-256" };

// No modulo bias: a draw at or above the last full multiple of 10^6 is drawn again.
export function newCode() {
  const limit = Math.floor(2 ** 32 / 10 ** CODE_LEN) * 10 ** CODE_LEN;
  const v = new Uint32Array(1);
  do {
    crypto.getRandomValues(v);
  } while (v[0] >= limit);
  return String(v[0] % 10 ** CODE_LEN).padStart(CODE_LEN, "0");
}

export function hex(bytes) {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}

// The fields of a listed unit to show, in the order of its line, all but the key:
// unit, and the optional hw, since, status and notes. A field shows as it is, so a status
// such as "lost" is a fact about the unit and changes nothing else.
function fields(u) {
  return Object.entries(u).filter(([name]) => name !== "key").map(([n, v]) => [n, String(v)]);
}

// result: "unreadable" (not a sigu QR), "mismatch" (not signed for this code),
// "uncertified" (signed for this code, but the key is not in `units`),
// or "certified" (the key is in `units`) with the unit's number and its fields.
export async function check(bytes, code, units) {
  if (!bytes || bytes.length !== SIZE || bytes[0] !== 1) return { result: "unreadable" };
  const pubkey = bytes.subarray(1, 66);
  let key;
  try {
    // Refuses a point that is not on the curve.
    key = await crypto.subtle.importKey(
      "raw", pubkey, { name: "ECDSA", namedCurve: "P-256" }, false, ["verify"]);
  } catch {
    return { result: "unreadable" };
  }
  const msg = new TextEncoder().encode(PREFIX + code);
  if (!(await crypto.subtle.verify(ECDSA, key, bytes.subarray(66), msg))) {
    return { result: "mismatch", pubkey: hex(pubkey) };
  }
  const u = units.find((u) => u.key === hex(pubkey));
  if (u) return { result: "certified", unit: u.unit, fields: fields(u), pubkey: hex(pubkey) };
  return { result: "uncertified", pubkey: hex(pubkey) };
}
