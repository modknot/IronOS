#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Host-side RFB smoke test for the IronOS VNC server (no-password mode)."""
import socket
import struct
import sys
import time

def recv_exact(s, n):
    data = b""
    while len(data) < n:
        part = s.recv(n - len(data))
        if not part:
            raise RuntimeError("short read")
        data += part
    return data

def connect(port):
    s = socket.create_connection(("127.0.0.1", port), timeout=10)
    s.settimeout(30)
    ver = recv_exact(s, 12)
    if not ver.startswith(b"RFB "):
        raise RuntimeError("bad banner %r" % ver)
    s.sendall(b"RFB 003.008\n")
    count = recv_exact(s, 1)[0]
    types = recv_exact(s, count)
    if 1 not in types:
        raise RuntimeError("None auth not offered: %r" % types)
    s.sendall(b"\x01")
    result = struct.unpack(">I", recv_exact(s, 4))[0]
    if result != 0:
        raise RuntimeError("security result %d" % result)
    return s

def main():
    port = int(sys.argv[1])
    s = connect(port)
    s.sendall(b"\x01")  # ClientInit: shared
    hdr = recv_exact(s, 24)
    w, h = struct.unpack(">HH", hdr[:4])
    namelen = struct.unpack(">I", hdr[20:24])[0]
    name = recv_exact(s, namelen)
    if not w or not h or b"IronOS" not in name:
        raise RuntimeError("bad ServerInit %dx%d %r" % (w, h, name))
    # Full framebuffer request.
    s.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
    msg = recv_exact(s, 4)
    if msg[0] != 0:
        raise RuntimeError("expected FramebufferUpdate, got type %d" % msg[0])
    nrects = struct.unpack(">H", msg[2:4])[0]
    if nrects <= 0:
        raise RuntimeError("empty update")
    pixels = 0
    for _ in range(nrects):
        rh = recv_exact(s, 12)
        rx, ry, rw, rhh, enc = struct.unpack(">HHHHi", rh)
        if enc != 0:
            raise RuntimeError("unexpected encoding %d" % enc)
        data = recv_exact(s, rw * rhh * 4)
        pixels += rw * rhh
    if pixels < w * h:
        raise RuntimeError("partial initial update %d/%d" % (pixels, w * h))
    # Exercise input injection paths (key down/up, pointer move/click).
    s.sendall(struct.pack(">BBHI", 4, 1, 0, ord("a")))
    s.sendall(struct.pack(">BBHI", 4, 0, 0, ord("a")))
    s.sendall(struct.pack(">BBHH", 5, 1, w // 2, h // 2))
    s.sendall(struct.pack(">BBHH", 5, 0, w // 2, h // 2))
    time.sleep(0.2)
    s.close()
    # Reconnect to verify the listener survives a client session.
    s = connect(port)
    s.close()
    print("vnc_probe: PASS %dx%d %d rects" % (w, h, nrects))

if __name__ == "__main__":
    main()
