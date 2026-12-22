#!/usr/bin/env python3
"""Figures for the "Lames" engine (UI: Mallets), drawn from the tables written into docs/lames/*.csv by
tests/engines/lames/lames_modes.py and lames_tuned_bars.py (modal tables) and tests/engines/lames/test_lames.cpp
(measurements).
    python3 tests/engines/lames/plot_lames.py"""
import csv
import math
import os
from collections import defaultdict

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

DOC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "docs", "lames")
# the repository's categorical palette (fixed order, validated for colour-vision deficiencies) and text inks
C = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
INK, INK2, GRID = "#191919", "#666666", "#e4e4e4"
plt.rcParams.update({
    "font.size": 9, "axes.edgecolor": INK2, "axes.labelcolor": INK, "xtick.color": INK2, "ytick.color": INK2,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6, "axes.spines.top": False,
    "axes.spines.right": False, "legend.frameon": False, "axes.titlesize": 10, "axes.titleweight": "bold",
    "lines.linewidth": 2.0, "figure.dpi": 130,
})
NAMES = {"toypiano": "Toy Piano", "glockenspiel": "Glockenspiel", "celesta": "Celesta", "musicbox": "Music Box",
         "kalimba": "Kalimba", "handpan": "Handpan", "tonguedrum": "Tongue Drum", "gender": "Gendèr",
         "crotales": "Crotales", "glasses": "Glasses", "marimba": "Marimba", "vibraphone": "Vibraphone"}
ORDER = list(NAMES.keys())


def num(v):
    try:
        return float(v)
    except ValueError:
        return v


def read(name):
    with open(os.path.join(DOC, name)) as f:
        return [{k: num(v) for k, v in row.items()} for row in csv.DictReader(f)]


def save(fig, name):
    fig.savefig(os.path.join(DOC, name), bbox_inches="tight", facecolor="white")
    plt.close(fig)


def label_end(ax, x, y, text, color):
    ax.annotate(text, (x[-1], y[-1]), xytext=(4, 0), textcoords="offset points", va="center", fontsize=8, color=INK)
    ax.plot([x[-1]], [y[-1]], "o", color=color, ms=4)


# ---------------------------------------------------------------------------------------------------------------
def fig_bars():
    rows = read("modes_barres.csv")
    fig, axs = plt.subplots(1, 2, figsize=(9, 3.4))
    for ax, key, ttl in ((axs[0], "r2", "f2 / f1"), (axs[1], "r3", "f3 / f1")):
        for k, s in enumerate((0.005, 0.05, 0.11)):
            pts = sorted((r["forme"], r[key]) for r in rows if abs(r["h_sur_L"] - s) < 1e-4)
            x, y = [p[0] for p in pts], [p[1] for p in pts]
            ax.plot(x, y, color=C[k], label="h/L = %g" % s)
        ax.set_xlabel("Forme (-1 : creusée  …  0 : uniforme  …  +1 : bombée)")
        ax.set_title("Barre libre-libre : " + ttl)
    axs[0].axhline(4.0, color=INK2, lw=0.8, ls="--")
    axs[0].annotate("marimba 1 : 4", (-0.95, 4.0), xytext=(0, 4), textcoords="offset points", fontsize=8, color=INK2)
    axs[0].axhline(2.7565, color=INK2, lw=0.8, ls=":")
    axs[0].annotate("Euler-Bernoulli 2,756", (0.2, 2.7565), xytext=(0, 4), textcoords="offset points", fontsize=8, color=INK2)
    axs[0].legend(loc="upper right")
    save(fig, "modes_barres.png")


def fig_tines():
    rows = read("modes_lames_pincees.csv")
    fig, axs = plt.subplots(1, 3, figsize=(11, 3.2))
    spec = (("boite_a_musique", "Dent de peigne + masse de plomb", "masse en bout / masse de la dent"),
            ("kalimba", "Lame de kalimba", "Forme (-1 : bout aminci … +1 : long talon)"),
            ("langue", "Langue de tambour", "conicité de la largeur"))
    for ax, (cfg, ttl, xl) in zip(axs, spec):
        pts = sorted((r["parametre"], r["r2"]) for r in rows if r["config"] == cfg)
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[0], marker="o", ms=4)
        ax.set_title(ttl)
        ax.set_xlabel(xl)
        ax.set_ylabel("f2 / f1")
        ax.axhline(6.267, color=INK2, lw=0.8, ls=":")
    axs[1].axhspan(5.3, 6.8, color=C[3], alpha=0.15, lw=0)
    axs[1].annotate("mesures de Chapman (2012) : 5,3 … 6,8", (-1.0, 6.72), fontsize=8, color=INK2)
    axs[0].annotate("console uniforme 6,267", (0.6, 6.4), fontsize=8, color=INK2)
    save(fig, "modes_lames_pincees.png")


def fig_shapes():
    rows = read("modes_formes.csv")
    titles = {"barre_libre": "Barre libre-libre uniforme", "barre_creusee": "Barre creusée (Forme -1)",
              "tige": "Tige encastrée (piano jouet)", "kalimba": "Lame de kalimba (Forme 0)"}
    fig, axs = plt.subplots(1, 4, figsize=(12, 2.8), sharey=True)
    for ax, cfg in zip(axs, titles):
        for k in range(1, 5):
            pts = [(r["x"], r["phi"]) for r in rows if r["config"] == cfg and int(r["mode"]) == k]
            ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[k - 1], label="mode %d" % k, lw=1.6)
        ax.set_title(titles[cfg], fontsize=9)
        ax.set_xlabel("x / L")
        ax.axhline(0, color=INK2, lw=0.6)
    axs[0].legend(loc="lower left", fontsize=7)
    save(fig, "formes_modales.png")


def fig_hertz():
    rows = read("hertz.csv")
    fig, ax = plt.subplots(figsize=(5, 4))
    for k, fs in enumerate((48000, 96000, 192000)):
        pts = [(r["T_hertz_us"], r["T_mesure_us"]) for r in rows if int(r["fs"]) == fs and r["lambda"] == 0]
        ax.plot([p[0] for p in pts], [p[1] for p in pts], "o", color=C[k], ms=6, label="%g kHz" % (fs / 1000))
    lim = [20, 2000]
    ax.plot(lim, lim, color=INK2, lw=0.8, ls="--")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("durée de Hertz théorique (µs)")
    ax.set_ylabel("durée mesurée (µs)")
    ax.set_title("Contact : choc de Hertz élastique")
    ax.legend(loc="upper left")
    save(fig, "hertz.png")


def fig_contact():
    rows = read("contact.csv")
    exc = []
    for r in rows:
        if r["excitateur"] not in exc:
            exc.append(r["excitateur"])
    fig, axs = plt.subplots(1, 2, figsize=(10, 3.6), sharey=True)
    for k, e in enumerate(exc):
        h = sorted((r["durete"], r["contact_ms"]) for r in rows if r["excitateur"] == e and r["velocite"] == 0.8)
        v = sorted((r["velocite"], r["contact_ms"]) for r in rows if r["excitateur"] == e and r["durete"] == 0.5)
        axs[0].plot([p[0] for p in h], [p[1] for p in h], color=C[k], marker="o", ms=4, label=e)
        axs[1].plot([p[0] for p in v], [p[1] for p in v], color=C[k], marker="o", ms=4, label=e)
    axs[0].set_yscale("log")
    axs[0].set_xlabel("Dureté")
    axs[1].set_xlabel("vélocité")
    axs[0].set_ylabel("durée du contact (ms)")
    axs[0].set_title("Durée du contact selon la dureté")
    axs[1].set_title("… et selon la vélocité (Dureté 0,5)")
    axs[1].legend(loc="upper left", bbox_to_anchor=(1.02, 1.0), fontsize=8)
    save(fig, "contact.png")


def fig_pitch():
    rows = read("justesse.csv")
    fig, ax = plt.subplots(figsize=(9, 3.2))
    for k, m in enumerate(ORDER):
        ys = [r["ecart_percu_cents"] for r in rows if r["modele"] == m]
        ax.plot([k + 0.04 * (i - len(ys) / 2) for i in range(len(ys))], ys, "o", color=C[0], ms=4)
    ax.set_xticks(range(len(ORDER)))
    ax.set_xticklabels([NAMES[m] for m in ORDER], rotation=30, ha="right")
    ax.set_ylabel("hauteur perçue - cible (cents)")
    ax.set_ylim(-3, 3)
    ax.axhline(0, color=INK2, lw=0.8)
    ax.set_title("Justesse sur toute la tessiture, notes fractionnaires comprises")
    save(fig, "justesse.png")


def fig_decay():
    rows = read("decroissance.csv")
    fig, ax = plt.subplots(figsize=(9, 3.2))
    for k, m in enumerate(ORDER):
        r = [x for x in rows if x["modele"] == m][0]
        ax.plot([k], [r["t60_loi_s"]], "s", color=C[1], ms=7, label="loi" if k == 0 else None)
        ax.plot([k], [r["t60_mesure_s"]], "o", color=C[0], ms=5, label="mesure" if k == 0 else None)
        ax.plot([k, k], [r["t60_resonance0_s"], r["t60_resonance1_s"]], color=C[0], lw=1, alpha=0.5)
    ax.set_yscale("log")
    ax.set_xticks(range(len(ORDER)))
    ax.set_xticklabels([NAMES[m] for m in ORDER], rotation=30, ha="right")
    ax.set_ylabel("T60 du fondamental (s)")
    ax.set_title("Décroissance : loi de pertes et mesure (trait : Résonance 0 … 1)")
    ax.legend(loc="upper left")
    save(fig, "decroissance.png")


def fig_phenomena():
    fig, axs = plt.subplots(1, 3, figsize=(12, 3.2))
    om = read("ombak.csv")
    axs[0].plot([r["note"] for r in om], [r["battement_mesure_hz"] for r in om], "o-", color=C[0], ms=5)
    axs[0].axhline(om[0]["battement_reglage_hz"], color=INK2, lw=0.8, ls="--")
    axs[0].set_ylim(4, 7)
    axs[0].set_xlabel("note MIDI")
    axs[0].set_ylabel("battement (Hz)")
    axs[0].set_title("Ombak du gendèr")
    bz = read("buzz.csv")
    for k, g in enumerate(sorted({r["gresillement"] for r in bz})):
        pts = sorted((r["velocite"], r["atterrissages"]) for r in bz if r["gresillement"] == g)
        axs[1].plot([p[0] for p in pts], [p[1] for p in pts], "o-", color=C[k], ms=4, label="Grésillement %g" % g)
    axs[1].set_xlabel("vélocité")
    axs[1].set_ylabel("chocs des capsules (1 s)")
    axs[1].set_title("Grésillement du kalimba")
    axs[1].legend(loc="upper left", fontsize=7)
    nl = read("nonlineaire.csv")
    for k, v in enumerate(sorted({r["non_linearite"] for r in nl})):
        pts = sorted((r["t_s"], r["octave_db"] - r["fondamental_db"]) for r in nl if r["non_linearite"] == v)
        axs[2].plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], label="Couplage %g" % v)
    axs[2].set_xlabel("temps (s)")
    axs[2].set_ylabel("octave - fondamental (dB)")
    axs[2].set_title("Handpan : l'octave nourrie par le fondamental")
    axs[2].legend(loc="lower right", fontsize=7)
    save(fig, "phenomenes.png")


def fig_spectra():
    rows = read("spectres.csv")
    by = defaultdict(list)
    for r in rows:
        by[r["modele"]].append((r["frequence_hz"], r["niveau_dbfs"]))
    fig, axs = plt.subplots(2, 6, figsize=(16, 5), sharex=True, sharey=True)
    for ax, m in zip(axs.flat, ORDER):
        pts = sorted(by[m])
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[0], lw=1.2)
        note = [r["note"] for r in rows if r["modele"] == m][0]
        f0 = 440.0 * 2 ** ((note - 69) / 12)
        ax.axvline(f0, color=C[1], lw=0.8, ls=":")
        ax.set_xscale("log")
        ax.set_ylim(-110, -10)
        ax.set_title("%s (%s)" % (NAMES[m], int(note)), fontsize=8)
    for ax in axs[1]:
        ax.set_xlabel("fréquence (Hz)")
    for ax in axs[:, 0]:
        ax.set_ylabel("dBFS")
    save(fig, "spectres.png")


def fig_cpu():
    rows = read("cpu.csv")
    wasm = {r["cas"]: r["pourcent_coeur"] for r in read("cpu_wasm.csv")} if os.path.exists(os.path.join(DOC, "cpu_wasm.csv")) else {}
    fig, ax = plt.subplots(figsize=(9, 4.2))
    names = [r["cas"] for r in rows]
    vals = [r["pourcent_coeur"] for r in rows]
    ax.barh([i - 0.18 for i in range(len(names))], vals, color=C[0], height=0.34, label="natif (test, g++ -O2)")
    wv = [wasm.get(n, 0.0) for n in names]
    if any(wv):
        ax.barh([i + 0.18 for i in range(len(names))], wv, color=C[1], height=0.34, label="WebAssembly (node, bench_lames)")
    for i, v in enumerate(vals):
        ax.annotate("%.2f %%" % v, (v, i - 0.18), xytext=(3, 0), textcoords="offset points", va="center", fontsize=7, color=INK)
    ax.axvline(5.0, color=INK2, lw=0.8, ls="--")
    ax.set_yticks(range(len(names)))
    ax.set_yticklabels(names, fontsize=8)
    ax.invert_yaxis()
    ax.set_xlabel("% d'un cœur pour 8 notes qui résonnent (48 kHz hôte, qualité Haute = 2x)")
    ax.set_title("Coût CPU")
    ax.legend(loc="lower right", fontsize=7)
    save(fig, "cpu.png")


def fig_marimba():
    fig, axs = plt.subplots(1, 3, figsize=(13, 3.4))
    rows = read("modes_marimba_vibraphone.csv")
    for k, (bar, ttl) in enumerate((("marimba", "marimba (palissandre)"), ("vibraphone", "vibraphone (aluminium)"))):
        for g, ls in ((0.0, "-"), (-1.0, ":")):
            pts = sorted((r["h_sur_L"], r["r2"], r["r3"]) for r in rows if r["barre"] == bar and abs(r["forme"] - g) < 1e-6)
            lab = ttl + (" accordée" if g == 0 else " non creusée")
            axs[0].plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], ls=ls, label=lab + " f2/f1")
            axs[0].plot([p[0] for p in pts], [p[2] for p in pts], color=C[k], ls=ls, alpha=0.6)
    axs[0].set_xlabel("élancement h0 / L")
    axs[0].set_ylabel("rapport au fondamental")
    axs[0].set_title("Barres creusées : 1 : 4 : 10 et 1 : 4")
    axs[0].legend(loc="center right", fontsize=6)
    mv = read("marimba_vibraphone.csv")
    for k, m in enumerate(("marimba", "vibraphone")):
        pts = sorted((r["note"], r["t60_fond_sans_tube_s"], r["t60_fond_avec_tube_s"], r["p4_db"]) for r in mv if r["modele"] == m)
        axs[1].plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], ls=":", marker="o", ms=3, label=m + " barre seule")
        axs[1].plot([p[0] for p in pts], [p[2] for p in pts], color=C[k], marker="o", ms=3, label=m + " avec tube")
    axs[1].set_yscale("log")
    axs[1].set_xlabel("note MIDI")
    axs[1].set_ylabel("T60 du fondamental (s)")
    axs[1].set_title("Le tube raccourcit le fondamental")
    axs[1].legend(loc="upper right", fontsize=6)
    mo = read("moteur.csv")
    xs = [r["vitesse_hz"] for r in mo]
    axs[2].plot(xs, [r["profondeur_fond_db"] for r in mo], "o-", color=C[0], ms=4, label="fondamental (par le tube)")
    axs[2].plot(xs, [r["profondeur_4f_db"] for r in mo], "o-", color=C[1], ms=4, label="4 f1 (rayonné par la barre)")
    axs[2].set_xlabel("vitesse du moteur (Hz, 0 = arrêté)")
    axs[2].set_ylabel("modulation crête à crête (dB)")
    axs[2].set_title("Vibraphone : moteur et disques")
    axs[2].legend(loc="center right", fontsize=7)
    save(fig, "marimba_vibraphone.png")


def fig_organic():
    rows = read("organique.csv")
    fig, ax = plt.subplots(figsize=(9, 3.0))
    r50 = [r for r in rows if r["life"] == 50]
    ax.bar(range(len(r50)), [r["centroide_ecart_pct"] for r in r50], color=C[0], width=0.6)
    ax.axhspan(1.0, 3.0, color=C[2], alpha=0.12)
    ax.set_xticks(range(len(r50)))
    ax.set_xticklabels([NAMES.get(r["modele"], r["modele"]) for r in r50], rotation=30, ha="right")
    ax.set_ylabel("écart-type du centroïde (%)")
    ax.set_title("8 notes identiques à Life 50 % (bande : 1–3 %) ; à Life 0 elles sont identiques")
    save(fig, "organique.png")


if __name__ == "__main__":
    for f in (fig_bars, fig_tines, fig_shapes, fig_hertz, fig_contact, fig_pitch, fig_decay, fig_phenomena, fig_spectra,
              fig_cpu, fig_marimba, fig_organic):
        try:
            f()
        except FileNotFoundError as e:
            print("skipped", f.__name__, e)
    print("figures in", os.path.abspath(DOC))
