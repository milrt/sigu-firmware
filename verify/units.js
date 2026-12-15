// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The genuine units, with the identity key of each device, as the page shows it after a check.
// Only this list makes a device genuine, so every line is a reviewed commit.
// For a listed unit, the page shows "Certified" and its fields in this order, except the key.
// unit is required. hw (the board revision), since (the day we added the key),
// status (for example "tester", "lost" or "retired") and notes are optional.
// The page shows them as they are.
// The repo is public, so don't put names or order numbers in notes.
//   { unit: 7, hw: "proto-1", since: "2026-12-15", status: "lost",
//     notes: "R12 changed to 10k", key: "04..." },

export const UNITS = [
  {unit: 1, hw: "nRF54L15-DK", since: "2026-12-15", status: "ok", key: "0479b1b1d9a30e28ccaf9f4864922416af2004c13a8f67b18847f2922941e7cfbd34c0bdde9e9cb2da2f6521725d807e4485f83845edf73fd3a03f9d6924dc087b"}
];
