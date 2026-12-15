// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the code of the verify page, like the phone does after a camera frame.
//   node verify_page.mjs check <hex of the QR bytes> <code> [units as JSON, or "site"]
//   node verify_page.mjs scan <jsQR.js> <rgba file> <width> <height> <code>
//   node verify_page.mjs codes <n>
// Prints the result as JSON.
// Without units the list is empty, so a test never trusts a key by accident.
// "site" takes the page's own list from verify/units.js.

import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { UNITS } from "../verify/units.js";
import { check, newCode } from "../verify/verify.js";

const [cmd, ...args] = process.argv.slice(2);
const bytes = (h) => Uint8Array.from(h.match(/../g) || [], (x) => parseInt(x, 16));

if (cmd === "check") {
  const units = args[2] === "site" ? UNITS : JSON.parse(args[2] || "[]");
  console.log(JSON.stringify(await check(bytes(args[0]), args[1], units)));
} else if (cmd === "scan") {
  const [jsqrPath, rgbaPath, width, height, code] = args;
  const jsQR = createRequire(import.meta.url)(jsqrPath);
  const rgba = new Uint8ClampedArray(readFileSync(rgbaPath));
  const qr = jsQR(rgba, Number(width), Number(height), { inversionAttempts: "dontInvert" });
  const r = await check(qr ? Uint8Array.from(qr.binaryData) : null, code, []);
  console.log(JSON.stringify(r));
} else if (cmd === "codes") {
  console.log(JSON.stringify(Array.from({ length: Number(args[0]) }, newCode)));
}
