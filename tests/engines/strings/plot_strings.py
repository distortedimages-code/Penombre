#!/usr/bin/env python3
"""Penombre - "Strings": figures of docs/strings/ from the tables written by penombre_test_strings.
Run from the repository root (python3 tests/engines/strings/plot_strings.py). Requires numpy and matplotlib."""
import csv
import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

D = "docs/strings/"
MODELS = ["violin", "viola", "cello", "bass", "viol", "harp", "nylon", "steel"]
NAMES = ["Violon", "Alto", "Violoncelle", "Contrebasse", "Viole", "Harpe", "Guitare nylon", "Guitare acier"]


def rows(name):
    with open(D + name) as f:
        return list(csv.DictReader(f))


def bodies():
    fig, axes = plt.subplots(4, 2, figsize=(13, 12), sharey=True)
    # (dB re. a unit modal peak)
    modes = rows("body_modes.csv")
    for ax, m, nm in zip(axes.flat, MODELS, NAMES):
        r = rows("body_%s.csv" % m)
        hz = np.array([float(x["hz"]) for x in r])
        l = np.array([float(x["left_db"]) for x in r])
        rr = np.array([float(x["right_db"]) for x in r])
        ax.semilogx(hz, l, lw=0.8, label="gauche")
        ax.semilogx(hz, rr, lw=0.8, alpha=0.7, label="droite")
        for x in modes:
            if x["model"] == m:
                ax.axvline(float(x["published_hz"]), color="k", ls=":", lw=0.8)
                ax.text(float(x["published_hz"]), 13, x["mode"], fontsize=7, rotation=90, va="top")
        ax.set_xlim(40, 12000)
        ax.set_ylim(-45, 15)
        ax.set_title(nm, fontsize=10)
        ax.grid(True, which="both", alpha=0.25)
    axes[0, 0].legend(fontsize=8)
    fig.suptitle("Réponse des corps (force au chevalet -> rayonnement, deux directions). Pointillés : modes publiés")
    plt.tight_layout()
    plt.savefig(D + "corps.png", dpi=80)


def schelleng():
    r = rows("schelleng.csv")
    fig, axes = plt.subplots(1, 2, figsize=(13, 4.5))
    for ax, m in zip(axes, ["cello", "violin"]):
        sel = [x for x in r if x["model"] == m]
        pos = sorted(set(float(x["position"]) for x in sel))
        pr = sorted(set(float(x["pressure"]) for x in sel))
        z = np.zeros((len(pos), len(pr)))
        c = np.zeros_like(z)
        for x in sel:
            i, j = pos.index(float(x["position"])), pr.index(float(x["pressure"]))
            z[i, j] = float(x["slips_per_period"])
            c[i, j] = float(x["centroid_hz"])
        im = ax.imshow(c, origin="lower", aspect="auto", cmap="viridis")
        for i in range(len(pos)):
            for j in range(len(pr)):
                s = z[i, j]
                lab = "H" if 0.9 < s < 1.12 else ("x%.1f" % s if s > 1 else "raucous")
                ax.text(j, i, lab, ha="center", va="center", fontsize=8, color="w")
        ax.set_xticks(range(len(pr)), ["%d" % p for p in pr])
        ax.set_yticks(range(len(pos)), ["%d" % p for p in pos])
        ax.set_xlabel("Pression (%)  -> force")
        ax.set_ylabel("Position d'archet (%)  0 = ponticello, 100 = tasto")
        ax.set_title(("Violoncelle ré3" if m == "cello" else "Violon la4") + " : couleur = centroïde (Hz)")
        plt.colorbar(im, ax=ax)
    plt.tight_layout()
    plt.savefig(D + "schelleng.png", dpi=80)


def pitch_attack():
    fig, axes = plt.subplots(1, 2, figsize=(13, 4.5))
    r = rows("pitch.csv")
    for m, nm in zip(MODELS, NAMES):
        for pl in ("0", "1"):
            s = [x for x in r if x["model"] == m and x["plucked"] == pl]
            if s:
                axes[0].plot([float(x["note"]) for x in s], [float(x["cents"]) for x in s], "o" if pl == "0" else "x",
                             ms=4, label=nm + (" (pincé)" if pl == "1" else ""))
    axes[0].axhspan(-2, 2, color="g", alpha=0.08)
    axes[0].set_xlabel("note MIDI (fractionnaire)")
    axes[0].set_ylabel("écart (cents)")
    axes[0].set_title("Justesse en régime établi (cible = hauteur visée par le musicien)")
    axes[0].legend(fontsize=6, ncol=2)
    h = rows("helmholtz.csv")
    for m, nm in zip(MODELS[:5], NAMES[:5]):
        s = [x for x in h if x["model"] == m and float(x["attack_ms"]) > 0]
        axes[1].plot([float(x["note"]) for x in s], [float(x["attack_ms"]) for x in s], "o", ms=3, label=nm)
    axes[1].set_xlabel("note MIDI")
    axes[1].set_ylabel("ms")
    axes[1].set_title("Temps d'établissement du mouvement de Helmholtz (toutes vélocités)")
    axes[1].legend(fontsize=7)
    plt.tight_layout()
    plt.savefig(D + "justesse_attaque.png", dpi=80)


def organic_section():
    fig, axes = plt.subplots(1, 3, figsize=(15, 4.2))
    r = rows("organic.csv")
    for life, mk in (("0", "s"), ("50", "o"), ("100", "^")):
        for m, col in (("cello", "C0"), ("violin", "C1")):
            s = [x for x in r if x["model"] == m and x["life"] == life]
            c = np.array([float(x["centroid_hz"]) for x in s])
            p = np.array([float(x["pitch_cents"]) for x in s])
            axes[0].plot(range(8), c / c.mean(), mk + "-", color=col, ms=4, lw=0.6, label="%s Life %s %%" % (m, life))
            axes[1].plot(range(8), p - p.mean(), mk + "-", color=col, ms=4, lw=0.6)
    axes[0].set_title("8 notes identiques : centroïde relatif")
    axes[0].legend(fontsize=7)
    axes[1].set_title("8 notes identiques : hauteur (cents, centrée)")
    s = rows("section.csv")
    axes[2].plot([int(x["players"]) for x in s], [float(x["correlation"]) for x in s], "o-")
    axes[2].set_xlabel("musiciens")
    axes[2].set_ylabel("corrélation G/D")
    axes[2].set_title("Largeur du pupitre (accord tenu)")
    axes[2].set_ylim(0, 1)
    plt.tight_layout()
    plt.savefig(D + "organique_pupitre.png", dpi=80)


if __name__ == "__main__":
    bodies()
    schelleng()
    pitch_attack()
    organic_section()
