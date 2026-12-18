#!/usr/bin/env python3
"""Packs a compiled BRX System or App binary into an update file (.brxsys / .brxapp).

  brx_pack.py sys  system.bin  --version 1.0.0 [-o system.brxsys]
  brx_pack.py app  app_bic.bin --version 1.0.0 --name BIC [-o bic.brxapp]

The file is a 64 byte header and the binary. The header is what the Kernel checks before it loads an image
(layout in abi/brx_abi.br):  magic, abi, load address, payload size, payload crc32, entry, version, check, name[16].
"""
import argparse, struct, sys, zlib

SYS_LOAD, APP_LOAD, CODE_ALIAS = 0x3FCB5000, 0x3FCD5000, 0x700000
MAGIC = {"sys": 0x53585242, "app": 0x41585242}
LIMIT = {"sys": 0x40000 - 64, "app": 0x20000 - 64}   # region sizes in flash (system 256 KB, app slot 128 KB)
LOAD_MAX = {"sys": 0x20000, "app": 0xB000}            # RAM space for the code
ABI = 1

def version_u32(text):
    parts = [int(x) for x in text.split(".")]
    while len(parts) < 3:
        parts.append(0)
    if not all(0 <= p < 100 for p in parts) or len(parts) != 3:
        raise SystemExit("version must look like 1.0.0 (each part 0..99)")
    return parts[0] * 10000 + parts[1] * 100 + parts[2]

def pack(kind, payload, version, name):
    load = SYS_LOAD if kind == "sys" else APP_LOAD
    if len(payload) < 16:
        raise SystemExit("binary is too small")
    if len(payload) > min(LIMIT[kind], LOAD_MAX[kind]):
        raise SystemExit("binary is too big: %d bytes, the limit is %d" % (len(payload), min(LIMIT[kind], LOAD_MAX[kind])))
    words = [MAGIC[kind], ABI, load, len(payload), zlib.crc32(payload) & 0xFFFFFFFF, load + CODE_ALIAS, version]
    check = 0xB0B0CAFE
    for w in words:
        check ^= w
    nm = name.encode("ascii", "replace")[:16].ljust(16, b"\0")
    return struct.pack("<8I", *words, check) + nm + b"\0" * 16 + payload

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("kind", choices=["sys", "app"])
    ap.add_argument("binary")
    ap.add_argument("--version", required=True)
    ap.add_argument("--name", default=None)
    ap.add_argument("-o", "--output", default=None)
    a = ap.parse_args()
    payload = open(a.binary, "rb").read()
    name = a.name or ("SYSTEM" if a.kind == "sys" else "APP")
    out = a.output or a.binary.rsplit(".", 1)[0] + (".brxsys" if a.kind == "sys" else ".brxapp")
    data = pack(a.kind, payload, version_u32(a.version), name)
    open(out, "wb").write(data)
    print("%s: %d bytes (payload %d, crc32 %08x)" % (out, len(data), len(payload), zlib.crc32(payload) & 0xFFFFFFFF))

if __name__ == "__main__":
    main()
