// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The genuine units: each device's identity key, as the page shows it after a check.
// This list is the only thing that makes a device genuine, so every line is a reviewed commit.
// A listed unit shows "Certified" and its fields, in this order, all but the key.
// unit is required. hw (the board revision), since (the day the key was added),
// status (for example "tester", "lost" or "retired") and notes are optional, and shown as they are.
// The repo is public: no names or order numbers in notes.
//   { unit: 7, hw: "proto-1", since: "2026-12-15", status: "lost",
//     notes: "R12 changed to 10k", key: "04..." },

export const UNITS = [
  {unit: 1, hw: "nRF54L15-DK", since: "2026-12-15", status: "ok", key: "0479b1b1d9a30e28ccaf9f4864922416af2004c13a8f67b18847f2922941e7cfbd34c0bdde9e9cb2da2f6521725d807e4485f83845edf73fd3a03f9d6924dc087b"}
];
