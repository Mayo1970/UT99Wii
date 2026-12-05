#!/usr/bin/env python3
# Sampling CPU profiler over the Dolphin GDB stub: interrupt, read PC/LR and the stack chain, continue.
# Usage: gdb_sample.py sample HOST PORT OUT_FILE SECONDS INTERVAL_MS [WAIT_LOG] | report SAMPLES NM_FILE OUT_FILE
import bisect
import socket
import sys
import time


class Stub:
    def __init__(self, host, port, wait):
        end = time.time() + wait
        while True:
            try:
                self.s = socket.create_connection((host, port), timeout=5)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.5)
        self.s.settimeout(60)
        # Many tiny request/reply packets: Nagle plus delayed ACK would add about 40 ms to each.
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.buf = b""

    def _byte(self):
        if not self.buf:
            data = self.s.recv(4096)
            if not data:
                raise EOFError("stub closed")
            self.buf = data
        b, self.buf = self.buf[:1], self.buf[1:]
        return b

    def read_packet(self):
        while self._byte() != b"$":
            pass
        data = b""
        while True:
            b = self._byte()
            if b == b"#":
                break
            data += b
        self._byte()
        self._byte()
        self.s.sendall(b"+")
        return data.decode("latin-1")

    def send(self, cmd):
        cs = sum(cmd.encode()) & 0xFF
        self.s.sendall(("$%s#%02x" % (cmd, cs)).encode())

    def cmd(self, cmd):
        self.send(cmd)
        # A break sends extra stop replies (T05) and an empty packet; skip them.
        while True:
            r = self.read_packet()
            if r and r[0] != "T":
                return r

    def reg(self, n):
        return int(self.cmd("p%x" % n)[:8], 16)

    def frame(self, addr):
        r = self.cmd("m%x,8" % addr)
        if len(r) != 16 or r.startswith("E"):
            return 0, 0
        return int(r[:8], 16), int(r[8:], 16)


def valid_ram(a):
    return 0x80000000 <= a < 0x81800000 or 0x90000000 <= a < 0x94000000


def sample(host, port, out, seconds, interval_ms, wait_log=None):
    end_wait = time.time() + 900
    # The stub accepts one client only: connect once Dolphin listens, not through an early proxy socket.
    while wait_log:
        try:
            if "Waiting for gdb to connect" in open(wait_log, encoding="latin-1").read():
                break
        except OSError:
            pass
        if time.time() > end_wait:
            raise SystemExit("no GDB stub")
        time.sleep(1)
    while True:
        # docker-proxy accepts before Dolphin listens, so a closed handshake means retry.
        try:
            st = Stub(host, int(port), 900)
            st.send("?")
            st.read_packet()
            break
        except (EOFError, OSError):
            if time.time() > end_wait:
                raise
            time.sleep(1)
    st.send("c")
    n = 0
    end = None
    with open(out, "w") as f:
        try:
            while True:
                time.sleep(int(interval_ms) / 1000.0)
                st.s.sendall(b"\x03")
                stop = st.read_packet()
                if stop[:1] in ("W", "X"):
                    break
                if end is None:
                    end = time.time() + float(seconds)
                # The stop reply carries PC (40) and r1 (01).
                fields = dict(kv.split(":") for kv in stop[3:].split(";") if ":" in kv)
                pc = int(fields.get("40", "0"), 16)
                sp = int(fields.get("01", "0"), 16)
                lr = st.reg(67)
                chain = []
                nsp = st.frame(sp)[0] if valid_ram(sp) else 0
                for _ in range(32):
                    if not valid_ram(nsp) or nsp <= sp:
                        break
                    sp = nsp
                    nsp, ret = st.frame(sp)
                    chain.append(ret)
                f.write(" ".join("%08x" % v for v in [pc, lr] + chain) + "\n")
                f.flush()
                n += 1
                st.send("c")
                if time.time() > end:
                    break
        except (EOFError, OSError):
            pass
    print("SAMPLES %d" % n)


def report(samples, nm_file, out):
    addrs, names = [], []
    for line in open(nm_file, encoding="latin-1"):
        parts = line.rstrip("\n").split(" ", 2)
        if len(parts) == 3 and parts[1] in "tTwW":
            addrs.append(int(parts[0], 16))
            names.append(parts[2])

    def sym(a):
        i = bisect.bisect_right(addrs, a) - 1
        return names[i] if i >= 0 else "?"

    self_c, incl_c, total = {}, {}, 0
    for line in open(samples):
        v = [int(x, 16) for x in line.split()]
        if not v:
            continue
        total += 1
        leaf = sym(v[0])
        self_c[leaf] = self_c.get(leaf, 0) + 1
        # LR covers leaf functions that have not saved it yet; dedupe so recursion counts once.
        seen = set([leaf] + [sym(a - 4) for a in v[1:] if valid_ram(a)])
        for s in seen:
            incl_c[s] = incl_c.get(s, 0) + 1
    with open(out, "w") as f:
        f.write("samples %d\n\n== self\n" % total)
        for s, c in sorted(self_c.items(), key=lambda x: -x[1])[:80]:
            f.write("%6.2f%% %6d  %s\n" % (100.0 * c / total, c, s))
        f.write("\n== inclusive\n")
        for s, c in sorted(incl_c.items(), key=lambda x: -x[1])[:120]:
            f.write("%6.2f%% %6d  %s\n" % (100.0 * c / total, c, s))
    print("REPORT %s (%d samples)" % (out, total))


if __name__ == "__main__":
    if sys.argv[1] == "sample":
        sample(*sys.argv[2:8])
    else:
        report(*sys.argv[2:5])
