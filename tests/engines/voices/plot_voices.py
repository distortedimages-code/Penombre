#!/usr/bin/env python3
"""Penombre - Voices: figures of docs/voices/ from the measurement tables written by build/tools/penombre_test_voices
and from the area tables (core/src/engines/voices/VoicesAreas.inc). Run from the repository root:
    python3 tests/engines/voices/plot_voices.py
Static light-mode figures: reference categorical palette in fixed order, 2 px lines, recessive grid, legend + labels."""
import csv
import re

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

DOC = "docs/voices/"
SERIES = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
TEXT, TEXT2, GRID = "#191919", "#666666", "#e6e6e6"
plt.rcParams.update({
    "font.size": 10, "axes.edgecolor": "#bbbbbb", "axes.labelcolor": TEXT2, "xtick.color": TEXT2,
    "ytick.color": TEXT2, "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8, "axes.spines.top": False,
    "axes.spines.right": False, "lines.linewidth": 2.0, "legend.frameon": False, "axes.titlecolor": TEXT,
    "axes.titlesize": 11, "figure.facecolor": "white", "axes.facecolor": "white", "axes.axisbelow": True})


def rows(name):
    with open(DOC + name) as fh:
        return list(csv.DictReader(fh))


def areas():
    txt = open("core/src/engines/voices/VoicesAreas.inc").read()
    tab = [[float(x) for x in re.findall(r"(-?\d+\.\d+)f", line)] for line in txt.splitlines() if line.startswith("{")]
    names = ["A", "E", "I", "O", "Ou", "U"]
    classes = [("hommes", 17.8), ("femmes", 15.1), ("enfants", 13.9)]
    order = [0, 3, 4, 5, 2, 1]  # A O Ou U I E: the engine's vowel line
    fig, ax = plt.subplots(1, 3, figsize=(13, 3.8), sharey=True)
    for c, (cname, length) in enumerate(classes):
        x = np.linspace(0, length, 64)
        for k, v in enumerate(order):
            ax[c].plot(x, np.exp(tab[c * 6 + v]), color=SERIES[k], label=names[v])
        ax[c].set_title(f"{cname} ({length} cm)")
        ax[c].set_xlabel("distance depuis la glotte (cm)")
    ax[0].set_ylabel("aire (cm²)")
    ax[2].legend(loc="upper left", ncol=2)
    fig.suptitle("Fonctions d'aire ajustées (lèvres à droite)", color=TEXT)
    fig.tight_layout()
    fig.savefig(DOC + "aires.png", dpi=110)
    plt.close(fig)


def formants():
    data = [r for r in rows("formants.csv") if r["qualite"] == "haute"]
    fig, ax = plt.subplots(1, 3, figsize=(13, 4.2))
    for c, cname in enumerate(["hommes", "femmes", "enfants"]):
        sub = [r for r in data if r["classe"] == cname]
        seen = set()
        for r in sub:
            tgt = (float(r["cible_F2"]), float(r["cible_F1"]))
            if r["voyelle"] not in seen:
                ax[c].scatter(*tgt, s=70, facecolors="none", edgecolors=SERIES[0], linewidths=2,
                              label="cible publiée" if not seen else None, zorder=3)
                ax[c].annotate(r["voyelle"], tgt, textcoords="offset points", xytext=(-14, -4), color=TEXT, fontsize=10,
                               ha="right", va="center")
                seen.add(r["voyelle"])
            ax[c].scatter(float(r["F2_lpc_souffle"]), float(r["F1_lpc_souffle"]), s=40, color=SERIES[1],
                          edgecolors="white", linewidths=1.5, label="mesure (sortie, LPC)" if r is sub[0] else None,
                          zorder=4)
        ax[c].margins(0.14)
        ax[c].invert_xaxis()
        ax[c].invert_yaxis()
        ax[c].set_title(cname + " (" + ", ".join(sorted({r["type"] for r in sub})) + ")")
        ax[c].set_xlabel("F2 (Hz)")
    ax[0].set_ylabel("F1 (Hz)")
    ax[0].legend(loc="lower left")
    fig.suptitle("Formants : cibles (Hillenbrand 1995 ; Peterson & Barney 1952 pour /u/) et mesures sur la sortie",
                 color=TEXT)
    fig.tight_layout()
    fig.savefig(DOC + "formants.png", dpi=110)
    plt.close(fig)


def glottis():
    data = rows("lf.csv")
    rd = [float(r["Rd"]) for r in data]
    h = [float(r["H1_H2_dB"]) for r in data]
    fig, ax = plt.subplots(figsize=(6, 3.6))
    ax.plot(rd, h, color=SERIES[0], marker="o", markersize=7, markeredgecolor="white", markeredgewidth=1.5)
    for x, y in [(rd[0], h[0]), (rd[3], h[3]), (rd[-1], h[-1])]:
        ax.annotate(f"{y:+.1f} dB", (x, y), textcoords="offset points", xytext=(6, -12), color=TEXT, fontsize=9)
    ax.set_xlabel("Rd (forme de l'onde de débit LF)")
    ax.set_ylabel("H1 − H2 (dB)")
    ax.set_title("Source glottique : de la voix pressée à la voix soufflée")
    fig.tight_layout()
    fig.savefig(DOC + "glotte.png", dpi=110)
    plt.close(fig)


def choir():
    data = rows("choeur.csv")
    s = [int(r["chanteurs"]) for r in data]
    corr = [float(r["correlation_LR"]) for r in data]
    fig, ax = plt.subplots(figsize=(6, 3.6))
    ax.plot(s, corr, color=SERIES[0], marker="o", markersize=7, markeredgecolor="white", markeredgewidth=1.5)
    for x, y in zip(s, corr):
        ax.annotate(f"{y:.2f}", (x, y), textcoords="offset points", xytext=(5, 6), color=TEXT, fontsize=9)
    ax.set_xticks(s)
    ax.set_ylim(0, 1.08)
    ax.set_xlabel("chanteurs")
    ax.set_ylabel("corrélation gauche / droite")
    ax.set_title("Largeur du chœur (1 = mono)")
    fig.tight_layout()
    fig.savefig(DOC + "choeur.png", dpi=110)
    plt.close(fig)


def cpu():
    data = rows("cpu.csv")
    labels = [f"{r['cas']} ({'Haute' if r['qualite'] == 'haute' else 'Éco'})" for r in data]
    vals = [float(r["pourcent_coeur"]) for r in data]
    fig, ax = plt.subplots(figsize=(8, 0.45 * len(vals) + 1.0))
    y = np.arange(len(vals))[::-1]
    ax.barh(y, vals, height=0.62, color=SERIES[0])
    for yy, v in zip(y, vals):
        ax.text(v + 0.15, yy, f"{v:.1f} %", va="center", color=TEXT, fontsize=9)
    ax.set_yticks(y)
    ax.set_yticklabels(labels)
    ax.set_xlabel("% d'un cœur (hôte 48 kHz)")
    ax.grid(axis="y", visible=False)
    ax.set_title("Coût de calcul (natif, temps CPU, meilleur de 3)")
    fig.tight_layout()
    fig.savefig(DOC + "cpu.png", dpi=110)
    plt.close(fig)


def overtone():
    data = rows("diphonique.csv")
    h = [int(r["harmonique"]) for r in data]
    e = [float(r["emergence_dB"]) for r in data]
    fig, ax = plt.subplots(figsize=(6, 3.6))
    ax.bar(h, e, width=0.62, color=SERIES[0])
    for x, y in zip(h, e):
        ax.text(x, y + 0.4, f"{y:+.1f}", ha="center", color=TEXT, fontsize=9)
    ax.axhline(10, color=TEXT2, linewidth=1, linestyle=(0, (4, 3)))
    ax.set_xticks(h)
    ax.set_xlabel("harmonique visé (bourdon La1, 110 Hz)")
    ax.set_ylabel("émergence sur les voisins (dB)")
    ax.grid(axis="x", visible=False)
    ax.set_title("Chant diphonique : l'harmonique choisi ressort (tirets : 10 dB)")
    fig.tight_layout()
    fig.savefig(DOC + "diphonique.png", dpi=110)
    plt.close(fig)


if __name__ == "__main__":
    areas()
    formants()
    glottis()
    choir()
    cpu()
    overtone()
    print("figures written to", DOC)
