#!/usr/bin/env python3
"""
Formats Partition 2 (LBA 2048, 67584 sectors = 33 MiB) of aether-x86-c700.img
as a specification-compliant FAT32 volume with seeded directories & files.
"""
import os
import struct
import sys

PART_LBA = 4096
PART_SECS = 67584
BYTES_PER_SEC = 512
SEC_PER_CLUS = 1
RESERVED_SECS = 32
NUM_FATS = 2
FAT_SECS = 528
ROOT_CLUS = 2
FSINFO_SEC = 1
BACKUP_BOOT_SEC = 6
EOC = 0x0FFFFFFF

DATA_START_SEC = RESERVED_SECS + NUM_FATS * FAT_SECS  # 1088 relative to part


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


def main() -> None:
    if len(sys.argv) != 2:
        print("Usage: mkfat32.py <img_path>", file=sys.stderr)
        sys.exit(1)

    img_path = sys.argv[1]
    part_offset = PART_LBA * BYTES_PER_SEC

    # 1. Boot Sector (VBR) at relative sector 0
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
    struct.pack_into("<I", vbr, 67, 0xAE743200)
    vbr[71:82] = b"AETHER_FAT "
    vbr[82:90] = b"FAT32   "
    vbr[510] = 0x55
    vbr[511] = 0xAA

    # 2. FAT table + cluster tracking (next free starts at cluster 3)
    fat = bytearray(FAT_SECS * BYTES_PER_SEC)
    struct.pack_into("<III", fat, 0, 0x0FFFFFF8, 0x0FFFFFFF, EOC)  # 0, 1, 2 (root)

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

    def alloc_file(text: str) -> tuple[int, int]:
        return alloc_bytes(text.encode("ascii", errors="replace"))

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

    # Seed root files & directories
    readme_txt = (
        "Aether-x86 OS v3.8 - Particao FAT32 Real (Etapa 2)\n"
        "Arquivos salvos aqui persistem de verdade no disco!\n"
        "Protecao ativa: HDs internos exigem confirmacao antes de gravar.\n"
    )
    c, sz = alloc_file(readme_txt)
    add_dirent(ROOT_CLUS, make_dirent("README.TXT", 0x20, c, sz))

    notas_txt = "Notas no disco FAT32.\nEdite no Bloco de Notas e clique Salvar!\n"
    c, sz = alloc_file(notas_txt)
    add_dirent(ROOT_CLUS, make_dirent("NOTAS.TXT", 0x20, c, sz))

    docs_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("DOCS", 0x10, docs_clus, 0))
    c, sz = alloc_file("Pasta DOCS dentro do FAT32 real do Aether-x86.\n")
    add_dirent(docs_clus, make_dirent("BEMVINDO.TXT", 0x20, c, sz))

    sys_clus = alloc_dir(ROOT_CLUS)
    add_dirent(ROOT_CLUS, make_dirent("SISTEMA", 0x10, sys_clus, 0))
    c, sz = alloc_file("DRIVER=ATA_PIO_28BIT\nFS=FAT32\nHDD_GUARD=ON\n")
    add_dirent(sys_clus, make_dirent("DISCO.INF", 0x20, c, sz))

    # Seed /VIDEOS directory with real .AEV / .BMP media files if present
    videos_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "videos")
    if os.path.isdir(videos_dir):
        media_files = sorted(
            f for f in os.listdir(videos_dir)
            if os.path.isfile(os.path.join(videos_dir, f))
            and f.upper().endswith((".AEV", ".BMP"))
        )
        if media_files:
            vid_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("VIDEOS", 0x10, vid_clus, 0))
            for fname in media_files:
                fpath = os.path.join(videos_dir, fname)
                with open(fpath, "rb") as mf:
                    raw_bytes = mf.read()
                c, sz = alloc_bytes(raw_bytes)
                add_dirent(vid_clus, make_dirent(fname, 0x20, c, sz))

    # Seed /APPS directory with external .AEX binaries (run outside kernel.bin)
    apps_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "apps_aex")
    if os.path.isdir(apps_dir):
        app_files = sorted(
            f for f in os.listdir(apps_dir)
            if os.path.isfile(os.path.join(apps_dir, f))
            and f.upper().endswith(".AEX")
        )
        if app_files:
            app_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("APPS", 0x10, app_clus, 0))
            for fname in app_files:
                fpath = os.path.join(apps_dir, fname)
                with open(fpath, "rb") as af:
                    raw_bytes = af.read()
                c, sz = alloc_bytes(raw_bytes)
                add_dirent(app_clus, make_dirent(fname, 0x20, c, sz))

    # Seed /DOOM directory with genuine PureDOOM binary + DOOM1.WAD (4.1 MB)
    base_dir = os.path.dirname(os.path.abspath(__file__))
    doom_dir = os.path.join(base_dir, "doom_data")
    if os.path.isdir(doom_dir):
        doom_files = sorted(
            f for f in os.listdir(doom_dir)
            if os.path.isfile(os.path.join(doom_dir, f))
            and f.upper().endswith((".AEX", ".WAD"))
        )
        if doom_files:
            d_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("DOOM", 0x10, d_clus, 0))
            for fname in doom_files:
                fpath = os.path.join(doom_dir, fname)
                with open(fpath, "rb") as df:
                    raw_bytes = df.read()
                c, sz = alloc_bytes(raw_bytes)
                add_dirent(d_clus, make_dirent(fname, 0x20, c, sz))
                print(f"  FAT32 /DOOM/{fname.upper()}: {sz} bytes")

    # Seed /BIN directory with real freestanding ELF32 executables (Phase 9)
    bin_elf_dir = os.path.join(base_dir, "bin_elf")
    if os.path.isdir(bin_elf_dir):
        elf_files = sorted(
            f for f in os.listdir(bin_elf_dir)
            if os.path.isfile(os.path.join(bin_elf_dir, f))
            and f.upper().endswith(".ELF")
        )
        if elf_files:
            b_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("BIN", 0x10, b_clus, 0))
            for fname in elf_files:
                fpath = os.path.join(bin_elf_dir, fname)
                with open(fpath, "rb") as ef:
                    raw_bytes = ef.read()
                c, sz = alloc_bytes(raw_bytes)
                add_dirent(b_clus, make_dirent(fname, 0x20, c, sz))
                print(f"  FAT32 /BIN/{fname.upper()}: {sz} bytes")

    # Seed /FW directory with real Linux firmware RTW8821C.BIN (139 KB)
    fw_dir = os.path.join(base_dir, "fw")
    if os.path.isdir(fw_dir):
        fw_files = sorted(
            f for f in os.listdir(fw_dir)
            if os.path.isfile(os.path.join(fw_dir, f))
            and f.upper().endswith(".BIN")
        )
        if fw_files:
            f_clus = alloc_dir(ROOT_CLUS)
            add_dirent(ROOT_CLUS, make_dirent("FW", 0x10, f_clus, 0))
            for fname in fw_files:
                fpath = os.path.join(fw_dir, fname)
                with open(fpath, "rb") as ff:
                    raw_bytes = ff.read()
                c, sz = alloc_bytes(raw_bytes)
                add_dirent(f_clus, make_dirent(fname, 0x20, c, sz))
                print(f"  FAT32 /FW/{fname.upper()}: {sz} bytes")

    total_data_clusters = (PART_SECS - DATA_START_SEC) // SEC_PER_CLUS
    free_clusters = total_data_clusters - (next_clus - 2)

    # 3. FSInfo sector
    fsi = bytearray(512)
    struct.pack_into("<I", fsi, 0, 0x41615252)
    struct.pack_into("<I", fsi, 484, 0x61417272)
    struct.pack_into("<I", fsi, 488, free_clusters)
    struct.pack_into("<I", fsi, 492, next_clus)
    fsi[510] = 0x55
    fsi[511] = 0xAA

    with open(img_path, "r+b") as f:
        f.seek(part_offset)
        f.write(vbr)
        f.seek(part_offset + FSINFO_SEC * BYTES_PER_SEC)
        f.write(fsi)
        f.seek(part_offset + BACKUP_BOOT_SEC * BYTES_PER_SEC)
        f.write(vbr)
        f.seek(part_offset + (BACKUP_BOOT_SEC + 1) * BYTES_PER_SEC)
        f.write(fsi)

        # Write FAT1 and FAT2
        for fat_idx in range(NUM_FATS):
            f.seek(part_offset + (RESERVED_SECS + fat_idx * FAT_SECS) * BYTES_PER_SEC)
            f.write(fat)

        # Write populated clusters
        for c_id, blk in clusters.items():
            rel_sec = DATA_START_SEC + (c_id - 2) * SEC_PER_CLUS
            f.seek(part_offset + rel_sec * BYTES_PER_SEC)
            f.write(blk)

    print(f"FAT32 Partition 2 formatted at LBA {PART_LBA}: {total_data_clusters} clusters, {free_clusters} free")


if __name__ == "__main__":
    main()
