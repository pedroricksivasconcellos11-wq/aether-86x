/*
 * Aether-x86 OS - ELF32 i386 Executable Loader (Phase 1 Rewrite)
 * Parses, validates, and loads standard ELF32 (ET_EXEC / EM_386) binaries
 * directly from FAT32 or RAM buffers, preparing for real C/game runtimes.
 */
#ifndef AETHER_ELF_LOADER_H
#define AETHER_ELF_LOADER_H

#include "types.h"

#define ELF_MAGIC0      0x7FU
#define ELF_MAGIC1      'E'
#define ELF_MAGIC2      'L'
#define ELF_MAGIC3      'F'
#define ELFCLASS32      1U
#define ELFCLASS64      2U
#define ELFDATA2LSB     1U
#define ET_EXEC         2U
#define ET_DYN          3U
#define EM_386          3U
#define EM_X86_64       62U
#define EM_AARCH64      183U
#define PT_LOAD         1U
#define PT_DYNAMIC      2U
#define PT_INTERP       3U

#define PF_X            0x1U
#define PF_W            0x2U
#define PF_R            0x4U

typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} elf32_ehdr_t;

typedef struct __attribute__((packed)) {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
} elf32_phdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} elf64_ehdr_t;

typedef struct __attribute__((packed)) {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} elf64_phdr_t;

typedef struct {
    bool     valid;
    uint16_t type;
    uint16_t machine;
    uint32_t entry_vaddr;
    uint32_t load_segs;
    uint32_t total_memsz;
    uint32_t min_vaddr;
    uint32_t max_vaddr;
    bool     needs_interp;
    bool     has_dynamic;
    char     error[64];
} elf32_info_t;

typedef struct {
    bool     valid;
    uint16_t type;
    uint16_t machine;
    uint32_t entry_lo;
    uint32_t entry_hi;
    uint32_t load_segs;
    uint32_t total_memsz_lo;
    uint32_t min_vaddr_lo;
    uint32_t min_vaddr_hi;
    uint32_t max_vaddr_lo;
    uint32_t max_vaddr_hi;
    bool     needs_interp;
    bool     has_dynamic;
    char     error[64];
} elf64_info_t;

bool elf32_inspect_mem(const void *buf, uint32_t len, elf32_info_t *out);
bool elf32_inspect_file(const char *fat32_path, elf32_info_t *out);
bool elf32_load_to_heap(const void *buf, uint32_t len, elf32_info_t *out,
                        void **out_image_base, uint32_t *out_entry_offset);

bool elf64_inspect_mem(const void *buf, uint32_t len, elf64_info_t *out);
bool elf64_inspect_file(const char *fat32_path, elf64_info_t *out);

#endif
