/*
 * Aether-x86 OS - Phase 6 PE32 (.EXE/.DLL) Inspector Implementation
 */
#include "pe_loader.h"
#include "fat32.h"
#include "kheap.h"
#include "libc_shim.h"
#include "string.h"

typedef struct __attribute__((packed)) {
    uint16_t e_magic;
    uint8_t  pad[58];
    uint32_t e_lfanew;
} mz_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint16_t machine;
    uint16_t num_sections;
    uint32_t time_stamp;
    uint32_t ptr_symtab;
    uint32_t num_syms;
    uint16_t opt_hdr_size;
    uint16_t characteristics;
} pe_coff_t;

typedef struct __attribute__((packed)) {
    char     name[8];
    uint32_t virt_size;
    uint32_t virt_addr;
    uint32_t raw_size;
    uint32_t raw_ptr;
    uint32_t reloc_ptr;
    uint32_t line_ptr;
    uint16_t num_relocs;
    uint16_t num_lines;
    uint32_t chars;
} pe_sec_t;

typedef struct __attribute__((packed)) {
    uint32_t orig_first_thunk;
    uint32_t time_stamp;
    uint32_t forwarder;
    uint32_t name_rva;
    uint32_t first_thunk;
} pe_imp_desc_t;

static void set_err(pe32_info_t *out, const char *msg) {
    out->valid = false;
    k_strncpy(out->error, msg, sizeof(out->error) - 1U);
    out->error[sizeof(out->error) - 1U] = '\0';
}

static uint32_t rva_to_raw(uint32_t rva, const pe_sec_t *secs, uint16_t nsec) {
    for (uint16_t i = 0; i < nsec; i++) {
        uint32_t span = secs[i].virt_size > secs[i].raw_size ? secs[i].virt_size : secs[i].raw_size;
        if (rva >= secs[i].virt_addr && rva < secs[i].virt_addr + span) {
            return secs[i].raw_ptr + (rva - secs[i].virt_addr);
        }
    }
    return 0U;
}

static void classify_dll(pe32_info_t *out, const char *name) {
    if (aether_strcasecmp(name, "KERNEL32.DLL") == 0 ||
        aether_strcasecmp(name, "USER32.DLL") == 0 ||
        aether_strcasecmp(name, "GDI32.DLL") == 0 ||
        aether_strcasecmp(name, "ADVAPI32.DLL") == 0 ||
        aether_strcasecmp(name, "SHELL32.DLL") == 0) {
        out->needs_win32 = true;
    }
    if (aether_strcasecmp(name, "D3D8.DLL") == 0 ||
        aether_strcasecmp(name, "D3D9.DLL") == 0 ||
        aether_strcasecmp(name, "DDRAW.DLL") == 0) {
        out->needs_d3d = true;
    }
    if (aether_strcasecmp(name, "OPENGL32.DLL") == 0 ||
        aether_strcasecmp(name, "GLU32.DLL") == 0) {
        out->needs_opengl = true;
    }
    if (aether_strcasecmp(name, "DSOUND.DLL") == 0 ||
        aether_strcasecmp(name, "WINMM.DLL") == 0) {
        out->needs_dsound = true;
    }
    if (aether_strcasecmp(name, "WS2_32.DLL") == 0 ||
        aether_strcasecmp(name, "WSOCK32.DLL") == 0) {
        out->needs_network = true;
    }
}

bool pe32_inspect_mem(const void *buf, uint32_t len, pe32_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!buf || len < sizeof(mz_hdr_t)) {
        set_err(out, "Arquivo muito pequeno para cabecalho MZ.");
        return false;
    }

    const uint8_t *b = (const uint8_t *)buf;
    const mz_hdr_t *mz = (const mz_hdr_t *)b;
    if (mz->e_magic != 0x5A4DU) {
        set_err(out, "Assinatura DOS MZ ausente.");
        return false;
    }
    if (mz->e_lfanew == 0U || mz->e_lfanew + sizeof(pe_coff_t) > len) {
        set_err(out, "Executavel DOS antigo (sem cabecalho PE32).");
        return false;
    }

    const pe_coff_t *coff = (const pe_coff_t *)(b + mz->e_lfanew);
    if (coff->signature != 0x00004550U) {
        set_err(out, "Assinatura PE\\0\\0 invalida.");
        return false;
    }

    out->machine = coff->machine;
    out->num_sections = coff->num_sections;

    uint32_t opt_off = mz->e_lfanew + sizeof(pe_coff_t);
    if (opt_off + coff->opt_hdr_size > len || coff->opt_hdr_size < 96U) {
        set_err(out, "Optional Header PE truncado.");
        return false;
    }

    const uint8_t *opt = b + opt_off;
    uint16_t magic = *(const uint16_t *)(opt + 0);
    if (magic == 0x010BU) {
        /* PE32 */
        out->entry_rva  = *(const uint32_t *)(opt + 16);
        out->image_base = *(const uint32_t *)(opt + 28);
        out->image_size = *(const uint32_t *)(opt + 56);
        out->subsystem  = *(const uint16_t *)(opt + 68);
        uint32_t num_dirs = *(const uint32_t *)(opt + 92);
        uint32_t sec_off = opt_off + coff->opt_hdr_size;
        if (num_dirs >= 2U && sec_off + (uint32_t)coff->num_sections * sizeof(pe_sec_t) <= len) {
            uint32_t imp_rva = *(const uint32_t *)(opt + 96 + 8);
            if (imp_rva > 0U) {
                const pe_sec_t *secs = (const pe_sec_t *)(b + sec_off);
                uint32_t imp_raw = rva_to_raw(imp_rva, secs, coff->num_sections);
                for (int i = 0; i < PE_MAX_DLLS && imp_raw > 0U && imp_raw + sizeof(pe_imp_desc_t) <= len; i++) {
                    const pe_imp_desc_t *imp = (const pe_imp_desc_t *)(b + imp_raw);
                    if (imp->name_rva == 0U) break;
                    uint32_t name_raw = rva_to_raw(imp->name_rva, secs, coff->num_sections);
                    if (name_raw > 0U && name_raw < len) {
                        const char *dn = (const char *)(b + name_raw);
                        int k = 0;
                        while (name_raw + (uint32_t)k < len && dn[k] && k < 23) {
                            out->dlls[out->dll_count][k] = dn[k];
                            k++;
                        }
                        out->dlls[out->dll_count][k] = '\0';
                        classify_dll(out, out->dlls[out->dll_count]);
                        out->dll_count++;
                    }
                    imp_raw += sizeof(pe_imp_desc_t);
                }
            }
        }
    } else {
        set_err(out, "Apenas PE32 (32-bit) detalhado e suportado.");
        return false;
    }

    out->valid = true;
    k_strcpy(out->error, "OK");
    return true;
}

bool pe32_inspect_file(const char *fat32_path, pe32_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!fat32_path || !fat32_path[0] || !fat32_is_mounted()) {
        set_err(out, "Caminho invalido ou FAT32 desmontado.");
        return false;
    }
    fat32_entry_t st;
    if (!fat32_stat(fat32_path, &st) || st.is_dir) {
        set_err(out, "Arquivo nao encontrado no FAT32.");
        return false;
    }
    uint32_t max_read = st.size > (1024U * 1024U) ? (1024U * 1024U) : st.size;
    uint8_t *buf = (uint8_t *)kmalloc(max_read);
    if (!buf) {
        set_err(out, "Heap insuficiente para ler PE32.");
        return false;
    }
    uint32_t got = 0U;
    bool ok = fat32_read_file(fat32_path, buf, max_read, &got);
    if (ok) ok = pe32_inspect_mem(buf, got, out);
    else set_err(out, "Falha ao ler arquivo do FAT32.");
    kfree(buf);
    return ok;
}
