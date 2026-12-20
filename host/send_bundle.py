#!/usr/bin/env python3
"""Send a layer bundle to the knob's layerview firmware over USB serial (same protocol as web/index.html)."""
import sys, time, serial

def lines(s, until, timeout):
    t = time.time()
    buf = b""
    while time.time() - t < timeout:
        buf += s.read(s.in_waiting or 1)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            l = l.decode(errors="replace").strip()
            if l.startswith("#"):
                print("  device", l)
                continue
            if until(l):
                return l
    raise TimeoutError("no reply")

port, path = sys.argv[1], sys.argv[2]
data = open(path, "rb").read()
s = serial.Serial(port, 115200, timeout=0.1)
time.sleep(0.3)
s.reset_input_buffer()
s.write(b"HELLO\n"); print(lines(s, lambda l: l.startswith("KNOBLAYERS"), 3))
s.write(b"PUT %d\n" % len(data)); r = lines(s, lambda l: l in ("READY",) or l.startswith("ERR"), 3); print(r)
t0 = time.time()
for off in range(0, len(data), 1024):
    chunk = data[off:off + 1024]
    s.write(chunk)
    lines(s, lambda l, e=off + len(chunk): l == "ACK %d" % e or l.startswith("ERR"), 5)
print("sent %d bytes in %.2fs" % (len(data), time.time() - t0))
print(lines(s, lambda l: l.startswith("OK") or l.startswith("ERR"), 30))
