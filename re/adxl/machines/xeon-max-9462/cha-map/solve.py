#!/usr/bin/env python3
"""Rebuild the mesh from routes.csv, check it, and (with physical addresses) solve the address hash."""
import collections
import csv

CHAS = 40


def table(path):
    with open(path) as f:
        return list(csv.DictReader(f))


# ---- placement ------------------------------------------------------------------
route = collections.defaultdict(lambda: collections.defaultdict(dict))
for r in table("routes.csv"):
    route[int(r["core"]), int(r["cha"])][int(r["event"], 16)][int(r["stop"])] = float(r["per_load"])
CORES = 1 + max(c for c, _ in route)
# A core and the CHA on its tile use no mesh stop.
tile = {}
for c in range(CORES):
    own = [k for k in range(CHAS) if (c, k) not in route]
    assert len(own) == 1, (c, own)
    tile[c] = own[0]
print("CHA on the tile of each core:", " ".join(f"{c}:{k}" for c, k in tile.items()))
print("CHAs on tiles without a usable core:", *sorted(set(range(CHAS)) - set(tile.values())))

# Stops of the request (core -> CHA) and the answer. 0xb0 and 0xb1 are vertical, 0xb6 and 0xb9
# horizontal. In 0xb1, a request counts about 0.8 per load and the answer about 1.6.
paths = {}
for (c, k), e in route.items():
    paths[c, k] = dict(request_v=set(e[0xb0]), request_h=set(e[0xb6]), answer_h=set(e[0xb9]),
                       answer_v={s for s, x in e[0xb1].items() if x > 1.2})

rows, cols = collections.Counter(), collections.Counter()
for (c, k), p in paths.items():                         # a path is vertical first, then horizontal
    for links, end, stops in ((cols, tile[c], p["request_v"]), (rows, k, p["request_h"]), (cols, k, p["answer_v"]), (rows, tile[c], p["answer_h"])):
        for s in stops:
            if s != end:
                links[tuple(sorted((s, end)))] += 1


def groups(links):
    parent = list(range(CHAS))

    def find(a):
        while parent[a] != a:
            a = parent[a]
        return a
    for (a, b), n in links.items():
        if n >= 5:                                      # single links are noise of other programs
            parent[find(a)] = find(b)
    g = collections.defaultdict(list)
    for i in range(CHAS):
        g[find(i)].append(i)
    return list(g.values())


row_sets, col_sets = groups(rows), groups(cols)
row_of = {k: i for i, g in enumerate(row_sets) for k in g}
col_of = {k: i for i, g in enumerate(col_sets) for k in g}


def order(sets, of, near, far):
    """Order the lines: a stop on the way lies between the start and the end."""
    between = collections.Counter()
    for (c, k), p in paths.items():
        for a, b, stops in ((tile[c], k, p[near]), (k, tile[c], p[far])):
            for s in stops:
                if len({of[a], of[b], of[s]}) == 3:
                    between[of[a], of[s], of[b]] += 1
                    between[of[b], of[s], of[a]] += 1
    todo = [frozenset((a, s, b)) for (a, s, b) in between]
    middle = {t: max(t, key=lambda m: between[tuple(x for x in t if x != m)[0], m, tuple(x for x in t if x != m)[1]]) for t in todo}
    ends = collections.Counter(m for m in middle.values())
    first = min(range(len(sets)), key=lambda i: (ends[i], 0 not in sets[i]))
    # distance from one end: how many lines lie between it and line i
    dist = {i: sum(1 for t, m in middle.items() if first in t and i in t and m not in (first, i)) for i in range(len(sets))}
    dist[first] = -1
    assert len(set(dist.values())) == len(sets), dist
    return sorted(range(len(sets)), key=dist.get)


row_order = order(row_sets, row_of, "request_v", "answer_v")
col_order = order(col_sets, col_of, "request_h", "answer_h")
if 0 not in row_sets[row_order[0]] and 0 not in row_sets[row_order[1]]:
    row_order.reverse()
if 0 not in col_sets[col_order[0]] and 0 not in col_sets[col_order[1]]:
    col_order.reverse()
pos = {k: (row_order.index(row_of[k]), col_order.index(col_of[k])) for k in range(CHAS)}
at = {v: k for k, v in pos.items()}
assert len(at) == CHAS, "two CHAs at one place"
core_at = {k: c for c, k in tile.items()}
print(f"\n{len(row_order)} rows x {len(col_order)} columns. CHA/core, '-': no core, '.': no CHA seen")
for r in range(len(row_order)):
    print("  " + " ".join(f"{at[r, c]:>3}/{core_at.get(at[r, c], '-'):<3}" if (r, c) in at else "   .   " for c in range(len(col_order))))


def predict(a, b):
    """Stops from tile a to tile b: along the column of a, then along the row of b."""
    (r0, c0), (r1, c1) = pos[a], pos[b]
    step = lambda x, y: range(x + 1, y + 1) if y > x else range(x - 1, y - 1, -1)
    return {at[r, c0] for r in step(r0, r1) if (r, c0) in at}, {at[r1, c] for c in step(c0, c1) if (r1, c) in at}


good = 0
for (c, k), p in paths.items():
    good += predict(tile[c], k) == (p["request_v"], p["request_h"]) and predict(k, tile[c]) == (p["answer_v"], p["answer_h"])
print(f"\nroutes that this grid predicts exactly: {good} of {len(paths)}")
with open("tiles.csv", "w") as f:
    f.write("cha,core,cluster,row,column\n")
    for k in range(CHAS):
        f.write(f"{k},{core_at.get(k, '')},{k // 10},{pos[k][0]},{pos[k][1]}\n")

lat = collections.defaultdict(list)
for r in table("latency.csv"):
    a, b = pos[tile[int(r["core"])]], pos[int(r["cha"])]
    if int(r["cha"]) // 10 != tile[int(r["core"])] // 10:
        continue                                        # another SNC cluster: extra delay
    lat[abs(a[0] - b[0]) + abs(a[1] - b[1])].append(float(r["cycles"]) / 2.7)
print("L3 hit latency by distance in grid steps, inside a cluster (ns, average):", " ".join(f"{d}:{sum(v) / len(v):.0f}" for d, v in sorted(lat.items())))

# ---- address hash ---------------------------------------------------------------
masks = {int(r["address_bit"]): int(r["hash_mask"]) for r in table("bits.csv")}
pages = [(int(r["physical_page"], 16), int(r["hash_constant"])) for r in table("pages.csv")]


def solve(pages):
    """GF(2): the difference of two pages in the address gives the difference in the hash."""
    basis = {}
    a0, h0 = pages[0]
    for a, h in pages[1:]:
        x, y = a ^ a0, h ^ h0
        while x and x.bit_length() in basis:
            bx, by = basis[x.bit_length()]
            x, y = x ^ bx, y ^ by
        if x:
            basis[x.bit_length()] = x, y
        elif y:
            return None
    return basis


if all(a for a, _ in pages):
    basis = solve(pages)
    if basis is None:
        print("\nthe bits above 20 are NOT a pure XOR hash")
    else:
        for n in sorted(basis):                         # reduce: one address bit per equation where possible
            x, y = basis[n]
            for m in sorted(basis):
                if m < n and x >> (m - 1) & 1:
                    x, y = x ^ basis[m][0], y ^ basis[m][1]
            basis[n] = x, y
        print("\nbits above 20, checked on all pages:")
        for n, (x, y) in sorted(basis.items()):
            bits = [b for b in range(21, 60) if x >> b & 1]
            if len(bits) == 1:
                masks[bits[0]] = y
            else:
                print("  only known together: address bits", *bits, f"-> hash mask {y:07b}")
        const = pages[0][1]
        for b, m in masks.items():
            if b > 20 and pages[0][0] >> b & 1:
                const ^= m
        same = [b for b in range(21, 60) if len({a >> b & 1 for a, _ in pages}) == 1 and pages[0][0] >> b & 1]
        print(f"  constant: {const:07b}", f"(includes address bits {same}, which were 1 in every page)" if same else "")
if any(b > 20 for b in masks):
    with open("hash.csv", "w") as f:
        f.write("address_bit,hash_mask\n")
        for b, m in sorted(masks.items()):
            f.write(f"{b},{m}\n")
print("\naddress bits of each hash bit:")
for i in range(7):
    print(f"  h{i} = " + " ^ ".join(f"a{b}" for b, m in sorted(masks.items()) if m >> i & 1))
