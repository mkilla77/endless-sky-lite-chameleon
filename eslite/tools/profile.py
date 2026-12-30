"""Flat profile of the measured steps: maps insnmark's per-address counts
(profile=<file>) to functions using the ELF's symbol table.

Usage: python -I profile.py <symbols.txt> <profile.txt> [top-N]
  symbols.txt: output of  riscv-none-elf-nm -n -C --defined-only <elf>
Prints the top functions and a summary by class (the part before "::"), by
instructions or, when the profile has cache misses (a run with cache=1), by
estimated cycles in the pessimistic model of analyze.py:
  1.6 * instructions + 45 * (I-cache misses + D-cache load misses) + 2 * stores
"""
import bisect
import collections
import re
import sys


def load_symbols(path):
    addrs, names = [], []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.rstrip("\n").split(" ", 2)
            if len(parts) == 3 and parts[1] in ("T", "t", "W", "w"):
                addrs.append(int(parts[0], 16))
                names.append(parts[2])
    return addrs, names


def owner(name):
    # "Engine::CalculateStep()" -> "Engine"; free functions and lambdas by their prefix.
    base = re.sub(r"\(.*", "", name)
    base = re.sub(r"<.*>", "", base)
    parts = base.split("::")
    if parts[0] in ("std", "__gnu_cxx"):
        return "std library"
    if len(parts) >= 2:
        return parts[0] if parts[0] != "(anonymous namespace)" else parts[1]
    if base.startswith(("__", "_")) or base in ("memcpy", "memset", "malloc", "free", "strlen", "memcmp"):
        return "libc/libgcc"
    return base


def main():
    addrs, names = load_symbols(sys.argv[1])
    top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    # Per function: instructions, I-cache misses, D-cache load misses, stores.
    counts = collections.defaultdict(lambda: [0, 0, 0, 0])
    with open(sys.argv[2]) as f:
        for line in f:
            parts = line.split()
            a = int(parts[0], 16)
            values = [int(x) for x in parts[1:]] + [0] * (5 - len(parts))
            i = bisect.bisect_right(addrs, a) - 1
            c = counts[names[i] if i >= 0 else "?"]
            for k in range(4):
                c[k] += values[k]
    totals = [sum(c[k] for c in counts.values()) for k in range(4)]
    has_misses = totals[1] + totals[2] > 0

    def cost(c):
        return 1.6 * c[0] + 45 * (c[1] + c[2]) + 2 * c[3] if has_misses else c[0]

    total = sum(cost(c) for c in counts.values())
    print(f"total {totals[0] / 1e6:.1f} M instructions in the measured steps", end="")
    if has_misses:
        print(f", {totals[1] / 1e3:.0f}k I-cache misses, {totals[2] / 1e3:.0f}k D-cache load misses,"
              f" {total / 1e6:.1f} M cycles (pessimistic)")
        print("  share of cycles; then instructions, I$ and D$ misses as shares of their totals")
    else:
        print()
    ranked = sorted(counts.items(), key=lambda kv: -cost(kv[1]))
    for name, c in ranked[:top]:
        line = f"{100 * cost(c) / total:6.2f}%"
        if has_misses:
            line += "".join(f" {100 * c[k] / max(1, totals[k]):5.1f}" for k in range(3))
        print(f"{line}  {name[:140]}")
    per_class = collections.defaultdict(lambda: [0, 0, 0, 0])
    for name, c in counts.items():
        for k in range(4):
            per_class[owner(name)][k] += c[k]
    print("\nby class / prefix:")
    for name, c in sorted(per_class.items(), key=lambda kv: -cost(kv[1]))[:30]:
        line = f"{100 * cost(c) / total:6.2f}%"
        if has_misses:
            line += "".join(f" {100 * c[k] / max(1, totals[k]):5.1f}" for k in range(3))
        print(f"{line}  {name[:100]}")


if __name__ == "__main__":
    main()
