#!/usr/bin/env python3
"""
Builds a complete 36 MiB GPT-partitioned UEFI bootable disk image (aether-x86-uefi-gpt.img)
with dual-architecture EFI System Partition (BOOTIA32.EFI + BOOTX64.EFI) and FAT32 payload.
"""
import os
import struct
import sys
import uuid
import zlib

TOTAL_SECS = 73728          # 36 MiB (73,728 * 512 = 37,748,736 bytes)
PART_LBA = 2048             # 1 MiB GPT alignment
PART_LAST_LBA = 71679       # 69,632 sectors = 34 MiB ESP
PART_SECS = PART_LAST_LBA - PART_LBA + 1

BYTES_PER_SEC = 512
SEC_PER_CLUS = 1
RESERVED_SECS = 32
NUM_FATS = 2
FAT_SECS = 544              # Supports up to 69,630 clusters
ROOT_CLUS = 2
FSINFO_SEC = 1
BACKUP_BOOT_SEC = 6
EOC = 0x0FFFFFFF

DATA_START_SEC = RESERVED_SECS + NUM_FATS * FAT_SECS  # 1120 -> 68,512 data clusters (>= 65,525 FAT32 min)

# Standard EFI System Partition GUID: C12A7328-F81F-11D2-BA4B-00A0C93EC93B
ESP_TYPE_GUID = uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B").bytes_le
DISK_GUID = uuid.UUID("AE74E860-2026-4E86-9F10-AETHER860001"[:36].replace("AETHER", "AE74E8")).bytes_le if False else uuid.uuid5(uuid.NAMESPACE_DNS, "aether-x86.uefi.gpt.disk").bytes_le
PART_GUID = uuid.uuid5(uuid.NAMESPACE_DNS, "aether-x86.uefi.gpt.esp").bytes_le


def make_83(name: str) -> bytes:
    if name == ".":
        return b".          "
    if name == "..":
        return b"..         "
    if "." in name:
        base, ext = name.rsplit(".", 1)
    else:
        base, ext = name, ""
    base = base.upper()[:8].ljust(8, " ")
    ext = ext.upper()[:3].ljust(3, " ")
    return (base + ext).encode("ascii")


def make_dirent(name: str, attr: int, clus: int, size: int) -> bytes:
    ent = bytearray(32)
    ent[0:11] = make_83(name)
    ent[11] = attr
    struct.pack_into("<H", ent, 20, (clus >> 16) & 0xFFFF)
    struct.pack_into("<H", ent, 26, clus & 0xFFFF)
    struct.pack_into("<I", ent, 28, size)
    return bytes(ent)


def build_gpt_header(my_lba: int, alt_lba: int, part_entry_lba: int, array_crc: int) -> bytes:
    hdr = bytearray(512)
    hdr[0:8] = b"EFI PART"
    struct.pack_into("<IIIIQQQQ", hdr, 8,
                     0x00010000,            # Revision 1.0
                     92,                    # HeaderSize
                     0,                     # HeaderCRC32 placeholder
                     0,                     # Reserved
                     my_lba,
                     alt_lba,
                     34,                    # FirstUsableLBA
                     TOTAL_SECS - 34)       # LastUsableLBA (73694)
    hdr[56:72] = DISK_GUID
    struct.pack_into("<QIII", hdr, 72,
                     part_entry_lba,
                     128,                   # NumberOfPartitionEntries
                     128,                   # SizeOfPartitionEntry
                     array_crc)
    crc = zlib.crc32(hdr[:92]) & 0xFFFFFFFF
    struct.pack_into("<I", hdr, 16, crc)
    return bytes(hdr)


def main() -> None:
    if len(sys.argv) != 6:
        print("Usage: mkgpt.py <out.img> <BOOTIA32.EFI> <BOOTX64.EFI> <kernel.bin> <apkg.bin>", file=sys.stderr)
        sys.exit(1)

    out_img, efi32_path, efi64_path, kernel_path, apkg_path = sys.argv[1:6]
    base_dir = os.path.dirname(os.path.abspath(__file__))

    img = bytearray(TOTAL_SECS * BYTES_PER_SEC)

    # 1. Protective MBR (LBA 0)
    img[446 + 1] = 0x00
    img[446 + 2] = 0x02
    img[446 + 3] = 0x00
    img[446 + 4] = 0xEE     # GPT Protective Partition
    img[446 + 5] = 0xFF
    img[446 + 6] = 0xFF
    img[446 + 7] = 0xFF
    struct.pack_into("<II", img, 446 + 8, 1, TOTAL_SECS - 1)
    img[510] = 0x55
    img[511] = 0xAA

    # 2. GPT Partition Entry Array (128 * 128B = 32 sectors)
    entries = bytearray(128 * 128)
    entries[0:16] = ESP_TYPE_GUID
    entries[16:32] = PART_GUID
    struct.pack_into("<QQQ", entries, 32, PART_LBA, PART_LAST_LBA, 0)
    part_name = "AETHER EFI SYSTEM".encode("utf-16le")
    entries[56:56 + len(part_name)] = part_name
    array_crc = zlib.crc32(entries) & 0xFFFFFFFF

    primary_hdr = build_gpt_header(1, TOTAL_SECS - 1, 2, array_crc)
    backup_hdr = build_gpt_header(TOTAL_SECS - 1, 1, TOTAL_SECS - 33, array_crc)

    img[1 * BYTES_PER_SEC:2 * BYTES_PER_SEC] = primary_hdr
    img[2 * BYTES_PER_SEC:34 * BYTES_PER_SEC] = entries
    img[(TOTAL_SECS - 33) * BYTES_PER_SEC:(TOTAL_SECS - 1) * BYTES_PER_SEC] = entries
    img[(TOTAL_SECS - 1) * BYTES_PER_SEC:TOTAL_SECS * BYTES_PER_SEC] = backup_hdr

    # 3. FAT32 EFI System Partition at LBA 2048
    part_off = PART_LBA * BYTES_PER_SEC
    vbr = bytearray(512)
    vbr[0:3] = b"\xEB\x58\x90"
    vbr[3:11] = b"AETHER32"
    struct.pack_into("<HBHBHHBHHHII", vbr, 11,
                     BYTES_PER_SEC, SEC_PER_CLUS, RESERVED_SECS, NUM_FATS,
                     0, 0, 0xF8, 0, 63, 255, PART_LBA, PART_SECS)
    struct.pack_into("<IHHIHH", vbr, 36,
                     FAT_SECS, 0, 0, ROOT_CLUS, FSINFO_SEC, BACKUP_BOOT_SEC)
    vbr[64] = 0x80
    vbr[66] = 0x29
    struct.pack_into("<I", vbr, 67, 0xAE74E860)
    vbr[71:82] = b"AETHER_UEFI"
    vbr[82:90] = b"FAT32   "
    vbr[510] = 0x55
    vbr[511] = 0xAA

    fat = bytearray(FAT_SECS * BYTES_PER_SEC)
    struct.pack_into("<III", fat, 0, 0x0FFFFFF8, 0x0FFFFFFF, EOC)

    next_clus = 3
    clusters: dict[int, bytearray] = {ROOT_CLUS: bytearray(512)}
    dir_chains: dict[int, list[int]] = {ROOT_CLUS: [ROOT_CLUS]}

    def alloc_bytes(raw: bytes) -> tuple[int, int]:
        nonlocal next_clus
        if len(raw) == 0:
            return 0, 0
        first = next_clus
        pos = 0
        prev = 0
        while pos < len(raw):
            c = next_clus
            next_clus += 1
            if prev:
                struct.pack_into("<I", fat, prev * 4, c)
            blk = bytearray(512)
            chunk = raw[pos:pos + 512]
            blk[:len(chunk)] = chunk
            clusters[c] = blk
            prev = c
            pos += len(chunk)
        struct.pack_into("<I", fat, prev * 4, EOC)
        return first, len(raw)

    def alloc_dir(parent_clus: int) -> int:
        nonlocal next_clus
        c = next_clus
        next_clus += 1
        struct.pack_into("<I", fat, c * 4, EOC)
        blk = bytearray(512)
        blk[0:32] = make_dirent(".", 0x10, c, 0)
        blk[32:64] = make_dirent("..", 0x10, 0 if parent_clus == ROOT_CLUS else parent_clus, 0)
        clusters[c] = blk
        dir_chains[c] = [c]
        return c

    def add_dirent(dir_clus: int, ent: bytes) -> None:
        nonlocal next_clus
        chain = dir_chains[dir_clus]
        for dc in chain:
            blk = clusters[dc]
            for off in range(0, 512, 32):
                if blk[off] == 0:
                    blk[off:off + 32] = ent
                    return
        new_dc = next_clus
        next_clus += 1
        struct.pack_into("<I", fat, chain[-1] * 4, new_dc)
        struct.pack_into("<I", fat, new_dc * 4, EOC)
        blk = bytearray(512)
        blk[0:32] = ent
        clusters[new_dc] = blk
        chain.append(new_dc)

    # UEFI Boot Hierarchy: \EFI\BOOT\BOOTIA32.EFI + \EFI\BOOT\BOOTX64.EFI
    efi_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("EFI", 0x10, efi_clus, 0))
    boot_clus = alloc_dir(efi_clus)
    add_dirent(efi_clus, make_dirent("BOOT", 0x10, boot_clus, 0))

    with open(efi32_path, "rb") as f:
        c, sz = alloc_bytes(f.read())
        add_dirent(boot_clus, make_dirent("BOOTIA32.EFI", 0x20, c, sz))
    with open(efi64_path, "rb") as f:
        c, sz = alloc_bytes(f.read())
        add_dirent(boot_clus, make_dirent("BOOTX64.EFI", 0x20, c, sz))

    # Kernel & APKG Payload: \AETHER\KERNEL.BIN + \AETHER\APKG.BIN
    aether_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("AETHER", 0x10, aether_clus, 0))
    with open(kernel_path, "rb") as f:
        c, sz = alloc_bytes(f.read())
        add_dirent(aether_clus, make_dirent("KERNEL.BIN", 0x20, c, sz))
    with open(apkg_path, "rb") as f:
        c, sz = alloc_bytes(f.read())
        add_dirent(aether_clus, make_dirent("APKG.BIN", 0x20, c, sz))

    # Seed standard user files and directories
    readme_txt = (
        "Aether-x86 OS - Versao UEFI GPT (32-bit IA32 + 64-bit x86_64)\n"
        "Boot compativel com notebooks UEFI modernos e tablets Atom Bay Trail (CCE TF74W).\n"
        "Kernel carregado de \\AETHER\\KERNEL.BIN na particao EFI FAT32.\n"
    ).encode("ascii")
    c, sz = alloc_bytes(readme_txt)
    add_dirent(ROOT_CLUS, make_dirent("README.TXT", 0x20, c, sz))

    notas_txt = b"Notas no disco FAT32 GPT (UEFI).\nEdite no Bloco de Notas e clique Salvar!\n"
    c, sz = alloc_bytes(notas_txt)
    add_dirent(ROOT_CLUS, make_dirent("NOTAS.TXT", 0x20, c, sz))

    docs_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("DOCS", 0x10, docs_clus, 0))
    c, sz = alloc_bytes(b"Pasta DOCS dentro da ESP FAT32 GPT do Aether-x86.\n")
    add_dirent(docs_clus, make_dirent("BEMVINDO.TXT", 0x20, c, sz))

    sys_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("SISTEMA", 0x10, sys_clus, 0))
    c, sz = alloc_bytes(b"BOOT=UEFI_GPT\nARCH=IA32+X64\nFS=FAT32\n")
    add_dirent(sys_clus, make_dirent("DISCO.INF", 0x20, c, sz))

    videos_dir = os.path.join(base_dir, "videos")
    if os.path.isdir(videos_dir):
        media_files = sorted(
            fn for fn in os.listdir(videos_dir)
            if os.path.isfile(os.path.join(videos_dir, fn)) and fn.upper().endswith((".AEV", ".BMP"))
        )
        if media_files:
            vid_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("VIDEOS", 0x10, vid_clus, 0))
            for fn in media_files:
                with open(os.path.join(videos_dir, fn), "rb") as mf:
                    c, sz = alloc_bytes(mf.read())
                add_dirent(vid_clus, make_dirent(fn, 0x20, c, sz))

    apps_dir = os.path.join(base_dir, "apps_aex")
    if os.path.isdir(apps_dir):
        app_files = sorted(
            fn for fn in os.listdir(apps_dir)
            if os.path.isfile(os.path.join(apps_dir, fn)) and fn.upper().endswith(".AEX")
        )
        if app_files:
            app_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("APPS", 0x10, app_clus, 0))
            for fn in app_files:
                with open(os.path.join(apps_dir, fn), "rb") as af:
                    c, sz = alloc_bytes(af.read())
                add_dirent(app_clus, make_dirent(fn, 0x20, c, sz))

    doom_dir = os.path.join(base_dir, "doom_data")
    if os.path.isdir(doom_dir):
        doom_files = sorted(
            fn for fn in os.listdir(doom_dir)
            if os.path.isfile(os.path.join(doom_dir, fn)) and fn.upper().endswith((".AEX", ".WAD"))
        )
        if doom_files:
            d_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("DOOM", 0x10, d_clus, 0))
            for fn in doom_files:
                with open(os.path.join(doom_dir, fn), "rb") as df:
                    c, sz = alloc_bytes(df.read())
                add_dirent(d_clus, make_dirent(fn, 0x20, c, sz))

    fw_dir = os.path.join(base_dir, "fw")
    if os.path.isdir(fw_dir):
        fw_files = sorted(
            fn for fn in os.listdir(fw_dir)
            if os.path.isfile(os.path.join(fw_dir, fn)) and fn.upper().endswith(".BIN")
        )
        if fw_files:
            f_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("FW", 0x10, f_clus, 0))
            for fn in fw_files:
                with open(os.path.join(fw_dir, fn), "rb") as ff:
                    c, sz = alloc_bytes(ff.read())
                add_dirent(f_clus, make_dirent(fn, 0x20, c, sz))

    total_data_clusters = (PART_SECS - DATA_START_SEC) // SEC_PER_CLUS
    assert total_data_clusters >= 65525, f"FAT32 cluster count too small: {total_data_clusters}"
    free_clusters = total_data_clusters - (next_clus - 2)

    fsi = bytearray(512)
    struct.pack_into("<I", fsi, 0, 0x41615252)
    struct.pack_into("<I", fsi, 484, 0x61417272)
    struct.pack_into("<I", fsi, 488, free_clusters)
    struct.pack_into("<I", fsi, 492, next_clus)
    fsi[510] = 0x55
    fsi[511] = 0xAA

    # Write VBR + FSInfo + Backups + FAT1/FAT2 + Data Clusters into img
    img[part_off:part_off + 512] = vbr
    img[part_off + FSINFO_SEC * 512:part_off + (FSINFO_SEC + 1) * 512] = fsi
    img[part_off + BACKUP_BOOT_SEC * 512:part_off + (BACKUP_BOOT_SEC + 1) * 512] = vbr
    img[part_off + (BACKUP_BOOT_SEC + 1) * 512:part_off + (BACKUP_BOOT_SEC + 2) * 512] = fsi

    for fat_idx in range(NUM_FATS):
        foff = part_off + (RESERVED_SECS + fat_idx * FAT_SECS) * 512
        img[foff:foff + len(fat)] = fat

    for c_id, blk in clusters.items():
        rel_sec = DATA_START_SEC + (c_id - 2) * SEC_PER_CLUS
        coff = part_off + rel_sec * 512
        img[coff:coff + 512] = blk

    with open(out_img, "wb") as f:
        f.write(img)

    print(
        f"UEFI GPT image created: {out_img} ({len(img)} B, ESP FAT32 {total_data_clusters} clusters, {free_clusters} free)"
    )


if __name__ == "__main__":
    main()
