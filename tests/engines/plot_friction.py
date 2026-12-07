#!/usr/bin/env python3
"""Figures for the "Friction" engine (modal bowed string), drawn from the tables written by
tests/engines/test_friction.cpp into docs/friction/*.csv.   python3 tests/engines/plot_friction.py"""
import csv
import math
import os

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.colors import BoundaryNorm, ListedColormap  # noqa: E402

DOC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs", "friction")
# reference categorical palette (fixed order) and text inks
C = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
INK, INK2, GRID = "#191919", "#666666", "#e4e4e4"
plt.rcParams.update({
    "font.size": 9, "axes.edgecolor": INK2, "axes.labelcolor": INK, "xtick.color": INK2, "ytick.color": INK2,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6, "axes.spines.top": False,
    "axes.spines.right": False, "legend.frameon": False, "axes.titlesize": 10, "axes.titleweight": "bold",
    "lines.linewidth": 2.0, "figure.dpi": 130,
})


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
    print("wrote", os.path.join(DOC, name))


# ----------------------------------------------------------------------------- Schelleng
def schelleng():
    fits = read("schelleng_fit.csv")
    fig, axes = plt.subplots(1, 2, figsize=(11, 4.6), sharey=True)
    cmap = ListedColormap([C[0], C[1], C[2]])
    norm = BoundaryNorm([-0.5, 0.5, 1.5, 2.5], 3)
    for ax, (fname, th) in zip(axes, [("schelleng.csv", 0.0), ("schelleng_thermal.csv", 0.5)]):
        rows = read(fname)
        betas = sorted({r["beta"] for r in rows})
        forces = sorted({r["force"] for r in rows})
        grid = [[0] * len(betas) for _ in forces]
        for r in rows:
            grid[forces.index(r["force"])][betas.index(r["beta"])] = int(r["regime"])

        def edges(v):
            lv = [math.log(x) for x in v]
            e = [lv[0] - 0.5 * (lv[1] - lv[0])]
            e += [0.5 * (lv[i] + lv[i + 1]) for i in range(len(lv) - 1)]
            e += [lv[-1] + 0.5 * (lv[-1] - lv[-2])]
            return [math.exp(x) for x in e]

        ax.pcolormesh(edges(betas), edges(forces), grid, cmap=cmap, norm=norm, edgecolors="white", linewidth=0.6)
        ax.set_xscale("log")
        ax.set_yscale("log")
        ax.grid(False)
        bb = [0.03, 0.17]
        for fi in fits:
            if abs(fi["thermal"] - th) > 1e-3:
                continue
            xs = [bb[0] * (bb[1] / bb[0]) ** (i / 40) for i in range(41)]
            p, A, pt, At = fi["exponent"], fi["prefactor"], fi["theory_exponent"], fi["schelleng_prefactor"]
            which = fi["which"]
            ax.plot(xs, [A * x ** p for x in xs], color=INK, lw=2.0, solid_capstyle="round")
            xt = [0.02 * (0.3 / 0.02) ** (i / 40) for i in range(41)]
            ax.plot(xt, [At * x ** pt for x in xt], color=INK2, lw=1.2, ls=(0, (4, 3)))
            ax.annotate(f"measured F_{which} ~ β^{p:.2f}", (bb[1], A * bb[1] ** p), textcoords="offset points",
                        xytext=(4, 2 if which == "max" else -10), fontsize=8, color=INK)
            ax.annotate(f"Schelleng ~ β^{int(pt)}", (0.25, At * 0.25 ** pt), textcoords="offset points", xytext=(-40, 4),
                        fontsize=8, color=INK2)
        if th > 0 and os.path.exists(os.path.join(DOC, "schelleng_existence.csv")):
            # once established, Helmholtz motion survives a much wider band (slow force sweeps from the band centre)
            for r in read("schelleng_existence.csv"):
                if int(r["points"]) != 1 or r["exist_min"] <= 0:
                    continue
                ax.plot([r["beta"]] * 2, [r["exist_min"], r["exist_max"]], color=INK, lw=1.6, solid_capstyle="butt")
                for y in (r["exist_min"], r["exist_max"]):
                    ax.plot([r["beta"] / 1.04, r["beta"] * 1.04], [y, y], color=INK, lw=1.6)
        ax.set_xlim(edges(betas)[0], edges(betas)[-1])
        ax.set_ylim(edges(forces)[0], edges(forces)[-1])
        ax.set_xlabel("relative bow position β (bridge → fingerboard)")
        ax.set_title(f"Thermal rosin model {'off' if th == 0 else 'on (Thermique 0.5)'}", loc="left")
    axes[0].set_ylabel("bow force F_B (N)")
    handles = [plt.Rectangle((0, 0), 1, 1, color=C[i]) for i in range(3)] + [
        plt.Line2D([], [], color=INK, lw=2), plt.Line2D([], [], color=INK2, lw=1.2, ls=(0, (4, 3)))]
    handles.append(plt.Line2D([], [], color=INK, lw=1.6, marker="_", ms=8))
    labels = ["Helmholtz from rest (cold start)", "multiple slip / surface sound", "raucous / aperiodic",
              "power-law fit of the cold-start limits (0.03 ≤ β ≤ 0.17)", "Schelleng: F_max ∝ 1/β, F_min ∝ 1/β²",
              "existence band: Helmholtz once established, force swept ×40 over 3 s"]
    fig.legend(handles, labels, loc="lower center", ncol=3, bbox_to_anchor=(0.5, -0.12), fontsize=8)
    fig.suptitle("Schelleng diagram — violin D string (293.7 Hz), v_B = 0.15 m/s, modal string at 96 kHz", x=0.01,
                 ha="left", fontsize=11, fontweight="bold", color=INK)
    save(fig, "schelleng.png")


# ----------------------------------------------------------------------------- Guettler
def guettler():
    rows = read("guettler.csv")
    fig, axes = plt.subplots(1, 2, figsize=(11, 4.4), sharey=True)
    seq = ListedColormap(["#0b3d77", "#1a5fb4", "#257de0", "#5c9fe8", "#9cc4f1", "#d4e6fa"])
    norm = BoundaryNorm([0, 2.5, 5.5, 10.5, 20.5, 40.5, 1000], 6)
    for ax, th in zip(axes, [0.0, 0.5]):
        sub = [r for r in rows if abs(r["thermal"] - th) < 1e-3]
        acc = sorted({r["accel"] for r in sub})
        frc = sorted({r["force"] for r in sub})
        grid = [[float("nan")] * len(acc) for _ in frc]
        never = []
        for r in sub:
            i, j = frc.index(r["force"]), acc.index(r["accel"])
            if r["periods_to_helmholtz"] >= 0:
                grid[i][j] = r["periods_to_helmholtz"]
            else:
                never.append((r["accel"], r["force"]))

        def edges(v):
            lv = [math.log(x) for x in v]
            e = [lv[0] - 0.5 * (lv[1] - lv[0])] + [0.5 * (lv[k] + lv[k + 1]) for k in range(len(lv) - 1)]
            e += [lv[-1] + 0.5 * (lv[-1] - lv[-2])]
            return [math.exp(x) for x in e]

        ax.set_facecolor("#f0f0f0")
        pm = ax.pcolormesh(edges(acc), edges(frc), grid, cmap=seq, norm=norm, edgecolors="white", linewidth=0.5)
        ax.set_xscale("log")
        ax.set_yscale("log")
        ax.grid(False)
        ax.set_xlabel("bow acceleration (m/s²)")
        ax.set_title(f"Thermal rosin model {'off' if th == 0 else 'on (Thermique 0.5)'}", loc="left")
    axes[0].set_ylabel("bow force F_B (N)")
    cb = fig.colorbar(pm, ax=axes, ticks=[1.25, 4, 8, 15.5, 30.5, 520], fraction=0.03, pad=0.02)
    cb.ax.set_yticklabels(["≤ 2", "3–5", "6–10", "11–20", "21–40", "> 40"])
    cb.set_label("periods of pre-Helmholtz transient (gray: no Helmholtz within 0.3 s)")
    fig.suptitle("Guettler diagram — violin D string, β = 0.0866, bow from rest at constant acceleration and force",
                 x=0.01, ha="left", fontsize=11, fontweight="bold", color=INK)
    save(fig, "guettler.png")


# ----------------------------------------------------------------------------- flattening
def flattening():
    rows = [r for r in read("flattening.csv") if int(r["regime"]) == 0]
    f0s = sorted({r["f0"] for r in rows})
    fig, axes = plt.subplots(1, len(f0s), figsize=(11, 3.6), sharey=True)
    for ax, f0 in zip(axes, f0s):
        for k, th in enumerate([0.0, 0.5]):
            pts = sorted((r["force"], r["cents_vs_light"]) for r in rows if r["f0"] == f0 and abs(r["thermal"] - th) < 1e-3)
            if not pts:
                continue
            ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], marker="o", ms=4,
                    markeredgecolor="white", markeredgewidth=1.0, label=f"thermal {'off' if th == 0 else 'on'}")
        ax.set_xscale("log")
        ax.axhline(0, color=INK2, lw=0.8)
        ax.set_title(f"{f0:.0f} Hz", loc="left")
        ax.set_xlabel("bow force (N)")
    axes[0].set_ylabel("pitch vs the lightest Helmholtz stroke (cents)")
    axes[0].legend(loc="lower left")
    fig.suptitle("Pitch flattening with bow force (Helmholtz motion only; β = 0.0866, v_B = 0.15 m/s)", x=0.01, ha="left",
                 fontsize=11, fontweight="bold", color=INK)
    fig.tight_layout(rect=(0, 0, 1, 0.93))
    save(fig, "flattening.png")


# ----------------------------------------------------------------------------- Helmholtz motion
def helmholtz():
    w = read("helmholtz_wave.csv")
    b = read("helmholtz_beta.csv")
    fig, axes = plt.subplots(1, 3, figsize=(12, 3.6))
    t = [r["t_ms"] for r in w]
    axes[0].plot(t, [r["bridge_force_N"] for r in w], color=C[0])
    axes[0].set_title("Bridge force (sawtooth)", loc="left")
    axes[0].set_xlabel("time (ms)")
    axes[0].set_ylabel("N")
    axes[1].plot(t, [r["relative_velocity"] for r in w], color=C[0])
    axes[1].set_title("Bow-string relative velocity", loc="left")
    axes[1].set_xlabel("time (ms)")
    axes[1].set_ylabel("m/s (0 = sticking)")
    f0s = sorted({r["f0"] for r in b})
    for k, f0 in enumerate(f0s):
        pts = sorted((r["beta"], r["stick_fraction"]) for r in b if r["f0"] == f0)
        axes[2].plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], marker="o", ms=4, markeredgecolor="white",
                     markeredgewidth=1.0, label=f"{f0:.0f} Hz", lw=1.4)
    xs = [0.04 + i * 0.003 for i in range(45)]
    axes[2].plot(xs, [1 - x for x in xs], color=INK2, lw=1.2, ls=(0, (4, 3)), label="ideal 1 − β")
    axes[2].set_title("Stick fraction vs bow position", loc="left")
    axes[2].set_xlabel("β")
    axes[2].set_ylabel("fraction of the period sticking")
    axes[2].legend(fontsize=8)
    fig.suptitle("Helmholtz motion of the modal string (violin D, 293.7 Hz, Force 0.5 band centre)", x=0.01, ha="left",
                 fontsize=11, fontweight="bold", color=INK)
    fig.tight_layout()
    save(fig, "helmholtz.png")


# ----------------------------------------------------------------------------- thermal rosin
def thermal():
    fig, axes = plt.subplots(1, 2, figsize=(11, 3.8))
    for k, (name, lab) in enumerate([("thermal_loop_0.csv", "Thermique 0"), ("thermal_loop_05.csv", "Thermique 0.5"),
                                     ("thermal_loop_1.csv", "Thermique 1")]):
        rows = read(name)
        slip = [r for r in rows if abs(r["relative_velocity"]) > 0.02]
        axes[0].plot([abs(r["relative_velocity"]) for r in slip], [r["mu_eff"] for r in slip], color=C[k], lw=1.4,
                     marker="o", ms=2.5, label=lab)
        axes[1].plot([i / 96.0 for i in range(len(rows))], [r["temperature"] for r in rows], color=C[k], lw=1.4, label=lab)
    axes[0].set_xlabel("sliding speed |v_rel| (m/s)")
    axes[0].set_ylabel("friction coefficient μ = f / F_B")
    axes[0].set_title("Friction during the slips (loops = thermal hysteresis)", loc="left")
    axes[0].legend(fontsize=8)
    axes[1].set_xlabel("time (ms)")
    axes[1].set_ylabel("contact temperature (normalised)")
    axes[1].set_title("Contact temperature over two periods", loc="left")
    fig.suptitle("Thermal rosin model (simplified Woodhouse 2003) — violin D string in Helmholtz motion", x=0.01,
                 ha="left", fontsize=11, fontweight="bold", color=INK)
    fig.tight_layout()
    save(fig, "thermal.png")


def energy():
    rows = read("energy.csv")
    fig, ax = plt.subplots(figsize=(7, 3.4))
    names = ["bow resting (v_B = 0)", "bow lifted", "bow resting, 2× force"]
    for ph in range(3):
        pts = [(r["t"], r["energy"]) for r in rows if int(r["phase"]) == ph]
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[ph], label=names[ph])
    ax.set_yscale("log")
    ax.set_xlabel("time (s)")
    ax.set_ylabel("discrete string energy (J)")
    ax.legend(fontsize=8)
    ax.set_title("Energy never increases without bow work (no sample-to-sample increase)", loc="left")
    save(fig, "energy.png")


# ----------------------------------------------------------------------------- wolf note
def wolf():
    rows = read("wolf.csv")
    fig, ax = plt.subplots(figsize=(7, 3.4))
    for k, body in enumerate([0.6, 1.0]):
        pts = sorted((r["f0"], r["slips_per_period"]) for r in rows if abs(r["body"] - body) < 1e-3)
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=C[k], marker="o", ms=5, markeredgecolor="white",
                markeredgewidth=1.0, label=f"Corps {body:.1f}")
    ax.axvline(214.0, color=INK2, lw=1.0, ls=(0, (4, 3)))
    ax.annotate("B1+ body mode (214 Hz)", (214.0, 1.5), textcoords="offset points", xytext=(4, 0), fontsize=8, color=INK2)
    ax.set_xlabel("note (Hz)")
    ax.set_ylabel("slips per period")
    ax.legend(fontsize=8)
    ax.set_title("Cello wolf: a light, lively body (Corps 1) breaks the note into double slip", loc="left")
    save(fig, "wolf.png")


# ----------------------------------------------------------------------------- sympathetic halo
def sympathetic():
    rows = read("sympathetic.csv")
    fig, ax = plt.subplots(figsize=(7, 3.4))
    labels = [f"Sympathie {r['sympathy']:.2f}\nHalo {r['halo']:.1f}" for r in rows]
    xs = list(range(len(rows)))
    ax.bar([x - 0.18 for x in xs], [r["tail_db_0_5s"] for r in rows], width=0.34, color=C[0], label="0.5 s after the bow")
    ax.bar([x + 0.18 for x in xs], [max(r["tail_db_1_5s"], -100) for r in rows], width=0.34, color=C[1],
           label="1.5 s after the bow")
    ax.set_xticks(xs)
    ax.set_xticklabels(labels, fontsize=7)
    ax.set_ylim(-100, 0)
    ax.set_ylabel("tail level vs the note (dB)")
    ax.legend(fontsize=8)
    ax.set_title("Sympathetic halo after a short D5 (violin, D-major strings)", loc="left")
    save(fig, "sympathetic.png")


if __name__ == "__main__":
    for f in (schelleng, guettler, flattening, helmholtz, thermal, energy, wolf, sympathetic):
        try:
            f()
        except FileNotFoundError as e:
            print("missing table:", e)
