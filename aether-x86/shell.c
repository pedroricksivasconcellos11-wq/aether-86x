/*
 * Aether-x86 OS v2.0 - Full Interactive Bare-Metal Shell
 * History (Up/Down), Tab Autocomplete, Live Status Bar, 50+ Commands.
 */
#include "shell.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "cpu.h"
#include "pci.h"
#include "power.h"
#include "net.h"
#include "tls.h"
#include "usb_net.h"
#include "ramfs.h"
#include "disk.h"
#include "fat32.h"
#include "kheap.h"
#include "editor.h"
#include "apps.h"
#include "updater.h"
#include "desktop.h"
#include "gfx.h"
#include "ata.h"
#include "c700_drv.h"
#include "wifi_wpa2.h"
#include "wifi_pci.h"
#include "aex_loader.h"
#include "elf_loader.h"
#include "libc_shim.h"
#include "libm_fpu.h"
#include "posix_fs.h"
#include "dyn_sym.h"
#include "sdl_lite.h"
#include "syscall.h"
#include "pe_loader.h"
#include "gpu_probe.h"
#include "string.h"

#define HIST_MAX 12
#define LINE_MAX 120

static char g_hist[HIST_MAX][LINE_MAX];
static int  g_hist_count = 0;
static bool g_exit_to_desktop = false;

static const char *g_cmd_list[] = {
    "help", "desktop", "gui", "sysinfo", "neofetch", "cpu", "mem", "lspci", "wifi", "date", "uptime",
    "bench", "ps", "top", "monitor", "sleep", "theme", "keymap", "clear", "history", "echo",
    "reboot", "shutdown", "version", "beep", "update", "setota", "autoupdate",
    "dhcp", "usb", "usblist", "ifconfig", "setip", "ping", "nslookup", "dnscache", "http", "browser", "curl", "tcp",
    "ntp", "arp", "route", "netstat", "tlsverify",
    "ls", "files", "cat", "write", "touch", "rm", "cp", "mv", "head", "wc", "grep",
    "hexdump", "df", "edit", "run",
    "disks", "mount", "unlockhdd", "pwd", "cd", "mkdir", "rmdir", "aex", "elf", "runelf", "pe", "gpu", "wifipci", "fpu", "runtime", "selftest", "syms", "syscalls", "int80test",
    "calc", "cal", "clock", "base", "hash", "memhex", "snake", "pong", "mines", "velha", "matrix", "paint", "piano",
    NULL
};

static void update_top_bar(void) {
    char left[64];
    char right[32];
    const net_config_t *nc = net_get_config();

    k_strcpy(left, " Aether-x86 v" AETHER_VERSION_STR " [C700] | ");
    if (!nc->nic_present) {
        k_strcat(left, "Sem NIC");
    } else if (nc->ip != 0) {
        char ipb[20];
        k_format_ip(nc->ip, ipb);
        k_strcat(left, ipb);
    } else if (net_link_up()) {
        k_strcat(left, "Link UP (use dhcp)");
    } else {
        k_strcat(left, "Cabo OFF");
    }

    rtc_time_t rt;
    rtc_read(&rt);
    char tb[12];
    rtc_format_time(&rt, tb);
    k_strcpy(right, tb);
    k_strcat(right, " | Up ");
    char up[12];
    k_utoa(timer_get_seconds(), up, 10);
    k_strcat(right, up);
    k_strcat(right, "s");

    vga_update_statusbar(left, right);
}

static void print_sysinfo(void) {
    const vga_theme_t *t = vga_get_theme();
    const cpu_info_t *ci = cpu_get_info();
    const net_config_t *nc = net_get_config();
    rtc_time_t rt;
    rtc_read(&rt);
    char db[16], tb[16];
    rtc_format_date(&rt, db);
    rtc_format_time(&rt, tb);

    vga_puts_color("     ___       __  __             ", t->accent);
    vga_puts_color("Aether-x86 OS v" AETHER_VERSION_STR "\n", t->prompt);
    vga_puts_color("    /   | ___ / /_/ /_  ___  ____ ", t->accent);
    vga_puts("Compaq Presario C700 Edition\n");
    vga_puts_color("   / /| |/ _ \\ __/ __ \\/ _ \\/ ___/", t->accent);
    vga_puts("Kernel: 32-bit Pure C+ASM (Zero Libc)\n");
    vga_puts_color("  / ___ /  __/ /_/ / / /  __/ /   ", t->accent);
    vga_puts("CPU: "); vga_puts(ci->brand); vga_putc('\n');
    vga_puts_color(" /_/  |_\\___/\\__/_/ /_/\\___/_/    ", t->accent);
    vga_puts("RAM: "); vga_print_dec(ci->ram_usable_kb / 1024U); vga_puts(" MB (E820)\n");
    vga_puts("                                  ");
    vga_puts("Rede: "); vga_puts(nc->nic_name); vga_putc('\n');
    vga_puts("                                  ");
    vga_puts("IP: "); vga_print_ip(nc->ip);
    vga_puts(net_link_up() ? " [UP]\n" : " [DOWN]\n");
    vga_puts("                                  ");
    vga_puts("Data/Hora: "); vga_puts(db); vga_putc(' '); vga_puts(tb); vga_putc('\n');
    vga_puts("                                  ");
    vga_puts("Teclado: "); vga_puts(kbd_get_keymap());
    vga_puts(" | Tema: "); vga_puts(t->name); vga_putc('\n');
}

static void print_help(const char *topic) {
    const vga_theme_t *t = vga_get_theme();
    if (!topic || !topic[0]) {
        vga_puts_color("=== COMANDOS DO AETHER-x86 OS v" AETHER_VERSION_STR " ===\n", t->accent);
        vga_puts_color("DESKTOP:  ", t->prompt);
        vga_puts("desktop (ou gui), files, monitor, cal, clock, browser, update, setota\n");
        vga_puts_color("INTERNET: ", t->prompt);
        vga_puts("dhcp, usb, usblist, ifconfig, setip, ping, nslookup, http, curl, ntp, wifi\n");
        vga_puts_color("ARQUIVOS: ", t->prompt);
        vga_puts("ls, cat, edit, write, touch, rm, cp, mv, head, wc, grep, hexdump, df, run\n");
        vga_puts_color("SISTEMA:  ", t->prompt);
        vga_puts("sysinfo, cpu, mem, lspci, aex, date, uptime, bench, ps, top, theme, reboot\n");
        vga_puts_color("APPS/JOG: ", t->prompt);
        vga_puts("calc, base, hash, memhex, snake, pong, mines, velha, matrix, paint, piano\n");
        vga_puts("Dica: Digite 'desktop' para voltar a Area de Trabalho grafica!\n");
        return;
    }
    if (k_strcasecmp(topic, "net") == 0) {
        vga_puts_color("=== INTERNET & REDE (TCP/IP PURO) ===\n", t->accent);
        vga_puts("  dhcp               - Pede IP automatico (Cabo RJ-45 ou USB Tether)\n");
        vga_puts("  usb / usblist      - Conecta celular Android (Ancoragem USB) via EHCI\n");
        vga_puts("  ifconfig           - Mostra MAC, IP, link e placa de rede\n");
        vga_puts("  setip ip m gw dns  - Configura IP estatico manualmente\n");
        vga_puts("  ping <host> [n]    - Envia pacotes ICMP Echo e mede latencia\n");
        vga_puts("  nslookup <dominio> - Resolve dominio via DNS UDP:53\n");
        vga_puts("  dnscache           - Mostra cache DNS local com TTL\n");
        vga_puts("  http <url>         - Abre pagina web (redirect, chunked, gzip, TLS 1.2)\n");
        vga_puts("  curl <url>         - Mostra resposta HTTP/HTTPS bruta\n");
        vga_puts("  tlsverify [on|off] - Validacao X.509 CA + SAN/CN (padrao: ON)\n");
        vga_puts("  tcp <host> <porta> - Testa conexao TCP e le resposta\n");
        vga_puts("  ntp [servidor]     - Consulta hora exata pela Internet (UDP:123)\n");
        vga_puts("  arp / route / netstat / wifi\n");
    } else if (k_strcasecmp(topic, "fs") == 0) {
        vga_puts_color("=== DISCO REAL (FAT32) & RAMFS ===\n", t->accent);
        vga_puts("  disks / mount <n>  - Lista HDs ATA / monta FAT32\n");
        vga_puts("  unlockhdd <n>      - Pede confirmacao para gravar em HD interno\n");
        vga_puts("  pwd / cd / mkdir / rmdir - Navega e cria/remove pastas reais\n");
        vga_puts("  ls / df            - Lista pasta atual / espaco livre FAT32\n");
        vga_puts("  edit <arq>         - Editor em tela cheia (salva no FAT32)\n");
        vga_puts("  cat <arq> / head <arq> [n] / wc <arq> / hexdump <arq>\n");
        vga_puts("  write <arq> <txt>  - Grava arquivo real no disco\n");
        vga_puts("  touch / rm / cp / mv / run <arq>\n");
    } else {
        print_help(NULL);
    }
}

static void print_disks(void) {
    const vga_theme_t *t = vga_get_theme();
    int dc = disk_count();
    if (dc == 0) {
        vga_puts_color("Nenhum disco ATA/IDE detectado.\n", t->warn);
        return;
    }
    vga_puts_color("ID  DEV  TAM     TIPO              FAT32   ESCRITA\n", t->accent);
    for (int i = 0; i < dc; i++) {
        const disk_dev_t *d = disk_get(i);
        if (!d) continue;
        vga_print_dec((uint32_t)i); vga_puts("   ");
        vga_puts(d->name); vga_puts("  ");
        vga_print_dec(d->total_mb); vga_puts("MB   ");
        vga_puts(d->kind == DISK_KIND_AETHER_IMG ? "Aether Media      " : "HD Interno        ");
        vga_puts(d->has_fat32 ? "SIM     " : "NAO     ");
        if (disk_can_write(i)) vga_puts_color("LIBERADA", t->prompt);
        else                   vga_puts_color("BLOQUEADA", t->warn);
        vga_puts("  "); vga_puts(d->model); vga_putc('\n');
    }
}

static void fat32_print_ls(void) {
    const vga_theme_t *t = vga_get_theme();
    fat32_vol_info_t vi;
    fat32_get_vol_info(&vi);
    vga_puts_color("[FAT32 ", t->accent);
    vga_puts(vi.dev_name); vga_putc(':'); vga_puts(fat32_getcwd());
    vga_puts(vi.read_only ? " (RO)]\n" : " (R/W)]\n");

    fat32_entry_t *ents = (fat32_entry_t *)kmalloc(sizeof(fat32_entry_t) * 64U);
    if (!ents) return;
    int n = fat32_list(NULL, ents, 64);
    for (int i = 0; i < n; i++) {
        if (ents[i].is_dir) {
            vga_puts_color("<PASTA>   ", t->accent);
            vga_puts(ents[i].name); vga_putc('\n');
        } else {
            vga_print_dec(ents[i].size);
            vga_puts(" B     ");
            vga_puts(ents[i].name); vga_putc('\n');
        }
    }
    kfree(ents);
}

static void fat32_print_cat(const char *path, int max_lines, bool hex) {
    uint8_t *buf = (uint8_t *)kmalloc(16384U);
    if (!buf) return;
    uint32_t got = 0;
    if (!fat32_read_file(path, buf, 16383U, &got)) {
        vga_puts_color("Erro: ", vga_get_theme()->err);
        vga_puts(fat32_get_last_err()); vga_putc('\n');
        kfree(buf);
        return;
    }
    if (hex) {
        uint32_t lim = got < 256U ? got : 256U;
        for (uint32_t off = 0; off < lim; off += 16) {
            vga_print_hex(off, 4); vga_puts(": ");
            for (uint32_t j = 0; j < 16 && off + j < lim; j++) {
                vga_print_hex(buf[off + j], 2); vga_putc(' ');
            }
            vga_putc('\n');
        }
    } else if (max_lines > 0) {
        int lines = 0;
        for (uint32_t i = 0; i < got && lines < max_lines; i++) {
            vga_putc((char)buf[i]);
            if (buf[i] == '\n') lines++;
        }
    } else {
        for (uint32_t i = 0; i < got; i++) vga_putc((char)buf[i]);
        if (got > 0 && buf[got - 1] != '\n') vga_putc('\n');
    }
    kfree(buf);
}

static void print_ps(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("PID  SERVICO         RING   ESTADO      DETALHE\n", t->accent);
    vga_puts("1    kernel_core     0      ATIVO       IDT/PIC/PIT + Paginacao 4KB\n");
    vga_puts("2    vga_console     0      ATIVO       80x25 Text Mode\n");
    vga_puts("3    ps2_kbd_srv     0      ATIVO       IRQ1 ");
    vga_puts(kbd_get_keymap()); vga_putc('\n');
    vga_puts("4    pci_bus_srv     0      ATIVO       ");
    vga_print_dec((uint32_t)pci_get_count()); vga_puts(" dispositivos\n");
    vga_puts("5    net_tcpip_srv   0      ");
    if (net_get_config()->nic_present) {
        vga_puts_color("ATIVO       ", t->prompt);
        vga_puts(net_get_config()->nic_name);
    } else {
        vga_puts_color("AGUARDANDO  ", t->warn);
        vga_puts("Sem NIC");
    }
    vga_putc('\n');
    vga_puts("6    disk_fat32_srv  0      ");
    if (fat32_is_mounted()) {
        vga_puts_color("MONTADO     ", t->prompt);
        vga_puts(fat32_getcwd());
    } else {
        vga_puts("RAMFS       sem FAT32 ATA");
    }
    vga_putc('\n');
    vga_puts("7    aether_shell    0      EXECUTANDO  HLT Idle: ");
    vga_print_dec(power_get_hlt_count()); vga_puts(" ciclos\n");
}

static void run_script(const char *name) {
    uint8_t *buf = NULL;
    uint32_t fsize = 0;
    if (fat32_is_mounted()) {
        buf = (uint8_t *)kmalloc(8192U);
        if (!buf || !fat32_read_file(name, buf, 8192U, &fsize)) {
            if (buf) kfree(buf);
            buf = NULL;
        }
    }
    const uint8_t *data = buf;
    if (!data) {
        int idx = ramfs_find(name);
        if (idx < 0) {
            vga_puts_color("Script nao encontrado.\n", vga_get_theme()->err);
            return;
        }
        const ramfs_file_t *f = ramfs_get(idx);
        data  = f->data;
        fsize = f->size;
    }

    char line[LINE_MAX];
    uint32_t i = 0;
    while (i < fsize) {
        int li = 0;
        while (i < fsize && data[i] != '\n' && li < LINE_MAX - 1) {
            char c = (char)data[i++];
            if (c != '\r') line[li++] = c;
        }
        line[li] = '\0';
        if (i < fsize && data[i] == '\n') i++;
        char *tr = k_trim(line);
        if (tr[0] && tr[0] != '#') {
            vga_puts_color("$ ", vga_get_theme()->accent);
            vga_puts(tr); vga_putc('\n');
            shell_exec(tr);
        }
    }
    if (buf) kfree(buf);
}

void shell_exec(const char *raw_line) {
    char copy[LINE_MAX];
    k_strncpy(copy, raw_line, sizeof(copy));
    char *line = k_trim(copy);
    if (!line[0]) return;

    /* Extract first token without destroying tail for commands like calc/echo/write */
    char cmd[32];
    int ci = 0;
    const char *p = line;
    while (*p && !k_isspace(*p) && ci < 31) cmd[ci++] = *p++;
    cmd[ci] = '\0';
    while (*p && k_isspace(*p)) p++;
    const char *rest = p;

    char argbuf[LINE_MAX];
    k_strncpy(argbuf, line, sizeof(argbuf));
    char *argv[8];
    int argc = k_split_args(argbuf, argv, 8);
    if (argc == 0) return;

    const vga_theme_t *t = vga_get_theme();

    if (k_strcasecmp(cmd, "help") == 0 || k_strcmp(cmd, "?") == 0) {
        print_help(argc > 1 ? argv[1] : NULL);
    } else if (k_strcasecmp(cmd, "sysinfo") == 0 || k_strcasecmp(cmd, "neofetch") == 0) {
        print_sysinfo();
    } else if (k_strcasecmp(cmd, "cpu") == 0) {
        cpu_print_info();
    } else if (k_strcasecmp(cmd, "mem") == 0 || k_strcasecmp(cmd, "free") == 0) {
        mem_print_map();
    } else if (k_strcasecmp(cmd, "lspci") == 0) {
        pci_print_devices();
    } else if (k_strcasecmp(cmd, "gpu") == 0) {
        gpu_probe_print();
    } else if (k_strcasecmp(cmd, "wifipci") == 0) {
        wifi_pci_print();
    } else if (k_strcasecmp(cmd, "runelf") == 0) {
        if (argc < 2) {
            vga_puts("Use: runelf <caminho_fat32.elf> (ex: runelf /BIN/HELLO.ELF)\n");
        } else if (!fat32_is_mounted()) {
            vga_puts_color("FAT32 nao montado.\n", VGA_LIGHT_RED);
        } else {
            fat32_entry_t st;
            if (!fat32_stat(argv[1], &st) || st.is_dir || st.size == 0 || st.size > 1024U * 1024U) {
                vga_puts_color("Arquivo ELF32 nao encontrado ou invalido.\n", VGA_LIGHT_RED);
            } else {
                uint8_t *raw = (uint8_t *)kmalloc(st.size);
                uint32_t got = 0;
                if (!raw || !fat32_read_file(argv[1], raw, st.size, &got)) {
                    if (raw) kfree(raw);
                    vga_puts_color("Falha ao ler ELF32 do FAT32.\n", VGA_LIGHT_RED);
                } else {
                    elf32_info_t ei;
                    void *img = NULL;
                    uint32_t entry_off = 0;
                    if (!elf32_load_to_heap(raw, got, &ei, &img, &entry_off)) {
                        vga_puts_color("Erro ELF32: ", VGA_LIGHT_RED);
                        vga_puts(ei.error);
                        vga_puts("\n");
                    } else if (ei.needs_interp) {
                        vga_puts_color("ELF32 dinamico (PT_INTERP) nao suportado ainda.\n", VGA_YELLOW);
                        kfree(img);
                    } else {
                        char line[96];
                        aether_snprintf(line, sizeof(line),
                            "Executando ELF32 (%u B) em 0x%08X + 0x%X...\n",
                            ei.total_memsz, (unsigned)(uintptr_t)img, entry_off);
                        vga_puts_color(line, VGA_LIGHT_CYAN);
                        int (*entry_fn)(void) = (int (*)(void))((uint8_t *)img + entry_off);
                        int rc = entry_fn();
                        kfree(img);
                        aether_snprintf(line, sizeof(line), "ELF32 finalizado com codigo: %d\n", rc);
                        vga_puts_color(line, VGA_LIGHT_GREEN);
                    }
                    kfree(raw);
                }
            }
        }
    } else if (k_strcasecmp(cmd, "aex") == 0) {
        aex_print_status();
    } else if (k_strcasecmp(cmd, "fpu") == 0) {
        const cpu_info_t *ci = cpu_get_info();
        char line[96];
        aether_snprintf(line, sizeof(line), "x87 FPU: %s | SSE/SSE2: %s\n",
                        ci->fpu_enabled ? "ATIVO (CR0+FNINIT)" : "inativo",
                        ci->sse_enabled ? "ATIVO (CR4 OSFXSR)" : "inativo");
        vga_puts_color(line, VGA_LIGHT_CYAN);
    } else if (k_strcasecmp(cmd, "runtime") == 0) {
        const cpu_info_t *ci = cpu_get_info();
        char line[112];
        vga_puts_color("=== AETHER-X86 RUNTIME (FASE 10 - HIGH-MEM 768KB) ===\n", VGA_LIGHT_CYAN);
        kheap_stats_t hs;
        kheap_get_stats(&hs);
        aether_snprintf(line, sizeof(line),
            "CPU FPU: %s | SSE: %s | Heap livre/total: %u / %u KB\n",
            ci->fpu_enabled ? "OK" : "OFF",
            ci->sse_enabled ? "OK" : "OFF",
            (unsigned)(hs.free_bytes / 1024U),
            (unsigned)(hs.total_bytes / 1024U));
        vga_puts(line);
        aether_snprintf(line, sizeof(line),
            "ELF32/PE32: OK | libc+ (%d syms) | Wi-Fi PCI/USB | int 0x80: ATIVO | syscalls: %d (%u)\n", dyn_sym_count(), syscall_table_size(), syscall_get_count());
        vga_puts(line);
        aether_snprintf(line, sizeof(line),
            "APKG carregados: %d/%d | FAT32: %s\n",
            aex_loaded_count(), aex_bundle_count(),
            fat32_is_mounted() ? "MONTADO" : "desmontado");
        vga_puts(line);
    } else if (k_strcasecmp(cmd, "selftest") == 0) {
        const cpu_info_t *ci = cpu_get_info();
        int pass = 0, fail = 0;
        vga_puts_color("=== AETHER-X86 RUNTIME SELFTEST ===\n", VGA_LIGHT_CYAN);
        /* 1. Kernel Heap */
        if (kheap_check_integrity()) { vga_puts_color("[OK] kheap integridade\n", VGA_LIGHT_GREEN); pass++; }
        else { vga_puts_color("[FALHA] kheap corrompido\n", VGA_LIGHT_RED); fail++; }
        /* 2. libc_shim expanded (snprintf/strtol/strtoul/strtok_r/itoa/ctype) */
        char snbuf[32];
        char tokbuf[16] = "a,b;c";
        char *sp = NULL;
        char *t1 = aether_strtok_r(tokbuf, ",;", &sp);
        char *t2 = aether_strtok_r(NULL, ",;", &sp);
        char itbuf[16];
        aether_itoa(-123, itbuf, 10);
        aether_snprintf(snbuf, sizeof(snbuf), "%s:%04X:%d", "OK", 0x2A, -7);
        if (k_strcmp(snbuf, "OK:002A:-7") == 0 &&
            aether_strtol("0xFF", NULL, 0) == 255 &&
            aether_strtoul("0xCAFE", NULL, 16) == 0xCAFEUL &&
            t1 && t2 && k_strcmp(t1, "a") == 0 && k_strcmp(t2, "b") == 0 &&
            k_strcmp(itbuf, "-123") == 0 && aether_isxdigit('F')) {
            vga_puts_color("[OK] libc_shim++ (snprintf/strtoul/strtok_r/itoa/ctype)\n", VGA_LIGHT_GREEN); pass++;
        } else {
            vga_puts_color("[FALHA] libc_shim++\n", VGA_LIGHT_RED); fail++;
        }
        /* 3. x87 FPU + libm_fpu */
        if (ci->fpu_enabled) {
            double s = aether_sqrt(144.0);
            double h = aether_hypot(3.0, 4.0);
            if (aether_fabs(s - 12.0) < 1e-6 && aether_fabs(h - 5.0) < 1e-6) {
                vga_puts_color("[OK] x87 FPU + libm (sqrt/hypot)\n", VGA_LIGHT_GREEN); pass++;
            } else {
                vga_puts_color("[FALHA] x87 FPU resultado inesperado\n", VGA_LIGHT_RED); fail++;
            }
        } else {
            vga_puts_color("[SKIP] x87 FPU ausente nesta CPU\n", VGA_YELLOW);
        }
        /* 3b. Dynamic Symbol Resolver */
        if (dyn_sym_find("aether_sqrt") != NULL && dyn_sym_find("aether_fopen") != NULL) {
            vga_puts_color("[OK] dyn_sym resolver (busca binaria)\n", VGA_LIGHT_GREEN); pass++;
        } else {
            vga_puts_color("[FALHA] dyn_sym resolver\n", VGA_LIGHT_RED); fail++;
        }
        /* 3c. Hardware int 0x80 Syscall Gate */
        if (aether_int80_call(SYS_SYM_FIND, (uint32_t)(uintptr_t)"aether_fopen", 0, 0) != 0) {
            vga_puts_color("[OK] int 0x80 gate (hardware trap)\n", VGA_LIGHT_GREEN); pass++;
        } else {
            vga_puts_color("[FALHA] int 0x80 gate\n", VGA_LIGHT_RED); fail++;
        }
        /* 3d. Unified Syscall ABI */
        if (aether_syscall(SYS_SYM_FIND, (uint32_t)(uintptr_t)"aether_sqrt", 0, 0) != 0 &&
            aether_syscall(SYS_FPU_INFO, 0, 0, 0) >= 0) {
            vga_puts_color("[OK] syscall ABI (SYS_SYM_FIND/SYS_FPU_INFO)\n", VGA_LIGHT_GREEN); pass++;
        } else {
            vga_puts_color("[FALHA] syscall ABI\n", VGA_LIGHT_RED); fail++;
        }
        /* 4. POSIX FS over FAT32 */
        if (fat32_is_mounted()) {
            AETHER_FILE *fp = aether_fopen("/VIDEOS/FOTO_TESTE.BMP", "rb");
            if (fp) {
                uint8_t sig[2] = {0, 0};
                size_t rd = aether_fread(sig, 1, 2, fp);
                aether_fseek(fp, 0, AETHER_SEEK_END);
                long sz = aether_ftell(fp);
                aether_fclose(fp);
                if (rd == 2 && sig[0] == 'B' && sig[1] == 'M' && sz > 1000) {
                    vga_puts_color("[OK] POSIX FS (fopen/fread/fseek BMP)\n", VGA_LIGHT_GREEN); pass++;
                } else {
                    vga_puts_color("[FALHA] POSIX FS leitura BMP\n", VGA_LIGHT_RED); fail++;
                }
            } else {
                vga_puts_color("[INFO] POSIX FS OK (FOTO_TESTE.BMP nao encontrado)\n", VGA_LIGHT_CYAN);
            }
        } else {
            vga_puts_color("[SKIP] FAT32 desmontado\n", VGA_YELLOW);
        }
        char sum[64];
        aether_snprintf(sum, sizeof(sum), "Total: %d OK, %d FALHA(S)\n", pass, fail);
        vga_puts_color(sum, fail == 0 ? VGA_LIGHT_GREEN : VGA_LIGHT_RED);
    } else if (k_strcasecmp(cmd, "syms") == 0) {
        const char *flt = (argc > 1) ? argv[1] : "";
        int shown = 0;
        char line[96];
        aether_snprintf(line, sizeof(line), "Simbolos dinamicos do kernel (%d total):\n", dyn_sym_count());
        vga_puts_color(line, VGA_LIGHT_CYAN);
        for (int i = 0; i < dyn_sym_count(); i++) {
            const dyn_sym_t *s = dyn_sym_get(i);
            if (!s) continue;
            if (flt[0] && !aether_strstr(s->name, flt)) continue;
            aether_snprintf(line, sizeof(line), "  0x%08X  %s\n", s->addr, s->name);
            vga_puts(line);
            shown++;
            if (shown >= 18) {
                vga_puts("  ... (use: syms <filtro> para buscar mais)\n");
                break;
            }
        }
        if (shown == 0) vga_puts("  Nenhum simbolo encontrado para esse filtro.\n");
    } else if (k_strcasecmp(cmd, "int80test") == 0) {
        int32_t fpu_fl = aether_int80_call(SYS_FPU_INFO, 0, 0, 0);
        int32_t sym_p  = aether_int80_call(SYS_SYM_FIND, (uint32_t)(uintptr_t)"aether_sqrt", 0, 0);
        int32_t ticks  = aether_int80_call(SYS_SDL_TICKS, 0, 0, 0);
        char line[112];
        aether_snprintf(line, sizeof(line),
            "int 0x80 OK | FPU_FLAGS=0x%X | sqrt=0x%08X | ticks=%d ms\n",
            (unsigned)fpu_fl, (unsigned)sym_p, (int)ticks);
        vga_puts_color(line, (sym_p != 0) ? VGA_LIGHT_GREEN : VGA_LIGHT_RED);
    } else if (k_strcasecmp(cmd, "syscalls") == 0) {
        char line[96];
        aether_snprintf(line, sizeof(line),
            "ABI Syscalls Aether-x86 (%d entradas, %u chamadas feitas):\n",
            syscall_table_size(), syscall_get_count());
        vga_puts_color(line, VGA_LIGHT_CYAN);
        vga_puts("  1=EXIT  3=READ  4=WRITE  5=OPEN  6=CLOSE  19=LSEEK\n");
        vga_puts("  45=BRK  78=TICKS  90=ALLOC  91=FREE\n");
        vga_puts("  200=SYM_FIND  201=SDL_TICKS  202=SDL_POLL  210=FPU_INFO\n");
    } else if (k_strcasecmp(cmd, "pe") == 0) {
        if (argc < 2) {
            vga_puts("Use: pe <caminho_fat32.exe> (ex: pe /APPS/JOGO.EXE)\n");
        } else {
            pe32_info_t pi;
            if (pe32_inspect_file(argv[1], &pi)) {
                char line[112];
                aether_snprintf(line, sizeof(line),
                    "PE32 OK | Machine: 0x%04X | Secoes: %u | Entry RVA: 0x%08X\n",
                    pi.machine, pi.num_sections, pi.entry_rva);
                vga_puts_color(line, VGA_LIGHT_GREEN);
                aether_snprintf(line, sizeof(line),
                    "ImageBase: 0x%08X | Size: %u bytes | Subsys: %u\n",
                    pi.image_base, pi.image_size, pi.subsystem);
                vga_puts(line);
                if (pi.dll_count > 0) {
                    vga_puts("DLLs importadas: ");
                    for (int i = 0; i < pi.dll_count; i++) {
                        vga_puts(pi.dlls[i]);
                        if (i + 1 < pi.dll_count) vga_puts(", ");
                    }
                    vga_puts("\n");
                }
                vga_puts_color("Bloqueadores para rodar nativo no Aether-x86:\n", VGA_YELLOW);
                if (pi.needs_win32)   vga_puts("  - API Win32 completa (kernel32/user32/gdi32)\n");
                if (pi.needs_d3d)     vga_puts("  - Driver GPU Direct3D 8/9 (aceleracao 3D)\n");
                if (pi.needs_opengl)  vga_puts("  - Driver GPU OpenGL 1.4+ (Mesa/GPU)\n");
                if (pi.needs_dsound)  vga_puts("  - Subsistema DirectSound / WinMM\n");
                if (pi.needs_network) vga_puts("  - Pilha Winsock (ws2_32.dll)\n");
                if (!pi.needs_win32 && !pi.needs_d3d && !pi.needs_opengl && !pi.needs_dsound && !pi.needs_network) {
                    vga_puts("  - Nenhuma DLL pesada detectada (requer loader Win32 basico).\n");
                }
            } else {
                vga_puts_color("PE32 invalido: ", VGA_LIGHT_RED);
                vga_puts(pi.error);
                vga_puts("\n");
            }
        }
    } else if (k_strcasecmp(cmd, "elf") == 0 || k_strcasecmp(cmd, "elf64") == 0) {
        if (argc < 2) {
            vga_puts("Use: elf <caminho.elf> (ex: elf /BIN/HELLO.ELF ou elf64 /BIN/HELLO64.ELF)\n");
        } else {
            elf32_info_t ei;
            elf64_info_t e64;
            if (k_strcasecmp(cmd, "elf") == 0 && elf32_inspect_file(argv[1], &ei)) {
                char line[112];
                aether_snprintf(line, sizeof(line),
                    "ELF32 OK | Entry: 0x%08X | Segs PT_LOAD: %u | Mem: %u bytes\n",
                    ei.entry_vaddr, ei.load_segs, ei.total_memsz);
                vga_puts_color(line, VGA_LIGHT_GREEN);
                aether_snprintf(line, sizeof(line),
                    "Range: 0x%08X..0x%08X | Dinamico: %s | Interp: %s\n",
                    ei.min_vaddr, ei.max_vaddr,
                    ei.has_dynamic ? "sim" : "nao",
                    ei.needs_interp ? "sim" : "nao");
                vga_puts(line);
            } else if (elf64_inspect_file(argv[1], &e64)) {
                char line[128];
                const char *arch = (e64.machine == EM_X86_64) ? "x86-64 (AMD64)" :
                                   (e64.machine == EM_AARCH64) ? "ARM64 (AArch64)" : "Outro 64-bit";
                aether_snprintf(line, sizeof(line),
                    "ELF64 OK [%s] | Entry: 0x%08X%08X | PT_LOAD: %u | Mem: %u B\n",
                    arch, e64.entry_hi, e64.entry_lo, e64.load_segs, e64.total_memsz_lo);
                vga_puts_color(line, VGA_LIGHT_GREEN);
                aether_snprintf(line, sizeof(line),
                    "Dinamico: %s | Interp: %s | CPU 64-bit (LM): %s\n",
                    e64.has_dynamic ? "sim" : "nao",
                    e64.needs_interp ? "sim" : "nao",
                    cpu_get_info()->long_mode ? "SIM" : "NAO");
                vga_puts(line);
            } else {
                vga_puts_color("ELF invalido: ", VGA_LIGHT_RED);
                vga_puts(k_strcasecmp(cmd, "elf64") == 0 ? e64.error : ei.error);
                vga_puts("\n");
            }
        }
    } else if (k_strcasecmp(cmd, "wifi") == 0 || k_strcasecmp(cmd, "wifi-scan") == 0) {
        pci_print_wifi_report();
        wifi_wpa2_print_selftest();
        vga_puts("Dica: wifi pmk <ssid> <senha> deriva chave WPA2-PSK real.\n");
    } else if (k_strncmp(cmd, "wifi pmk ", 9) == 0) {
        char copy[96];
        k_strncpy(copy, cmd + 9, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char *sp = (char *)k_strchr(copy, ' ');
        if (!sp) {
            vga_puts("Use: wifi pmk <ssid> <senha_8_a_63_chars>\n");
        } else {
            *sp = '\0';
            uint8_t pmk[32];
            if (wpa2_derive_pmk(sp + 1, copy, pmk)) {
                vga_puts("PMK WPA2-PSK (4096 iteracoes PBKDF2-SHA1):\n");
                for (int i = 0; i < 32; i++) vga_print_hex(pmk[i], 2);
                vga_putc('\n');
            } else {
                vga_puts("Erro: senha deve ter 8..63 chars e SSID 1..32 chars.\n");
            }
        }
    } else if (k_strcasecmp(cmd, "drivers") == 0 || k_strcasecmp(cmd, "dispositivos") == 0) {
        c700_print_drivers();
    } else if (k_strcasecmp(cmd, "acpi") == 0) {
        c700_print_acpi();
    } else if (k_strcasecmp(cmd, "bateria") == 0) {
        c700_print_battery();
    } else if (k_strcasecmp(cmd, "brilho") == 0) {
        vga_puts("Brilho LCD: "); vga_print_dec((uint32_t)c700_get_backlight()); vga_puts("% (use: brilho 15..100)\n");
    } else if (k_strncmp(cmd, "brilho ", 7) == 0) {
        c700_set_backlight(k_atoi(cmd + 7));
        vga_puts(c700_get_hw()->last_msg); vga_putc('\n');
    } else if (k_strcasecmp(cmd, "ejetar") == 0) {
        if (atapi_drive_count() > 0 && atapi_eject(0)) vga_puts("DVD-RW ejetado!\n");
        else vga_puts("Nenhum drive optico ATAPI encontrado.\n");
    } else if (k_strcasecmp(cmd, "date") == 0) {
        rtc_time_t rt; rtc_read(&rt);
        char db[16], tb[16];
        rtc_format_date(&rt, db); rtc_format_time(&rt, tb);
        vga_puts("Data: "); vga_puts(db); vga_puts("  Hora (BIOS): "); vga_puts(tb); vga_putc('\n');
    } else if (k_strcasecmp(cmd, "uptime") == 0) {
        uint32_t s = timer_get_seconds();
        vga_puts("Uptime: "); vga_print_dec(s / 3600); vga_puts("h ");
        vga_print_dec((s % 3600) / 60); vga_puts("m ");
        vga_print_dec(s % 60); vga_puts("s  | HLT economia: ");
        vga_print_dec(power_get_hlt_count()); vga_putc('\n');
    } else if (k_strcasecmp(cmd, "ps") == 0 || k_strcasecmp(cmd, "top") == 0) {
        print_ps();
    } else if (k_strcasecmp(cmd, "bench") == 0) {
        app_bench();
    } else if (k_strcasecmp(cmd, "sleep") == 0) {
        uint32_t ms = (argc > 1) ? (uint32_t)k_atoi(argv[1]) : 1000;
        vga_puts("Dormindo com CPU HLT por "); vga_print_dec(ms); vga_puts("ms...\n");
        timer_sleep_ms(ms);
    } else if (k_strcasecmp(cmd, "theme") == 0) {
        if (argc < 2) vga_puts("Temas: emerald, amber, ocean, matrix, classic, light\n");
        else { vga_set_theme(argv[1]); update_top_bar(); }
    } else if (k_strcasecmp(cmd, "keymap") == 0) {
        if (argc < 2) { vga_puts("Layout atual: "); vga_puts(kbd_get_keymap()); vga_puts(" (use: keymap br|us)\n"); }
        else { kbd_set_keymap(argv[1]); vga_puts("Layout alterado para: "); vga_puts(kbd_get_keymap()); vga_putc('\n'); }
    } else if (k_strcasecmp(cmd, "clear") == 0 || k_strcasecmp(cmd, "cls") == 0) {
        vga_clear(); update_top_bar();
    } else if (k_strcasecmp(cmd, "history") == 0) {
        for (int i = 0; i < g_hist_count; i++) {
            vga_print_dec((uint32_t)(i + 1)); vga_puts(": ");
            vga_puts(g_hist[i]); vga_putc('\n');
        }
    } else if (k_strcasecmp(cmd, "echo") == 0) {
        vga_puts(rest); vga_putc('\n');
    } else if (k_strcasecmp(cmd, "version") == 0) {
        vga_puts("Aether-x86 OS v" AETHER_VERSION_STR " (Compaq Presario C700 Desktop) - 100% Pure C+ASM\n");
    } else if (k_strcasecmp(cmd, "desktop") == 0 || k_strcasecmp(cmd, "gui") == 0) {
        g_exit_to_desktop = true;
        return;
    } else if (k_strcasecmp(cmd, "update") == 0) {
        updater_run(true, true);
        update_top_bar();
    } else if (k_strcasecmp(cmd, "setota") == 0) {
        if (argc < 2) {
            vga_puts("URL OTA atual: "); vga_puts(updater_get_url()); vga_putc('\n');
        } else {
            updater_set_url(argv[1]);
            vga_puts("URL OTA salva: "); vga_puts(updater_get_url()); vga_putc('\n');
        }
    } else if (k_strcasecmp(cmd, "autoupdate") == 0) {
        if (argc > 1 && (k_strcasecmp(argv[1], "off") == 0 || k_strcmp(argv[1], "0") == 0)) {
            updater_set_auto_enabled(false);
        } else if (argc > 1 && (k_strcasecmp(argv[1], "on") == 0 || k_strcmp(argv[1], "1") == 0)) {
            updater_set_auto_enabled(true);
        }
        vga_puts("Auto-Update no boot/conexao: ");
        vga_puts(updater_is_auto_enabled() ? "ATIVADO\n" : "DESATIVADO\n");
    } else if (k_strcasecmp(cmd, "beep") == 0) {
        uint32_t f = (argc > 1) ? (uint32_t)k_atoi(argv[1]) : 440;
        uint32_t d = (argc > 2) ? (uint32_t)k_atoi(argv[2]) : 150;
        speaker_beep(f, d);
    } else if (k_strcasecmp(cmd, "reboot") == 0) {
        power_reboot();
    } else if (k_strcasecmp(cmd, "shutdown") == 0 || k_strcasecmp(cmd, "poweroff") == 0) {
        power_shutdown();
    }
    /* Networking & Internet */
    else if (k_strcasecmp(cmd, "dhcp") == 0) {
        net_dhcp_discover(true);
        update_top_bar();
    } else if (k_strcasecmp(cmd, "usb") == 0 || k_strcasecmp(cmd, "tether") == 0) {
        if (net_try_usb_tether(true)) {
            net_dhcp_discover(true);
        } else {
            usbnet_print_scan();
        }
        update_top_bar();
    } else if (k_strcasecmp(cmd, "usblist") == 0 || k_strcasecmp(cmd, "lsusb") == 0) {
        if (!usbnet_is_present()) usbnet_init(NULL, false);
        usbnet_print_scan();
    } else if (k_strcasecmp(cmd, "ifconfig") == 0 || k_strcasecmp(cmd, "ip") == 0) {
        net_print_ifconfig();
    } else if (k_strcasecmp(cmd, "setip") == 0) {
        if (argc < 5) vga_puts("Uso: setip <ip> <mascara> <gateway> <dns>\n");
        else {
            uint32_t ip, m, gw, dns;
            if (k_parse_ip(argv[1], &ip) && k_parse_ip(argv[2], &m) &&
                k_parse_ip(argv[3], &gw) && k_parse_ip(argv[4], &dns)) {
                net_set_static(ip, m, gw, dns);
                net_print_ifconfig();
                update_top_bar();
            } else vga_puts_color("IP invalido.\n", t->err);
        }
    } else if (k_strcasecmp(cmd, "ping") == 0) {
        if (argc < 2) vga_puts("Uso: ping <ip_ou_dominio> [quantidade]\n");
        else net_ping(argv[1], argc > 2 ? k_atoi(argv[2]) : 4);
    } else if (k_strcasecmp(cmd, "nslookup") == 0 || k_strcasecmp(cmd, "dns") == 0) {
        if (argc < 2) vga_puts("Uso: nslookup <dominio>\n");
        else { uint32_t ip; net_dns_resolve(argv[1], &ip, true); }
    } else if (k_strcasecmp(cmd, "dnscache") == 0) {
        net_print_dns_cache();
    } else if (k_strcasecmp(cmd, "tlsverify") == 0) {
        if (argc > 1 && (k_strcasecmp(argv[1], "off") == 0 || k_strcmp(argv[1], "0") == 0)) {
            tls_set_strict_verify(false);
        } else if (argc > 1 && (k_strcasecmp(argv[1], "on") == 0 || k_strcmp(argv[1], "1") == 0)) {
            tls_set_strict_verify(true);
        }
        vga_puts("Validacao estrita de certificados TLS X.509: ");
        vga_puts_color(tls_get_strict_verify() ? "ATIVADA (CA Raiz + SAN/CN + Data)\n" : "DESATIVADA\n",
                       tls_get_strict_verify() ? t->prompt : t->warn);
    } else if (k_strcasecmp(cmd, "http") == 0 || k_strcasecmp(cmd, "browse") == 0) {
        if (argc < 2) vga_puts("Uso: http <url>  (ex: http example.com)\n");
        else net_http_get(argv[1], false);
    } else if (k_strcasecmp(cmd, "curl") == 0) {
        if (argc < 2) vga_puts("Uso: curl <url>\n");
        else net_http_get(argv[1], true);
    } else if (k_strcasecmp(cmd, "tcp") == 0) {
        if (argc < 3) vga_puts("Uso: tcp <host> <porta> [mensagem]\n");
        else net_tcp_probe(argv[1], (uint16_t)k_atoi(argv[2]), argc > 3 ? argv[3] : NULL);
    } else if (k_strcasecmp(cmd, "ntp") == 0) {
        net_ntp_query(argc > 1 ? argv[1] : NULL);
    } else if (k_strcasecmp(cmd, "arp") == 0) {
        net_print_arp();
    } else if (k_strcasecmp(cmd, "route") == 0) {
        net_print_route();
    } else if (k_strcasecmp(cmd, "netstat") == 0) {
        net_print_stats();
    }
    /* Disk / FAT32 & RAMFS File Commands */
    else if (k_strcasecmp(cmd, "disks") == 0) {
        print_disks();
    } else if (k_strcasecmp(cmd, "mount") == 0) {
        if (argc < 2) vga_puts("Uso: mount <indice_disco> (veja com 'disks')\n");
        else if (fat32_mount(k_atoi(argv[1]))) {
            vga_puts_color("FAT32 montado com sucesso.\n", t->prompt);
        } else {
            vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n');
        }
    } else if (k_strcasecmp(cmd, "unlockhdd") == 0) {
        if (argc < 2) { vga_puts("Uso: unlockhdd <indice_disco>\n"); }
        else {
            int di = k_atoi(argv[1]);
            const disk_dev_t *dd = disk_get(di);
            if (!dd) vga_puts_color("Disco nao existe.\n", t->err);
            else if (disk_can_write(di)) vga_puts("Este disco ja esta liberado para gravacao.\n");
            else {
                vga_puts_color("PERIGO: liberar escrita no HD interno (", t->warn);
                vga_puts(dd->model); vga_puts(")?\nDigite 'S' para confirmar ou outra tecla para cancelar: ");
                uint8_t ans = kbd_getc();
                vga_putc((char)ans); vga_putc('\n');
                if (ans == 's' || ans == 'S') {
                    disk_confirm_internal_write(di, true);
                    vga_puts_color("Escrita liberada no disco selecionado.\n", t->prompt);
                } else {
                    vga_puts("Cancelado. HD interno continua protegido.\n");
                }
            }
        }
    } else if (k_strcasecmp(cmd, "pwd") == 0) {
        vga_puts(fat32_is_mounted() ? fat32_getcwd() : "/ramfs"); vga_putc('\n');
    } else if (k_strcasecmp(cmd, "cd") == 0) {
        if (!fat32_is_mounted()) vga_puts_color("Pastas exigem particao FAT32 montada.\n", t->warn);
        else if (argc < 2) { vga_puts(fat32_getcwd()); vga_putc('\n'); }
        else if (!fat32_chdir(argv[1])) { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
    } else if (k_strcasecmp(cmd, "mkdir") == 0) {
        if (!fat32_is_mounted()) vga_puts_color("Pastas exigem particao FAT32 montada.\n", t->warn);
        else if (argc < 2) vga_puts("Uso: mkdir <pasta>\n");
        else if (fat32_mkdir(argv[1])) vga_puts_color("Pasta criada no FAT32.\n", t->prompt);
        else { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
    } else if (k_strcasecmp(cmd, "rmdir") == 0) {
        if (!fat32_is_mounted()) vga_puts_color("Pastas exigem particao FAT32 montada.\n", t->warn);
        else if (argc < 2) vga_puts("Uso: rmdir <pasta>\n");
        else if (fat32_rmdir(argv[1])) vga_puts_color("Pasta removida do FAT32.\n", t->prompt);
        else { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
    } else if (k_strcasecmp(cmd, "ls") == 0 || k_strcasecmp(cmd, "dir") == 0) {
        if (fat32_is_mounted()) fat32_print_ls();
        else ramfs_list();
    } else if (k_strcasecmp(cmd, "df") == 0) {
        if (fat32_is_mounted()) {
            fat32_vol_info_t vi; fat32_get_vol_info(&vi);
            vga_puts("FAT32 ("); vga_puts(vi.dev_name); vga_puts("): ");
            vga_print_dec(vi.free_kb); vga_puts(" KB livres / ");
            vga_print_dec(vi.total_kb); vga_puts(" KB totais\n");
        } else ramfs_df();
    } else if (k_strcasecmp(cmd, "cat") == 0 || k_strcasecmp(cmd, "type") == 0) {
        if (argc < 2) vga_puts("Uso: cat <arquivo>\n");
        else if (fat32_is_mounted()) fat32_print_cat(argv[1], 0, false);
        else ramfs_cat(argv[1]);
    } else if (k_strcasecmp(cmd, "head") == 0) {
        if (argc < 2) vga_puts("Uso: head <arquivo> [linhas]\n");
        else if (fat32_is_mounted()) fat32_print_cat(argv[1], argc > 2 ? k_atoi(argv[2]) : 10, false);
        else ramfs_head(argv[1], argc > 2 ? k_atoi(argv[2]) : 10);
    } else if (k_strcasecmp(cmd, "wc") == 0) {
        if (argc < 2) vga_puts("Uso: wc <arquivo>\n");
        else if (fat32_is_mounted()) {
            fat32_entry_t st;
            if (fat32_stat(argv[1], &st)) {
                vga_print_dec(st.size); vga_puts(" bytes (FAT32)\n");
            } else vga_puts_color("Arquivo nao encontrado.\n", t->err);
        } else ramfs_wc(argv[1]);
    } else if (k_strcasecmp(cmd, "grep") == 0) {
        if (argc < 3) vga_puts("Uso: grep <texto> <arquivo>\n");
        else ramfs_grep(argv[1], argv[2]);
    } else if (k_strcasecmp(cmd, "hexdump") == 0) {
        if (argc < 2) vga_puts("Uso: hexdump <arquivo>\n");
        else if (fat32_is_mounted()) fat32_print_cat(argv[1], 0, true);
        else ramfs_hexdump(argv[1]);
    } else if (k_strcasecmp(cmd, "touch") == 0) {
        if (argc < 2) vga_puts("Uso: touch <arquivo>\n");
        else if (fat32_is_mounted()) {
            fat32_entry_t st;
            if (!fat32_stat(argv[1], &st)) {
                if (!fat32_write_file(argv[1], "", 0)) {
                    vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n');
                }
            }
        } else if (ramfs_find(argv[1]) < 0) ramfs_write(argv[1], "", 0, false);
    } else if (k_strcasecmp(cmd, "write") == 0) {
        if (argc < 3) vga_puts("Uso: write <arquivo> <texto>\n");
        else {
            const char *txt = rest;
            while (*txt && !k_isspace(*txt)) txt++;
            while (*txt && k_isspace(*txt)) txt++;
            char buf[256];
            k_strncpy(buf, txt, 250);
            k_strcat(buf, "\n");
            if (fat32_is_mounted()) {
                if (fat32_write_file(argv[1], buf, (uint32_t)k_strlen(buf))) {
                    vga_puts_color("Arquivo salvo no FAT32 real.\n", t->prompt);
                } else {
                    vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n');
                }
            } else if (ramfs_write(argv[1], buf, (uint32_t)k_strlen(buf), false)) {
                vga_puts_color("Arquivo salvo no RAMFS.\n", t->prompt);
            } else vga_puts_color("Falha ao salvar.\n", t->err);
        }
    } else if (k_strcasecmp(cmd, "rm") == 0 || k_strcasecmp(cmd, "del") == 0) {
        if (argc < 2) vga_puts("Uso: rm <arquivo>\n");
        else if (fat32_is_mounted()) {
            if (!fat32_delete(argv[1])) { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
        } else if (!ramfs_delete(argv[1])) vga_puts_color("Arquivo nao encontrado.\n", t->err);
    } else if (k_strcasecmp(cmd, "cp") == 0) {
        if (argc < 3) vga_puts("Uso: cp <origem> <destino>\n");
        else if (fat32_is_mounted()) {
            if (!fat32_copy(argv[1], argv[2])) { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
        } else if (!ramfs_copy(argv[1], argv[2])) vga_puts_color("Erro ao copiar.\n", t->err);
    } else if (k_strcasecmp(cmd, "mv") == 0) {
        if (argc < 3) vga_puts("Uso: mv <origem> <destino>\n");
        else if (fat32_is_mounted()) {
            if (!fat32_rename(argv[1], argv[2])) { vga_puts_color(fat32_get_last_err(), t->err); vga_putc('\n'); }
        } else if (!ramfs_rename(argv[1], argv[2])) vga_puts_color("Erro ao renomear.\n", t->err);
    } else if (k_strcasecmp(cmd, "edit") == 0) {
        editor_open(argc > 1 ? argv[1] : NULL);
        update_top_bar();
    } else if (k_strcasecmp(cmd, "run") == 0) {
        if (argc < 2) vga_puts("Uso: run <script> (ex: run DEMO.SH)\n");
        else run_script(argv[1]);
    }
    /* Apps & Games */
    else if (k_strcasecmp(cmd, "calc") == 0) {
        app_calc(rest);
    } else if (k_strcasecmp(cmd, "base") == 0) {
        app_base_conv(rest);
    } else if (k_strcasecmp(cmd, "hash") == 0) {
        if (!rest[0]) vga_puts("Uso: hash <texto>\n");
        else {
            vga_puts("FNV-1a: 0x"); vga_print_hex(k_fnv1a(rest, k_strlen(rest)), 8);
            vga_puts(" | CRC32: 0x"); vga_print_hex(k_crc32(rest, k_strlen(rest)), 8);
            vga_putc('\n');
        }
    } else if (k_strcasecmp(cmd, "memhex") == 0) {
        uint32_t addr = (argc > 1) ? k_atoh(argv[1]) : 0x00A00000;
        app_memhex(addr, 128);
    } else if (k_strcasecmp(cmd, "snake") == 0) {
        app_snake(); update_top_bar();
    } else if (k_strcasecmp(cmd, "pong") == 0) {
        app_pong(); update_top_bar();
    } else if (k_strcasecmp(cmd, "mines") == 0) {
        app_minesweeper(); update_top_bar();
    } else if (k_strcasecmp(cmd, "velha") == 0) {
        app_tictactoe(); update_top_bar();
    } else if (k_strcasecmp(cmd, "files") == 0) {
        app_file_manager(); update_top_bar();
    } else if (k_strcasecmp(cmd, "cal") == 0 || k_strcasecmp(cmd, "clock") == 0) {
        app_calendar(); update_top_bar();
    } else if (k_strcasecmp(cmd, "monitor") == 0) {
        app_sys_monitor(); update_top_bar();
    } else if (k_strcasecmp(cmd, "browser") == 0) {
        app_browser(argc > 1 ? argv[1] : NULL); update_top_bar();
    } else if (k_strcasecmp(cmd, "matrix") == 0) {
        app_matrix(); update_top_bar();
    } else if (k_strcasecmp(cmd, "paint") == 0) {
        app_paint(); update_top_bar();
    } else if (k_strcasecmp(cmd, "piano") == 0) {
        app_piano();
    } else {
        vga_puts_color("Comando desconhecido: ", t->err);
        vga_puts(cmd);
        vga_puts("  (digite 'help')\n");
    }
}

void shell_init(void) {
    print_sysinfo();
    vga_puts("\n");
    vga_puts_color("Digite 'desktop' p/ Area de Trabalho | 'update' p/ atualizar | 'help' p/ ajuda\n\n",
                   vga_get_theme()->prompt);
    update_top_bar();
}

static void push_history(const char *line) {
    if (!line[0]) return;
    if (g_hist_count > 0 && k_strcmp(g_hist[g_hist_count - 1], line) == 0) return;
    if (g_hist_count < HIST_MAX) {
        k_strncpy(g_hist[g_hist_count++], line, LINE_MAX);
    } else {
        for (int i = 1; i < HIST_MAX; i++) k_strcpy(g_hist[i - 1], g_hist[i]);
        k_strncpy(g_hist[HIST_MAX - 1], line, LINE_MAX);
    }
}

void shell_run(void) {
    char line[LINE_MAX];
    uint32_t last_sec = 0xFFFFFFFFU;

    g_exit_to_desktop = false;
    while (!g_exit_to_desktop) {
        const vga_theme_t *t = vga_get_theme();
        vga_puts_color("aether@c700:~$ ", t->prompt);
        vga_flush_gfx();

        int len = 0;
        int hist_pos = g_hist_count;
        line[0] = '\0';

        for (;;) {
            /* Keep live status bar ticking & handle background ARP/ICMP/USB hot-plug */
            uint32_t sec = timer_get_seconds();
            if (sec != last_sec) {
                last_sec = sec;
                net_background_tick();
                update_top_bar();
            }
            net_poll();
            usb_hid_poll();

            if (!kbd_has_key()) {
                vga_flush_gfx();
                power_idle_hlt();
                continue;
            }

            uint8_t k = kbd_getc_nonblock();
            if (k == '\n') {
                vga_putc('\n');
                break;
            } else if (k == KEY_CTRL_L) {
                vga_clear();
                update_top_bar();
                vga_puts_color("aether@c700:~$ ", t->prompt);
                vga_puts(line);
            } else if (k == '\b') {
                if (len > 0) {
                    line[--len] = '\0';
                    vga_backspace();
                }
            } else if (k == KEY_UP) {
                if (hist_pos > 0) {
                    while (len > 0) { vga_backspace(); len--; }
                    hist_pos--;
                    k_strcpy(line, g_hist[hist_pos]);
                    len = (int)k_strlen(line);
                    vga_puts(line);
                }
            } else if (k == KEY_DOWN) {
                while (len > 0) { vga_backspace(); len--; }
                if (hist_pos < g_hist_count - 1) {
                    hist_pos++;
                    k_strcpy(line, g_hist[hist_pos]);
                    len = (int)k_strlen(line);
                    vga_puts(line);
                } else {
                    hist_pos = g_hist_count;
                    line[0] = '\0';
                }
            } else if (k == '\t') {
                /* Simple command autocomplete */
                if (len > 0) {
                    for (int i = 0; g_cmd_list[i]; i++) {
                        if (k_strncmp(g_cmd_list[i], line, (size_t)len) == 0) {
                            while (len > 0) { vga_backspace(); len--; }
                            k_strcpy(line, g_cmd_list[i]);
                            len = (int)k_strlen(line);
                            vga_puts(line);
                            break;
                        }
                    }
                }
            } else if (k_isprint((char)k) && len < LINE_MAX - 1) {
                line[len++] = (char)k;
                line[len] = '\0';
                vga_putc((char)k);
            }
        }

        push_history(line);
        shell_exec(line);
        if (g_exit_to_desktop) break;
        update_top_bar();
    }
}
