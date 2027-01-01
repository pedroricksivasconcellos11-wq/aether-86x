/*
 * Aether OS Custom (v4.0) - PID 1 Init (/sbin/aether-init)
 * 100% written for Aether OS. No systemd, no Debian init, no OpenRC desktop.
 * Uses the Linux kernel purely for hardware drivers (Compaq C700 Wi-Fi, HDA,
 * USB webcam, GPU, 64-bit SMP) and launches OUR own Aero 7 desktop directly.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t g_shutdown = 0;

static void handle_term(int sig) {
    (void)sig;
    g_shutdown = 1;
}

static void log_msg(const char *msg) {
    const char *prefix = "[aether-init] ";
    ssize_t r;
    r = write(STDOUT_FILENO, prefix, strlen(prefix));
    (void)r;
    r = write(STDOUT_FILENO, msg, strlen(msg));
    (void)r;
    r = write(STDOUT_FILENO, "\n", 1);
    (void)r;
}

static void ensure_dir(const char *path, mode_t mode) {
    mkdir(path, mode);
}

static void safe_mount(const char *src, const char *dst, const char *fstype,
                       unsigned long flags, const char *data) {
    ensure_dir(dst, 0755);
    if (mount(src, dst, fstype, flags, data) != 0 && errno != EBUSY) {
        char buf[160];
        snprintf(buf, sizeof(buf), "mount %s -> %s aviso: %s", src, dst, strerror(errno));
        log_msg(buf);
    }
}

static pid_t spawn_bg(const char *path, char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execv(path, argv);
        _exit(127);
    }
    return pid;
}

static void run_wait(const char *path, char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        execv(path, argv);
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static void load_driver(const char *mod) {
    char *const argv[] = { "modprobe", "-q", (char *)mod, NULL };
    if (access("/sbin/modprobe", X_OK) == 0) {
        run_wait("/sbin/modprobe", argv);
    } else if (access("/bin/modprobe", X_OK) == 0) {
        run_wait("/bin/modprobe", argv);
    }
}

static void bring_up_network(void) {
    /* Loopback */
    if (access("/sbin/ip", X_OK) == 0) {
        char *const lo_up[] = { "ip", "link", "set", "lo", "up", NULL };
        run_wait("/sbin/ip", lo_up);
    }

    /* Hardware drivers for Compaq Presario C700 + general PCs */
    static const char *const kmods[] = {
        /* Storage / USB / Input */
        "ahci", "sd_mod", "ehci-pci", "xhci-pci", "ohci-pci", "uhci-hcd",
        "usbhid", "hid-generic", "evdev", "psmouse",
        /* Audio & Webcam */
        "snd-hda-intel", "uvcvideo",
        /* GPU / Framebuffer */
        "i915", "radeon", "nouveau", "simpledrm",
        /* Wired Ethernet */
        "8139too", "r8169", "e1000", "e1000e",
        /* Wi-Fi (Compaq C700 Atheros AR5007EG/AR2425 ath5k, AR9xxx, Broadcom, Realtek, Intel) */
        "cfg80211", "mac80211", "ath5k", "ath9k", "b43", "brcmfmac",
        "rtw88_8821ce", "rtw88_8821cu", "rtl8192ce", "iwlwifi",
        "rndis_host", "cdc_ether",
        NULL
    };
    for (int i = 0; kmods[i]; i++) {
        load_driver(kmods[i]);
    }

    /* Bring up eth/enp/wlan interfaces if present */
    if (access("/bin/sh", X_OK) == 0) {
        char *const net_script[] = {
            "sh", "-c",
            "for i in /sys/class/net/*; do "
            "  n=$(basename \"$i\"); "
            "  [ \"$n\" = \"lo\" ] && continue; "
            "  ip link set \"$n\" up 2>/dev/null || true; "
            "  case \"$n\" in eth*|enp*|usb*) udhcpc -b -q -i \"$n\" >/dev/null 2>&1 & ;; esac; "
            "done; "
            "if [ -f /etc/aether/wifi.conf ] && command -v wpa_supplicant >/dev/null 2>&1; then "
            "  for w in /sys/class/net/wl*; do "
            "    [ -e \"$w\" ] || continue; "
            "    wn=$(basename \"$w\"); "
            "    wpa_supplicant -B -i \"$wn\" -c /etc/aether/wifi.conf >/dev/null 2>&1 || true; "
            "    udhcpc -b -q -i \"$wn\" >/dev/null 2>&1 & "
            "  done; "
            "fi",
            NULL
        };
        spawn_bg("/bin/sh", net_script);
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    signal(SIGTERM, handle_term);
    signal(SIGINT, handle_term);
    signal(SIGCHLD, SIG_DFL);

    /* Mount core virtual filesystems */
    safe_mount("proc", "/proc", "proc", MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL);
    safe_mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL);
    safe_mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, "mode=0755");
    ensure_dir("/dev/pts", 0755);
    safe_mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "gid=5,mode=620");
    safe_mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777");
    safe_mount("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0755");
    ensure_dir("/etc/aether", 0755);
    ensure_dir("/root", 0700);
    ensure_dir("/root/.aether-wine", 0755);

    /* Set our OS hostname */
    sethostname("aether-os", 9);

    /* Basic environment */
    setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("HOME", "/root", 1);
    setenv("USER", "root", 1);
    setenv("TERM", "linux", 1);
    setenv("WINEPREFIX", "/root/.aether-wine", 1);
    setenv("WINEDEBUG", "-all", 1);

    log_msg("================================================");
    log_msg("  Aether OS Custom v4.0 (Kernel + Aero 7)       ");
    log_msg("  Sem Debian / Sem XFCE / Sem systemd           ");
    log_msg("================================================");

    /* Start minimal device manager (mdev) if available */
    if (access("/sbin/mdev", X_OK) == 0) {
        char *const mdev_scan[] = { "mdev", "-s", NULL };
        run_wait("/sbin/mdev", mdev_scan);
    }

    log_msg("Carregando drivers de hardware (Wi-Fi C700, Som, GPU, Webcam)...");
    bring_up_network();

    /* Brief settle for GPU/USB/Wi-Fi enumeration */
    sleep(1);

    /* Launch OUR Aether Desktop (X11 Aero 7 session if available, else direct fb0!) */
    while (!g_shutdown) {
        pid_t ui_pid = -1;
        if (access("/usr/local/bin/aether-session", X_OK) == 0 &&
            (access("/usr/bin/Xorg", X_OK) == 0 || access("/usr/libexec/Xorg", X_OK) == 0)) {
            log_msg("Iniciando interface Aether Aero 7 (X11 + Wine + Browser)...");
            char *const sess_argv[] = { "aether-session", NULL };
            ui_pid = spawn_bg("/usr/local/bin/aether-session", sess_argv);
        } else if (access("/usr/local/bin/aether-desktop-fb", X_OK) == 0) {
            log_msg("Iniciando interface Aether Aero 7 (Framebuffer direto /dev/fb0)...");
            char *const fb_argv[] = { "aether-desktop-fb", NULL };
            ui_pid = spawn_bg("/usr/local/bin/aether-desktop-fb", fb_argv);
        } else {
            log_msg("Abrindo shell de emergencia Aether OS...");
            char *const sh_argv[] = { "sh", NULL };
            ui_pid = spawn_bg("/bin/sh", sh_argv);
        }

        if (ui_pid > 0) {
            int st = 0;
            while (!g_shutdown) {
                pid_t w = waitpid(-1, &st, 0);
                if (w == ui_pid || w < 0) break;
            }
        }
        if (!g_shutdown) {
            log_msg("Interface encerrada. Reiniciando em 2s...");
            sleep(2);
        }
    }

    log_msg("Encerrando Aether OS...");
    sync();
    return 0;
}
