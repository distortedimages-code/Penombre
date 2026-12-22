#!/usr/bin/env python3
"""Marimba and vibraphone bars of the "Lames" engine: undercut bars tuned by finite elements.

    python3 tests/engines/lames/lames_tuned_bars.py      (numpy + scipy; a few minutes)

Writes core/src/engines/lames/LamesTunedTables.cpp (the data the engine interpolates at note-on) and
docs/lames/modes_marimba_vibraphone.csv.

A marimba bar is a free-free rosewood bar whose middle is cut away from below (the "undercut" or arch): thinning the
middle lowers the fundamental much more than the overtones (the fundamental bends the bar in the middle, the second
mode has a node there), so the maker can bring the first overtone to two octaves (4 f1) and, by also shaping the arch,
the second overtone to three octaves and a major third (10 f1): 1 : 4 : 10 (Moore 1970; Bork, Applied Acoustics 46,
1995; Petrolito & Legge, JASA 102, 1997; Fletcher & Rossing 1998, ch. 19). A vibraphone bar is aluminium, undercut the
same way but tuned 1 : 4 only (its third partial is left where the arch puts it).

Model: the Timoshenko beam of lames_modes.py (600 elements; wood: E / G = 14 along the grain, shear coefficient 5/6;
aluminium: nu = 0.33). Thickness profile h(x) = h0 (1 - c1 a(x; 0.35) - c2 a(x; 0.10)), a(x; w) = max(0, 1 - ((x - 1/2)
/ w)^2): a wide parabolic arch over the central 70 % and a narrow one over the central 20 %. A single arch cannot give
1 : 4 : 10 (least squares stop at about 1 : 4.15 : 9.8 for every width and exponent tried); the second, narrow term
(c2 < 0: a slightly thicker ridge in the middle of the arch, i.e. the deepest cut on either side of the centre, as on
real bars) reaches the two targets exactly. Marimba: (c1, c2) solved for f2/f1 = 4, f3/f1 = 10; vibraphone: c2 = 0,
c1 solved for f2/f1 = 4.

Table axes: slenderness h0 / L (7 values) x geometry g (Forme): -1 uniform bar, -0.5 half the tuned undercut, 0 the
tuned bar, +0.5 / +1 deeper main arch (c1 + 0.06 / + 0.12: overtones above 4 and 10). Per entry: the BeamEntry of
lames_modes.py, plus the node of the fundamental (where the cords hold the bar) and three torsion factors (Rayleigh
quotient of the free-free torsion modes cos(n pi x) on the profile: J ~ h^3, I_p ~ h, relative to the uniform bar).
"""
import math
import os
import sys

import numpy as np
from scipy.optimize import brentq, least_squares

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lames_modes import NMODES, NPTS, NSHAPE, beam  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
OUT_CPP = os.path.join(ROOT, "core", "src", "engines", "lames", "LamesTunedTables.cpp")
DOC = os.path.join(ROOT, "docs", "lames")

SLENDER = [0.02, 0.035, 0.05, 0.07, 0.09, 0.11, 0.13]
GEOM = [-1.0, -0.5, 0.0, 0.5, 1.0]
W1, W2 = 0.35, 0.10
MATERIALS = [("marimba", 14.0, 0.29, True), ("vibraphone", None, 0.33, False)]


def profile(c1, c2):
    def h(x):
        d = abs(x - 0.5)
        return 1.0 - c1 * max(0.0, 1.0 - (d / W1) ** 2) - c2 * max(0.0, 1.0 - (d / W2) ** 2)
    return h


def ratios(s, c1, c2, EG, nu, nmodes=4):
    O, r, m, p, sh = beam(s, h=profile(c1, c2), EG=EG, nu=nu, nmodes=nmodes)
    return r


def tune(s, EG, nu, both, guess):
    if both:
        def res(p):
            r = ratios(s, p[0], p[1], EG, nu)
            return [r[1] - 4.0, 0.4 * (r[2] - 10.0)]
        # (finite-difference step 1e-4: the default one is lost in the rounding of the eigenvalues)
        sol = least_squares(res, guess, bounds=([0.0, -0.8], [0.95, 0.9]), xtol=1e-12, ftol=1e-12, diff_step=1e-4)
        return float(sol.x[0]), float(sol.x[1])
    c1 = brentq(lambda c: ratios(s, c, 0.0, EG, nu, 3)[1] - 4.0, 0.2, 0.9, xtol=1e-9)
    return c1, 0.0


def torsion(h, n):
    x = np.linspace(0.0, 1.0, 2001)
    hx = np.array([h(v) for v in x])
    num = np.trapezoid(hx ** 3 * np.sin(n * math.pi * x) ** 2, x)
    den = np.trapezoid(hx * np.cos(n * math.pi * x) ** 2, x)
    return math.sqrt(num / den)


def node(shape):
    # first zero crossing of the fundamental's shape (free-free: positive at the ends, negative in the middle)
    xs = np.linspace(0.0, 1.0, NPTS)
    for i in range(NPTS - 1):
        if shape[i] > 0.0 >= shape[i + 1]:
            return float(xs[i] + (xs[i + 1] - xs[i]) * shape[i] / (shape[i] - shape[i + 1]))
    return 0.224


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


def main():
    os.makedirs(DOC, exist_ok=True)
    tables, nodes, tors, profs = [], [], [], []
    rows = []
    for name, EG, nu, both in MATERIALS:
        tuned = {}
        guess = [0.75, -0.07]
        # continuation from the stout bars (where the two targets are easy to reach) to the slender ones
        for s in sorted(SLENDER, reverse=True):
            c1, c2 = tune(s, EG, nu, both, guess)
            guess = [c1, c2]
            tuned[s] = (c1, c2)
            r = ratios(s, c1, c2, EG, nu)
            print("%-10s h/L %.3f: c1 %.4f c2 %+.4f  ratios %.4f %.4f %.4f" % (name, s, c1, c2, r[1], r[2], r[3]), flush=True)
        T, N, Q, P = [], [], [], []
        for s in SLENDER:
            row, nrow, qrow, prow = [], [], [], []
            for g in GEOM:
                c1, c2 = tuned[s]
                if g <= 0.0:
                    c1, c2 = (1.0 + g) * c1, (1.0 + g) * c2
                else:
                    c1 = c1 + 0.12 * g
                h = profile(c1, c2)
                e = beam(s, h=h, EG=EG, nu=nu)
                row.append(e)
                nrow.append(node(e[4][0]))
                qrow.append([torsion(h, n) for n in (1, 2, 3)])
                hmin = min(h(v) for v in np.linspace(0.0, 1.0, 401))
                prow.append([c1, c2, hmin])
                rows.append((name, s, g, c1, c2, hmin, e[0], e[1][:6], nrow[-1], qrow[-1]))
            T.append(row)
            N.append(nrow)
            Q.append(qrow)
            P.append(prow)
        tables.append(T)
        nodes.append(N)
        tors.append(Q)
        profs.append(P)

    with open(os.path.join(DOC, "modes_marimba_vibraphone.csv"), "w") as f:
        f.write("barre,h_sur_L,forme,c1,c2,epaisseur_min,Omega1,r1,r2,r3,r4,r5,r6,noeud,torsion1,torsion2,torsion3\n")
        for name, s, g, c1, c2, hmin, O, r, nd, q in rows:
            f.write("%s,%.3f,%.2f,%.4f,%.4f,%.3f,%.4f,%s,%.4f,%s\n" % (name, s, g, c1, c2, hmin, O, ",".join("%.4f" % v for v in r),
                                                                    nd, ",".join("%.4f" % v for v in q)))

    with open(OUT_CPP, "w") as f:
        f.write("// Penombre — \"Lames\": marimba and vibraphone bars (undercut, tuned 1 : 4 : 10 and 1 : 4) computed by\n"
                "// tests/engines/lames/lames_tuned_bars.py (Timoshenko beam finite elements). GENERATED FILE: edit the script,\n"
                "// not this file. See LamesTables.h.\n")
        f.write('#include "LamesTables.h"\n\nnamespace pnb {\nnamespace lames {\n\n')
        f.write("const float kTunedSlender[kTunedNumS] = {" + ", ".join(fmt(v) for v in SLENDER) + "};\n")
        f.write("const float kTunedGeom[kTunedNumG] = {" + ", ".join(fmt(v) for v in GEOM) + "};\n\n")
        f.write("const BeamEntry kTuned[kTunedBars][kTunedNumS][kTunedNumG] = {\n")
        f.write(",\n".join(" {" + ",\n  ".join("{" + ",\n   ".join(entry(e) for e in row) + "}" for row in T) + "}" for T in tables))
        f.write("};\n\n")
        f.write("const float kTunedNode[kTunedBars][kTunedNumS][kTunedNumG] = {\n")
        f.write(",\n".join(" {" + ", ".join("{" + ", ".join(fmt(v) for v in row) + "}" for row in N) + "}" for N in nodes))
        f.write("};\n\n")
        f.write("const float kTunedTorsion[kTunedBars][kTunedNumS][kTunedNumG][3] = {\n")
        f.write(",\n".join(" {" + ",\n  ".join("{" + ", ".join("{" + ", ".join(fmt(v) for v in q) + "}" for q in row) + "}"
                                               for row in Q) + "}" for Q in tors))
        f.write("};\n\n")
        f.write("const float kTunedProfile[kTunedBars][kTunedNumS][kTunedNumG][3] = {\n")
        f.write(",\n".join(" {" + ",\n  ".join("{" + ", ".join("{" + ", ".join(fmt(v) for v in q) + "}" for q in row) + "}"
                                               for row in P) + "}" for P in profs))
        f.write("};\n\n}  // namespace lames\n}  // namespace pnb\n")
    print("wrote", OUT_CPP)


if __name__ == "__main__":
    main()
