#!/usr/bin/env python3
"""Recover the DRAM address map from the BIOS (ACPI ADXL) and check maps with it.

The tool decodes random physical addresses of one NUMA node through
/proc/adxl_xlate (see adxl_xlate.c). From the answers it

  1. finds the XOR function of address bits behind every DRAM field,
  2. counts the banks and works out the row size,
  3. optionally compares a drama++ map with the banks the BIOS names.

Examples:
  sudo ./adxl_check.py -N 2                          # recover the layout
  sudo ./adxl_check.py -N 2 -w bios_map.txt          # and write it as a map
  sudo ./adxl_check.py -N 2 -m map.txt               # check a map
  sudo ./adxl_check.py -N 2 -s decode.csv.gz         # save the BIOS answers
  ./adxl_check.py -l decode.csv.gz -m map.txt        # reuse them without root
  sudo ./adxl_check.py -d 0x9bacc05c80               # decode single addresses

Exit status: 0 = success, 1 = the map disagrees with the BIOS, 2 = error.
"""
import argparse
import collections
import csv
import glob
import gzip
import os
import random
import re
import sys

PROC = "/proc/adxl_xlate"
UNUSED = (1 << 64) - 1        # the firmware's "field not used" value
LINE = 64                     # cache line size in bytes
GIB = 1 << 30
LOW_LIMIT = 4 * GIB           # below this, address holes make the layout irregular
CHUNK = 512                   # addresses per write to PROC
FIT_SAMPLES = 512             # samples used to solve for an XOR function

# Fields that give a position inside a bank. All other fields name the bank.
INSIDE = re.compile(r"address|row|col", re.IGNORECASE)


class Error(Exception):
    """A problem that the user can act on."""


# ---- BIOS access and saved samples -------------------------------------------

def decode(addrs):
    """Return one {field: value} dict per address; None if the BIOS rejects it."""
    results = []
    for start in range(0, len(addrs), CHUNK):
        part = addrs[start:start + CHUNK]
        try:
            with open(PROC, "w") as f:
                f.write("clear\n" + "\n".join(map(hex, part)) + "\n")
            with open(PROC) as f:
                lines = f.read().splitlines()
        except FileNotFoundError:
            raise Error(f"{PROC} does not exist; load the module first (make load)")
        except PermissionError:
            raise Error(f"cannot open {PROC}; run as root")
        if len(lines) != len(part):
            raise Error(f"expected {len(part)} results from {PROC}, got {len(lines)}")
        for addr, line in zip(part, lines):
            fields = dict(token.split("=", 1) for token in line.split())
            if int(fields.pop("addr"), 16) != addr:
                raise Error(f"results from {PROC} are out of order; is another user active?")
            if "error" in fields:
                results.append(None)
            else:
                results.append({k: int(v, 16) for k, v in fields.items()})
    return results


def node_ranges(node):
    """Physical address ranges [start, end) of a NUMA node, above LOW_LIMIT."""
    base = "/sys/devices/system"
    paths = glob.glob(f"{base}/node/node{node}/memory[0-9]*")
    if not paths:
        raise Error(f"NUMA node {node} has no memory or does not exist")
    with open(f"{base}/memory/block_size_bytes") as f:
        size = int(f.read(), 16)
    ranges = []
    for block in sorted(int(os.path.basename(p)[len("memory"):]) for p in paths):
        start, end = max(block * size, LOW_LIMIT), (block + 1) * size
        if start < end:
            ranges.append((start, end))
    if not ranges:
        raise Error(f"node {node} has no memory above 4 GiB")
    return ranges


def random_addresses(ranges, count, seed):
    """Random cache-line addresses, spread evenly over the ranges."""
    rng = random.Random(seed)
    span = sum(end - start for start, end in ranges)
    addrs = set()
    while len(addrs) < min(count, span // LINE // 2):
        offset = rng.randrange(span) // LINE * LINE
        for start, end in ranges:
            if offset < end - start:
                addrs.add(start + offset)
                break
            offset -= end - start
    addrs = sorted(addrs)
    rng.shuffle(addrs)
    return addrs


def open_text(path, mode):
    return (gzip.open if path.endswith(".gz") else open)(path, mode + "t", newline="")


def save_samples(path, samples):
    names = list(samples[0][1])
    with open_text(path, "w") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow(["addr"] + names)
        for addr, fields in samples:
            out.writerow([hex(addr)] + [hex(fields[n]) for n in names])


def load_samples(path):
    with open_text(path, "r") as f:
        rows = csv.reader(f)
        header = next(rows, None)
        if not header or header[0] != "addr":
            raise Error(f"{path} is not a file written by --save")
        samples = [(int(r[0], 16), dict(zip(header[1:], (int(v, 16) for v in r[1:]))))
                   for r in rows]
    if not samples:
        raise Error(f"{path} contains no samples")
    return samples


# ---- XOR functions -----------------------------------------------------------

def parity(x):
    return bin(x).count("1") & 1


def bits_of(mask):
    return [b for b in range(mask.bit_length()) if mask >> b & 1]


def xor_name(mask):
    return " ^ ".join(map(str, bits_of(mask))) or "constant"


def solve_xor(addrs, values):
    """Find (mask, const) with parity(addr & mask) ^ const == value, or None.

    Gaussian elimination over GF(2). Bit `width` of a row is the constant term,
    bit `width + 1` is the right-hand side.
    """
    width = max(a.bit_length() for a in addrs)
    rhs = 1 << (width + 1)
    pivots = {}
    for addr, value in zip(addrs, values):
        row = addr | 1 << width | (rhs if value else 0)
        for p, pivot_row in pivots.items():
            if row >> p & 1:
                row ^= pivot_row
        coeffs = row & (rhs - 1)
        if not coeffs:
            if row:
                return None           # 0 = 1: not an XOR of address bits
            continue
        p = (coeffs & -coeffs).bit_length() - 1
        for q in pivots:
            if pivots[q] >> p & 1:
                pivots[q] ^= row
        pivots[p] = row
    solution = sum(1 << p for p, row in pivots.items() if row & rhs)
    return solution & ((1 << width) - 1), solution >> width & 1


def fit_field_bits(samples, fields, offset):
    """Return {(field, bit): mask or None} for every field bit that changes.

    None means that the bit is not an XOR of address bits on this node. Every
    function is solved on a few samples and then verified on all of them.
    """
    addrs = [a - offset for a, _ in samples]
    varying = 0
    for a in addrs:
        varying |= a ^ addrs[0]
    addrs = [a & varying for a in addrs]    # constant bits only add clutter
    result = {}
    for field in fields:
        column = [v[field] for _, v in samples]
        for bit in range(max(column).bit_length()):
            values = [x >> bit & 1 for x in column]
            if min(values) == max(values):
                continue
            fit = solve_xor(addrs[:FIT_SAMPLES], values[:FIT_SAMPLES])
            if fit and any(parity(a & fit[0]) ^ fit[1] != v for a, v in zip(addrs, values)):
                fit = None
            result[field, bit] = fit[0] if fit else None
    return result


def find_offset(samples, fields):
    """Find the address offset that makes the most field bits plain XORs.

    Memory above 4 GiB is often shifted by the size of the I/O hole below it.
    """
    lowest = min(a for a, _ in samples)
    best = None
    for offset in range(0, min(4 * GIB, lowest) + 1, GIB // 4):
        fits = fit_field_bits(samples, fields, offset)
        solved = [m for m in fits.values() if m is not None]
        score = (len(solved), -sum(len(bits_of(m)) for m in solved))
        if best is None or score > best[0]:
            best = (score, offset)
    return best[1]


def independent(masks):
    """Drop masks that are XORs of earlier ones."""
    kept, basis = [], []
    for mask in masks:
        rest = mask
        for b in basis:
            rest = min(rest, rest ^ b)
        if rest:
            basis.append(rest)
            basis.sort(reverse=True)
            kept.append(mask)
    return kept


# ---- drama++ maps ------------------------------------------------------------

def read_map(path):
    """Return (offset, masks) of a drama++ map with one region."""
    offset, masks, regions = 0, [], 0
    with open(path) as f:
        for number, line in enumerate(f, 1):
            line = line.split("#")[0].strip()
            if not line:
                continue
            words = line.split()
            if line.startswith("["):
                regions += 1
            elif words[0] == "offset" and len(words) == 2:
                offset = int(words[1], 0)
            elif all(w.isdigit() for w in words):
                masks.append(sum(1 << b for b in set(map(int, words))))
            else:
                raise Error(f"{path}:{number}: unsupported map line: {line}")
    if regions > 1:
        raise Error(f"{path}: maps with more than one region are not supported")
    if not masks:
        raise Error(f"{path}: no bank functions found")
    return offset, masks


def write_map(path, offset, fits):
    masks = independent([m for m in fits.values() if m])
    with open(path, "w") as f:
        f.write(f"[{LOW_LIMIT:#x}-{UNUSED:#x}]\n")
        if offset:
            f.write(f"offset {offset:#x}\n")
        for mask in masks:
            names = ", ".join(f"{n}[{b}]" for (n, b), m in fits.items() if m == mask)
            f.write(f"# {names}\n{' '.join(map(str, bits_of(mask)))}\n")
    return len(masks)


# ---- Reports -----------------------------------------------------------------

def report_layout(samples, ident, inside, offset):
    """Print the address layout. Return the XOR fits of the bank fields."""
    fits = fit_field_bits(samples, ident, offset)
    position = fit_field_bits(samples, inside, offset)

    print(f"\n== Address layout (physical address - {offset:#x}) ==")
    for (field, bit), mask in list(fits.items()) + list(position.items()):
        print(f"  {field + f'[{bit}]':24s} "
              f"{'not an XOR of address bits' if mask is None else xor_name(mask)}")

    constant = [f"{f}={samples[0][1][f]}" for f in ident if not any(k[0] == f for k in fits)]
    if constant:
        print(f"  constant on this node: {', '.join(constant)}")

    columns = [m for (f, _), m in position.items() if re.search("col", f, re.IGNORECASE)]
    if columns and None not in columns:
        lines = 1 << len(independent(columns))
        print(f"  row size: {lines} lines x {LINE} B = {lines * LINE // 1024} KiB")
    return fits


def report_map(path, samples, ident):
    """Compare a map with the BIOS. Return True if they agree."""
    offset, masks = read_map(path)
    banks_of = collections.defaultdict(set)
    ids_of = collections.defaultdict(set)
    skipped = 0
    for addr, fields in samples:
        if addr < offset:
            skipped += 1
            continue
        bank_id = sum(parity((addr - offset) & m) << i for i, m in enumerate(masks))
        bank = tuple(fields[f] for f in ident)
        banks_of[bank_id].add(bank)
        ids_of[bank].add(bank_id)

    print(f"\n== Map check: {path} ==")
    if skipped:
        print(f"  skipped {skipped} addresses below the map offset")
    if not banks_of:
        raise Error("no sampled address is covered by the map")

    per_id = collections.Counter(map(len, banks_of.values()))
    per_bank = collections.Counter(map(len, ids_of.values()))
    print(f"  bank IDs in the map       : {len(banks_of)}")
    print(f"  banks named by the BIOS   : {len(ids_of)}")
    print(f"  BIOS banks per map ID     : {dict(per_id)}")
    print(f"  map IDs per BIOS bank     : {dict(per_bank)}")

    if set(per_bank) != {1}:
        print("  FAIL: the map gives different IDs to addresses in the same bank.")
        return False
    if set(per_id) == {1}:
        print("  PASS: every map ID is exactly one physical bank.")
        return True

    differing = collections.Counter()
    for banks in banks_of.values():
        values = [set(column) for column in zip(*banks)]
        differing[", ".join(f for f, v in zip(ident, values) if len(v) > 1)] += 1
    print("  fields that differ inside one map ID:")
    for names, count in differing.most_common():
        print(f"    {count:5d} IDs: {names}")
    if len(per_id) == 1 and len(differing) == 1:
        print(f"  PASS (merged): every map ID is a clean group of {next(iter(per_id))} banks.")
        print("  The BIOS cannot tell if such a group behaves as one bank; use a timing test.")
        return True
    print("  FAIL: the map merges banks unevenly.")
    return False


# ---- Command line ------------------------------------------------------------

def parse_args():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-N", "--node", type=int, default=0, help="NUMA node to sample (default: 0)")
    ap.add_argument("-n", "--samples", type=int, default=20000,
                    help="number of random addresses (default: 20000)")
    ap.add_argument("-m", "--map", action="append", default=[], metavar="FILE",
                    help="check this drama++ map (repeatable)")
    ap.add_argument("-w", "--write-map", metavar="FILE", help="write the BIOS layout as a drama++ map")
    ap.add_argument("-s", "--save", metavar="FILE", help="save the BIOS answers as CSV (.gz to compress)")
    ap.add_argument("-l", "--load", metavar="FILE", help="use saved answers instead of the BIOS")
    ap.add_argument("-d", "--decode", nargs="+", metavar="ADDR", help="decode these addresses and exit")
    ap.add_argument("--offset", type=lambda s: int(s, 0),
                    help="address offset (default: detect automatically)")
    ap.add_argument("--seed", type=int, default=1, help="random seed (default: 1)")
    args = ap.parse_args()
    if args.samples < 2 * FIT_SAMPLES:
        ap.error(f"--samples must be at least {2 * FIT_SAMPLES}")
    return args


def decode_and_print(texts):
    try:
        addrs = [int(t, 0) for t in texts]
    except ValueError as e:
        raise Error(e)
    failed = False
    for addr, fields in zip(addrs, decode(addrs)):
        if fields is None:
            print(f"{addr:#x}: rejected by the BIOS")
            failed = True
            continue
        print(f"{addr:#x}:")
        for name, value in fields.items():
            if value != UNUSED:
                print(f"  {name:22s} {value:#x}" if "Address" in name else f"  {name:22s} {value}")
    return not failed


def run(args):
    if args.decode:
        return decode_and_print(args.decode)

    if args.load:
        samples = load_samples(args.load)
        print(f"{len(samples)} addresses from {args.load}")
    else:
        addrs = random_addresses(node_ranges(args.node), args.samples, args.seed)
        samples = [(a, v) for a, v in zip(addrs, decode(addrs)) if v is not None]
        print(f"{len(samples)} of {len(addrs)} random addresses on node {args.node} decoded")
    if len(samples) < 2 * FIT_SAMPLES:
        raise Error("too few decoded addresses")

    names = [n for n in samples[0][1] if any(v[n] != UNUSED for _, v in samples)]
    samples = [(a, {n: v[n] for n in names}) for a, v in samples]
    if args.save:
        save_samples(args.save, samples)
        print(f"saved to {args.save}")

    ident = [n for n in names if not INSIDE.search(n)]
    inside = [n for n in names if INSIDE.search(n) and "address" not in n.lower()]
    print(f"distinct banks named by the BIOS: {len({tuple(v[f] for f in ident) for _, v in samples})}")

    offset = args.offset
    if offset is None:
        # Row bits help: bank functions may use only bits below the offset.
        offset = find_offset(samples, ident + inside)
    elif not 0 <= offset <= min(a for a, _ in samples):
        raise Error("--offset must be between 0 and the lowest sampled address")
    fits = report_layout(samples, ident, inside, offset)

    if args.write_map:
        if None in fits.values():
            raise Error("some bank fields are not XORs of address bits; no map written")
        count = write_map(args.write_map, offset, fits)
        print(f"\nwrote {count} functions to {args.write_map}")

    return all([report_map(path, samples, ident) for path in args.map])


def main():
    try:
        return 0 if run(parse_args()) else 1
    except (Error, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
