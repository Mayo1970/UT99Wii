#!/usr/bin/env python3
# CPU profile from the profile run's sampler: big-endian u32 records of thread, PC, LR and 13 return addresses.
# Usage: prof_report.py SAMPLES.bin NM_FILE OUT_FILE [MAIN_THREAD_HEX] [--spikes LOG]
# --spikes: profile each PROFSPIKE frame of LOG from its s0/s1 sample range.
import bisect
import re
import struct
import sys

WORDS = 16


def valid_ram(a):
    return 0x80000000 <= a < 0x81800000 or 0x90000000 <= a < 0x94000000


def top(f, counts, n, label, limit):
    f.write("  %s\n" % label)
    for s, c in sorted(counts.items(), key=lambda x: -x[1])[:limit]:
        f.write("  %6.2f%% %5d  %s\n" % (100.0 * c / n, c, s))


def write_spikes(f, spike_log, count, record):
    spikes = []
    for line in open(spike_log, encoding="latin-1"):
        m = re.search(r"(PROFSPIKE .*s0=(\d+) s1=(\d+))", line)
        if m:
            spikes.append((m.group(1).strip(), int(m.group(2)), int(m.group(3))))
    all_self, all_incl, all_n = {}, {}, 0
    f.write("\n== spikes (%d)\n" % len(spikes))
    for text, s0, s1 in spikes:
        f.write("\n%s\n" % text)
        self_c, incl_c, n = {}, {}, 0
        for i in range(s0, min(s1, count)):
            rec = record(i)
            if rec is None:
                continue
            n += 1
            leaf, seen = rec
            self_c[leaf] = self_c.get(leaf, 0) + 1
            all_self[leaf] = all_self.get(leaf, 0) + 1
            for s in seen:
                incl_c[s] = incl_c.get(s, 0) + 1
                all_incl[s] = all_incl.get(s, 0) + 1
        all_n += n
        if not n:
            f.write("  no samples\n")
            continue
        top(f, self_c, n, "self (%d samples)" % n, 8)
        top(f, incl_c, n, "inclusive", 30)
    if all_n:
        f.write("\n== all spike frames (%d samples)\n" % all_n)
        top(f, all_self, all_n, "self", 40)
        top(f, all_incl, all_n, "inclusive", 100)


def main():
    args = sys.argv[1:]
    spike_log = None
    if "--spikes" in args:
        i = args.index("--spikes")
        spike_log = args[i + 1]
        del args[i:i + 2]
    samples, nm_file, out = args[0:3]
    main_thread = int(args[3], 16) if len(args) > 3 else None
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

    def record(n):
        r = records[n * WORDS:(n + 1) * WORDS]
        if main_thread is not None and r[0] != main_thread:
            return None
        leaf = sym(r[1])
        # LR covers leaf functions that have not saved it yet; a set counts recursion once.
        return leaf, set([leaf, sym(r[2] - 4)] + [sym(a - 4) for a in r[3:] if a and valid_ram(a)])

    threads = {}
    self_c, incl_c, total = {}, {}, 0
    for n in range(count):
        t = records[n * WORDS]
        threads[t] = threads.get(t, 0) + 1
        rec = record(n)
        if rec is None:
            continue
        total += 1
        leaf, seen = rec
        self_c[leaf] = self_c.get(leaf, 0) + 1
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
        if spike_log:
            write_spikes(f, spike_log, count, record)
    print("REPORT %s (%d samples)" % (out, total))


if __name__ == "__main__":
    main()
