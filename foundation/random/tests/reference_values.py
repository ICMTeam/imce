# SPDX-License-Identifier: Apache-2.0
"""Independent reference values for the tests of foundation.random.

Computes, from the published algorithms and data and without the code under
test, the known answers that engines_test.cc and sequences_test.cc compare
with, and checks that each constant those files declare equals its value
here:

- Philox4x32-10: the three vectors of Random123's kat_vectors
  (philox4x32 10 ...), and output 10000 of C++26's philox4x32
  ([rand.predef]: 1955073260), from the round function of Salmon et al.;
- Pcg32: the first six outputs of pcg-c-basic's pcg32-demo with seed 42 and
  sequence 54 (pcg32_srandom_r);
- SplitMix64: the first five outputs from the state 1234567 (Vigna's
  splitmix64.c);
- xoroshiro128++: the first ten outputs from the state {1, 2} (Blackman and
  Vigna's xoroshiro128plusplus.c);
- Sobol: points 0 to 7 of dimensions 1 to 3, and two digests of the 32-bit
  integer coordinates of all 1024 dimensions (points 0 to 4095 by the
  recursion of Joe and Kuo's sobol.cc, X_i = X_{i-1} XOR v_c with c the
  position of the lowest zero bit of i - 1; points 2^32 - 64 to 2^32 - 1
  from the Gray code), read from ../data/new-joe-kuo-6.21201.1024. The
  digest is h <- (h XOR x) * 0x100000001b3 mod 2^64 over the coordinates x
  point by point, from h = 0xcbf29ce484222325.

  python3 reference_values.py           prints the values
  python3 reference_values.py --check   exits 1 unless every constant of
                                        the test sources equals its value
"""

from __future__ import annotations

import pathlib
import re
import sys

M32 = (1 << 32) - 1
M64 = (1 << 64) - 1
TESTS = pathlib.Path(__file__).resolve().parent
DATA = TESTS.parent / "data" / "new-joe-kuo-6.21201.1024"


def philox(counter: list[int], key: list[int]) -> list[int]:
    """Philox4x32-10 of Salmon, Moraes, Dror and Shaw (SC 2011)."""
    c, k = list(counter), list(key)
    for _ in range(10):
        p0, p1 = 0xD2511F53 * c[0], 0xCD9E8D57 * c[2]
        c = [((p1 >> 32) ^ c[1] ^ k[0]) & M32, p1 & M32,
             ((p0 >> 32) ^ c[3] ^ k[1]) & M32, p0 & M32]
        k = [(k[0] + 0x9E3779B9) & M32, (k[1] + 0xBB67AE85) & M32]
    return c


def philox_output(seed: int, n: int) -> int:
    """Output n (1-based) of C++26 philox4x32 seeded with seed < 2^32."""
    block, word = divmod(n - 1, 4)
    counter = [block & M32, (block >> 32) & M32, 0, 0]
    return philox(counter, [seed, 0])[word]


def pcg32(seed: int, sequence: int, n: int) -> list[int]:
    """The first n outputs of pcg32 after pcg32_srandom_r(seed, sequence)."""
    state, increment = 0, ((sequence << 1) | 1) & M64
    out = []

    def step() -> int:
        nonlocal state
        old = state
        state = (old * 6364136223846793005 + increment) & M64
        shifted = (((old >> 18) ^ old) >> 27) & M32
        rotation = old >> 59
        return ((shifted >> rotation) | (shifted << ((-rotation) & 31))) & M32

    step()
    state = (state + seed) & M64
    step()
    for _ in range(n):
        out.append(step())
    return out


def splitmix64(state: int, n: int) -> list[int]:
    """The first n outputs of splitmix64.c from the given state."""
    out = []
    for _ in range(n):
        state = (state + 0x9E3779B97F4A7C15) & M64
        z = state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
        out.append(z ^ (z >> 31))
    return out


def xoroshiro128pp(s0: int, s1: int, n: int) -> list[int]:
    """The first n outputs of xoroshiro128plusplus.c from {s0, s1}."""
    def rotl(x: int, k: int) -> int:
        return ((x << k) | (x >> (64 - k))) & M64

    out = []
    for _ in range(n):
        out.append((rotl((s0 + s1) & M64, 17) + s0) & M64)
        s1 ^= s0
        s0 = rotl(s0, 49) ^ s1 ^ ((s1 << 21) & M64)
        s1 = rotl(s1, 28)
    return out


def sobol_directions() -> list[list[int]]:
    """v[j][k - 1], k = 1..32, of dimensions j = 0..1023, as in sobol.cc."""
    lines = DATA.read_text(encoding="ascii").split("\n")[1:-1]
    table = [[1 << (32 - k) for k in range(1, 33)]]
    for line in lines:
        fields = [int(f) for f in line.split()]
        s, a, m = fields[1], fields[2], fields[3:]
        v = [0] * 33
        for i in range(1, s + 1):
            v[i] = m[i - 1] << (32 - i)
        for i in range(s + 1, 33):
            v[i] = v[i - s] ^ (v[i - s] >> s)
            for k in range(1, s):
                v[i] ^= ((a >> (s - 1 - k)) & 1) * v[i - k]
        table.append(v[1:])
    return table


def digest(h: int, x: int) -> int:
    """One step of the digest."""
    return ((h ^ x) * 0x100000001B3) & M64


def sobol_values() -> dict[str, list[int]]:
    """The Sobol constants: first points and the two digests."""
    v = sobol_directions()
    dims = len(v)
    x = [0] * dims
    first = []
    low = 0xCBF29CE484222325
    for i in range(4096):
        if i > 0:
            c = 0
            while (i - 1) >> c & 1:
                c += 1
            for j in range(dims):
                x[j] ^= v[j][c]
        if i < 8:
            first.extend(x[:3])
        for j in range(dims):
            low = digest(low, x[j])
    high = 0xCBF29CE484222325
    for i in range((1 << 32) - 64, 1 << 32):
        gray = i ^ (i >> 1)
        bits = [k for k in range(32) if gray >> k & 1]
        for j in range(dims):
            value = 0
            for k in bits:
                value ^= v[j][k]
            high = digest(high, value)
    return {"kSobolFirstPoints": first, "kSobolDigestLow": [low],
            "kSobolDigestHigh": [high]}


def engine_values() -> dict[str, list[int]]:
    """The engine constants."""
    return {
        "kPhiloxZero": philox([0, 0, 0, 0], [0, 0]),
        "kPhiloxOnes": philox([M32] * 4, [M32, M32]),
        "kPhiloxPi": philox([0x243F6A88, 0x85A308D3, 0x13198A2E, 0x03707344],
                            [0xA4093822, 0x299F31D0]),
        "kPhiloxStd10000": [philox_output(20111115, 10000)],
        "kPcg32Seed42Sequence54": pcg32(42, 54, 6),
        "kSplitMix64State1234567": splitmix64(1234567, 5),
        "kXoroshiroState12": xoroshiro128pp(1, 2, 10),
    }


def declared(text: str, name: str) -> list[int] | None:
    """The integers of the braced initializer of constant `name`."""
    match = re.search(r"\b" + name + r"\b[^{;]*\{([^}]*)\}", text)
    if match is None:
        return None
    return [int(token.rstrip("ULul"), 0)
            for token in re.findall(r"0[xX][0-9A-Fa-f]+[uUlL]*|\d+[uUlL]*",
                                    match.group(1))]


def main(argv: list[str]) -> int:
    """Prints the values, or checks the test sources with --check."""
    groups = {"engines_test.cc": engine_values(),
              "sequences_test.cc": sobol_values()}
    if not argv:
        for source, values in groups.items():
            for name, value in values.items():
                print(source, name, ", ".join(hex(x) for x in value))
        return 0
    if argv != ["--check"]:
        print("usage: reference_values.py [--check]")
        return 2
    if engine_values()["kPhiloxStd10000"] != [1955073260]:
        print("reference_values: the Philox round function is wrong")
        return 1
    failures = 0
    for source, values in groups.items():
        text = (TESTS / source).read_text(encoding="utf-8")
        for name, value in values.items():
            found = declared(text, name)
            if found != value:
                print(f"reference_values: {source} {name} is {found}, "
                      f"expected {value}")
                failures += 1
            else:
                print(f"reference_values: {source} {name}: {len(value)} "
                      "values agree")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
