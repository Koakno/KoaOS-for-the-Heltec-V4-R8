#!/usr/bin/env python3
"""Runs koalink.py against koa_link.h over a pipe that loses packets. python3 test_link.py"""
import os, random, select, subprocess, tempfile, sys
import koalink as k

here = os.path.dirname(os.path.abspath(__file__))


class Pipe:
    def __init__(self, proc, loss):
        self.p, self.loss, self.un = proc, loss, k.Unslip()

    def write(self, b):
        if random.random() >= self.loss:
            self.p.stdin.write(b)
            self.p.stdin.flush()

    def read(self, wait):
        if not select.select([self.p.stdout], [], [], wait)[0]:
            return b""
        frames = self.un.feed(os.read(self.p.stdout.fileno(), 65536))
        return b"".join(k.slip(f) for f in frames if random.random() >= self.loss)


def run(loss, root, host):
    random.seed(int(loss * 100) + 1)
    proc = subprocess.Popen([host, root], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        n = k.Node(Pipe(proc, loss), "pc")
        dst = n.find("board")
        data = bytes(random.randrange(256) for _ in range(20000)) + bytes([0xC0, 0xDB]) * 50
        assert n.send(dst, "up.bin", data, log=lambda *_: None)
        assert open(root + "/inbox/up.bin", "rb").read() == data
        assert n.send(dst, "empty.txt", b"", log=lambda *_: None) and os.path.getsize(root + "/inbox/empty.txt") == 0
        assert n.ls(dst) == [("notes.txt", 5000)]
        out = tempfile.mkdtemp()
        assert open(n.get(dst, "notes.txt", out), "rb").read() == b"n" * 5000
        assert n.msg(dst, "hello board")
        for bad in ("missing", "../secret"):
            try:
                n.get(dst, bad, out)
                raise AssertionError("fetched " + bad)
            except SystemExit:
                pass
        print("loss %2d%%: send, ls, get, msg ok" % (loss * 100))
    finally:
        proc.kill()


if __name__ == "__main__":
    tmp = tempfile.mkdtemp()
    host = tmp + "/linkhost"
    subprocess.check_call(["g++", "-std=c++17", "-Wall", "-Wno-format-truncation", "-g", "-fsanitize=address,undefined", "-o", host, here + "/test_host.cpp"])
    for loss in (0.0, 0.1, 0.25):
        root = tempfile.mkdtemp()
        os.makedirs(root + "/inbox")
        os.makedirs(root + "/share")
        open(root + "/share/notes.txt", "wb").write(b"n" * 5000)
        open(root + "/secret", "wb").write(b"secret")
        run(loss, root, host)
