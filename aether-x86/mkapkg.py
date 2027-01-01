#!/usr/bin/env python3
"""
Packs external .AEX programs into an APKG boot bundle (LBA 800..1823)
so Aether-x86 can execute apps outside kernel.bin even on BIOS USB pendrives.
"""
import os
import struct
import sys
import zlib

APKG_MAGIC = 0x474B5041  # "APKG"
AEX_MAGIC = 0x31584541   # "AEX1"
APKG_FLAG_DEFLATE = 1
MAX_ENTRIES = 32
HDR_SIZE = 16 + MAX_ENTRIES * 32  # 1040 bytes
MAX_BUNDLE_BYTES = 512 * 1024


def main() -> None:
    if len(sys.argv) < 3:
        print("Usage: mkapkg.py <out_apkg.bin> <app1.aex> [app2.aex ...]", file=sys.stderr)
        sys.exit(1)

    out_path = sys.argv[1]
    inputs = sys.argv[2:]
    if len(inputs) > MAX_ENTRIES:
        print(f"Too many .AEX files (max {MAX_ENTRIES})", file=sys.stderr)
        sys.exit(1)

    payloads = bytearray()
    entries_meta = []
    offset = HDR_SIZE
    raw_total = 0

    for inp in inputs:
        raw = bytearray(open(inp, "rb").read())
        if len(raw) < 64 or struct.unpack_from("<I", raw, 0)[0] != AEX_MAGIC:
            print(f"Invalid .AEX binary: {inp}", file=sys.stderr)
            sys.exit(1)
        # Patch exact file_size into aex_hdr_t.file_size (offset 16)
        struct.pack_into("<I", raw, 16, len(raw))
        with open(inp, "wb") as wf:
            wf.write(raw)

        co = zlib.compressobj(9, zlib.DEFLATED, -15)
        comp = co.compress(bytes(raw)) + co.flush()
        if len(comp) + 16 < len(raw):
            blob = comp
            flags = APKG_FLAG_DEFLATE
        else:
            blob = bytes(raw)
            flags = 0

        name = os.path.basename(inp).upper()[:15].encode("ascii")
        entries_meta.append((name, offset, len(raw), len(blob), flags))
        raw_total += len(raw)
        payloads.extend(blob)
        pad = (16 - (len(blob) % 16)) % 16
        if pad:
            payloads.extend(b"\x00" * pad)
            offset += pad
        offset += len(blob)

    total_bytes = HDR_SIZE + len(payloads)
    if total_bytes > MAX_BUNDLE_BYTES:
        print(f"APKG bundle exceeds 512 KB cap ({total_bytes} bytes)", file=sys.stderr)
        sys.exit(1)

    hdr = bytearray(HDR_SIZE)
    struct.pack_into("<IIII", hdr, 0, APKG_MAGIC, len(entries_meta), total_bytes, 0)
    for idx, (name, off, sz, csz, flags) in enumerate(entries_meta):
        base = 16 + idx * 32
        hdr[base:base + len(name)] = name
        struct.pack_into("<IIII", hdr, base + 16, off, sz, csz, flags)

    with open(out_path, "wb") as out_f:
        out_f.write(hdr)
        out_f.write(payloads)

    print(f"APKG bundle: {len(entries_meta)} app(s), {total_bytes} bytes compressed (raw {raw_total} bytes, max {MAX_BUNDLE_BYTES})")


if __name__ == "__main__":
    main()
