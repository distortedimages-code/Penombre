#!/usr/bin/env python3
"""Pénombre — builds the impulse responses shipped with the instrument (assets/ir/*.flac).

Reproducible: every source is downloaded from its original publisher (whole files, or single members of
large zip archives through HTTP range requests), checked against a SHA-256, then processed the same way:

  spaces : channel selection / B-format decoding to a stereo pair of virtual supercardioids (+-60 deg),
           resampling to 48 kHz, onset trim (0.5 ms kept before the direct sound), end of the IR at the
           measurement noise floor, faster decay where the natural tail is longer than the cap (gain envelope
           exp(-k t) after the first 80 ms), cap (5 s), half-cosine fade-out, 20 Hz high-pass.
  bodies : force -> near-field pressure transfer functions (Tikhonov deconvolution by the impact hammer)
           or measured complex accelerances turned into impulse responses, 300 ms, faded.
  all    : pink-noise loudness gain (pink noise in = same RMS out) stored in the generated C++ table,
           files peak-normalised to -0.3 dBFS, TPDF dither, 16-bit stereo FLAC (ffmpeg).

Outputs: assets/ir/*.flac, assets/ir/LICENCES.md, assets/ir/manifest.json and the C++ table
core/src/fx/ImpulseLibrary.h (file names, French display names, gains) — the single source of truth for
the engine, the web page and the plugin.

Usage: python3 tools/ir/prepare.py [--cache DIR]      (needs numpy, scipy, curl and ffmpeg)
"""
import argparse
import hashlib
import json
import math
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from fractions import Fraction

import numpy as np
import scipy.io
import scipy.io.wavfile
import scipy.signal

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "assets", "ir")
HEADER = os.path.join(ROOT, "core", "src", "fx", "ImpulseLibrary.h")
SR = 48000

OPENAIR = "https://webfiles.york.ac.uk/OPENAIR/IRs/"
AIR_ZIP = "https://www.iks.rwth-aachen.de/fileadmin/user_upload/downloads/forschung/tools-downloads/air_database_release_1_4.zip"
DETMOLD_ZIP = "https://zenodo.org/api/records/4116247/files/DetmoldSRIR_v01.zip/content"
SAUNA_ZIP = "https://zenodo.org/api/records/14851522/files/1s_IRs_02_2025.zip/content"
UKE_ZIP = "https://zenodo.org/api/records/24480321/files/zenodo_deposit_v5.zip/content"

# ------------------------------------------------------------------------------------------------ sources
SOURCES = {
    "hamilton": dict(url=OPENAIR + "hamilton-mausoleum/stereo/hm2_000_ortf_48k.wav",
                     sha="395dc0ba9003aeaaa52a66f425c5d0316748805ab9fc1af4f9936503f1e22a92"),
    "minster": dict(url=OPENAIR + "york-minster/stereo/minster1_000_ortf_48k.wav",
                    sha="2fbf0285a8d4bb083b32d052d2e0359e1bc59cc426ec93098ad4e322862afb63"),
    "r1": dict(url=OPENAIR + "r1-nuclear-reactor-hall/stereo/r1_ortf-48k.wav",
               sha="77a39d4ee15ee336624d078962045775005e9a488c8453e9f5fa4656a3467e2d"),
    "jacklyons": dict(url=OPENAIR + "jack-lyons-concert-hall-university-york/b-format/rir_jack_lyons_lp1_96k.wav",
                      sha="dd4b4b45a7466787fca4076e361b206334f1731c029254494b5254c2847750aa"),
    "creswell": dict(url=OPENAIR + "creswell-crags/b-format/1_r_rhcbottom_s_rhc_bottom.wav",
                     sha="e0cb5f1f278b0cc00fac1c5abb3d43987012d09d4a5f922648a5530893d340fe"),
    "tunnel": dict(url=OPENAIR + "innocent-railway-tunnel/b-format/middle_tunnel_1way_bformat.wav",
                   sha="6b52c21ce55fe2cd8785ff73e4d9fb744f4fd36166b71c1c4081eeeaee0be774"),
    "slinky": dict(url=OPENAIR + "slinky-ir/mono/slinky_ir.wav",
                   sha="cad790a7e990d789623af4573c668cdf21f6c9099a2b1636747d5a08c30895c8"),
    "aula_l": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_aula_carolina_0_1_3_90_3.mat",
                   sha="4594a51a56554a08966b0081ef48feef8c47f246f3732cff29925b9e5f7f0e90"),
    "aula_r": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_aula_carolina_1_1_3_90_3.mat",
                   sha="df810543a76643e034641f03ed05c2c8140e78f75485d8bcb80d35199cb9f35f"),
    "stair_l": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_stairway_0_1_1_90.mat",
                    sha="3a355bfe630c9f0db8138dd7f05ac10b308be9a0b7c9752f1971345b4d5ab5b3"),
    "stair_r": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_stairway_1_1_1_90.mat",
                    sha="d11882354d289825e38c53d07c1c9fe07d90f43a959339eba80ef3db9e10c136"),
    "lecture_l": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_lecture_0_0_3.mat",
                      sha="9fcf6f35dcbed23255166296b799a10a985af9a64ab668a2f8341ef99cb8b817"),
    "lecture_r": dict(zip=AIR_ZIP, member="AIR_1_4/air_binaural_lecture_1_0_3.mat",
                      sha="d393c26de4986d89805a0dc698e96bde993f335a40e82cc48b6971189377e186"),
    "air_licence": dict(zip=AIR_ZIP, member="AIR_1_4/license.txt", sha=None),
    "brahmssaal": dict(zip=DETMOLD_ZIP, member="SetA_SingleSources/Data/Brahmssaal/DummyHead/C1S1R4.wav",
                       sha="77cac202206fd15c316f04ab2b8ec68b26145cc1c1b4df9feab1d759b648b910"),
    "sauna": dict(zip=SAUNA_ZIP, member="1s_IRs_02_2025/IR_Sauna_test_meas_2023_03_30T12_55_01_0300.wav",
                  sha="366104e1816e4d427a65be34108c8c0e319d7f0a39b94b408c1cd4f62dfc0c01"),
    "guitars": dict(url="https://zenodo.org/api/records/4604577/files/qualified_selected_impulses.mat/content",
                    sha="8a016fab0b3f086a49b2e740c2588fc61938fd09251aab5314413ea4bab72fb6"),
    "uke_radiativity": dict(zip=UKE_ZIP, member="zenodo_deposit/data/instrument_radiativity_hybrid_xz.txt",
                            sha="e337424cf6080010245fa531e0727a5da73d3a3a6f28a974e556123e54060532"),
    "rabab": dict(url="https://zenodo.org/api/records/10079910/files/"
                      "Bridge_admittance_rabab_IWK_2020_Force_ACC_Bridge_average.via/content",
                  sha="978bbe75d77f9d93e58a0f1b85862da9bdf2e6329073e6a8f458a2edeb549b9a"),
}


# ------------------------------------------------------------------------------------------------ download
def curl(url, rng=None):
    args = ["curl", "-sS", "-L", "--fail", "-m", "900"]
    if rng:
        args += ["-r", rng]
    r = subprocess.run(args + [url], capture_output=True)
    if r.returncode != 0:
        raise RuntimeError(f"download failed: {url}: {r.stderr.decode(errors='replace')}")
    return r.stdout


def remote_zip_member(url, member):
    """Extracts one member of a remote zip with HTTP range requests (central directory, then the member)."""
    head = subprocess.run(["curl", "-sSIL", "-m", "60", url], capture_output=True).stdout.decode("latin1")
    total = None
    for line in head.splitlines():
        if line.lower().startswith("content-length:"):
            total = int(line.split(":")[1])
    tail = curl(url, f"{max(0, total - 70000)}-{total - 1}")
    i = tail.rfind(b"PK\x05\x06")
    cd_size, cd_off = struct.unpack("<II", tail[i + 12:i + 20])
    if cd_off == 0xFFFFFFFF:
        j = tail.rfind(b"PK\x06\x06")
        cd_size, cd_off = struct.unpack("<QQ", tail[j + 40:j + 56])
    cd = curl(url, f"{cd_off}-{cd_off + cd_size - 1}")
    p = 0
    while cd[p:p + 4] == b"PK\x01\x02":
        method, _crc, csize, usize, nlen, elen, clen = struct.unpack("<H4xIIIHHH", cd[p + 10:p + 34])
        off = struct.unpack("<I", cd[p + 42:p + 46])[0]
        name = cd[p + 46:p + 46 + nlen].decode("utf-8", "replace")
        extra = cd[p + 46 + nlen:p + 46 + nlen + elen]
        q = 0
        while q + 4 <= len(extra):
            hid, hlen = struct.unpack("<HH", extra[q:q + 4])
            if hid == 1:
                vals, k = extra[q + 4:q + 4 + hlen], 0
                if usize == 0xFFFFFFFF:
                    usize = struct.unpack("<Q", vals[k:k + 8])[0]; k += 8
                if csize == 0xFFFFFFFF:
                    csize = struct.unpack("<Q", vals[k:k + 8])[0]; k += 8
                if off == 0xFFFFFFFF:
                    off = struct.unpack("<Q", vals[k:k + 8])[0]
            q += 4 + hlen
        if name == member:
            lh = curl(url, f"{off}-{off + 29}")
            n2, e2 = struct.unpack("<HH", lh[26:30])
            start = off + 30 + n2 + e2
            data = curl(url, f"{start}-{start + csize - 1}")
            return zlib.decompress(data, -15) if method == 8 else data
        p += 46 + nlen + elen + clen
    raise RuntimeError(f"{member} not found in {url}")


def fetch(key, cache):
    s = SOURCES[key]
    path = os.path.join(cache, key)
    if not os.path.exists(path):
        print(f"  downloading {key}")
        data = remote_zip_member(s["zip"], s["member"]) if "zip" in s else curl(s["url"])
        with open(path, "wb") as f:
            f.write(data)
    if s["sha"]:
        with open(path, "rb") as f:
            h = hashlib.sha256(f.read()).hexdigest()
        if h != s["sha"]:
            raise RuntimeError(f"checksum mismatch for {key}: {h}")
    return path


# ------------------------------------------------------------------------------------------------ loaders
def read_wav(path):
    sr, x = scipy.io.wavfile.read(path)
    if x.dtype.kind in "iu":
        x = x.astype(np.float64) / float(np.iinfo(x.dtype).max)
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 1:
        x = x[:, None]
    return float(sr), x


def read_air(path):
    m = scipy.io.loadmat(path)
    return float(np.squeeze(m["air_info"]["fs"][0][0])), np.squeeze(m["h_air"]).astype(np.float64)


def bformat_to_stereo(x, angle_deg=60.0, p=0.63):
    """FuMa W X Y Z -> two virtual first-order microphones at +-angle (p = 0.63: supercardioids; their
    diffuse-field correlation is about 0.25, so the decoded tail is wide while the front stays centred)."""
    w, X, Y = x[:, 0] * math.sqrt(2.0), x[:, 1], x[:, 2]
    a = math.radians(angle_deg)
    left = (1 - p) * w + p * (X * math.cos(a) + Y * math.sin(a))
    right = (1 - p) * w + p * (X * math.cos(a) - Y * math.sin(a))
    return np.stack([left, right], axis=1)


def resample(x, sr):
    if sr == SR:
        return x
    fr = Fraction(SR, int(round(sr))).limit_denominator(1000)
    return scipy.signal.resample_poly(x, fr.numerator, fr.denominator, axis=0, window=("kaiser", 10.0))


def deconvolve(y, f, eps_rel=3e-3):
    """Force -> response transfer function (Tikhonov-regularised spectral division)."""
    n = 1 << int(math.ceil(math.log2(len(y) * 2)))
    Y, F = np.fft.rfft(y, n), np.fft.rfft(f, n)
    eps = eps_rel * np.max(np.abs(F) ** 2)
    return np.fft.irfft(Y * np.conj(F) / (np.abs(F) ** 2 + eps), n)[: len(y)]


def frf_to_ir(freqs, H, fs, n, f_lo=25.0, f_hi=None):
    """Complex frequency response on any grid -> causal IR of n samples at fs (magnitude interpolated in
    log, unwrapped phase linearly; tapered below f_lo and above f_hi)."""
    f_hi = f_hi or freqs[-1]
    grid = np.arange(n // 2 + 1) * fs / n
    mag = np.exp(np.interp(grid, freqs, np.log(np.abs(H) + 1e-30)))
    ph = np.interp(grid, freqs, np.unwrap(np.angle(H)))
    taper = np.ones_like(grid)
    lo = grid < f_lo
    taper[lo] = 0.5 - 0.5 * np.cos(np.pi * grid[lo] / f_lo)
    hi0 = 0.8 * f_hi
    hi = grid > hi0
    taper[hi] = np.where(grid[hi] < f_hi, 0.5 + 0.5 * np.cos(np.pi * (grid[hi] - hi0) / (f_hi - hi0)), 0.0)
    spec = mag * taper * np.exp(1j * ph)
    spec[0] = 0.0
    return np.fft.irfft(spec, n)


# ------------------------------------------------------------------------------------------------ processing
def edc_db(h):
    e = np.cumsum((h ** 2)[::-1])[::-1]
    return 10 * np.log10(e / max(e[0], 1e-30) + 1e-30)


def t30(h, sr=SR):
    d = edc_db(h)
    i5, i35 = int(np.argmax(d < -5)), int(np.argmax(d < -35))
    if i35 > i5:
        return 2.0 * (i35 - i5) / sr
    i25 = int(np.argmax(d < -25))
    return 3.0 * (i25 - i5) / sr if i25 > i5 else float("nan")


def runtime_bands_t30(x):
    """T30 of the low (< 300 Hz), mid and high (> 3 kHz) bands of the mono sum, with the same filters as
    ImpulseBank::analyse (2nd-order Butterworth) — stored in the C++ table so the engine need not analyse."""
    m = x.mean(axis=1)
    lo = scipy.signal.sosfilt(scipy.signal.butter(2, 300, "low", fs=SR, output="sos"), m)
    mid = scipy.signal.sosfilt(scipy.signal.butter(2, 3000, "low", fs=SR, output="sos"),
                               scipy.signal.sosfilt(scipy.signal.butter(2, 300, "high", fs=SR, output="sos"), m))
    hi = scipy.signal.sosfilt(scipy.signal.butter(2, 3000, "high", fs=SR, output="sos"), m)
    out = []
    for b in (lo, mid, hi):
        d = edc_db(b)
        i5 = int(np.argmax(d < -5))
        t = 0.0
        for span in (30.0, 20.0, 10.0):
            ie = int(np.argmax(d < -5 - span))
            if ie > i5:
                t = (ie - i5) / SR * 60.0 / span
                break
        out.append(round(t, 3))
    return out


def band_t30(h, fc):
    sos = scipy.signal.butter(3, [fc / 1.414, min(fc * 1.414, 0.45 * SR)], btype="band", fs=SR, output="sos")
    return t30(scipy.signal.sosfilt(sos, h))


def trim_onset(x, keep_ms=0.5, thr_db=-40.0):
    a = np.max(np.abs(x), axis=1)
    on = int(np.argmax(a > a.max() * 10 ** (thr_db / 20)))
    keep = int(keep_ms * 1e-3 * SR)
    start = max(0, on - keep)
    y = x[start:].copy()
    k = on - start
    if k > 1:
        y[:k] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(k) / k))[:, None]
    return y


def envelope_db(x, win_ms=20.0):
    p = np.sum(x ** 2, axis=1)
    w = int(win_ms * 1e-3 * SR)
    sm = np.convolve(p, np.ones(w) / w, mode="same")
    return 10 * np.log10(sm + 1e-30)


def decay_slope(env, floor):
    """Decay rate (dB/s, > 0) of the energy envelope, fitted between 10 and 40 dB below its maximum."""
    m = int(np.argmax(env))
    top = env[m]
    a = m + int(np.argmax(env[m:] < top - 10.0))
    lim = max(top - 40.0, floor + 10.0)
    b = a + int(np.argmax(env[a:] < lim))
    if b <= a + SR // 50:
        return None
    t = np.arange(a, b) / SR
    return -np.polyfit(t, env[a:b], 1)[0]


def finish_space(x, cap_s, fade_s=0.4):
    """Trim, end at the noise floor, accelerate decays that would not fit in the cap, cap and fade."""
    x = trim_onset(x)
    env = envelope_db(x)
    n = len(x)
    floor = np.median(env[int(n * 0.9):]) if n > SR // 2 else env.min()
    above = np.nonzero(env > floor + 6.0)[0]
    end = int(above[-1]) if len(above) else n
    cap = int(cap_s * SR)
    slope = decay_slope(env, floor)
    want = 65.0 / (0.9 * cap_s)  # 65 dB of decay before 90 % of the cap
    if slope is not None and slope < want and end > 0.9 * cap:
        t = np.arange(n) / SR
        x = x * (10.0 ** (-(want - slope) * np.maximum(0.0, t - 0.08) / 20.0))[:, None]
    end = min(end, cap, n)
    x = x[:end].copy()
    f = min(int(fade_s * SR), end // 3)
    x[end - f:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]
    sos = scipy.signal.butter(2, 20.0, btype="high", fs=SR, output="sos")
    return scipy.signal.sosfilt(sos, x, axis=0)


def finish_body(x, length_s=0.3):
    x = trim_onset(x, keep_ms=0.25, thr_db=-30.0)
    n = min(len(x), int(length_s * SR))
    x = x[:n].copy()
    f = int(0.4 * n)
    x[n - f:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]
    sos = scipy.signal.butter(2, 30.0, btype="high", fs=SR, output="sos")
    return scipy.signal.sosfilt(sos, x, axis=0)


def pink_gain(x):
    """Gain that makes pink noise come out at the same RMS (average over the channels)."""
    n = 1 << int(math.ceil(math.log2(len(x) * 2)))
    f = np.fft.rfftfreq(n, 1.0 / SR)
    w = np.where(f >= 20.0, 1.0 / np.maximum(f, 1.0), 0.0)
    w /= w.sum()
    e = np.mean([np.sum(np.abs(np.fft.rfft(x[:, c], n)) ** 2 * w) for c in range(x.shape[1])])
    return 1.0 / math.sqrt(e)


# ------------------------------------------------------------------------------------------------ catalogue
OA_PAGE = "https://www.openair.hosted.york.ac.uk/?page_id="
CC_BY = ("CC BY 4.0", "https://creativecommons.org/licenses/by/4.0/")
MIT = ("MIT", "https://opensource.org/licenses/MIT")


def ld_openair_stereo(key):
    def f(c):
        return read_wav(fetch(key, c))
    return f


def ld_openair_bformat(key):
    def f(c):
        sr, x = read_wav(fetch(key, c))
        return sr, bformat_to_stereo(x)
    return f


def ld_air_pair(kl, kr):
    def f(c):
        sr, l = read_air(fetch(kl, c))
        _, r = read_air(fetch(kr, c))
        n = min(len(l), len(r))
        return sr, np.stack([l[:n], r[:n]], axis=1)
    return f


def ld_mono(key):
    def f(c):
        sr, x = read_wav(fetch(key, c))
        return sr, np.repeat(x[:, :1], 2, axis=1)
    return f


def ld_guitar(number, position=1):
    """Archive Mores 2021: hammer (ch 1) at the bridge centre, near-field mics treble (ch 5) / bass (ch 6)."""
    def f(c):
        q = scipy.io.loadmat(fetch("guitars", c))["qualified_selected_impulses"]
        seg = q[number - 1, position * 48000:(position + 1) * 48000, :].astype(np.float64)
        ham = seg[:, 0]
        return 48000.0, np.stack([deconvolve(seg[:, 4], ham), deconvolve(seg[:, 5], ham)], axis=1)
    return f


def minimum_phase(mag):
    """Minimum-phase impulse response for an rfft magnitude grid (real cepstrum, folded)."""
    n = 2 * (len(mag) - 1)
    cep = np.fft.irfft(np.log(np.maximum(mag, 1e-9 * mag.max())), n)
    w = np.zeros(n)
    w[0], w[1:n // 2], w[n // 2] = 1.0, 2.0, 1.0
    return np.fft.irfft(np.exp(np.fft.rfft(cep * w)), n)


def ld_uke_radiativity(key, angles=(3, 5)):
    """Radiativity |p/F| (Pa/N, 1 Hz steps up to 20 kHz) at two angles of the semicircle around the front
    (67.5 and 112.5 degrees) -> minimum-phase impulse responses."""
    def f(c):
        rows = np.loadtxt(fetch(key, c), skiprows=1)
        fr = rows[:, 0]
        out = []
        for a in angles:
            grid = np.arange(SR // 2 + 1, dtype=np.float64)
            mag = np.interp(grid, fr, rows[:, 1 + a], left=0.0, right=0.0)
            taper = np.clip((grid - 40.0) / 60.0, 0.0, 1.0) * np.clip((19000.0 - grid) / 3000.0, 0.0, 1.0)
            out.append(minimum_phase(np.maximum(mag * taper, 1e-6 * mag.max())))
        return float(SR), np.stack(out, axis=1)
    return f


def ld_rabab(c):
    """VIAS export: 7200 log-spaced lines, frequency / magnitude / phase / re / im (accelerance)."""
    with open(fetch("rabab", c), encoding="latin1") as fh:
        lines = fh.read().splitlines()
    rows = np.array([[float(v) for v in l.split()] for l in lines[8:] if l.strip()])
    H = rows[:, 3] + 1j * rows[:, 4]
    h = frf_to_ir(rows[:, 0], H, SR, SR, f_lo=40.0, f_hi=15000.0)
    return float(SR), np.repeat(h[:, None], 2, axis=1)


def openair(page, space, authors, attribution):
    return dict(collection="OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)",
                page=OA_PAGE + str(page), title=space, authors=authors, licence=CC_BY,
                attribution=attribution)


AIR_META = dict(collection="Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)",
                page="https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/",
                authors="Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant, Peter Vary",
                licence=MIT,
                attribution="Copyright (c) 2011 RWTH Aachen University, Institute of Communication Systems "
                            "and Data Processing (IND), Marco Jeub — MIT License (full text below).")

GUITAR_META = dict(collection="Archive for the acoustical documentation of classical Spanish guitars, flamenco "
                              "guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)",
                   page="https://zenodo.org/records/4604577", authors="Robert Mores (HAW Hamburg)", licence=CC_BY,
                   attribution="Robert Mores, Archive for the acoustical documentation of classical Spanish "
                               "guitars..., Zenodo, 2021, doi:10.5281/zenodo.4604577, CC BY 4.0.")
UKE_META = dict(collection="Data and code for: Vibroacoustic reproducibility of 3D-printed PLA+ and wood "
                           "soundboards for ukuleles (Zenodo 10.5281/zenodo.24480321)",
                page="https://zenodo.org/records/24480321",
                authors="Sebastián Labraña, Ayelen Gajardo, Víctor Correa, Carolina Espinoza (LAÚD, Universidad de Chile)",
                licence=CC_BY,
                attribution="Labraña, Gajardo, Correa, Espinoza, Vibroacoustic reproducibility of 3D-printed PLA+ "
                            "and wood soundboards for ukuleles — data, Zenodo, 2026, doi:10.5281/zenodo.24480321, CC BY 4.0.")

CATALOGUE = [
    # ---------------------------------------------------------------- spaces (order = "Espace" choices)
    dict(id="sauna", name="Sauna", kind=0, load=lambda c: read_wav(fetch("sauna", c)), cap=1.0,
         desc="Finnish sauna lined with wood, Aalto University (Espoo): near and far microphones as left and right, "
              "first measurement of the session.",
         meta=dict(collection="Dataset of sauna impulse responses (Zenodo 10.5281/zenodo.14851522)",
                   page="https://zenodo.org/records/14851522",
                   authors="Karolina Prawda, Arttu Pitkänen, Sebastian J. Schlecht (Aalto University)",
                   licence=CC_BY,
                   attribution="K. Prawda, A. Pitkänen, S. J. Schlecht, Dataset of sauna impulse responses, Zenodo, "
                               "2024/2025, doi:10.5281/zenodo.14851522, CC BY 4.0.")),
    dict(id="escalier", name="Escalier", kind=0, load=ld_air_pair("stair_l", "stair_r"), cap=2.0,
         desc="Stairwell, RWTH Aachen, binaural (dummy head), position 1, azimuth 90 degrees.", meta=AIR_META),
    dict(id="classe", name="Salle de classe", kind=0, load=ld_air_pair("lecture_l", "lecture_r"), cap=2.0,
         desc="Lecture room with parquet floor and wooden tables (10.8 x 10.9 x 3.15 m), RWTH Aachen, two omni "
              "microphones 17 cm apart.", meta=AIR_META),
    dict(id="salon", name="Salon de musique", kind=0, load=ld_openair_stereo("brahmssaal"), cap=3.0,
         desc="Brahmssaal, chamber music hall (about 100 seats) of the Detmold University of Music, dummy head, "
              "row 6.",
         meta=dict(collection="Open Database of Spatial Room Impulse Responses at Detmold University of Music "
                              "(Zenodo 10.5281/zenodo.4116247)",
                   page="https://zenodo.org/records/4116247",
                   authors="Sebastià V. Amengual Garí, Banu Sahin, Dusty Eddy, Malte Kob",
                   licence=CC_BY,
                   attribution="S. V. Amengual Garí, B. Sahin, D. Eddy, M. Kob, Open Database of Spatial Room "
                               "Impulse Responses at Detmold University of Music, AES 149th Convention, 2020; "
                               "Zenodo doi:10.5281/zenodo.4116247, CC BY 4.0.")),
    dict(id="grotte", name="Grotte", kind=0, load=ld_openair_bformat("creswell"), cap=3.0,
         desc="Robin Hood's Cave, Creswell Crags (limestone gorge, Derbyshire / Nottinghamshire), inside the cave, "
              "B-format decoded to two virtual supercardioids.",
         meta=openair(441, "Creswell Crags", "Francis Stevens, Joe Rees-Jones",
                      "www.openairlib.net — Audiolab, University of York — Francis Stevens, Joe Rees-Jones")),
    dict(id="tunnel", name="Tunnel", kind=0, load=ld_openair_bformat("tunnel"), cap=4.0,
         desc="Innocent Railway Tunnel, Edinburgh (517 m, 1831), middle of the tunnel, B-format decoded to two "
              "virtual supercardioids.",
         meta=openair(525, "Innocent Railway Tunnel", "Audiolab, University of York",
                      "www.openairlib.net — Audiolab, University of York")),
    dict(id="concert", name="Salle de concert", kind=0, load=ld_openair_bformat("jacklyons"), cap=3.5,
         desc="Jack Lyons Concert Hall, University of York, listener position 1, B-format decoded to two virtual "
              "supercardioids.",
         meta=openair(571, "Jack Lyons Concert Hall", "Audiolab, University of York",
                      "www.openairlib.net — Audiolab, University of York")),
    dict(id="chapelle", name="Chapelle", kind=0, load=ld_air_pair("aula_l", "aula_r"), cap=5.0,
         desc="Aula Carolina, Aachen (former church, 570 m2, high ceiling), binaural (dummy head), position 3.",
         meta=AIR_META),
    dict(id="reacteur", name="Hall du réacteur", kind=0, load=ld_openair_stereo("r1"), cap=5.0,
         desc="R1 nuclear reactor hall, KTH Stockholm (concrete hall 25 m underground), ORTF pair.",
         meta=openair(626, "R1 Nuclear Reactor Hall", "Dr. Damian T. Murphy",
                      "www.openairlib.net — Audiolab, University of York — Dr. Damian T. Murphy")),
    dict(id="cathedrale", name="Cathédrale", kind=0, load=ld_openair_stereo("minster"), cap=5.0,
         desc="York Minster (gothic cathedral), ORTF pair; the 7.5 s tail is shortened to 5 s.",
         meta=openair(797, "York Minster", "Audiolab, University of York",
                      "www.openairlib.net — Audiolab, University of York")),
    dict(id="mausolee", name="Mausolée", kind=0, load=ld_openair_stereo("hamilton"), cap=5.0,
         desc="Hamilton Mausoleum, Scotland (stone, octagonal dome, one of the longest reverberations of any "
              "building), ORTF pair; the 14 s tail is shortened to 5 s.",
         meta=openair(502, "Hamilton Mausoleum", "Dr. Damian T. Murphy",
                      "www.openairlib.net — Audiolab, University of York — Dr. Damian T. Murphy")),
    dict(id="ressort", name="Ressort", kind=0, load=ld_mono("slinky"), cap=4.0,
         desc="A stretched Slinky toy spring (mono, dispersive 'spring reverb' chirps); low-frequency tail shortened.",
         meta=openair(652, "Slinky IR", "Audiolab, University of York",
                      "www.openairlib.net — Audiolab, University of York")),
    # ---------------------------------------------------------------- bodies (order = "Corps" choices)
    dict(id="guitare_torres", name="Guitare Torres", kind=1, load=ld_guitar(47), length=0.3,
         desc="Antonio de Torres guitar, Sevilla 1859 (Museu de la Música de Barcelona, inv. 626): impact at the "
              "bridge centre -> near-field microphones treble / bass side, deconvolved by the hammer force.",
         meta=GUITAR_META),
    dict(id="guitare_carton", name="Guitare carton", kind=1, load=ld_guitar(51), length=0.3,
         desc="Antonio de Torres guitar with papier-mache back and sides, Sevilla 1862 (Museu de la Música de "
              "Barcelona, inv. 625), built to show that the soundboard makes the sound; same method.",
         meta=GUITAR_META),
    dict(id="guitare_romantique", name="Guitare romantique", kind=1, load=ld_guitar(54), length=0.3,
         desc="Josef Pagés romantic guitar, Cádiz 1806 (Museu de la Música de Barcelona, inv. 452), same method.",
         meta=GUITAR_META),
    dict(id="guitare_flamenca", name="Guitare flamenca", kind=1, load=ld_guitar(20), length=0.3,
         desc="Faustino Conde flamenca negra, Madrid 1964, same method.", meta=GUITAR_META),
    dict(id="ukulele", name="Ukulélé", kind=1, load=ld_uke_radiativity("uke_radiativity"), length=0.25,
         desc="Complete ukulele with an Engelmann spruce soundboard (control instrument 'hybrid'): measured "
              "radiativity |p/F| at 0.6 m, 67.5 and 112.5 degrees, turned into minimum-phase impulse responses.",
         meta=UKE_META),
    dict(id="rabab", name="Rabâb", kind=1, load=ld_rabab, length=0.3,
         desc="Moroccan rabāb (walnut body, goatskin top, Fès 2015): averaged bridge accelerance (impact hammer, "
              "mdw Vienna), turned into an impulse response.",
         meta=dict(collection="Bridge admittance measurements of a Moroccan rabāb (Zenodo 10.5281/zenodo.10079910)",
                   page="https://zenodo.org/records/10079910", authors="Thilo Hirsch, Alexander Mayer",
                   licence=CC_BY,
                   attribution="T. Hirsch, A. Mayer, Bridge admittance measurements of a Moroccan rabāb, Zenodo, "
                               "2023, doi:10.5281/zenodo.10079910, CC BY 4.0.")),
]


# ------------------------------------------------------------------------------------------------ output
def write_flac(path, x, rng):
    pk = np.max(np.abs(x))
    store = 10 ** (-0.3 / 20) / pk
    y = x * store
    tpdf = (rng.random(y.shape) - rng.random(y.shape))  # +-1 LSB triangular
    q = np.clip(np.round(y * 32767.0 + tpdf), -32768, 32767).astype(np.int16)
    with tempfile.TemporaryDirectory() as td:
        wav = os.path.join(td, "x.wav")
        scipy.io.wavfile.write(wav, SR, q)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav, "-c:a", "flac", "-compression_level", "12",
                        "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", path], check=True)
    return store


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default=os.path.join(os.path.dirname(__file__), ".cache"))
    args = ap.parse_args()
    os.makedirs(args.cache, exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    rng = np.random.default_rng(20261207)
    manifest = []
    for e in CATALOGUE:
        print(f"{e['id']}:")
        sr, x = e["load"](args.cache)
        x = resample(np.asarray(x, dtype=np.float64), sr)
        x = finish_space(x, e["cap"]) if e["kind"] == 0 else finish_body(x, e["length"])
        mono = x.mean(axis=1)
        rt = t30(mono) if e["kind"] == 0 else float("nan")
        bands = {fc: band_t30(mono, fc) for fc in (250, 1000, 4000)} if e["kind"] == 0 else {}
        gain = pink_gain(x)
        store = write_flac(os.path.join(OUT, e["id"] + ".flac"), x, rng)
        size = os.path.getsize(os.path.join(OUT, e["id"] + ".flac"))
        print(f"   {len(x) / SR:.2f} s  T30 {rt:.2f} s  {', '.join(f'{k}: {v:.2f}' for k, v in bands.items())}"
              f"  {size / 1024:.0f} KiB")
        manifest.append(dict(id=e["id"], file=e["id"] + ".flac", name=e["name"], kind=e["kind"],
                             t60=runtime_bands_t30(x) if e["kind"] == 0 else [0.0, 0.0, 0.0],
                             seconds=round(len(x) / SR, 3), t30=None if not np.isfinite(rt) else round(rt, 2),
                             gain=float(gain / store), bytes=size, desc=e["desc"], **{k: v for k, v in e["meta"].items()
                                                                                       if k != "licence"},
                             licence=e["meta"]["licence"][0], licence_url=e["meta"]["licence"][1]))
    with open(os.path.join(OUT, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=1)
    write_header(manifest)
    write_licences(manifest, args.cache)
    total = sum(m["bytes"] for m in manifest)
    print(f"total {total / 1048576:.2f} MiB in {len(manifest)} files")


def write_header(manifest):
    spaces = [m for m in manifest if m["kind"] == 0]
    bodies = [m for m in manifest if m["kind"] == 1]
    lines = ["// Penombre — impulse responses shipped in assets/ir/. GENERATED by tools/ir/prepare.py: do not edit.",
             "// Sources, authors and licences: assets/ir/LICENCES.md.", "#pragma once", "", "namespace pnb {", "",
             "struct ImpulseInfo {",
             "    const char* file;   // file name in assets/ir/ (16-bit stereo FLAC, 48 kHz)",
             "    const char* name;   // display name (French)",
             "    int kind;           // 0 = space (Espace), 1 = instrument body (Corps)",
             "    float gain;         // decoded samples x gain -> unit pink-noise loudness",
             "    float seconds;      // length",
             "    float t60[3];       // T30 (s) of the low (< 300 Hz), mid, high (> 3 kHz) bands (spaces)",
             "};", "",
             f"inline constexpr int kNumSpaceImpulses = {len(spaces)};",
             f"inline constexpr int kNumBodyImpulses = {len(bodies)};",
             "inline constexpr int kNumImpulses = kNumSpaceImpulses + kNumBodyImpulses;",
             "/// Spaces first (slot = Espace choice), then bodies (slot = kNumSpaceImpulses + Corps choice - 1).",
             "inline constexpr ImpulseInfo kImpulses[kNumImpulses] = {"]
    for m in spaces + bodies:
        t = ", ".join(f"{v:.3f}f" for v in m["t60"])
        lines.append(f'    {{"{m["file"]}", "{m["name"]}", {m["kind"]}, {m["gain"]:.6g}f, {m["seconds"]:.3f}f, {{{t}}}}},')
    lines += ["};", "", "}  // namespace pnb", ""]
    with open(HEADER, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def write_licences(manifest, cache):
    air = open(fetch("air_licence", cache), encoding="utf-8", errors="replace").read().strip()
    L = ["# Réponses impulsionnelles — sources et licences", "",
         "Every file in this folder is derived from a measured impulse response published under a licence that "
         "allows commercial use and redistribution: **CC BY 4.0** (attribution required) or the **MIT License** "
         "(notice reproduced below). The derived files are distributed under the same licence as their source. "
         "Processing (reproducible with `tools/ir/prepare.py`, which downloads every source and checks its "
         "SHA-256): channel selection or B-format decoding to two virtual supercardioids at ±60°, resampling to "
         "48 kHz, onset trim, end at the noise floor, tails longer than the cap shortened with a decaying gain "
         "envelope, fade-out, high-pass, loudness normalisation, 16-bit TPDF-dithered FLAC. Instrument bodies are "
         "force-to-pressure or force-to-acceleration transfer functions converted to impulse responses (see each "
         "entry). Changes were made; the authors and publishers do not endorse Pénombre.", "",
         "| File | Name | Length | Source | Licence |", "|---|---|---|---|---|"]
    for m in manifest:
        L.append(f"| `{m['file']}` | {m['name']} | {m['seconds']:.2f} s | [{m['title'] if 'title' in m else m['collection']}]"
                 f"({m['page']}) | [{m['licence']}]({m['licence_url']}) |")
    L += ["", "## Details and attribution", ""]
    for m in manifest:
        L += [f"### `{m['file']}` — {m['name']}", "",
              f"- **What**: {m['desc']}",
              f"- **Collection**: {m['collection']}",
              f"- **Source page**: <{m['page']}>",
              f"- **Authors**: {m['authors']}",
              f"- **Licence**: [{m['licence']}]({m['licence_url']})",
              f"- **Attribution**: {m['attribution']}", ""]
    L += ["## MIT License of the AIR database (files `escalier.flac`, `classe.flac`, `chapelle.flac`)", "", "```",
          air, "```", "",
          "## Sources considered and rejected", "",
          "- MIT IR Survey (Traer & McDermott 2016): no licence stated by the authors on the download page or in "
          "the archive (mirrors claim CC BY 4.0, but the primary source does not) — not used.",
          "- EchoThief (Chris Warren): \"For commercial licensing, please contact innovation@sdsu.edu\" — not free "
          "for commercial use.",
          "- C4DM Room IR dataset (Queen Mary): CC BY-NC — non-commercial.",
          "- MicIRP (vintage microphones): CC BY-SA — share-alike, and not spaces.",
          "- OpenAIR spaces whose licence could not be confirmed from their page (e.g. Koli National Park forest, "
          "St Patrick's Church Patrington): not used. The OpenAIR site certificate had expired at the time of "
          "writing; the licences of the spaces used were confirmed from their pages through a search engine "
          "(each page states \"licensed under a Creative Commons Attribution 4.0 International License\").",
          "- Samplicity (Bricasti M7 captures): recordings of a commercial hardware unit — not used.",
          "- Voxengo, Fokke van Saane, Freesound: not evaluated in depth (their hosts were not reachable from the "
          "build environment, and the OpenAIR / AIR / Zenodo sources already covered the needs with clear "
          "licences).", ""]
    with open(os.path.join(OUT, "LICENCES.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L))


if __name__ == "__main__":
    sys.exit(main())
