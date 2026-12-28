#!/usr/bin/env python3
"""koalink.py - talk to KoaOS boards through an ESP8266 bridge. Same protocol as KoaOS/koa_link.h.

  koalink.py [-p PORT] [-c CHANNEL] list
  koalink.py ... ls DEVICE            files in the device's /share
  koalink.py ... send DEVICE FILE     the board asks before accepting (or: link autoaccept on)
  koalink.py ... get DEVICE NAME      fetch /share/NAME into the current folder
  koalink.py ... msg DEVICE|all TEXT
  koalink.py ... listen [--yes]       show messages, accept files with --yes
Needs pyserial (sudo apt install python3-serial).
"""
import argparse, hashlib, os, random, socket, struct, sys, time

HELLO, MSG, ACK, OFFER, ACCEPT, REJECT, DATA, DACK, DONE, ABORT, LS, LSR, GET, ERR = range(1, 15)
ALL, CHUNK, WINDOW = 0xFFFFFFFF, 200, 4
END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD


def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def slip(p):
    return bytes([END]) + p.replace(bytes([ESC]), bytes([ESC, ESC_ESC])).replace(bytes([END]), bytes([ESC, ESC_END])) + bytes([END])


class Unslip:
    def __init__(self):
        self.buf, self.esc = bytearray(), False

    def feed(self, data):
        for c in data:
            if c == END:
                if self.buf:
                    yield bytes(self.buf)
                self.buf.clear()
                self.esc = False
            elif c == ESC:
                self.esc = True
            else:
                if self.esc:
                    c = END if c == ESC_END else ESC if c == ESC_ESC else c
                    self.esc = False
                if len(self.buf) < 300:
                    self.buf.append(c)


def text(b):
    return "".join(chr(c) if 32 <= c < 127 else "?" for c in b)


def safe_name(n):
    return 0 < len(n) < 40 and not n.startswith(".") and all(32 <= ord(c) < 127 and c not in "/\\" for c in n)


class Node:
    def __init__(self, port, name=None):
        self.port, self.un = port, Unslip()
        self.id = random.randrange(1, ALL)
        self.name = (name or socket.gethostname())[:15]
        self.seq = random.randrange(65536)
        self.devs, self.inbox, self.hello_at, self.seen = {}, [], 0, []

    def put(self, type_, dst, pay=b""):
        self.seq = (self.seq + 1) & 0xFFFF
        h = struct.pack("<2sBBIIHB", b"K\x01", type_, 0, self.id, dst, self.seq, len(pay)) + pay
        self.port.write(slip(h + struct.pack("<H", crc16(h))))
        return self.seq

    def poll(self, wait=0.02):
        """one step: send our beacon when due, return the packets addressed to us"""
        if time.monotonic() >= self.hello_at:
            self.put(HELLO, ALL, b"\x01" + self.name.encode("ascii", "replace"))
            self.hello_at = time.monotonic() + 4
        out = []
        for p in self.un.feed(self.port.read(wait)):
            if len(p) < 17 or p[:2] != b"K\x01" or len(p) != 17 + p[14] or struct.unpack("<H", p[-2:])[0] != crc16(p[:-2]):
                continue
            _, t, _, src, dst, seq, n = struct.unpack("<2sBBIIHB", p[:15])
            d = p[15:-2]
            if src == self.id or dst not in (self.id, ALL):
                continue
            if t == HELLO and d:
                self.devs[src] = (text(d[1:])[:15], d[0], time.monotonic())
            elif t == MSG and d and 1 + d[0] <= len(d):
                if dst == self.id:
                    self.put(ACK, src, struct.pack("<H", seq))
                if (src, seq) not in self.seen:
                    self.seen = (self.seen + [(src, seq)])[-64:]
                    self.inbox.append((text(d[1:1 + d[0]]), text(d[1 + d[0]:])))
            out.append((t, src, seq, d))
        return out

    def wait_for(self, seconds, fn):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for pkt in self.poll():
                r = fn(*pkt)
                if r is not None:
                    return r
        return None

    def find(self, who, seconds=12):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.poll()
            for i, (n, _, _) in self.devs.items():
                if who in (n, "%08x" % i):
                    return i
        raise SystemExit("no device called %r (try: list)" % who)

    def msg(self, dst, body):
        b = body.encode("ascii", "replace")[:159]
        pay = bytes([len(self.name)]) + self.name.encode() + b
        seq = self.put(MSG, dst, pay)
        h = struct.pack("<2sBBIIHB", b"K\x01", MSG, 0, self.id, dst, seq, len(pay)) + pay
        frame = slip(h + struct.pack("<H", crc16(h)))          # resends must reuse the number
        for _ in range(3 if dst == ALL else 8):
            if self.wait_for(0.4, lambda t, s, q, d: True if t == ACK and s == dst and d == struct.pack("<H", seq) else None):
                return True
            self.port.write(frame)
        return dst == ALL

    def send(self, dst, name, data, log=print):
        if not safe_name(name):
            raise SystemExit("file names: under 40 plain characters, no leading dot")
        xid, n = random.randrange(65536), (len(data) + CHUNK - 1) // CHUNK
        offer = struct.pack("<HI", xid, len(data)) + hashlib.sha256(data).digest() + name.encode()
        state = {"base": 0, "on": False, "progress": time.monotonic(), "next": 0.0, "sent": 0}
        log("waiting for the other side to accept...")
        while True:
            now = time.monotonic()
            if now - state["progress"] > (30 if state["on"] else 60):
                self.put(ABORT, dst, struct.pack("<H", xid))
                raise SystemExit("lost contact" if state["on"] else "no answer")
            if not state["on"]:
                if now >= state["next"]:
                    self.put(OFFER, dst, offer)
                    state["next"] = now + 0.7
            else:
                if now >= state["next"]:
                    state["sent"], state["next"] = state["base"], now + 0.3
                    if state["base"] >= n:
                        if n:
                            self.put(DATA, dst, struct.pack("<HH", xid, n - 1) + data[(n - 1) * CHUNK:])
                        else:
                            self.put(OFFER, dst, offer)
                state["sent"] = max(state["sent"], state["base"])
                while state["sent"] < min(n, state["base"] + WINDOW):
                    i = state["sent"]
                    self.put(DATA, dst, struct.pack("<HH", xid, i) + data[i * CHUNK:(i + 1) * CHUNK])
                    state["sent"] += 1
            for t, src, _, d in self.poll(0.005):
                if src != dst or len(d) < 2 or struct.unpack("<H", d[:2])[0] != xid:
                    continue
                if t == ACCEPT and not state["on"]:
                    state.update(on=True, next=0.0, progress=time.monotonic())
                elif t == REJECT:
                    raise SystemExit("refused (declined, busy or not enough space)")
                elif t == DACK and len(d) >= 4:
                    got = struct.unpack("<H", d[2:4])[0]
                    if state["base"] < got <= n:
                        state.update(base=got, progress=time.monotonic(), next=time.monotonic() + 0.3)
                elif t == DONE:
                    if len(d) >= 3 and d[2]:
                        return True
                    raise SystemExit("the copy failed its check")
                elif t == ABORT:
                    raise SystemExit("cancelled by the other side")

    def receive(self, offer_from, d, folder=".", log=print):
        """d is an OFFER payload that has been agreed to; returns the saved path"""
        xid, size = struct.unpack("<HI", d[:6])
        sha, name = d[6:38], text(d[38:])
        if not safe_name(name):
            self.put(REJECT, offer_from, struct.pack("<H", xid))
            return None
        n, got, buf = (size + CHUNK - 1) // CHUNK, 0, bytearray()
        heard = time.monotonic()
        self.put(ACCEPT, offer_from, struct.pack("<H", xid))
        while got < n:
            if time.monotonic() - heard > 30:
                raise SystemExit("lost contact")
            for t, src, _, p in self.poll():
                if src != offer_from or len(p) < 2 or struct.unpack("<H", p[:2])[0] != xid:
                    continue
                heard = time.monotonic()
                if t == OFFER:
                    self.put(ACCEPT, src, p[:2])
                elif t == ABORT:
                    raise SystemExit("cancelled by the sender")
                elif t == DATA and len(p) >= 4:
                    if struct.unpack("<H", p[2:4])[0] == got and len(p) - 4 == min(CHUNK, size - got * CHUNK):
                        buf += p[4:]
                        got += 1
                    if got < n:
                        self.put(DACK, src, struct.pack("<HH", xid, got))
        ok = hashlib.sha256(buf).digest() == sha
        for _ in range(3):
            self.put(DONE, offer_from, struct.pack("<HB", xid, ok))
        self.wait_for(1.0, lambda t, s, q, p: self.put(DONE, s, struct.pack("<HB", xid, ok)) and None
                      if s == offer_from and t in (DATA, OFFER) else None)
        if not ok:
            raise SystemExit("the copy failed its check")
        path = os.path.join(folder, name)
        k = 1
        while os.path.exists(path):                       # never overwrite what is already here
            path = os.path.join(folder, "%d-%s" % (k, name))
            k += 1
        with open(path, "wb") as f:
            f.write(buf)
        return path

    def ls(self, dst):
        files, i, total = [], 0, 1
        while i < total:
            for _ in range(8):
                self.put(LS, dst, struct.pack("<H", i))
                r = self.wait_for(0.4, lambda t, s, q, d: d if t == LSR and s == dst and len(d) >= 8
                                  and struct.unpack("<H", d[:2])[0] == i else None)
                if r:
                    break
            else:
                raise SystemExit("no answer")
            total, size = struct.unpack("<HI", r[2:8])
            if i < total:
                files.append((text(r[8:]), size))
            i += 1
        return files

    def get(self, dst, name, folder="."):
        for _ in range(12):
            self.put(GET, dst, name.encode())

            def answer(t, s, q, d):
                if s != dst:
                    return None
                if t == ERR:
                    raise SystemExit(text(d))
                if t == OFFER and len(d) > 38 and text(d[38:]) == name:
                    return d
                return None
            d = self.wait_for(0.7, answer)
            if d:
                return self.receive(dst, d, folder)
        raise SystemExit("no answer")


class SerialPort:
    def __init__(self, dev, channel):
        import serial
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = dev, 460800, 0.02
        self.s.dtr = self.s.rts = False                     # don't reset the NodeMCU on open
        self.s.open()
        time.sleep(1.5)
        self.s.reset_input_buffer()
        if channel:
            self.write(slip(bytes([0, ord("C"), channel])))

    def write(self, b):
        self.s.write(b)

    def read(self, wait):
        self.s.timeout = wait
        first = self.s.read(1)
        return first + self.s.read(self.s.in_waiting) if first else b""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-p", "--port", default="/dev/ttyUSB0")
    ap.add_argument("-c", "--channel", type=int, choices=range(1, 11), default=1)
    ap.add_argument("--yes", action="store_true")
    ap.add_argument("cmd", choices=["list", "ls", "send", "get", "msg", "listen"])
    ap.add_argument("args", nargs="*")
    a = ap.parse_args()
    need = {"list": 0, "ls": 1, "send": 2, "get": 2, "msg": 2, "listen": 0}[a.cmd]
    if len(a.args) < need:
        ap.error("%s needs %d argument(s)" % (a.cmd, need))
    node = Node(SerialPort(a.port, a.channel))
    if a.cmd == "list":
        node.wait_for(9, lambda *x: None)
        for i, (n, kind, _) in node.devs.items():
            print("%08x  %-16s %s" % (i, n, "computer" if kind else "board"))
        if not node.devs:
            print("nothing heard (is the channel right, and 'link on' on the board?)")
    elif a.cmd == "ls":
        for n, size in node.ls(node.find(a.args[0])):
            print("%8d  %s" % (size, n))
    elif a.cmd == "send":
        with open(a.args[1], "rb") as f:
            data = f.read()
        t0 = time.monotonic()
        node.send(node.find(a.args[0]), os.path.basename(a.args[1]), data)
        print("sent %d bytes in %.1f s" % (len(data), time.monotonic() - t0))
    elif a.cmd == "get":
        print("saved", node.get(node.find(a.args[0]), a.args[1]))
    elif a.cmd == "msg":
        dst = ALL if a.args[0] == "all" else node.find(a.args[0])
        print("sent" if node.msg(dst, " ".join(a.args[1:])) else "no reply")
    else:
        print("listening as %s, Ctrl-C to stop" % node.name)
        while True:
            for t, src, _, d in node.poll():
                if t == OFFER and len(d) > 38 and a.yes:
                    print("saved", node.receive(src, d))
                elif t == OFFER and len(d) > 38:
                    node.put(REJECT, src, d[:2])
                    print("refused a file (start with --yes to take them)")
            while node.inbox:
                print("%s: %s" % node.inbox.pop(0))


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
