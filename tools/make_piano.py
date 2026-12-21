#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 swtdr34mz
"""The plugin's piano: res/piano.flac and res/piano.idx from the Salamander Grand Piano V3 samples (Alexander Holm,
CC-BY 3.0: https://archive.org/details/SalamanderGrandPianoV3, as remapped in
https://github.com/sfzinstruments/SalamanderGrandPiano). All 30 notes (a minor third apart, A0 .. C8), four velocity
layers (4, 8, 12, 16 of 16), stereo, 44,100 Hz, 16 bits, each levelled, cut to a few seconds (longer in the bass) with
a crossfaded loop at the end (the engine lets it fade on). The FM-1 mod has nine notes of layer 12, mono, 4 bits.
Run: tools/make_piano.py PATH/TO/SalamanderGrandPiano/Samples  (needs ffmpeg and numpy).

Then the mechanics' own sounds: the damper falling back on the strings (rel, one per note) and the pedal down and up.
res/piano.flac: every sample one after the other. res/piano.idx (little-endian): "PNO2", the count, the rate, the
channels (2); then per sample 16 bytes: root (MIDI), layer (0 = softest), kind (0 note, 1 damper, 2 pedal down,
3 pedal up), 0, its first frame in the FLAC, its length and the loop's start (frames; a sound: its last). The plugin decodes the FLAC once and hands index + frames to g_samples."""
import struct, subprocess, sys
import numpy as np

SR = 44100
NAMES = ["A0", "C1", "D#1", "F#1", "A1", "C2", "D#2", "F#2", "A2", "C3", "D#3", "F#3", "A3", "C4", "D#4", "F#4", "A4",
         "C5", "D#5", "F#5", "A5", "C6", "D#6", "F#6", "A6", "C7", "D#7", "F#7", "A7", "C8"]
LAYERS = [4, 8, 12, 16]
LOOP_S, XFADE_S, RMS_TARGET = 0.25, 0.08, 0.20


def load(path):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", path, "-ac", "2", "-ar", str(SR), "-af",
                          "aresample=resampler=soxr:precision=28", "-f", "f32le", "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, dtype=np.float32).astype(np.float64).reshape(-1, 2)


def main(src):
    entries, blobs, off = [], [], 0
    for k, name in enumerate(NAMES):
        root = 21 + 3 * k
        secs = min(7.5, max(3.0, 7.5 - (root - 21) * 0.055))
        for li, lay in enumerate(LAYERS):
            x = load(f"{src}/{name}v{lay}.flac")
            mono = np.abs(x).max(axis=1)
            on = int(np.argmax(mono > mono.max() * 0.02))
            x = x[max(0, on - int(0.002 * SR)):]                    # from the hammer (2 ms before)
            n = min(int(secs * SR), len(x))
            x = x[:n].copy()
            x *= RMS_TARGET / np.sqrt(np.mean(x[:int(0.3 * SR)] ** 2))   # levelled on the first 0.3 s
            pk = np.abs(x).max()
            if pk > 0.95: x *= 0.95 / pk
            lp, xf = n - int(LOOP_S * SR), int(XFADE_S * SR)        # the loop, its end crossfaded into its lead-in
            w = np.linspace(0.0, 1.0, xf)[:, None]
            x[n - xf:] = x[n - xf:] * (1.0 - w) + x[lp - xf:lp] * w
            blobs.append(np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2"))
            entries.append(struct.pack("<BBBBIII", root, li, 0, 0, off, n, lp))
            off += n
        print(f"{name}: {secs:.2f} s x {len(LAYERS)}")
    def sound(path, root, kind, secs, peak):          # a one-shot, at a set peak, faded out at its end
        nonlocal off
        x = load(path)
        n = min(len(x), int(secs * SR))
        x = x[:n].copy()
        x *= peak / max(1e-9, np.abs(x).max())
        f = min(n // 4, int(0.05 * SR))
        x[n - f:] *= np.linspace(1.0, 0.0, f)[:, None]
        blobs.append(np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2"))
        entries.append(struct.pack("<BBBBIII", root, 0, kind, 0, off, n, n - 1))
        off += n
    for k in range(len(NAMES)):
        root = 21 + 3 * k
        sound(f"{src}/rel{root - 20}.flac", root, 1, 1.0, 0.25)
    sound(f"{src}/pedalD1.flac", 60, 2, 1.5, 0.3)
    sound(f"{src}/pedalU1.flac", 60, 3, 0.7, 0.3)
    open("res/piano.idx", "wb").write(struct.pack("<4sIII", b"PNO2", len(entries), SR, 2) + b"".join(entries))
    pcm = np.concatenate(blobs).tobytes()
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "s16le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-compression_level", "12", "res/piano.flac"], input=pcm, check=True)
    print(f"{len(entries)} samples, {off / SR:.0f} s, {len(pcm) / 1e6:.0f} MB in memory")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "Samples")
