#!/usr/bin/env python3
"""Penombre - "Strings" renders: WAV (build/strings_wav, written by penombre_test_strings) -> MP3 (renders/strings_mp3).

The presets carry voice effects (vfx.*: reverb, chorus) that the engine does not render itself (the per-track voice
effects are a separate module). To hear the presets roughly as intended, their reverb is APPROXIMATED here by a
convolution with one of the measured rooms of assets/ir (CC BY 4.0 / MIT, see assets/ir/LICENCES.md), at the preset's
mix; the demonstrations stay dry. Requires numpy, scipy and ffmpeg. Run from the repository root.
"""
import csv
import os
import re
import struct
import subprocess
import sys

import numpy as np
from scipy.signal import fftconvolve

WAV = "build/strings_wav/"
MP3 = "renders/strings_mp3/"
IR = "assets/ir/"
# reverb type (vfx.reverb) -> measured room standing in for it
ROOMS = {1: "escalier", 2: "concert", 3: "salon", 4: "classe", 5: "chapelle", 6: "chapelle", 7: "ressort"}


def read_wav(path):
    with open(path, "rb") as f:
        d = f.read()
    i = d.find(b"data")
    n = struct.unpack("<I", d[i + 4:i + 8])[0]
    return np.frombuffer(d[i + 8:i + 8 + n], dtype=np.float32).reshape(-1, 2).astype(np.float64)


def write_wav(path, x, sr=48000):
    x = np.clip(x, -1.0, 1.0).astype(np.float32)
    with open(path, "wb") as f:
        n = x.size * 4
        f.write(b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, sr, sr * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", n) + x.tobytes())


def load_ir(name):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", IR + name + ".flac", "-f", "f32le", "-acodec", "pcm_f32le",
                          "-ar", "48000", "-ac", "2", "-"], capture_output=True, check=True).stdout
    h = np.frombuffer(raw, dtype=np.float32).reshape(-1, 2).astype(np.float64)
    return h / np.sqrt(np.sum(h ** 2) / 2.0)


def room(x, fx):
    kind = int(fx.get("vfx.reverb", 0))
    if kind == 0 or kind not in ROOMS:
        return x
    mix = fx.get("vfx.rvmix", 25.0) / 100.0
    pre = int(fx.get("vfx.rvpredelay", 12.0) * 48.0)
    h = load_ir(ROOMS[kind])
    # stretch the measured decay towards the preset's decay time with an exponential envelope
    t60 = {"escalier": 0.8, "concert": 1.8, "salon": 2.3, "classe": 0.8, "chapelle": 5.0, "ressort": 3.0}[ROOMS[kind]]
    want = fx.get("vfx.rvdecay", t60)
    t = np.arange(h.shape[0]) / 48000.0
    h = h * np.exp(-6.91 * t * (1.0 / max(want, 0.2) - 1.0 / t60))[:, None]
    h /= np.sqrt(np.sum(h ** 2) / 2.0)
    wet = np.stack([fftconvolve(x[:, 0], h[:, 0]), fftconvolve(x[:, 1], h[:, 1])], axis=1)[: x.shape[0] + 48000 * 2]
    wet = np.concatenate([np.zeros((pre, 2)), wet])[: wet.shape[0]]
    dry = np.concatenate([x, np.zeros((wet.shape[0] - x.shape[0], 2))])
    out = dry * (1.0 - 0.5 * mix) + wet * mix * 0.9
    peak = np.max(np.abs(out))
    return out * (0.89 / peak if peak > 0.89 else 1.0)


def slug(s):
    return re.sub(r"[^a-z0-9]+", "_", s.lower()).strip("_")


def main():
    os.makedirs(MP3, exist_ok=True)
    names = {}
    if os.path.exists("docs/strings/presets.csv"):
        with open("docs/strings/presets.csv") as f:
            for row in csv.DictReader(f):
                names[row["file"]] = row["name"]
    for fn in sorted(os.listdir(WAV)):
        if not fn.endswith(".wav") or fn.startswith("click_"):
            continue
        x = read_wav(WAV + fn)
        fx = {}
        if os.path.exists(WAV + fn + ".fx"):
            for line in open(WAV + fn + ".fx"):
                k, v = line.strip().split("=")
                fx[k] = float(v)
        y = room(x, fx)
        base = fn[:-4]
        if fn in names:
            base = base + "_" + slug(names[fn])
        tmp = WAV + "_tmp.wav"
        write_wav(tmp, y)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", tmp, "-b:a", "192k", MP3 + base + ".mp3"], check=True)
        os.remove(tmp)
        print(MP3 + base + ".mp3")


if __name__ == "__main__":
    sys.exit(main())
