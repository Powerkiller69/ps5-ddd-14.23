#!/usr/bin/env python3
"""Dump SceShellCore memory from a PS5 through ps5debug-NG (TCP 744).

Run this on a PC on the same network as the PS5, while ps5debug-NG is loaded:

    python3 dump_shellcore.py <PS5_IP> [-o shellcore_1423.bin]

It writes a flat image: file offset 0 is SceShellCore's map base (the same
base the payload computes). Map info goes to <out>.maps.txt.

The result is used to find turnOffBdDrive for a new firmware:

    objdump -D -b binary -m i386:x86-64 --adjust-vma=<base> shellcore_1423.bin
"""

import argparse
import socket
import struct
import sys

MAGIC = 0xFFAABBCC
CMD_PROC_LIST = 0xBDAA0001
CMD_PROC_READ = 0xBDAA0002
CMD_PROC_MAPS = 0xBDAA0004
CMD_SUCCESS = 0x40000000

PROCESS_NAME_SIZE = 32
MAP_RECORD_SIZE = 58
PROC_RECORD_SIZE = PROCESS_NAME_SIZE + 4
PROT_READ = 0x1
PROT_WRITE = 0x2
PROT_EXEC = 0x4


def bitswap32(x):
    return ((x >> 1) & 0x55555555) | ((x << 1) & 0xAAAAAAAA)


class Debugger:
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=10)
        self.sock.settimeout(10)

    def _recv(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise ConnectionError("connection closed by ps5debug-NG")
            buf += chunk
        return buf

    def _cmd(self, cmd, body=b""):
        self.sock.sendall(struct.pack("<III", MAGIC, cmd, len(body)) + body)
        status = struct.unpack("<I", self._recv(4))[0]
        if bitswap32(status) != CMD_SUCCESS:
            raise RuntimeError(
                "command 0x%08x failed (status 0x%08x)" % (cmd, status))

    def list_processes(self):
        self._cmd(CMD_PROC_LIST)
        count = struct.unpack("<I", self._recv(4))[0]
        data = self._recv(count * PROC_RECORD_SIZE)
        out = []
        for i in range(count):
            rec = data[i * PROC_RECORD_SIZE:(i + 1) * PROC_RECORD_SIZE]
            name = rec[:PROCESS_NAME_SIZE].split(b"\0", 1)[0].decode(
                "ascii", "replace")
            pid = struct.unpack("<i", rec[PROCESS_NAME_SIZE:])[0]
            out.append((name, pid))
        return out

    def maps(self, pid):
        self._cmd(CMD_PROC_MAPS, struct.pack("<I", pid & 0xFFFFFFFF))
        count = struct.unpack("<I", self._recv(4))[0]
        data = self._recv(count * MAP_RECORD_SIZE)
        out = []
        for i in range(count):
            rec = data[i * MAP_RECORD_SIZE:(i + 1) * MAP_RECORD_SIZE]
            name = rec[:PROCESS_NAME_SIZE].split(b"\0", 1)[0].decode(
                "ascii", "replace")
            start, end, offset, prot = struct.unpack("<QQQH", rec[PROCESS_NAME_SIZE:])
            out.append({"name": name, "start": start, "end": end,
                        "offset": offset, "prot": prot})
        return out

    def read(self, pid, addr, length):
        self._cmd(CMD_PROC_READ,
                  struct.pack("<IQI", pid & 0xFFFFFFFF, addr, length))
        return self._recv(length)


def safe_read(db, pid, addr, length):
    """Read with smaller chunks when the debugger refuses a big read."""
    size = length
    while size >= 0x10:
        try:
            return db.read(pid, addr, size)
        except (RuntimeError, ConnectionError, socket.timeout):
            size //= 2
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("host")
    ap.add_argument("--port", type=int, default=744)
    ap.add_argument("-o", "--out", default="shellcore_dump.bin")
    args = ap.parse_args()

    db = Debugger(args.host, args.port)

    pids = [pid for name, pid in db.list_processes() if name == "SceShellCore"]
    if len(pids) != 1:
        sys.exit("SceShellCore not found (or more than one): %r" % (pids,))
    pid = pids[0]
    print("SceShellCore pid=%d" % pid)

    maps = db.maps(pid)
    print("%d maps" % len(maps))

    low = [m for m in maps
           if m["start"] < m["end"] and m["start"] < 0x100000000
           and m["offset"] <= m["start"]]
    if not low:
        sys.exit("no low-address maps found")

    # Same base rule as the payload: first exec map below 4 GB.
    execs = [m for m in low if m["prot"] & PROT_EXEC]
    if not execs:
        sys.exit("no exec map below 4 GB found")
    first = execs[0]
    base = first["start"] - first["offset"] if first["offset"] else first["start"]
    print("base=0x%x" % base)

    with open(args.out + ".maps.txt", "w") as f:
        for m in maps:
            f.write("%-32s start=0x%x end=0x%x off=0x%x prot=0x%x\n" % (
                m["name"], m["start"], m["end"], m["offset"], m["prot"]))

    # Dump every readable low map into one flat file (rva = addr - base).
    with open(args.out, "wb") as f:
        for m in sorted(low, key=lambda x: x["start"]):
            if not (m["prot"] & PROT_READ):
                continue
            size = m["end"] - m["start"]
            if size > 0x8000000:  # 128 MB guard
                print("skip large map 0x%x..0x%x" % (m["start"], m["end"]))
                continue
            pos = m["start"] - base
            if pos < 0:
                continue
            print("read 0x%x..0x%x prot=0x%x" % (
                m["start"], m["end"], m["prot"]))
            f.seek(pos)
            done = 0
            while done < size:
                want = min(0x10000, size - done)
                chunk = safe_read(db, pid, m["start"] + done, want)
                if chunk is None:
                    f.seek(pos + done)
                    f.write(b"\0" * want)
                    print("  read failed at 0x%x, zero filled" % (
                        m["start"] + done))
                else:
                    f.write(chunk)
                done += want

    print("wrote %s (base=0x%x, rva = addr - base)" % (args.out, base))


if __name__ == "__main__":
    main()
