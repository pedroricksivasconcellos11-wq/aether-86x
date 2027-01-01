/*
 * Aether-x86 OS - ELF32 i386 Executable Loader Implementation (Phase 1 Rewrite)
 */
#include "elf_loader.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"

static void set_err(elf32_info_t *out, const char *msg) {
    out->valid = false;
    k_strncpy(out->error, msg, sizeof(out->error) - 1U);
    out->error[sizeof(out->error) - 1U] = '\0';
}

bool elf32_inspect_mem(const void *buf, uint32_t len, elf32_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!buf || len < sizeof(elf32_ehdr_t)) {
        set_err(out, "Arquivo menor que cabecalho ELF32.");
        return false;
    }

    const elf32_ehdr_t *eh = (const elf32_ehdr_t *)buf;
    if (eh->e_ident[0] != ELF_MAGIC0 || eh->e_ident[1] != ELF_MAGIC1 ||
        eh->e_ident[2] != ELF_MAGIC2 || eh->e_ident[3] != ELF_MAGIC3) {
        set_err(out, "Assinatura ELF invalida.");
        return false;
    }
    if (eh->e_ident[4] != ELFCLASS32 || eh->e_ident[5] != ELFDATA2LSB) {
        set_err(out, "Apenas ELF32 little-endian eh suportado.");
        return false;
    }
    if (eh->e_machine != EM_386) {
        set_err(out, "Arquitetura nao eh x86 i386 (EM_386).");
        return false;
    }
    if (eh->e_type != ET_EXEC && eh->e_type != ET_DYN) {
        set_err(out, "Tipo ELF nao executavel.");
        return false;
    }
    if (eh->e_phentsize < sizeof(elf32_phdr_t) || eh->e_phnum == 0U) {
        set_err(out, "Sem program headers validos.");
        return false;
    }
    uint32_t ph_end = eh->e_phoff + (uint32_t)eh->e_phnum * (uint32_t)eh->e_phentsize;
    if (ph_end < eh->e_phoff || ph_end > len) {
        set_err(out, "Program headers fora do limite do arquivo.");
        return false;
    }

    out->type = eh->e_type;
    out->machine = eh->e_machine;
    out->entry_vaddr = eh->e_entry;
    out->min_vaddr = 0xFFFFFFFFU;
    out->max_vaddr = 0U;

    const uint8_t *base = (const uint8_t *)buf;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        const elf32_phdr_t *ph = (const elf32_phdr_t *)(base + eh->e_phoff +
                                  (uint32_t)i * (uint32_t)eh->e_phentsize);
        if (ph->p_type == PT_INTERP) {
            out->needs_interp = true;
        } else if (ph->p_type == PT_DYNAMIC) {
            out->has_dynamic = true;
        } else if (ph->p_type == PT_LOAD) {
            if (ph->p_memsz == 0U) continue;
            if (ph->p_filesz > ph->p_memsz) {
                set_err(out, "Segmento PT_LOAD com filesz > memsz.");
                return false;
            }
            if (ph->p_offset + ph->p_filesz < ph->p_offset ||
                ph->p_offset + ph->p_filesz > len) {
                set_err(out, "Segmento PT_LOAD truncado no arquivo.");
                return false;
            }
            uint32_t seg_end = ph->p_vaddr + ph->p_memsz;
            if (seg_end < ph->p_vaddr) {
                set_err(out, "Overflow de endereco virtual em PT_LOAD.");
                return false;
            }
            if (ph->p_vaddr < out->min_vaddr) out->min_vaddr = ph->p_vaddr;
            if (seg_end > out->max_vaddr) out->max_vaddr = seg_end;
            out->load_segs++;
        }
    }

    if (out->load_segs == 0U || out->max_vaddr <= out->min_vaddr) {
        set_err(out, "Nenhum segmento PT_LOAD carregavel.");
        return false;
    }

    out->total_memsz = out->max_vaddr - out->min_vaddr;
    out->valid = true;
    k_strcpy(out->error, "OK");
    return true;
}

bool elf32_inspect_file(const char *fat32_path, elf32_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!fat32_path || !fat32_path[0]) {
        set_err(out, "Caminho invalido.");
        return false;
    }
    if (!fat32_is_mounted()) {
        set_err(out, "FAT32 nao montado.");
        return false;
    }
    fat32_entry_t st;
    if (!fat32_stat(fat32_path, &st) || st.is_dir) {
        set_err(out, "Arquivo nao encontrado no FAT32.");
        return false;
    }
    uint32_t max_read = st.size > (1024U * 1024U) ? (1024U * 1024U) : st.size;
    if (max_read < sizeof(elf32_ehdr_t)) {
        set_err(out, "Arquivo muito pequeno para ELF32.");
        return false;
    }
    uint8_t *buf = (uint8_t *)kmalloc(max_read);
    if (!buf) {
        set_err(out, "Sem RAM no heap para inspecionar ELF32.");
        return false;
    }
    uint32_t got = 0;
    bool ok = fat32_read_file(fat32_path, buf, max_read, &got);
    if (ok) ok = elf32_inspect_mem(buf, got, out);
    else set_err(out, "Falha ao ler arquivo do FAT32.");
    kfree(buf);
    return ok;
}

bool elf32_load_to_heap(const void *buf, uint32_t len, elf32_info_t *out,
                        void **out_image_base, uint32_t *out_entry_offset) {
    if (!out_image_base || !out_entry_offset) return false;
    *out_image_base = NULL;
    *out_entry_offset = 0;

    if (!elf32_inspect_mem(buf, len, out)) return false;
    if (out->total_memsz > 32U * 1024U * 1024U) {
        set_err(out, "Imagem ELF32 excede limite de 32 MB.");
        return false;
    }

    uint8_t *img = (uint8_t *)kzalloc(out->total_memsz);
    if (!img) {
        set_err(out, "Heap insuficiente para carregar segmentos PT_LOAD.");
        return false;
    }

    const elf32_ehdr_t *eh = (const elf32_ehdr_t *)buf;
    const uint8_t *base = (const uint8_t *)buf;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        const elf32_phdr_t *ph = (const elf32_phdr_t *)(base + eh->e_phoff +
                                  (uint32_t)i * (uint32_t)eh->e_phentsize);
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0U) continue;
        uint32_t rel = ph->p_vaddr - out->min_vaddr;
        if (ph->p_filesz > 0U) {
            memcpy(img + rel, base + ph->p_offset, ph->p_filesz);
        }
        /* .bss tail (p_memsz - p_filesz) is already zeroed by kzalloc */
    }

    *out_image_base = img;
    *out_entry_offset = (out->entry_vaddr >= out->min_vaddr)
                        ? (out->entry_vaddr - out->min_vaddr) : 0U;
    return true;
}

static void set_err64(elf64_info_t *out, const char *msg) {
    out->valid = false;
    k_strncpy(out->error, msg, sizeof(out->error) - 1U);
    out->error[sizeof(out->error) - 1U] = '\0';
}

bool elf64_inspect_mem(const void *buf, uint32_t len, elf64_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!buf || len < sizeof(elf64_ehdr_t)) {
        set_err64(out, "Arquivo menor que cabecalho ELF64.");
        return false;
    }

    const elf64_ehdr_t *eh = (const elf64_ehdr_t *)buf;
    if (eh->e_ident[0] != ELF_MAGIC0 || eh->e_ident[1] != ELF_MAGIC1 ||
        eh->e_ident[2] != ELF_MAGIC2 || eh->e_ident[3] != ELF_MAGIC3) {
        set_err64(out, "Assinatura ELF invalida.");
        return false;
    }
    if (eh->e_ident[4] != ELFCLASS64 || eh->e_ident[5] != ELFDATA2LSB) {
        set_err64(out, "Apenas ELF64 little-endian eh suportado aqui.");
        return false;
    }
    if (eh->e_type != ET_EXEC && eh->e_type != ET_DYN) {
        set_err64(out, "Tipo ELF64 nao executavel.");
        return false;
    }
    if (eh->e_phentsize < sizeof(elf64_phdr_t) || eh->e_phnum == 0U) {
        set_err64(out, "Sem program headers ELF64 validos.");
        return false;
    }
    if ((uint32_t)(eh->e_phoff >> 32) != 0U) {
        set_err64(out, "Offset phoff ELF64 fora do alcance 32-bit.");
        return false;
    }
    uint32_t phoff = (uint32_t)eh->e_phoff;
    uint32_t ph_end = phoff + (uint32_t)eh->e_phnum * (uint32_t)eh->e_phentsize;
    if (ph_end < phoff || ph_end > len) {
        set_err64(out, "Program headers ELF64 fora do arquivo.");
        return false;
    }

    out->type     = eh->e_type;
    out->machine  = eh->e_machine;
    out->entry_lo = (uint32_t)(eh->e_entry & 0xFFFFFFFFULL);
    out->entry_hi = (uint32_t)(eh->e_entry >> 32);
    out->min_vaddr_lo = 0xFFFFFFFFU;
    out->min_vaddr_hi = 0xFFFFFFFFU;

    const uint8_t *base = (const uint8_t *)buf;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        const elf64_phdr_t *ph = (const elf64_phdr_t *)(base + phoff +
                                  (uint32_t)i * (uint32_t)eh->e_phentsize);
        if (ph->p_type == PT_INTERP) {
            out->needs_interp = true;
        } else if (ph->p_type == PT_DYNAMIC) {
            out->has_dynamic = true;
        } else if (ph->p_type == PT_LOAD) {
            if (ph->p_memsz == 0ULL) continue;
            if (ph->p_filesz > ph->p_memsz) {
                set_err64(out, "PT_LOAD ELF64 com filesz > memsz.");
                return false;
            }
            uint64_t end_v = ph->p_vaddr + ph->p_memsz;
            if (end_v < ph->p_vaddr) {
                set_err64(out, "Overflow em PT_LOAD ELF64.");
                return false;
            }
            uint64_t min_v = ((uint64_t)out->min_vaddr_hi << 32) | out->min_vaddr_lo;
            uint64_t max_v = ((uint64_t)out->max_vaddr_hi << 32) | out->max_vaddr_lo;
            if (ph->p_vaddr < min_v) {
                out->min_vaddr_lo = (uint32_t)(ph->p_vaddr & 0xFFFFFFFFULL);
                out->min_vaddr_hi = (uint32_t)(ph->p_vaddr >> 32);
            }
            if (end_v > max_v) {
                out->max_vaddr_lo = (uint32_t)(end_v & 0xFFFFFFFFULL);
                out->max_vaddr_hi = (uint32_t)(end_v >> 32);
            }
            out->load_segs++;
        }
    }

    if (out->load_segs == 0U) {
        set_err64(out, "Nenhum segmento PT_LOAD ELF64.");
        return false;
    }

    uint64_t min_v = ((uint64_t)out->min_vaddr_hi << 32) | out->min_vaddr_lo;
    uint64_t max_v = ((uint64_t)out->max_vaddr_hi << 32) | out->max_vaddr_lo;
    if (max_v > min_v) {
        out->total_memsz_lo = (uint32_t)((max_v - min_v) & 0xFFFFFFFFULL);
    }
    out->valid = true;
    k_strcpy(out->error, "OK");
    return true;
}

bool elf64_inspect_file(const char *fat32_path, elf64_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!fat32_path || !fat32_path[0]) {
        set_err64(out, "Caminho invalido.");
        return false;
    }
    if (!fat32_is_mounted()) {
        set_err64(out, "FAT32 nao montado.");
        return false;
    }
    fat32_entry_t st;
    if (!fat32_stat(fat32_path, &st) || st.is_dir) {
        set_err64(out, "Arquivo nao encontrado no FAT32.");
        return false;
    }
    uint32_t max_read = st.size > (1024U * 1024U) ? (1024U * 1024U) : st.size;
    if (max_read < sizeof(elf64_ehdr_t)) {
        set_err64(out, "Arquivo muito pequeno para ELF64.");
        return false;
    }
    uint8_t *buf = (uint8_t *)kmalloc(max_read);
    if (!buf) {
        set_err64(out, "Sem RAM no heap para inspecionar ELF64.");
        return false;
    }
    uint32_t got = 0;
    bool ok = fat32_read_file(fat32_path, buf, max_read, &got);
    if (ok) ok = elf64_inspect_mem(buf, got, out);
    else set_err64(out, "Falha ao ler arquivo do FAT32.");
    kfree(buf);
    return ok;
}
