// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The page: the code, the camera and the result. The checks are in verify.js.
// This is a file and not an inline script,
// because the CSP of the page only allows scripts from its own origin.

import { UNITS } from "./units.js";
import { check, newCode } from "./verify.js";

const $ = (id) => document.getElementById(id);
const video = $("video");
const canvas = document.createElement("canvas");
const ctx = canvas.getContext("2d", { willReadFrequently: true });
let code = "";
let stream = null;

function fields(r) {
  if (r.result === "unreadable") return [["reason", "not a sigu QR code"]];
  if (r.result === "mismatch") return [["reason", "not signed for this code"]];
  if (r.result === "uncertified") return [["reason", "key not in the list"]];
  return r.fields;
}

function start() {
  code = newCode();
  $("code").textContent = code.slice(0, 3) + " " + code.slice(3);
  $("ask").hidden = false;
  $("result").hidden = $("again").hidden = true;
}

function stopCamera() {
  if (stream) stream.getTracks().forEach((t) => t.stop());
  stream = null;
  $("camera").hidden = true;
}

async function show(bytes) {
  stopCamera();
  const r = await check(bytes, code, UNITS);
  const certified = r.result === "certified";
  $("result").className = certified ? "good" : "bad";
  $("title").textContent = certified ? "Certified" : "Not certified";
  $("fields").replaceChildren(...fields(r).map(([name, value]) => {
    const li = document.createElement("li");
    li.textContent = name + ": " + value;
    return li;
  }));
  const signed = !["unreadable", "mismatch"].includes(r.result);
  $("device").hidden = !signed;
  $("pubkey").textContent = signed ? r.pubkey : "";
  $("copy").textContent = "Copy the key";
  $("ask").hidden = true;
  $("result").hidden = $("again").hidden = false;
  // A code only works for one answer. "Verify again" makes a new one.
  code = "";
}

function frame() {
  if (!stream) return;
  if (video.readyState >= video.HAVE_CURRENT_DATA) {
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    ctx.drawImage(video, 0, 0);
    const img = ctx.getImageData(0, 0, canvas.width, canvas.height);
    const qr = jsQR(img.data, img.width, img.height, { inversionAttempts: "dontInvert" });
    if (qr) return show(Uint8Array.from(qr.binaryData));
  }
  requestAnimationFrame(frame);
}

$("scan").onclick = async () => {
  $("error").textContent = "";
  try {
    stream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: "environment" } });
  } catch (e) {
    $("error").textContent = "No camera: " + e.message;
    return;
  }
  video.srcObject = stream;
  await video.play();
  $("ask").hidden = true;
  $("camera").hidden = false;
  requestAnimationFrame(frame);
};
$("stop").onclick = () => { stopCamera(); $("ask").hidden = false; };
$("again").onclick = start;
$("copy").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("pubkey").textContent);
    $("copy").textContent = "Copied";
  } catch {
    $("copy").textContent = "Copy failed";
  }
};

start();
