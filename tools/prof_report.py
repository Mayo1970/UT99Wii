#!/usr/bin/env python3
# CPU profile from the profile run's sampler: big-endian u32 records of thread, PC, LR and 13 return addresses.
# Usage: prof_report.py SAMPLES.bin NM_FILE OUT_FILE [MAIN_THREAD_HEX]
import bisect
import struct
import sys

WORDS = 16


def valid_ram(a):
    return 0x80000000 <= a < 0x81800000 or 0x90000000 <= a < 0x94000000


def main():
    samples, nm_file, out = sys.argv[1:4]
    main_thread = int(sys.argv[4], 16) if len(sys.argv) > 4 else None
    addrs, names = [], []
    for line in open(nm_file, encoding="latin-1"):
        parts = line.rstrip("\n").split(" ", 2)
        if len(parts) == 3 and parts[1] in "tTwW":
            addrs.append(int(parts[0], 16))
            names.append(parts[2])

    def sym(a):
        i = bisect.bisect_right(addrs, a) - 1
        return names[i] if i >= 0 else "?"

    data = open(samples, "rb").read()
    count = len(data) // (4 * WORDS)
    records = struct.unpack(">%dI" % (count * WORDS), data[:count * 4 * WORDS])
    threads = {}
    self_c, incl_c, total = {}, {}, 0
    for n in range(count):
        r = records[n * WORDS:(n + 1) * WORDS]
        threads[r[0]] = threads.get(r[0], 0) + 1
        if main_thread is not None and r[0] != main_thread:
            continue
        total += 1
        leaf = sym(r[1])
        self_c[leaf] = self_c.get(leaf, 0) + 1
        # LR covers leaf functions that have not saved it yet; a set counts recursion once.
        seen = set([leaf, sym(r[2] - 4)] + [sym(a - 4) for a in r[3:] if a and valid_ram(a)])
        for s in seen:
            incl_c[s] = incl_c.get(s, 0) + 1
    if not total:
        raise SystemExit("no samples")
    with open(out, "w") as f:
        f.write("samples %d (thread filter %s)\n\n== threads\n" % (
            total, "%08x" % main_thread if main_thread is not None else "none"))
        for t, c in sorted(threads.items(), key=lambda x: -x[1]):
            f.write("%08x %6d\n" % (t, c))
        f.write("\n== self\n")
        for s, c in sorted(self_c.items(), key=lambda x: -x[1])[:100]:
            f.write("%6.2f%% %6d  %s\n" % (100.0 * c / total, c, s))
        f.write("\n== inclusive\n")
        for s, c in sorted(incl_c.items(), key=lambda x: -x[1])[:150]:
            f.write("%6.2f%% %6d  %s\n" % (100.0 * c / total, c, s))
    print("REPORT %s (%d samples)" % (out, total))


if __name__ == "__main__":
    main()
