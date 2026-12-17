#!/usr/bin/env python3
"""Penombre — "Electric": modal tables of the tines and reeds (generates core/src/engines/electric/ElectricTables.cpp).

Run from the repository root:  python3 tests/engines/electric/electric_modes.py

Model: a uniform Euler-Bernoulli cantilever (clamped at x = 0, free at x = L), Hermite cubic finite elements
(Ne elements), with a point mass m = mu rho A L at x = xi L (the tuning spring of a tine, the solder blob of a reed),
added consistently through the element shape functions. Checked against the closed-form roots of the bare cantilever
(beta_n L = 1.8751, 4.6941, 7.8548, 10.9955: ratios 1 : 6.2669 : 17.5475 : 34.3861).

For each key of each instrument the script stores, in dimensionless form:
  Omega1   omega1 L^2 sqrt(rho A / E I)    (gives the length that plays the note with the chosen cross-section)
  ratio    f_n / f_1 (n = 1..4)
  mmass    modal mass / (rho A L), mode shape normalised to +1 at the free end (where the pickup reads it)
  shape    phi_n(x / L) at 17 points, x / L = i / 16
and the physical length L (m) and beam mass rho A L (kg) of that key.

Geometry (sources in docs/electric/README.md):
  Tine piano   round spring-steel tine, d = 1.52 mm (0.060 in), tuning spring wound on the tine: about a quarter
               to a half of the tine's mass in the bass and middle, small at the top; it sits at 70-90 % of the length.
               The resulting lengths (about 160 mm at E1 down to 18 mm at E7) are those of the real harps.
  Bell tines   thinner tine, d = 1.2 mm, nearly bare (mu = 0.04 at the tip): the tine's own 1 : 6.3 overtone.
  Reed piano   flat spring-steel reed, width 4 mm, thickness 0.9 mm (bass) .. 0.6 mm (treble), solder at the tip:
               mu = 2 in the bass .. 0.15 at the top; lengths about 75 mm (A1) down to 14 mm (C7).
"""
import os
import sys

import numpy as np
import scipy.linalg as la

NE = 160
NPTS = 17
NMODES = 4


def hermite_shape(s, h):
    """Hermite cubic shape functions (w1, t1, w2, t2) at local coordinate s in [0, 1], element length h."""
    return np.array([1 - 3 * s**2 + 2 * s**3, h * (s - 2 * s**2 + s**3), 3 * s**2 - 2 * s**3, h * (-s**2 + s**3)])


def cantilever(masses, ne=NE):
    """masses: list of (mu, xi). Unit length, EI = 1, rho A = 1. Returns Omega (n), ratios, modal masses, shapes."""
    h = 1.0 / ne
    ke = np.array([[12, 6 * h, -12, 6 * h], [6 * h, 4 * h * h, -6 * h, 2 * h * h], [-12, -6 * h, 12, -6 * h],
                   [6 * h, 2 * h * h, -6 * h, 4 * h * h]]) / h**3
    me = h / 420.0 * np.array([[156, 22 * h, 54, -13 * h], [22 * h, 4 * h * h, 13 * h, -3 * h * h],
                               [54, 13 * h, 156, -22 * h], [-13 * h, -3 * h * h, -22 * h, 4 * h * h]])
    nd = 2 * (ne + 1)
    K = np.zeros((nd, nd))
    M = np.zeros((nd, nd))
    for e in range(ne):
        i = 2 * e
        K[i:i + 4, i:i + 4] += ke
        M[i:i + 4, i:i + 4] += me
    for mu, xi in masses:
        e = min(int(xi * ne), ne - 1)
        s = xi * ne - e
        N = hermite_shape(s, h)
        i = 2 * e
        M[i:i + 4, i:i + 4] += mu * np.outer(N, N)
    K = K[2:, 2:]
    M = M[2:, 2:]
    w2, V = la.eigh(K, M)
    om = np.sqrt(w2[:NMODES])
    ratios = om / om[0]
    mm = []
    shapes = []
    for n in range(NMODES):
        v = np.concatenate([[0.0, 0.0], V[:, n]])
        tip = v[-2]
        v = v / tip
        disp = v[0::2]
        vv = V[:, n] / tip
        mm.append(float(vv @ M @ vv))
        idx = np.linspace(0, ne, NPTS).round().astype(int)
        shapes.append(disp[idx])
    return om, ratios, np.array(mm), np.array(shapes)


def check():
    om, r, mm, sh = cantilever([])
    ref = np.array([1.875104, 4.694091, 7.854757, 10.995541]) ** 2
    err = np.max(np.abs(om / ref - 1))
    print("bare cantilever Omega:", om, "ratios", r, "max rel err %.2e" % err, "mmass", mm)
    assert err < 1e-4
    # tip mass mu = 1: Omega1 = 1.5573 (Laura et al. 1974, beta1 L = 1.2479)
    om1, _, _, _ = cantilever([(1.0, 1.0)])
    print("tip mass 1: Omega1 = %.4f (ref 1.5573)" % om1[0])
    assert abs(om1[0] / 1.5573 - 1) < 1e-3


def interp(table, k):
    xs = [a for a, _ in table]
    ys = [b for _, b in table]
    return float(np.interp(k, xs, ys))


STEEL_E, STEEL_RHO = 200e9, 7850.0


def instrument(name, keys, section, mu_of, xi_of):
    rows = []
    for k in keys:
        f0 = 440.0 * 2 ** ((k - 69) / 12.0)
        mu, xi = mu_of(k), xi_of(k)
        om, r, mm, sh = cantilever([(mu, xi)])
        EI, rA = section(k)
        L = np.sqrt(om[0] / (2 * np.pi * f0) * np.sqrt(EI / rA))
        rows.append((k, L, rA * L, om[0], r, mm, sh, mu, xi))
    print("%s:" % name)
    for k, L, m, O, r, mm, sh, mu, xi in rows[::4]:
        print("  key %5.1f  L %6.1f mm  mass %6.3f g  mu %.2f xi %.2f  ratios %s  mmass %s" %
              (k, L * 1e3, m * 1e3, mu, xi, np.array2string(r, precision=3), np.array2string(mm, precision=3)))
    return rows


def round_rod(d):
    return lambda k: (STEEL_E * np.pi * d**4 / 64.0, STEEL_RHO * np.pi * d * d / 4.0)


def flat_reed(k):
    b = 4e-3
    t = interp([(21, 0.9e-3), (60, 0.75e-3), (108, 0.6e-3)], k)
    return STEEL_E * b * t**3 / 12.0, STEEL_RHO * b * t


def cf(x, digits=6):
    """C++ float literal."""
    s = "%.*g" % (digits, x)
    if "e" in s:
        m, e = s.split("e")
        if "." not in m:
            m += ".0"
        s = m + "e" + e
    elif "." not in s:
        s += ".0"
    return s + "f"


def emit(f, cname, rows):
    f.write("const BeamKey %s[%d] = {\n" % (cname, len(rows)))
    for k, L, m, O, r, mm, sh, mu, xi in rows:
        f.write("  {%s, %s, %s, %s,\n" % (cf(k), cf(L), cf(m), cf(O)))
        f.write("   {%s},\n" % ", ".join(cf(x) for x in r))
        f.write("   {%s},\n" % ", ".join(cf(x) for x in mm))
        f.write("   {")
        f.write(",\n    ".join("{" + ", ".join(cf(x, 5) for x in s) + "}" for s in sh))
        f.write("}},\n")
    f.write("};\n\n")


def main():
    check()
    keys = list(range(21, 109, 3))
    tine = instrument("tine piano", keys, round_rod(1.52e-3),
                      lambda k: interp([(21, 0.32), (40, 0.28), (64, 0.36), (84, 0.40), (96, 0.22), (108, 0.06)], k),
                      lambda k: interp([(21, 0.72), (60, 0.80), (96, 0.86), (108, 0.92)], k))
    bell = instrument("bell tines", keys, round_rod(1.2e-3),
                      lambda k: 0.04, lambda k: 0.98)
    reed = instrument("reed piano", keys, flat_reed,
                      lambda k: interp([(21, 2.2), (45, 1.6), (69, 0.8), (90, 0.35), (108, 0.15)], k),
                      lambda k: 0.97)
    out = os.path.join("core", "src", "engines", "electric", "ElectricTables.cpp")
    with open(out, "w") as f:
        f.write("// Penombre — \"Electric\": modal tables of the tines and reeds.\n")
        f.write("// GENERATED by tests/engines/electric/electric_modes.py (Euler-Bernoulli cantilever with a point mass,\n")
        f.write("// Hermite finite elements, %d elements). Do not edit by hand.\n" % NE)
        f.write("#include \"ElectricTables.h\"\n\nnamespace pnb {\nnamespace electric {\n\n")
        emit(f, "kTineKeys", tine)
        emit(f, "kBellKeys", bell)
        emit(f, "kReedKeys", reed)
        f.write("}  // namespace electric\n}  // namespace pnb\n")
    print("wrote", out, "(%d keys per instrument)" % len(keys))


if __name__ == "__main__":
    sys.exit(main())
