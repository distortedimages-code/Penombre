#!/usr/bin/env python3
"""Figures of docs/piano/README.md from the measurement tables written by penombre_test_piano (docs/piano/*.csv).

    python3 tests/engines/piano/plot_piano.py [wav_dir]

Run from the repository root. With wav_dir (the PIANO_WAV_DIR of a "renders" run) it also draws spectrograms.
"""
import csv
import math
import os
import sys
from collections import defaultdict

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

DOC = "docs/piano/"
COL = {"concert": "#1f5f8b", "parlour": "#6a9fca", "upright": "#b5651d", "felt": "#7b3f8c", "old": "#8c7b3f",
       "prepared": "#3f8c5a"}
NAMES = {"concert": "Concert Grand", "parlour": "Parlour Grand", "upright": "Upright", "felt": "Felt Upright",
         "old": "Old Upright", "prepared": "Prepared"}


def rows(name):
    with open(DOC + name, newline="") as f:
        return list(csv.DictReader(f))


def save(fig, name):
    fig.tight_layout()
    fig.savefig(DOC + name, dpi=110)
    plt.close(fig)
    print("wrote", DOC + name)


def inharmonicity():
    # model curves (same formula as PianoModels.cpp)
    par = {"concert": (-7.972, 0.0842, -8.483, -0.0752), "parlour": (-7.875, 0.085, -7.706, -0.085),
           "upright": (-7.506, 0.081, -7.013, -0.075), "old": (-7.264, 0.082, -6.571, -0.07)}
    n = np.linspace(21, 108, 300)
    fig, ax = plt.subplots(1, 2, figsize=(12, 4.4))
    for k, (a, b, c, d) in par.items():
        ax[0].semilogy(n, np.exp(a + b * (n - 60)) + np.exp(c + d * (n - 21)), color=COL[k], label=NAMES[k] + " (modèle)")
    r = rows("inharmonicite.csv")
    for m in ("concert", "upright"):
        x = [int(q["note"]) for q in r if q["modele"] == m]
        ax[0].semilogy(x, [float(q["B_reference"]) for q in r if q["modele"] == m], "o", mfc="none", color=COL[m],
                       label=NAMES[m] + " : référence publiée")
        meas = [(int(q["note"]), float(q["B_mesure"])) for q in r if q["modele"] == m and float(q["B_mesure"]) > 0]
        ax[0].semilogy([p[0] for p in meas], [p[1] for p in meas], "x", color=COL[m], ms=8,
                       label=NAMES[m] + " : mesuré sur le son")
    ax[0].set_xlabel("note MIDI")
    ax[0].set_ylabel("coefficient d'inharmonicité B")
    ax[0].set_title("Inharmonicité le long du clavier")
    ax[0].legend(fontsize=7)
    ax[0].grid(alpha=0.3, which="both")
    p = rows("partiels.csv")
    for m, note, st in (("concert", "21", "-"), ("concert", "60", "-"), ("concert", "84", "-"), ("upright", "21", "--"),
                        ("upright", "60", "--")):
        q = [x for x in p if x["modele"] == m and x["note"] == note]
        ax[1].plot([int(x["k"]) for x in q], [float(x["erreur_cents"]) for x in q], st, marker=".", color=COL[m],
                   label="%s, note %s" % (NAMES[m], note))
    ax[1].axhline(0, color="k", lw=0.5)
    ax[1].set_xlabel("rang du partiel k")
    ax[1].set_ylabel("écart à f_k = k f1 √((1+Bk²)/(1+B)) (cents)")
    ax[1].set_title("Fréquence des partiels mesurée sur le son")
    ax[1].legend(fontsize=7)
    ax[1].grid(alpha=0.3)
    save(fig, "inharmonicite.png")


def pitch():
    r = rows("justesse.csv")
    fig, ax = plt.subplots(1, 2, figsize=(12, 4))
    for m in ("concert", "upright", "felt", "old"):
        q = [x for x in r if x["modele"] == m and x["unisson"] == "0"]
        ax[0].plot([float(x["note"]) for x in q], [float(x["erreur_cents"]) for x in q], "o-", ms=3, color=COL[m],
                   label=NAMES[m])
        ax[1].plot([float(x["note"]) for x in q], [float(x["stretch_cents"]) for x in q], "-", color=COL[m], label=NAMES[m])
    ax[0].axhspan(-1, 1, color="g", alpha=0.08)
    ax[0].set_xlabel("note (fractionnaire)")
    ax[0].set_ylabel("erreur du partiel 1 (cents)")
    ax[0].set_title("Justesse (étirement et notes microtonales compris)")
    ax[0].legend(fontsize=7)
    ax[0].grid(alpha=0.3)
    ax[1].set_xlabel("note")
    ax[1].set_ylabel("écart au tempérament égal (cents)")
    ax[1].set_title("Étirement de l'accord (type Railsback) à 100 %")
    ax[1].legend(fontsize=7)
    ax[1].grid(alpha=0.3)
    save(fig, "justesse.png")


def decay():
    r = rows("decroissance.csv")
    fig, ax = plt.subplots(figsize=(8, 4.4))
    for m in ("concert", "upright", "felt"):
        q = [x for x in r if x["modele"] == m]
        n = [int(x["note"]) for x in q]
        ax.semilogy(n, [float(x["T60_debut_s"]) for x in q], "o-", color=COL[m], label=NAMES[m] + " : son immédiat")
        ax.semilogy(n, [float(x["T60_fin_s"]) for x in q], "s--", color=COL[m], label=NAMES[m] + " : son rémanent")
        if m == "concert":
            ax.semilogy(n, [float(x["T60_cible_prompt"]) for x in q], ":", color="k", lw=0.8, label="cibles (grand de concert)")
            ax.semilogy(n, [float(x["T60_cible_after"]) for x in q], ":", color="k", lw=0.8)
    ax.set_xlabel("note")
    ax.set_ylabel("T60 du partiel 1 (s)")
    ax.set_title("Double déclin : son immédiat et son rémanent")
    ax.legend(fontsize=7)
    ax.grid(alpha=0.3, which="both")
    save(fig, "decroissance.png")


def velocity():
    r = rows("velocite.csv")
    fig, ax = plt.subplots(1, 2, figsize=(12, 4))
    for m, st in (("concert", "-"), ("felt", "--")):
        for note in ("36", "60", "84", "96"):
            q = [x for x in r if x["modele"] == m and x["note"] == note]
            v = [float(x["velocite"]) for x in q]
            lab = "%s %s" % (NAMES[m], note)
            ax[0].plot(v, [float(x["contact_ms"]) for x in q], st, marker="o", ms=3, label=lab)
            ax[1].plot(v, [float(x["centroide_hz"]) for x in q], st, marker="o", ms=3, label=lab)
    ax[0].set_xlabel("vélocité")
    ax[0].set_ylabel("durée du contact marteau-cordes (ms)")
    ax[0].set_title("Contact : plus court quand on frappe plus fort")
    ax[0].legend(fontsize=6, ncol=2)
    ax[0].grid(alpha=0.3)
    ax[1].set_xlabel("vélocité")
    ax[1].set_ylabel("centroïde spectral (Hz)")
    ax[1].set_title("Brillance : le centroïde monte avec la vélocité")
    ax[1].set_yscale("log")
    ax[1].legend(fontsize=6, ncol=2)
    ax[1].grid(alpha=0.3, which="both")
    save(fig, "velocite.png")


def hammer():
    r = rows("marteau.csv")
    curves = defaultdict(list)
    for x in r:
        curves[(x["modele"], x["note"], x["velocite"])].append((float(x["t_ms"]), float(x["force_N"])))
    fig, ax = plt.subplots(figsize=(8, 4))
    for (m, n, v), pts in curves.items():
        t = [p[0] for p in pts]
        f = [p[1] for p in pts]
        ax.plot(t, f, "--" if m == "felt" else "-", label="%s, note %s, vélocité %s" % (NAMES[m], n, v))
    ax.set_xlim(0, 6)
    ax.set_xlabel("temps depuis le premier contact (ms)")
    ax.set_ylabel("force totale sur les cordes (N)")
    ax.set_title("Impulsions de force du marteau (feutre non linéaire, réflexions)")
    ax.legend(fontsize=6)
    ax.grid(alpha=0.3)
    save(fig, "marteau.png")


def levels():
    r = rows("niveaux.csv")
    fig, ax = plt.subplots(figsize=(8, 3.6))
    for m in NAMES:
        q = [x for x in r if x["modele"] == m]
        ax.plot([float(x["note"]) for x in q], [float(x["crete_dbfs"]) for x in q], "o-", ms=3, color=COL[m], label=NAMES[m])
    ax.axhspan(-17, -13, color="g", alpha=0.08)
    ax.set_xlabel("note")
    ax.set_ylabel("crête (dBFS)")
    ax.set_title("Niveau d'une note seule à vélocité 0,8")
    ax.legend(fontsize=7, ncol=3)
    ax.grid(alpha=0.3)
    save(fig, "niveaux.png")


def organic():
    r = rows("organique.csv")
    fig, ax = plt.subplots(1, 2, figsize=(11, 3.8))
    for m, mk in (("concert", "o"), ("felt", "s")):
        for life, c in (("0", "k"), ("50", "#c46a1a"), ("100", "#b0222b")):
            q = [x for x in r if x["modele"] == m and x["life"] == life]
            i = [int(x["note_i"]) + 1 for x in q]
            c0 = np.mean([float(x["centroide_hz"]) for x in q])
            ax[0].plot(i, [100 * (float(x["centroide_hz"]) / c0 - 1) for x in q], mk + "-", color=c, ms=4,
                       label="%s, Life %s %%" % (NAMES[m], life))
            ax[1].plot(i, [float(x["crete_db"]) for x in q], mk + "-", color=c, ms=4)
    ax[0].set_xlabel("frappe n°")
    ax[0].set_ylabel("centroïde (% de la moyenne)")
    ax[0].set_title("8 frappes identiques (do4, vélocité 0,7)")
    ax[0].legend(fontsize=6)
    ax[0].grid(alpha=0.3)
    ax[1].set_xlabel("frappe n°")
    ax[1].set_ylabel("crête (dBFS)")
    ax[1].set_title("Niveau de chaque frappe")
    ax[1].grid(alpha=0.3)
    save(fig, "organique.png")


def glide():
    r = rows("glissement.csv")
    fig, ax = plt.subplots(figsize=(7, 3.6))
    for note in ("33", "60", "84", "105"):
        for vel, st in (("1.0", "-"), ("0.5", "--")):
            q = [x for x in r if x["note"] == note and x["velocite"] == vel and abs(float(x["ecart_cents"])) < 20]
            ax.plot([float(x["t_s"]) for x in q], [float(x["ecart_cents"]) for x in q], st, marker="o", ms=3,
                    label="note %s, vélocité %s" % (note, vel))
    ax.set_xscale("log")
    ax.set_xlabel("temps (s)")
    ax.set_ylabel("écart du partiel 1 (cents)")
    ax.set_title("Glissement de hauteur des notes fortes (modulation de tension)")
    ax.legend(fontsize=6, ncol=2)
    ax.grid(alpha=0.3, which="both")
    save(fig, "glissement.png")


def cpu():
    nat = rows("cpu.csv")
    wasm = rows("cpu_wasm.csv") if os.path.exists(DOC + "cpu_wasm.csv") else []
    labels = ["%s (%s)" % (x["cas"], "Haute" if x["qualite"] == "haute" else "Éco") for x in nat]
    y = np.arange(len(labels))
    fig, ax = plt.subplots(figsize=(8, 3.8))
    ax.barh(y - 0.2, [float(x["pourcent_coeur"]) for x in nat], 0.4, label="natif (x86-64, g++ -O3)")
    if wasm:
        w = {("%s (%s)" % (x["cas"], "Haute" if x["qualite"] == "haute" else "Éco")): float(x["pourcent_coeur"]) for x in wasm}
        ax.barh(y + 0.2, [w.get(l, 0.0) for l in labels], 0.4, label="WebAssembly (node, simd128)")
    ax.axvline(5.0, color="r", lw=0.8, ls="--", label="budget : 5 % (8 notes, Haute, natif)")
    ax.set_yticks(y)
    ax.set_yticklabels(labels, fontsize=7)
    ax.set_xlabel("% d'un cœur à 48 kHz")
    ax.set_title("Coût : 8 notes tenues (21 cordes) + table + pédale ; 32 notes")
    ax.legend(fontsize=7)
    ax.grid(alpha=0.3, axis="x")
    save(fig, "cpu.png")


def spectrograms(wav_dir):
    def readwav(p):
        with open(p, "rb") as f:
            d = f.read()
        return np.frombuffer(d[44:], dtype=np.float32).reshape(-1, 2)

    names = [("piano_lullaby_felt", "Lullaby Felt"), ("piano_concert_grand", "Concert Grand"), ("piano_cage_table", "Cage Table")]
    fig, axs = plt.subplots(len(names), 1, figsize=(11, 8.5))
    for ax, (n, title) in zip(axs, names):
        p = os.path.join(wav_dir, n + ".wav")
        if not os.path.exists(p):
            continue
        m = readwav(p).mean(axis=1)
        N, hop = 4096, 1024
        w = np.hanning(N)
        S = 20 * np.log10(np.array([np.abs(np.fft.rfft(w * m[i:i + N])) for i in range(0, len(m) - N, hop)]).T + 1e-9)
        f = np.fft.rfftfreq(N, 1 / 48000)
        t = np.arange(S.shape[1]) * hop / 48000
        k = (f >= 30) & (f <= 12000)
        ax.pcolormesh(t, f[k], S[k], vmin=S.max() - 85, vmax=S.max(), shading="auto", cmap="magma")
        ax.set_yscale("log")
        ax.set_ylabel("Hz")
        ax.set_title(title)
    axs[-1].set_xlabel("s")
    save(fig, "spectrogrammes.png")


if __name__ == "__main__":
    inharmonicity()
    pitch()
    decay()
    velocity()
    hammer()
    levels()
    organic()
    glide()
    cpu()
    if len(sys.argv) > 1:
        spectrograms(sys.argv[1])
