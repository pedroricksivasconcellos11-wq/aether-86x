#!/usr/bin/env python3
"""
Converts a freestanding statically-linked ELF (with --emit-relocs / -q)
into a specification-compliant UEFI PE32 (IA32) or PE32+ (x86_64) .EFI binary
with IMAGE_SUBSYSTEM_EFI_APPLICATION (10) and full .reloc base relocations.
"""
import struct
import sys
from collections import defaultdict

IMAGE_BASE = 0x00400000
SEC_ALIGN  = 0x1000
FILE_ALIGN = 0x0200

def align_up(v: int, a: int) -> int:
    return (v + a - 1) & ~(a - 1)

def parse_elf(data: bytes):
    if data[:4] != b"\x7fELF":
        raise ValueError("Not an ELF file")
    ei_class = data[4]
    if ei_class == 1:
        # ELF32
        e_entry, e_phoff, e_shoff = struct.unpack_from("<III", data, 24)
        e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)
        shs = [struct.unpack_from("<10I", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
        shstr = data[shs[e_shstrndx][4]:shs[e_shstrndx][4] + shs[e_shstrndx][5]]
        def sname(off):
            end = shstr.find(b"\x00", off)
            return shstr[off:end].decode("ascii", errors="replace")
        sec_info = {}
        relocs = []
        for s in shs:
            name = sname(s[0])
            sh_type, sh_flags, sh_addr, sh_off, sh_size = s[1], s[2], s[3], s[4], s[5]
            sec_info[name] = (sh_type, sh_flags, sh_addr, sh_off, sh_size)
            if sh_type == 9 and name in (".rel.text", ".rel.rodata", ".rel.data"):  # SHT_REL
                for off in range(0, sh_size, 8):
                    r_offset, r_info = struct.unpack_from("<II", data, sh_off + off)
                    r_type = r_info & 0xFF
                    if r_type == 1:      # R_386_32 -> IMAGE_REL_BASED_HIGHLOW (3)
                        relocs.append((r_offset, 3))
                    elif r_type in (2,): # R_386_PC32 -> PC-relative, no PE reloc needed
                        pass
                    else:
                        raise ValueError(f"Unsupported IA32 reloc type {r_type} in {name}")
            elif sh_type == 4:
                raise ValueError(f"Unexpected SHT_RELA {name} in ELF32")
        return 32, e_entry, sec_info, relocs
    elif ei_class == 2:
        # ELF64
        e_entry, e_phoff, e_shoff = struct.unpack_from("<QQQ", data, 24)
        e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 58)
        shs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
        shstr = data[shs[e_shstrndx][4]:shs[e_shstrndx][4] + shs[e_shstrndx][5]]
        def sname(off):
            end = shstr.find(b"\x00", off)
            return shstr[off:end].decode("ascii", errors="replace")
        sec_info = {}
        relocs = []
        for s in shs:
            name = sname(s[0])
            sh_type, sh_flags, sh_addr, sh_off, sh_size = s[1], s[2], s[3], s[4], s[5]
            sec_info[name] = (sh_type, sh_flags, sh_addr, sh_off, sh_size)
            if sh_type == 4 and name in (".rela.text", ".rela.rodata", ".rela.data"):  # SHT_RELA
                for off in range(0, sh_size, 24):
                    r_offset, r_info, _r_addend = struct.unpack_from("<QQq", data, sh_off + off)
                    r_type = r_info & 0xFFFFFFFF
                    if r_type == 1:          # R_X86_64_64 -> IMAGE_REL_BASED_DIR64 (10)
                        relocs.append((r_offset, 10))
                    elif r_type in (2, 4, 24): # PC32 / PLT32 / PC64 -> relative, no PE reloc
                        pass
                    elif r_type in (10, 11): # R_X86_64_32 / 32S -> cannot relocate > 4GB!
                        raise ValueError(f"Non-PIC reloc type {r_type} at 0x{r_offset:x} in {name}")
                    else:
                        raise ValueError(f"Unsupported x64 reloc type {r_type} in {name}")
        return 64, e_entry, sec_info, relocs
    else:
        raise ValueError("Unknown ELF class")

def build_pe_relocs(relocs):
    if not relocs:
        # UEFI accepts empty/single-dummy reloc block cleanly
        return struct.pack("<IIHH", 0, 12, 0, 0)
    pages = defaultdict(list)
    for vaddr, pe_type in relocs:
        rva = vaddr - IMAGE_BASE
        page_rva = rva & ~0xFFF
        off = rva & 0xFFF
        pages[page_rva].append((pe_type << 12) | off)
    out = bytearray()
    for page_rva in sorted(pages):
        entries = pages[page_rva]
        if len(entries) & 1:
            entries.append(0)  # IMAGE_REL_BASED_ABSOLUTE padding for 32-bit block alignment
        block_size = 8 + len(entries) * 2
        out += struct.pack("<II", page_rva, block_size)
        for e in entries:
            out += struct.pack("<H", e)
    return bytes(out)

def main():
    if len(sys.argv) != 3:
        print("Usage: mkefi.py <input.elf> <output.efi>", file=sys.stderr)
        sys.exit(1)

    elf_data = open(sys.argv[1], "rb").read()
    bits, e_entry, sec_info, relocs = parse_elf(elf_data)

    # Build contiguous flat image from VMA 0x00401000..end
    load_secs = [sec_info[n] for n in (".text", ".rodata", ".data", ".bss") if n in sec_info and sec_info[n][4] > 0]
    min_va = min(s[2] for s in load_secs)
    max_va = max(s[2] + s[4] for s in load_secs)
    assert min_va == IMAGE_BASE + 0x1000, f"Unexpected start VMA 0x{min_va:x}"

    raw_size_no_bss = max((s[2] + s[4] for n, s in sec_info.items() if n in (".text", ".rodata", ".data") and s[4] > 0), default=min_va) - min_va
    virt_size = max_va - min_va
    prog_buf = bytearray(align_up(raw_size_no_bss, FILE_ALIGN))
    for n in (".text", ".rodata", ".data"):
        if n in sec_info and sec_info[n][4] > 0:
            _, _, vaddr, foff, sz = sec_info[n]
            dst_off = vaddr - min_va
            prog_buf[dst_off:dst_off + sz] = elf_data[foff:foff + sz]

    reloc_raw = build_pe_relocs(relocs)
    reloc_padded = reloc_raw.ljust(align_up(len(reloc_raw), FILE_ALIGN), b"\x00")

    code_rva = 0x1000
    code_vsize = align_up(virt_size, SEC_ALIGN)
    reloc_rva = code_rva + code_vsize
    reloc_vsize = len(reloc_raw)
    size_of_image = reloc_rva + align_up(reloc_vsize, SEC_ALIGN)

    dos_stub_size = 0x80
    nt_off = dos_stub_size
    opt_size = 224 if bits == 32 else 240
    num_secs = 2  # .text/.data combined RWX/RX? Wait: UEFI likes separate or RWX .efi + .reloc
    sec_hdrs_size = num_secs * 40
    size_of_headers = align_up(nt_off + 24 + opt_size + sec_hdrs_size, FILE_ALIGN)

    code_raw_ptr = size_of_headers
    code_raw_sz  = len(prog_buf)
    reloc_raw_ptr = code_raw_ptr + code_raw_sz
    reloc_raw_sz  = len(reloc_padded)

    img = bytearray(size_of_headers + code_raw_sz + reloc_raw_sz)
    # DOS MZ Header
    struct.pack_into("<H", img, 0x00, 0x5A4D)
    struct.pack_into("<I", img, 0x3C, nt_off)

    # PE\0\0 Signature + COFF File Header (20 bytes)
    img[nt_off:nt_off + 4] = b"PE\x00\x00"
    coff = nt_off + 4
    machine = 0x014C if bits == 32 else 0x8664
    chars = 0x0102 if bits == 32 else 0x0022  # EXECUTABLE_IMAGE | (32BIT_MACHINE / LARGE_ADDRESS_AWARE)
    struct.pack_into("<HHIIIHH", img, coff, machine, num_secs, 0, 0, 0, opt_size, chars)

    # Optional Header
    opt = coff + 20
    entry_rva = e_entry - IMAGE_BASE
    if bits == 32:
        struct.pack_into("<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII", img, opt,
                         0x010B, 14, 0,
                         code_raw_sz, 0, 0,
                         entry_rva, code_rva, code_rva,
                         IMAGE_BASE, SEC_ALIGN, FILE_ALIGN,
                         0, 0, 0, 0, 0, 0, 0,
                         size_of_image, size_of_headers, 0,
                         10, 0,  # Subsystem = EFI_APPLICATION (10)
                         0, 0, 0, 0, 0, 16)
        dd_off = opt + 96
    else:
        struct.pack_into("<HBBIIIIIQIIHHHHHHIIIIHHQQQQII", img, opt,
                         0x020B, 14, 0,
                         code_raw_sz, 0, 0,
                         entry_rva, code_rva,
                         IMAGE_BASE, SEC_ALIGN, FILE_ALIGN,
                         0, 0, 0, 0, 0, 0, 0,
                         size_of_image, size_of_headers, 0,
                         10, 0,  # Subsystem = EFI_APPLICATION (10)
                         0, 0, 0, 0, 0, 16)
        dd_off = opt + 112

    # DataDirectory[5] = Base Relocation Table
    struct.pack_into("<II", img, dd_off + 5 * 8, reloc_rva, reloc_vsize)

    # Section Headers
    sh = opt + opt_size
    # Section 0: .aether (combined code+rodata+data+bss, RWE)
    struct.pack_into("<8sIIIIIIHHI", img, sh,
                     b".aether\x00", virt_size, code_rva, code_raw_sz, code_raw_ptr,
                     0, 0, 0, 0, 0xE0000060)  # CODE|INITIALIZED_DATA|MEM_EXECUTE|MEM_READ|MEM_WRITE
    # Section 1: .reloc
    struct.pack_into("<8sIIIIIIHHI", img, sh + 40,
                     b".reloc\x00\x00", reloc_vsize, reloc_rva, reloc_raw_sz, reloc_raw_ptr,
                     0, 0, 0, 0, 0x42000040)  # INITIALIZED_DATA|MEM_DISCARDABLE|MEM_READ

    img[code_raw_ptr:code_raw_ptr + code_raw_sz] = prog_buf
    img[reloc_raw_ptr:reloc_raw_ptr + reloc_raw_sz] = reloc_padded

    with open(sys.argv[2], "wb") as f:
        f.write(img)
    print(f"Generated {sys.argv[2]} ({bits}-bit UEFI PE{'32+' if bits == 64 else '32'}, {len(img)} B, {len(relocs)} relocs)")

if __name__ == "__main__":
    main()
