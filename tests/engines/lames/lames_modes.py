#!/usr/bin/env python3
"""Modal tables of the "Lames" engine: Timoshenko beam finite elements for the bars, rods and tines.

    python3 tests/engines/lames/lames_modes.py    (numpy + scipy; about a minute)

Writes core/src/engines/lames/LamesTables.cpp (the data the engine interpolates at note-on) and the measured
tables docs/lames/modes_*.csv. The figures are drawn by tests/engines/lames/plot_lames.py.

Model: a Timoshenko beam (bending + shear + rotary inertia), two-node elements with linear interpolation of the
deflection w and the section rotation theta, shear term under one-point (reduced) integration (no shear locking),
consistent mass for rho A (translation) and rho I (rotary inertia). 600 elements: the frequencies of the first 20
modes converge to < 0.1 % (checked against the closed-form Euler-Bernoulli roots in the slender limit, printed below).
Dimensionless units: E = rho = L = 1, reference section A0, I0 (thickness h0 = s L). The fundamental is reported as
Omega1 = omega1 L^2 sqrt(rho A0 / (E I0)) so that a bar of real dimensions plays f1 = Omega1 / (2 pi L^2) sqrt(E I0 / (rho A0)).

Configurations (one 1-D or 2-D table each):
  FF    free-free rectangular bar (glockenspiel, celesta, gender keys), slenderness h0/L x thickness profile
        h(x) = h0 (1 + c u(x)), u = parabolic arch over the central 64 % (c < 0: undercut as on marimba bars,
        c > 0: crowned / thicker middle as on many gamelan keys)
  ROD   clamped-free round rod (toy piano), slenderness d/L x clamp rotational stiffness k (units E I / L)
  TIP   clamped-free thin tine with a tip mass (music-box comb teeth weighted with lead), mass ratio mu = m_tip / (rho A L)
  KAL   kalimba tine, shape k in [-1, 1]: k > 0 Chapman's (2012) mounting, clamped at the pressure bar and simply
        supported on the bridge with a back length a = 0.4 k (front length 1); k < 0 the tine (rigidly held at the
        bridge) thinned towards the tip, thickness h0 (1 + 0.35 k x): the measured overtone ratios of real tines,
        5.3 .. 6.8 (Chapman), straddle the uniform cantilever's 6.27
  TONG  tongue of a steel tongue drum: tapered plate strip b(x) = b0 (1 - tau x) with an elastic root (rotational
        stiffness 6 E I0 / L: the tongue is cut out of a curved shell, its root is not rigid), taper tau
Per configuration and mode: frequency ratio f_n / f_1, modal mass (shape normalised to max |phi| = 1 on the sounding
part, in units of rho A0 L), net support force participation int(rho A phi) / (rho A0 L) (the force a mode sends into
the frame or soundboard is omega^2 rho A0 L times it) and the deflection shape of the first 8 modes at 33 points.
"""
import math
import os

import numpy as np
from scipy.linalg import eigh

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
OUT_CPP = os.path.join(ROOT, "core", "src", "engines", "lames", "LamesTables.cpp")
DOC = os.path.join(ROOT, "docs", "lames")

NMODES = 20      # frequency ratios / masses / participations per entry
NSHAPE = 8       # tabulated shapes
NPTS = 33        # shape samples x / L = i / 32
NEL = 600


def beam(s, section="rect", nu=0.29, h=None, b=None, length=1.0, back=0.0, clamp=None, krot=None, tip=0.0,
         nmodes=NMODES, EG=None):
    """Timoshenko beam modes. The beam spans [0, back + length]; the sounding part is [back, back + length].
    clamp: None (free left end) or 'clamped'; krot: rotational spring at x = 0 instead of a clamp (units E I0 / L);
    back > 0: simply supported at x = back (kalimba bridge) with the left end clamped.
    EG: ratio E / G of an orthotropic material (wood along the grain: about 10 .. 16); None = isotropic (2 (1 + nu)).
    Returns (Omega1, ratios, masses, participation, shapes[NSHAPE][NPTS])."""
    total = back + length
    n_el = int(round(NEL * total / length))
    xe = np.linspace(0.0, total, n_el + 1)
    nd = 2 * (n_el + 1)
    K = np.zeros((nd, nd))
    M = np.zeros((nd, nd))
    G = 1.0 / (2.0 * (1.0 + nu)) if EG is None else 1.0 / EG
    if section == "rect":
        kappa = 10.0 * (1.0 + nu) / (12.0 + 11.0 * nu) if EG is None else 5.0 / 6.0
        A0, I0 = s * 1.0, s ** 3 / 12.0          # width 1
    else:
        kappa = 6.0 * (1.0 + nu) / (7.0 + 6.0 * nu)
        A0, I0 = math.pi * s * s / 4.0, math.pi * s ** 4 / 64.0
    for e in range(n_el):
        x0, x1 = xe[e], xe[e + 1]
        l = x1 - x0
        xm = 0.5 * (x0 + x1) - back                 # coordinate on the sounding part
        hf = h(xm) if h is not None else 1.0
        bf = b(xm) if b is not None else 1.0
        if section == "rect":
            A, I = A0 * hf * bf, I0 * hf ** 3 * bf
        else:
            A, I = A0 * hf * hf, I0 * hf ** 4
        dofs = [2 * e, 2 * e + 1, 2 * e + 2, 2 * e + 3]   # w0 th0 w1 th1
        Kb = (I / l) * np.array([[0, 0, 0, 0], [0, 1, 0, -1], [0, 0, 0, 0], [0, -1, 0, 1]], float)
        Bs = np.array([-1.0 / l, -0.5, 1.0 / l, -0.5])
        Ks = kappa * G * A * l * np.outer(Bs, Bs)
        mw = A * l / 6.0 * np.array([[2, 1], [1, 2]], float)
        mr = I * l / 6.0 * np.array([[2, 1], [1, 2]], float)
        Me = np.zeros((4, 4))
        Me[np.ix_([0, 2], [0, 2])] = mw
        Me[np.ix_([1, 3], [1, 3])] = mr
        K[np.ix_(dofs, dofs)] += Kb + Ks
        M[np.ix_(dofs, dofs)] += Me
    if tip > 0.0:
        M[nd - 2, nd - 2] += tip * A0 * length
    keep = np.ones(nd, bool)
    if clamp == "clamped":
        keep[0] = keep[1] = False
    if krot is not None:
        keep[0] = False                              # pinned root ...
        K[1, 1] += krot * I0 / length                # ... with a rotational spring
    if back > 0.0:
        ib = int(round(back / total * n_el))
        K[2 * ib, 2 * ib] += 1e7 * I0 / length ** 3  # bridge: very stiff point support
    idx = np.where(keep)[0]
    Kr, Mr = K[np.ix_(idx, idx)], M[np.ix_(idx, idx)]
    free = clamp is None and krot is None
    want = nmodes + (2 if free else 0)
    lam, vec = eigh(Kr, Mr, subset_by_index=[0, want - 1])
    if free:
        lam, vec = lam[2:], vec[:, 2:]
    full = np.zeros((nd, vec.shape[1]))
    full[idx, :] = vec
    w = full[0::2, :]
    xs = xe - back
    front = xs >= -1e-12
    r0 = math.sqrt(I0 / A0)
    om = np.sqrt(np.maximum(lam, 0.0))
    Omega1 = om[0] / r0
    ratios, masses, parts, shapes = [], [], [], []
    xq = np.linspace(0.0, length, NPTS)
    Mww = M[0::2, 0::2]
    for k in range(vec.shape[1]):
        wk = w[:, k]
        mx = np.max(np.abs(wk[front]))
        # sign: positive at the free end (clamped-free) or at the left end (free-free)
        ref = wk[-1] if not free else wk[np.argmax(front)]
        sgn = 1.0 if ref >= 0 else -1.0
        phi = full[:, k] * sgn / mx
        mk = phi @ M @ phi / (A0 * length)
        pk = np.sum(Mww @ phi[0::2]) / (A0 * length)
        ratios.append(om[k] / om[0])
        masses.append(mk)
        parts.append(pk)
        if k < NSHAPE:
            shapes.append(np.interp(xq, xs[front], phi[0::2][front]))
    return Omega1, ratios, masses, parts, shapes


# ---------------------------------------------------------------------------------------------------------------
# closed-form checks (Euler-Bernoulli roots)
def eb_roots(cosh_eq, n):
    roots = []
    x = 1.0
    while len(roots) < n:
        a, b = x, x + 0.01
        if cosh_eq(a) * cosh_eq(b) < 0:
            for _ in range(80):
                m = 0.5 * (a + b)
                if cosh_eq(a) * cosh_eq(m) <= 0:
                    b = m
                else:
                    a = m
            roots.append(0.5 * (a + b))
        x += 0.01
    return np.array(roots)


def check():
    ff = eb_roots(lambda b: math.cos(b) * math.cosh(b) - 1.0, 8)
    cf = eb_roots(lambda b: math.cos(b) * math.cosh(b) + 1.0, 8)
    O, r, m, p, _ = beam(0.002)
    print("free-free, h/L = 0.002: Omega1 %.4f (EB %.4f)" % (O, ff[0] ** 2))
    print("   ratios FEM", " ".join("%.4f" % v for v in r[:6]))
    print("   ratios EB ", " ".join("%.4f" % v for v in (ff[:6] / ff[0]) ** 2))
    print("   modal masses (max|phi| = 1): %.4f %.4f (EB 0.25 0.25)" % (m[0], m[1]))
    O, r, m, p, _ = beam(0.002, section="rect", clamp="clamped")
    print("clamped-free, h/L = 0.002: Omega1 %.4f (EB %.4f)" % (O, cf[0] ** 2))
    print("   ratios FEM", " ".join("%.4f" % v for v in r[:6]))
    print("   ratios EB ", " ".join("%.4f" % v for v in (cf[:6] / cf[0]) ** 2))
    print("   participation mode 1 %.4f (EB 0.3915)" % p[0])
    O, r, m, p, _ = beam(0.002, section="rect", clamp="clamped", tip=1.0)
    # EB tip mass mu = 1: beta1 = 1.2479 (Laura et al. 1974)
    print("clamped-free + tip mass mu = 1: Omega1 %.4f (EB 1.2479^2 = %.4f)" % (O, 1.2479 ** 2))
    return ff, cf


# ---------------------------------------------------------------------------------------------------------------
def arch(c):
    return lambda x: 1.0 + c * max(0.0, 1.0 - ((x - 0.5) / 0.32) ** 2)


FF_S = [0.005, 0.03, 0.05, 0.07, 0.09, 0.11]
FF_P = [-1.0, -2.0 / 3.0, -1.0 / 3.0, 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0]
ROD_S = [0.01, 0.03, 0.05, 0.07, 0.09, 0.12]
ROD_K = [1e9, 30.0, 10.0, 4.0]
TIP_MU = [0.0, 0.1, 0.25, 0.5, 0.8, 1.2, 1.8]
KAL_K = [-1.0, -2.0 / 3.0, -1.0 / 3.0, 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0]   # < 0: tip thinned, > 0: back length
TONG_T = [-0.3, 0.0, 0.25, 0.5, 0.7]
UNDERCUT, CROWN = 0.61, 0.36   # arch depth at Forme -1 / +1


def ffProfile(p):
    return -UNDERCUT * (-p) if p < 0 else CROWN * p


def main():
    os.makedirs(DOC, exist_ok=True)
    ff, cf = check()
    entries = {}
    print("FF bars ...")
    entries["FF"] = [[beam(s, h=arch(ffProfile(p))) for p in FF_P] for s in FF_S]
    print("rods ...")
    entries["ROD"] = [[beam(s, section="round", clamp="clamped" if k > 1e8 else None, krot=None if k > 1e8 else k)
                       for k in ROD_K] for s in ROD_S]
    print("tines with tip mass ...")
    entries["TIP"] = [beam(0.03, clamp="clamped", tip=mu) for mu in TIP_MU]
    print("kalimba tines ...")
    entries["KAL"] = [beam(0.03, clamp="clamped", back=0.4 * k) if k > 0 else
                      beam(0.03, clamp="clamped", h=(lambda t: (lambda x: 1.0 - t * x))(-0.35 * k)) for k in KAL_K]
    print("tongues ...")
    entries["TONG"] = [beam(0.04, b=(lambda t: (lambda x: 1.0 - t * x))(t), krot=6.0) for t in TONG_T]

    # ---- CSV (docs)
    with open(os.path.join(DOC, "modes_barres.csv"), "w") as f:
        f.write("h_sur_L,forme,Omega1," + ",".join("r%d" % (k + 1) for k in range(8)) + "\n")
        for i, s in enumerate(FF_S):
            for j, p in enumerate(FF_P):
                O, r, m, pa, sh = entries["FF"][i][j]
                f.write("%.3f,%.3f,%.4f," % (s, p, O) + ",".join("%.4f" % v for v in r[:8]) + "\n")
    with open(os.path.join(DOC, "modes_tiges.csv"), "w") as f:
        f.write("d_sur_L,k_encastrement,Omega1," + ",".join("r%d" % (k + 1) for k in range(6)) + "\n")
        for i, s in enumerate(ROD_S):
            for j, k in enumerate(ROD_K):
                O, r, m, pa, sh = entries["ROD"][i][j]
                f.write("%.3f,%g,%.4f," % (s, min(k, 1e9), O) + ",".join("%.4f" % v for v in r[:6]) + "\n")
    with open(os.path.join(DOC, "modes_lames_pincees.csv"), "w") as f:
        f.write("config,parametre,Omega1," + ",".join("r%d" % (k + 1) for k in range(6)) + "\n")
        for mu, e in zip(TIP_MU, entries["TIP"]):
            f.write("boite_a_musique,%.2f,%.4f," % (mu, e[0]) + ",".join("%.4f" % v for v in e[1][:6]) + "\n")
        for a, e in zip(KAL_K, entries["KAL"]):
            f.write("kalimba,%.2f,%.4f," % (a, e[0]) + ",".join("%.4f" % v for v in e[1][:6]) + "\n")
        for t, e in zip(TONG_T, entries["TONG"]):
            f.write("langue,%.2f,%.4f," % (t, e[0]) + ",".join("%.4f" % v for v in e[1][:6]) + "\n")
    with open(os.path.join(DOC, "modes_formes.csv"), "w") as f:
        f.write("config,mode,x," + "phi\n")
        for name, e in (("barre_libre", entries["FF"][1][3]), ("barre_creusee", entries["FF"][1][0]),
                        ("tige", entries["ROD"][1][0]), ("kalimba", entries["KAL"][3])):
            for k in range(4):
                for i in range(NPTS):
                    f.write("%s,%d,%.4f,%.5f\n" % (name, k + 1, i / (NPTS - 1), e[4][k][i]))

    # ---- C++ tables
    def fmt(v):
        if abs(v) < 1e-6:
            return "0.f"
        t = "%.5g" % v
        if "." not in t and "e" not in t:
            t += "."
        return t + "f"

    def entry(e):
        O, r, m, pa, sh = e
        r = list(r) + [r[-1]] * (NMODES - len(r))
        s = "{" + fmt(O) + ", {" + ", ".join(fmt(v) for v in r[:NMODES]) + "},\n     {"
        s += ", ".join(fmt(min(v, 1e3)) for v in m[:NMODES]) + "},\n     {"
        s += ", ".join(fmt(v) for v in pa[:NMODES]) + "},\n     {"
        s += ",\n      ".join("{" + ", ".join(fmt(v) for v in row) + "}" for row in sh[:NSHAPE]) + "}}"
        return s

    with open(OUT_CPP, "w") as f:
        f.write("// Penombre — \"Lames\": modal tables computed by tests/engines/lames/lames_modes.py (Timoshenko beam finite\n"
                "// elements). GENERATED FILE: edit the script, not this file. See LamesTables.h.\n")
        f.write('#include "LamesTables.h"\n\nnamespace pnb {\nnamespace lames {\n\n')
        f.write("const float kFFSlender[kFFNumS] = {" + ", ".join(fmt(v) for v in FF_S) + "};\n")
        f.write("const float kFFProfile[kFFNumP] = {" + ", ".join(fmt(v) for v in FF_P) + "};\n")
        f.write("const float kRodSlender[kRodNumS] = {" + ", ".join(fmt(v) for v in ROD_S) + "};\n")
        f.write("const float kRodClamp[kRodNumK] = {" + ", ".join(fmt(min(v, 1e9)) for v in ROD_K) + "};\n")
        f.write("const float kTipMass[kTipNum] = {" + ", ".join(fmt(v) for v in TIP_MU) + "};\n")
        f.write("const float kKalShape[kKalNum] = {" + ", ".join(fmt(v) for v in KAL_K) + "};\n")
        f.write("const float kTongTaper[kTongNum] = {" + ", ".join(fmt(v) for v in TONG_T) + "};\n\n")
        f.write("const BeamEntry kFF[kFFNumS][kFFNumP] = {\n")
        f.write(",\n".join("  {" + ",\n   ".join(entry(e) for e in row) + "}" for row in entries["FF"]) + "};\n\n")
        f.write("const BeamEntry kRod[kRodNumS][kRodNumK] = {\n")
        f.write(",\n".join("  {" + ",\n   ".join(entry(e) for e in row) + "}" for row in entries["ROD"]) + "};\n\n")
        for nm, key in (("kTip", "TIP"), ("kKal", "KAL"), ("kTong", "TONG")):
            n = {"TIP": "kTipNum", "KAL": "kKalNum", "TONG": "kTongNum"}[key]
            f.write("const BeamEntry %s[%s] = {\n" % (nm, n) + ",\n".join("  " + entry(e) for e in entries[key]) + "};\n\n")
        f.write("}  // namespace lames\n}  // namespace pnb\n")
    print("wrote", OUT_CPP)
    # summary
    for i, s in enumerate(FF_S):
        print("FF h/L %.3f:" % s, "  ".join("p%+.2f: %.3f %.3f" % (p, entries["FF"][i][j][1][1], entries["FF"][i][j][1][2])
                                          for j, p in enumerate(FF_P)))
    for i, s in enumerate(ROD_S):
        print("ROD d/L %.3f:" % s, "  ".join("k%g: %.3f %.3f" % (min(k, 1e9), entries["ROD"][i][j][1][1],
                                                                  entries["ROD"][i][j][1][2]) for j, k in enumerate(ROD_K)))
    for mu, e in zip(TIP_MU, entries["TIP"]):
        print("TIP mu %.2f: Omega1 %.3f ratios %.3f %.3f" % (mu, e[0], e[1][1], e[1][2]))
    for a, e in zip(KAL_K, entries["KAL"]):
        print("KAL a %.2f: Omega1 %.3f ratios %.3f %.3f %.3f  masses %.3f %.3f %.3f" % (a, e[0], e[1][1], e[1][2], e[1][3],
                                                                                    e[2][0], e[2][1], e[2][2]))
    for t, e in zip(TONG_T, entries["TONG"]):
        print("TONG taper %.2f: Omega1 %.3f ratios %.3f %.3f" % (t, e[0], e[1][1], e[1][2]))


if __name__ == "__main__":
    main()
