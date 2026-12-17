#!/usr/bin/env python3
"""Penombre - Voices: vocal-tract area functions fitted to published vowel formants.

The engine's vocal tract is a Kelly-Lochbaum tube (one sample of delay per section and per direction, section length
c / fs). Such a digital tube is EXACTLY a cascade of cylinders of length c/fs, so its transfer function is computed
here in the frequency domain with chain (ABCD) matrices, with the same losses and lip radiation as the C++ code
(core/src/engines/voices/VoicesTract.cpp). This script:

  1. defines, for each vowel, a prototype area function (cm^2 versus distance from the glottis, cm) following the
     articulatory descriptions of the MRI studies (Fant 1960; Story, Titze & Hoffman 1996; Story 2008): place and
     degree of the tongue constriction, pharynx width, lip opening and rounding (the published tables themselves could
     not be downloaded when this engine was written: see docs/voices/README.md);
  2. fits, for adult men, adult women and children, the log-areas at 15 control points so that F1-F3 (and loosely F4)
     of the tube match the measured formants (Hillenbrand et al. 1995; Peterson & Barney 1952 for /u/; French /y/), with a
     penalty that keeps the shape close to the prototype and smooth;
  3. writes core/src/engines/voices/VoicesAreas.inc (64-point log-area tables) and docs/voices/areas_fit.csv.

Run from the repository root:  python3 tests/engines/voices/fit_areas.py  (about a minute)
"""
import csv
import math
import sys

import numpy as np
from scipy.optimize import least_squares

C = 35000.0          # speed of sound in the warm, humid vocal tract (cm/s), as in Story (2008)
FS_FIT = 96000.0     # tract rate of the "fine" tract (High quality)
NDENSE = 64          # points of the stored tables (normalised length 0..1, glottis -> lips)
SUB = 4              # sub-points per section when a table is sampled into N sections (geometric mean)

# ---------------------------------------------------------------------------------------------------------------
# Losses (identical to the C++ tract): per section and per traversal, mu = exp(-pi * B(A) / fs) with
# B(A) = B0 * sqrt(Aref / A) clamped to [0.6 B0, 3 B0]  (viscous + wall losses grow as the duct narrows).
B0 = 22.0
AREF = 3.0


def section_mu(A, fs):
    b = B0 * np.sqrt(AREF / np.maximum(A, 1e-4))
    b = np.clip(b, 0.6 * B0, 3.0 * B0)
    return np.exp(-math.pi * b / fs)


def lip_pole(A_end, fs):
    """One-pole low-pass of the lip (or nostril) reflection: r(z) = -(1-a)/(1-a z^-1), fc = c / (2 pi radius)."""
    radius = math.sqrt(max(A_end, 0.05) / math.pi)
    fc = C / (2.0 * math.pi * radius)
    fc = min(fc, 0.45 * fs)
    return math.exp(-2.0 * math.pi * fc / fs)


def tube_response(areas, fs, freqs, rg=1.0):
    """U_lips / U_glottis of the digital tube (closed-glottis reflection rg), complex, for each frequency."""
    areas = np.asarray(areas, dtype=float)
    w = 2.0 * math.pi * freqs / fs
    mu = section_mu(areas, fs)
    # chain from the lips back to the glottis
    a_l = lip_pole(areas[-1], fs)
    z1 = np.exp(-1j * w)
    lp = (1.0 - a_l) / (1.0 - a_l * z1)
    r = -lp
    Z = 1.0 / areas
    Zr = Z[-1] * (1.0 + r) / (1.0 - r)
    # [p; U] at the lip end: p = Zr U, U = 1
    p = Zr.copy()
    U = np.ones_like(p)
    for i in range(len(areas) - 1, -1, -1):
        g = 1j * w - math.log(mu[i])
        ch, sh = np.cosh(g), np.sinh(g)
        p, U = ch * p + Z[i] * sh * U, sh * p / Z[i] + ch * U
    # glottis: source flow Us with reflection rg -> Zg = Z0 (1 + rg) / (1 - rg)
    if rg >= 0.9999:
        Us = U
    else:
        Zg = Z[0] * (1.0 + rg) / (1.0 - rg)
        Us = U + p / Zg
    return 1.0 / Us


def peaks(freqs, mag, fmax=5200.0, nmax=5):
    """Local maxima of log|H| refined by parabolic interpolation."""
    lm = np.log(np.maximum(mag, 1e-12))
    out = []
    for i in range(1, len(freqs) - 1):
        if freqs[i] > fmax:
            break
        if lm[i] > lm[i - 1] and lm[i] >= lm[i + 1]:
            d = (lm[i - 1] - lm[i + 1]) / (2.0 * (lm[i - 1] - 2.0 * lm[i] + lm[i + 1]) + 1e-30)
            out.append(freqs[i] + d * (freqs[1] - freqs[0]))
            if len(out) >= nmax:
                break
    return out


FREQS = np.arange(60.0, 5600.0, 4.0)


def formants(areas, fs=FS_FIT):
    h = tube_response(areas, fs, FREQS)
    return peaks(FREQS, np.abs(h))


# ---------------------------------------------------------------------------------------------------------------
# Tables <-> sections (same arithmetic as VoicesTract.cpp: sampleArea())
def dense_from_ctrl(ux, logA):
    u = np.linspace(0.0, 1.0, NDENSE)
    return np.interp(u, ux, logA)


def sections_from_dense(dense, N):
    u = np.linspace(0.0, 1.0, NDENSE)
    acc = np.zeros(N)
    for s in range(SUB):
        us = (np.arange(N) + (s + 0.5) / SUB) / N
        acc += np.interp(us, u, dense)
    return np.exp(acc / SUB)


def n_sections(length_cm, fs):
    return max(8, int(round(length_cm * fs / C)))


# ---------------------------------------------------------------------------------------------------------------
# Targets: F1 F2 F3 (Hz). Hillenbrand, Getty, Clark & Wheeler (1995), J. Acoust. Soc. Am. 97(5), table V (men, women,
# children 10-12 years) for /a/ (hod), /e/ (hayed), /i/ (heed), /o/ (hoed); Peterson & Barney (1952), J. Acoust. Soc.
# Am. 24(2), table II for /u/ (a back, rounded "oo": the fronted /u/ of Hillenbrand's speakers is not the sung "ou");
# French /y/: approximate means for French speakers (men F1 300, F2 1800, F3 2150; Calliope 1989, Gendrot &
# Adda-Decker 2005), women and children scaled like /i/.
VOWELS = ["A", "E", "I", "O", "Ou", "U"]
TARGETS = {
    "men": {"A": (768, 1333, 2522), "E": (476, 2089, 2691), "I": (342, 2322, 3000), "O": (497, 910, 2459),
            "Ou": (300, 870, 2240), "U": (300, 1800, 2150)},
    "women": {"A": (936, 1551, 2815), "E": (536, 2530, 3047), "I": (437, 2761, 3372), "O": (555, 1035, 2828),
              "Ou": (370, 950, 2670), "U": (380, 2100, 2450)},
    "children": {"A": (1002, 1688, 2950), "E": (564, 2656, 3323), "I": (452, 3081, 3702), "O": (597, 1137, 2987),
                 "Ou": (430, 1170, 3260), "U": (420, 2350, 2800)},
}
F4_SOFT = {"men": 3450.0, "women": 4100.0, "children": 4400.0}
# total length (cm) of each class, glottis to the end of the lip zone (the last ~1 cm is either the protruded lip tube
# of a rounded vowel or the open flare of a spread one, so the tube keeps one length for every vowel)
LENGTH = {"men": 17.8, "women": 15.1, "children": 13.9}

# prototypes for men: (x cm from the glottis, area cm^2); x is rescaled to the class length
PROTO_MEN = {
    "A": [(0, .5), (1, .6), (2, .8), (3.5, .6), (5, .45), (6.5, .6), (8, 1.2), (9.5, 2.4), (11, 3.8), (12.5, 5.0),
          (14, 5.6), (15.5, 5.2), (16.8, 4.5), (17.8, 6.5)],
    "E": [(0, .5), (1, .7), (2, 1.3), (3.5, 2.8), (5, 4.2), (6.5, 4.8), (8, 4.8), (9.5, 4.2), (11, 3.0), (12.5, 1.6),
          (13.5, 1.0), (14.5, .9), (15.5, 1.3), (16.8, 2.5), (17.8, 5.0)],
    "I": [(0, .5), (1, .7), (2, 1.5), (3.5, 3.5), (5, 5.5), (6.5, 6.5), (8, 6.5), (9.5, 5.5), (11, 3.5), (12.5, 1.2),
          (13.5, .4), (14.5, .3), (15.5, .6), (16.8, 1.4), (17.8, 4.0)],
    "O": [(0, .5), (1, .7), (2, 1.2), (3.5, 1.6), (5, 1.6), (6.5, 1.5), (8, 1.0), (9.5, .8), (11, 1.6), (12.5, 3.5),
          (14, 4.5), (15.5, 3.5), (16.8, 1.5), (17.8, .9)],
    "Ou": [(0, .5), (1, .8), (2, 1.8), (3.5, 3.2), (5, 4.0), (6.5, 4.0), (8, 3.0), (9.5, 1.2), (10.5, .5), (11.5, .5),
           (12.5, 1.4), (14, 3.0), (15.5, 2.4), (16.8, .6), (17.8, .3)],
    "U": [(0, .5), (1, .7), (2, 1.5), (3.5, 3.3), (5, 5.0), (6.5, 6.0), (8, 6.0), (9.5, 5.0), (11, 3.2), (12.5, 1.3),
          (13.5, .6), (14.5, .6), (15.5, 1.4), (16.8, .8), (17.8, .35)],
}
UX = np.array([0, .05, .1, .16, .23, .3, .37, .44, .51, .58, .65, .72, .78, .84, .9, .945, 1.0])


def proto_logA(cls, v):
    pts = PROTO_MEN[v]
    xs = np.array([p[0] for p in pts]) / 17.8
    As = np.array([p[1] for p in pts])
    if cls == "women":   # smaller cross-sections, relatively shorter pharynx (Fitch & Giedd 1999)
        As = As * 0.78
        xs = warp(xs, 0.92)
    elif cls == "children":
        As = As * 0.62
        xs = warp(xs, 0.85)
    return np.interp(UX, xs, np.log(As))


def warp(xs, k):
    """Non-uniform scaling: the pharynx (first ~45 %) shrinks relative to the mouth by k."""
    y = np.where(xs < 0.45, xs * k, 0.45 * k + (xs - 0.45) * (1.0 - 0.45 * k) / 0.55)
    return y


def fit(cls, v, verbose=True):
    L = LENGTH[cls]
    N = n_sections(L, FS_FIT)
    tgt = np.array(TARGETS[cls][v], dtype=float)
    p0 = proto_logA(cls, v)

    # fitted jointly at the fine tract rate (96 kHz) and at the coarse ones (44.1 / 48 kHz: choirs, Eco)
    rates = [(FS_FIT, 3.0), (48000.0, 2.6), (44100.0, 2.4), (88200.0, 1.0)]

    def resid(x):
        dense = dense_from_ctrl(UX, x)
        r = []
        for fs, wgt in rates:
            f = formants(sections_from_dense(dense, n_sections(L, fs)), fs)
            for k in range(3):
                r.append(wgt * math.log(f[k] / tgt[k]) if k < len(f) else wgt)
            if fs == FS_FIT:
                r.append(0.6 * math.log(f[3] / F4_SOFT[cls]) if len(f) > 3 else 1.0)
        r.extend(0.12 * (x - p0))
        r.extend(0.2 * np.diff(x, 2))
        # keep areas within physiological limits (0.15 .. 9 cm^2 adult)
        amax = {"men": 9.0, "women": 7.0, "children": 5.5}[cls]
        r.extend(2.0 * np.maximum(0.0, x - math.log(amax)))
        r.extend(2.0 * np.maximum(0.0, math.log(0.12) - x))
        return np.array(r)

    sol = least_squares(resid, p0, diff_step=0.02, max_nfev=400)
    x = sol.x
    A = sections_from_dense(dense_from_ctrl(UX, x), N)
    f = formants(A)
    if verbose:
        err = [100.0 * (f[k] / tgt[k] - 1.0) for k in range(3)]
        print(f"  {cls:9s} {v:3s} N={N:2d}  F = {f[0]:6.0f} {f[1]:6.0f} {f[2]:6.0f} {f[3] if len(f) > 3 else 0:6.0f}"
              f"   target {tgt[0]:5.0f} {tgt[1]:5.0f} {tgt[2]:5.0f}   err % {err[0]:+5.1f} {err[1]:+5.1f} {err[2]:+5.1f}")
    return x


def main():
    out = {}
    rows = []
    for cls in ["men", "women", "children"]:
        for v in VOWELS:
            x = fit(cls, v)
            out[(cls, v)] = dense_from_ctrl(UX, x)
    # checks at the other tract rates (coarse tract of the choirs, hosts 44.1 .. 192 kHz)
    print("\nChecks at other tract rates (worst |error| % over F1-F3):")
    for cls in ["men", "women", "children"]:
        for fs in [44100.0, 48000.0, 88200.0, 96000.0]:
            worst = 0.0
            for v in VOWELS:
                N = n_sections(LENGTH[cls], fs)
                f = formants(sections_from_dense(out[(cls, v)], N), fs)
                tgt = TARGETS[cls][v]
                for k in range(3):
                    worst = max(worst, abs(100.0 * (f[k] / tgt[k] - 1.0)))
                rows.append([cls, v, int(fs), N] + [round(f[k]) for k in range(4)] + list(tgt))
            print(f"  {cls:9s} fs {fs:7.0f}  worst {worst:5.1f} %")
    with open("docs/voices/areas_fit.csv", "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["classe", "voyelle", "fs_tract", "N", "F1", "F2", "F3", "F4", "cible_F1", "cible_F2", "cible_F3"])
        w.writerows(rows)
    with open("core/src/engines/voices/VoicesAreas.inc", "w") as fh:
        fh.write("// Generated by tests/engines/voices/fit_areas.py - do not edit by hand.\n")
        fh.write("// Natural log of the area (cm^2), 64 points from the glottis (0) to the lips (1), per class and vowel.\n")
        fh.write("// Classes: men, women, children. Vowels: A E I O Ou U.\n")
        for cls in ["men", "women", "children"]:
            fh.write(f"// {cls}: total length {LENGTH[cls]} cm\n")
            for v in VOWELS:
                d = out[(cls, v)]
                fh.write("{" + ", ".join(f"{x:.4f}f" for x in d) + "},\n")
    print("wrote core/src/engines/voices/VoicesAreas.inc and docs/voices/areas_fit.csv")


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "proto":
        for cls in ["men"]:
            for v in VOWELS:
                N = n_sections(LENGTH[cls], FS_FIT)
                A = sections_from_dense(dense_from_ctrl(UX, proto_logA(cls, v)), N)
                print(v, [round(x) for x in formants(A)], TARGETS[cls][v])
    else:
        main()
