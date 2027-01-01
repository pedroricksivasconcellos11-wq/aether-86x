#!/usr/bin/env python3
"""Write initial persistent AOTA config sector at LBA 1910 of aether-x86-c700.img.
Layout matches ota_disk_cfg_t in updater.c (exactly 512 bytes):
  0..3     magic "AOTA"
  4        auto_enabled (uint8)
  5..7     reserved[3]
  8..11    last_code (uint32 LE)
  12..15   last_crc32 (uint32 LE)
  16..175  url[160] (ASCII, null-padded)
  176..179 last_apkg_crc32 (uint32 LE)
  180..511 pad[332]
"""
import re
import struct
import sys
import zlib

SECTOR_LBA = 2710
DEFAULT_URL = b"http://10.0.2.2:3000/ota/manifest.txt"

def main():
    if len(sys.argv) != 5:
        print("Usage: mkota_cfg.py <img> <kernel.bin> <apkg.bin> <updater.h>", file=sys.stderr)
        sys.exit(1)

    img_path, k_path, a_path, h_path = sys.argv[1:5]
    k_buf = open(k_path, "rb").read()
    a_buf = open(a_path, "rb").read()
    h_txt = open(h_path, "r", encoding="utf-8", errors="ignore").read()

    m = re.search(r"#define\s+AETHER_VERSION_CODE\s+(\d+)", h_txt)
    ver_code = int(m.group(1)) if m else 420
    k_crc = zlib.crc32(k_buf) & 0xFFFFFFFF
    a_crc = zlib.crc32(a_buf) & 0xFFFFFFFF

    url_field = DEFAULT_URL[:159].ljust(160, b"\x00")
    sector = struct.pack(
        "<4sB3sII160sI332s",
        b"AOTA",
        0,  # auto_enabled=0 on fresh build so offline boot stays instant; user triggers OTA or toggles auto
        b"\x00\x00\x00",
        ver_code,
        k_crc,
        url_field,
        a_crc,
        b"\x00" * 332,
    )
    assert len(sector) == 512, f"Bad sector size: {len(sector)}"

    with open(img_path, "r+b") as f:
        f.seek(SECTOR_LBA * 512)
        f.write(sector)

    print(
        f"OTA cfg LBA {SECTOR_LBA} written: CODE={ver_code} "
        f"CRC32={k_crc:08x} APKG_CRC32={a_crc:08x}"
    )

if __name__ == "__main__":
    main()
