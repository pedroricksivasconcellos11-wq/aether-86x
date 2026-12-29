/*
 * Aether-x86 OS v2.0 - RAMFS Implementation (Pre-seeded docs & batch scripts)
 */
#include "ramfs.h"
#include "kheap.h"
#include "string.h"
#include "vga.h"
#include "timer.h"

static ramfs_file_t *g_files = NULL;

static void seed_file(const char *name, const char *text) {
    ramfs_write(name, text, (uint32_t)k_strlen(text), false);
}

void ramfs_init(void) {
    if (!g_files) {
        g_files = (ramfs_file_t *)kzalloc(sizeof(ramfs_file_t) * RAMFS_MAX_FILES);
        if (!g_files) return;
    } else {
        memset(g_files, 0, sizeof(ramfs_file_t) * RAMFS_MAX_FILES);
    }

    seed_file("README.TXT",
        "Bem-vindo ao Aether-x86 OS v2.6 (Desktop + USB Tether Edition)!\n"
        "Feito 100% em Assembly x86 e C puro, SEM bibliotecas externas.\n"
        "Projetado especialmente para o notebook Compaq Presario C700.\n\n"
        "Novidades v2.6:\n"
        "- Ancoragem USB do celular Android (RNDIS/CDC-ECM via EHCI 2.0)!\n"
        "- Desktop grafico completo (comando 'desktop' ou 'gui').\n"
        "- Apps: files, cal/clock, calc, monitor, browser, edit.\n"
        "- Jogos: snake, pong, mines, velha, paint, piano, matrix.\n"
        "- Auto-Update pela Internet ('update' / 'setota <url>').\n");

    seed_file("C700.TXT",
        "=== COMPAQ PRESARIO C700 HARDWARE ===\n"
        "Arquitetura: x86 32-bit Protected Mode (Boot Legacy BIOS)\n"
        "Chipset: Intel GM965/GL960 + ICH8M (EHCI USB 2.0)\n"
        "Rede Cabo: Realtek RTL8139 / RTL8101E / RTL8136 (suportado!)\n"
        "Rede USB: Android Ancoragem USB RNDIS & CDC-ECM (comando 'usb')\n"
        "Teclado: PS/2 ABNT2 Brasil (troque com 'keymap br' ou 'us')\n"
        "Audio: PC Speaker integrado (teste com 'piano' ou 'beep')\n");

    seed_file("REDE.TXT",
        "=== GUIA DE INTERNET (CABO RJ-45 OU ANCORAGEM USB) ===\n"
        "Opcao A (Celular USB): Plugue o USB, ative 'Ancoragem USB' no Android\n"
        "         e digite 'usb' (ou F5 -> C no Desktop).\n"
        "Opcao B (Cabo RJ-45): Plugue o cabo do roteador e digite 'dhcp'.\n"
        "Testes: ping 1.1.1.1 | http example.com | browser | ntp | update\n");

    seed_file("DEMO.SH",
        "sysinfo\n"
        "ifconfig\n"
        "ls\n"
        "calc (25*4)+12\n");

    seed_file("NOTAS.TXT",
        "Minhas anotacoes no Aether-x86 OS:\n"
        "Edite este arquivo com: edit NOTAS.TXT\n"
        "Salve com Ctrl+S e saia com Ctrl+Q.\n");
}

int ramfs_find(const char *name) {
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        if (g_files[i].used && k_strcasecmp(g_files[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

bool ramfs_write(const char *name, const void *data, uint32_t size, bool append) {
    if (!name || !name[0]) return false;
    int idx = ramfs_find(name);
    if (idx < 0) {
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            if (!g_files[i].used) { idx = i; break; }
        }
        if (idx < 0) return false;
        memset(&g_files[idx], 0, sizeof(ramfs_file_t));
        g_files[idx].used = true;
        k_strncpy(g_files[idx].name, name, RAMFS_MAX_NAME);
        g_files[idx].created_sec = timer_get_seconds();
    }

    ramfs_file_t *f = &g_files[idx];
    uint32_t offset = append ? f->size : 0;
    if (offset >= RAMFS_MAX_CONTENT - 1) return false;
    uint32_t avail = (RAMFS_MAX_CONTENT - 1) - offset;
    uint32_t copy_len = (size < avail) ? size : avail;
    if (copy_len > 0 && data) {
        memcpy(f->data + offset, data, copy_len);
    }
    f->size = offset + copy_len;
    f->data[f->size] = '\0';
    return true;
}

bool ramfs_delete(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) return false;
    g_files[idx].used = false;
    g_files[idx].size = 0;
    return true;
}

bool ramfs_copy(const char *src, const char *dst) {
    int idx = ramfs_find(src);
    if (idx < 0) return false;
    return ramfs_write(dst, g_files[idx].data, g_files[idx].size, false);
}

bool ramfs_rename(const char *src, const char *dst) {
    int idx = ramfs_find(src);
    if (idx < 0 || !dst || !dst[0]) return false;
    k_strncpy(g_files[idx].name, dst, RAMFS_MAX_NAME);
    return true;
}

const ramfs_file_t *ramfs_get(int idx) {
    if (idx < 0 || idx >= RAMFS_MAX_FILES || !g_files[idx].used) return NULL;
    return &g_files[idx];
}

void ramfs_list(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("NOME                      TAMANHO   HASH(FNV1a)\n", t->accent);
    int count = 0;
    uint32_t total = 0;
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        if (!g_files[i].used) continue;
        count++;
        total += g_files[i].size;
        vga_puts(g_files[i].name);
        int pad = 26 - (int)k_strlen(g_files[i].name);
        while (pad-- > 0) vga_putc(' ');
        vga_print_dec(g_files[i].size);
        vga_puts(" B     0x");
        vga_print_hex(k_fnv1a(g_files[i].data, g_files[i].size), 8);
        vga_putc('\n');
    }
    vga_puts("Total: "); vga_print_dec((uint32_t)count);
    vga_puts(" arquivos, "); vga_print_dec(total); vga_puts(" bytes.\n");
}

void ramfs_df(void) {
    const vga_theme_t *t = vga_get_theme();
    uint32_t used_files = 0, used_bytes = 0;
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        if (g_files[i].used) { used_files++; used_bytes += g_files[i].size; }
    }
    uint32_t cap = RAMFS_MAX_FILES * RAMFS_MAX_CONTENT;
    vga_puts_color("=== USO DO RAMFS ===\n", t->accent);
    vga_puts("Arquivos: "); vga_print_dec(used_files); vga_puts(" / "); vga_print_dec(RAMFS_MAX_FILES); vga_putc('\n');
    vga_puts("Bytes:    "); vga_print_dec(used_bytes); vga_puts(" / "); vga_print_dec(cap); vga_puts(" B\n");
}

void ramfs_cat(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        vga_puts_color("Arquivo nao encontrado.\n", vga_get_theme()->err);
        return;
    }
    for (uint32_t i = 0; i < g_files[idx].size; i++) {
        vga_putc((char)g_files[idx].data[i]);
    }
    if (g_files[idx].size > 0 && g_files[idx].data[g_files[idx].size - 1] != '\n') {
        vga_putc('\n');
    }
}

void ramfs_head(const char *name, int lines) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        vga_puts_color("Arquivo nao encontrado.\n", vga_get_theme()->err);
        return;
    }
    int cur = 0;
    for (uint32_t i = 0; i < g_files[idx].size && cur < lines; i++) {
        char c = (char)g_files[idx].data[i];
        vga_putc(c);
        if (c == '\n') cur++;
    }
    if (cur < lines) vga_putc('\n');
}

void ramfs_wc(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        vga_puts_color("Arquivo nao encontrado.\n", vga_get_theme()->err);
        return;
    }
    uint32_t lines = 0, words = 0;
    bool in_word = false;
    for (uint32_t i = 0; i < g_files[idx].size; i++) {
        char c = (char)g_files[idx].data[i];
        if (c == '\n') lines++;
        if (k_isspace(c)) in_word = false;
        else if (!in_word) { in_word = true; words++; }
    }
    vga_print_dec(lines); vga_puts(" linhas, ");
    vga_print_dec(words); vga_puts(" palavras, ");
    vga_print_dec(g_files[idx].size); vga_puts(" bytes\n");
}

void ramfs_grep(const char *pattern, const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        vga_puts_color("Arquivo nao encontrado.\n", vga_get_theme()->err);
        return;
    }
    char line[256];
    uint32_t i = 0, lno = 1;
    while (i < g_files[idx].size) {
        int li = 0;
        while (i < g_files[idx].size && g_files[idx].data[i] != '\n' && li < 254) {
            line[li++] = (char)g_files[idx].data[i++];
        }
        line[li] = '\0';
        if (i < g_files[idx].size && g_files[idx].data[i] == '\n') i++;
        if (k_strstr(line, pattern)) {
            vga_puts_color("[L", vga_get_theme()->accent);
            vga_print_dec(lno);
            vga_puts_color("] ", vga_get_theme()->accent);
            vga_puts(line);
            vga_putc('\n');
        }
        lno++;
    }
}

void ramfs_hexdump(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        vga_puts_color("Arquivo nao encontrado.\n", vga_get_theme()->err);
        return;
    }
    const uint8_t *d = g_files[idx].data;
    uint32_t sz = g_files[idx].size;
    if (sz > 256) sz = 256;
    for (uint32_t off = 0; off < sz; off += 16) {
        vga_print_hex(off, 4);
        vga_puts(": ");
        for (uint32_t j = 0; j < 16; j++) {
            if (off + j < sz) { vga_print_hex(d[off + j], 2); vga_putc(' '); }
            else vga_puts("   ");
        }
        vga_puts(" |");
        for (uint32_t j = 0; j < 16 && off + j < sz; j++) {
            char c = (char)d[off + j];
            vga_putc(k_isprint(c) ? c : '.');
        }
        vga_puts("|\n");
    }
}
