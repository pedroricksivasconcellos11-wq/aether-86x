/*
 * Aether OS Custom (v4.0) - Native Aero 7 X11 Desktop Shell & Window Manager
 * 100% OUR code in pure C + libX11. Zero XFCE, zero GNOME, zero KDE, zero Debian!
 * Hosts real Windows .EXE apps (via Wine), Firefox/YouTube HD, DOOM, Webcam,
 * Wi-Fi manager (wpa_cli/ip), and Aether Terminal inside our own Aero 7 taskbar.
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TASKBAR_H 40
#define ICON_COUNT 7

typedef struct {
    const char *label;
    const char *cmd;
    unsigned long color;
} desktop_app_t;

static const desktop_app_t g_apps[ICON_COUNT] = {
    { "Navegador",     "firefox https://www.youtube.com &",                               0xDC2626UL },
    { "Portador .EXE", "/usr/local/bin/aether-exe-launch &",                              0x2563EBUL },
    { "Wi-Fi",         "xterm -T 'Aether Wi-Fi' -e /usr/local/bin/aether-wifi-cli &",     0x059669UL },
    { "DOOM",          "xterm -T 'Aether DOOM' -e sh -c 'chocolate-doom || crispy-doom || doom' &", 0xB91C1CUL },
    { "Webcam",        "guvcview &",                                                      0x7C3AEDUL },
    { "Fotos",         "ristretto &",                                                     0xD97706UL },
    { "Terminal",      "xterm -bg '#0b0e14' -fg '#e6edf3' -T 'Aether Terminal' &",        0x334155UL },
};

static Display *g_dpy = NULL;
static Window g_root = 0;
static Window g_bar = 0;
static Window g_menu = 0;
static int g_sw = 1024, g_sh = 768;
static int g_menu_open = 0;
static volatile sig_atomic_t g_quit = 0;

static void on_sig(int s) { (void)s; g_quit = 1; }

static void launch_cmd(const char *cmd) {
    if (!cmd) return;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

static unsigned long make_rgb(unsigned char r, unsigned char g, unsigned char b) {
    return ((unsigned long)r << 16) | ((unsigned long)g << 8) | (unsigned long)b;
}

static void draw_wallpaper(void) {
    GC gc = XCreateGC(g_dpy, g_root, 0, NULL);
    for (int y = 0; y < g_sh; y++) {
        int t = (g_sh > 1) ? (y * 255 / (g_sh - 1)) : 0;
        int r = 8 + (t * 22) / 255;
        int g = 68 + (t * 118) / 255;
        int b = 128 + (t * 92) / 255;
        XSetForeground(g_dpy, gc, make_rgb((unsigned char)r, (unsigned char)g, (unsigned char)b));
        XDrawLine(g_dpy, g_root, gc, 0, y, g_sw, y);
    }
    /* Desktop Icons */
    for (int i = 0; i < ICON_COUNT; i++) {
        int ix = 24 + (i / 6) * 110;
        int iy = 24 + (i % 6) * 92;
        XSetForeground(g_dpy, gc, g_apps[i].color);
        XFillRectangle(g_dpy, g_root, gc, ix + 14, iy, 44, 44);
        XSetForeground(g_dpy, gc, 0xE2E8F0UL);
        XDrawRectangle(g_dpy, g_root, gc, ix + 14, iy, 44, 44);
        XSetForeground(g_dpy, gc, 0xFFFFFFUL);
        XDrawString(g_dpy, g_root, gc, ix + 4, iy + 62,
                    g_apps[i].label, (int)strlen(g_apps[i].label));
    }
    /* Watermark */
    const char *wm = "Aether OS Custom v4.0  |  Aero 7  |  Linux Kernel + Wine";
    XSetForeground(g_dpy, gc, 0xE0F2FEUL);
    XDrawString(g_dpy, g_root, gc, g_sw - 380, g_sh - TASKBAR_H - 18, wm, (int)strlen(wm));
    XFreeGC(g_dpy, gc);
}

static void draw_taskbar(void) {
    GC gc = XCreateGC(g_dpy, g_bar, 0, NULL);
    XSetForeground(g_dpy, gc, 0x0F172AUL);
    XFillRectangle(g_dpy, g_bar, gc, 0, 0, (unsigned)g_sw, TASKBAR_H);
    XSetForeground(g_dpy, gc, 0x38BDF8UL);
    XDrawLine(g_dpy, g_bar, gc, 0, 0, g_sw, 0);

    /* Start Button */
    XSetForeground(g_dpy, gc, g_menu_open ? 0x0369A1UL : 0x0284C7UL);
    XFillRectangle(g_dpy, g_bar, gc, 6, 5, 92, TASKBAR_H - 10);
    XSetForeground(g_dpy, gc, 0x7DD3FCUL);
    XDrawRectangle(g_dpy, g_bar, gc, 6, 5, 92, TASKBAR_H - 10);
    XSetForeground(g_dpy, gc, 0xFFFFFFUL);
    XDrawString(g_dpy, g_bar, gc, 26, 25, "Aether", 6);

    /* Quick-launch bar */
    const char *quick[3] = { "Web", ".EXE", "Wi-Fi" };
    int qx = 112;
    for (int i = 0; i < 3; i++) {
        XSetForeground(g_dpy, gc, 0x1E293BUL);
        XFillRectangle(g_dpy, g_bar, gc, qx, 7, 68, TASKBAR_H - 14);
        XSetForeground(g_dpy, gc, 0x475569UL);
        XDrawRectangle(g_dpy, g_bar, gc, qx, 7, 68, TASKBAR_H - 14);
        XSetForeground(g_dpy, gc, 0xE2E8F0UL);
        XDrawString(g_dpy, g_bar, gc, qx + 16, 24, quick[i], (int)strlen(quick[i]));
        qx += 76;
    }

    /* Clock */
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char clk[32];
    snprintf(clk, sizeof(clk), "%02d:%02d", tm ? tm->tm_hour : 0, tm ? tm->tm_min : 0);
    XSetForeground(g_dpy, gc, 0xE2E8F0UL);
    XDrawString(g_dpy, g_bar, gc, g_sw - 58, 25, clk, (int)strlen(clk));

    XFreeGC(g_dpy, gc);
}

static void draw_menu(void) {
    if (!g_menu_open) return;
    GC gc = XCreateGC(g_dpy, g_menu, 0, NULL);
    int mh = ICON_COUNT * 34 + 54;
    XSetForeground(g_dpy, gc, 0x111827UL);
    XFillRectangle(g_dpy, g_menu, gc, 0, 0, 230, (unsigned)mh);
    XSetForeground(g_dpy, gc, 0x38BDF8UL);
    XDrawRectangle(g_dpy, g_menu, gc, 0, 0, 229, (unsigned)(mh - 1));
    XSetForeground(g_dpy, gc, 0x0284C7UL);
    XFillRectangle(g_dpy, g_menu, gc, 1, 1, 228, 30);
    XSetForeground(g_dpy, gc, 0xFFFFFFUL);
    XDrawString(g_dpy, g_menu, gc, 14, 21, "Aether OS Custom v4.0", 21);

    for (int i = 0; i < ICON_COUNT; i++) {
        int ry = 38 + i * 34;
        XSetForeground(g_dpy, gc, g_apps[i].color);
        XFillRectangle(g_dpy, g_menu, gc, 12, ry + 5, 18, 18);
        XSetForeground(g_dpy, gc, 0xE2E8F0UL);
        XDrawString(g_dpy, g_menu, gc, 40, ry + 19,
                    g_apps[i].label, (int)strlen(g_apps[i].label));
    }
    XFreeGC(g_dpy, gc);
}

int main(void) {
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGCHLD, SIG_IGN);

    g_dpy = XOpenDisplay(NULL);
    if (!g_dpy) {
        fprintf(stderr, "aether-desktop-x11: nao foi possivel abrir DISPLAY.\n");
        return 1;
    }
    int scr = DefaultScreen(g_dpy);
    g_root = RootWindow(g_dpy, scr);
    g_sw = DisplayWidth(g_dpy, scr);
    g_sh = DisplayHeight(g_dpy, scr);

    XSelectInput(g_dpy, g_root, SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask | ExposureMask);

    g_bar = XCreateSimpleWindow(g_dpy, g_root, 0, g_sh - TASKBAR_H,
                                (unsigned)g_sw, TASKBAR_H, 0, 0, 0x0F172AUL);
    XSelectInput(g_dpy, g_bar, ExposureMask | ButtonPressMask);
    XMapRaised(g_dpy, g_bar);

    int mh = ICON_COUNT * 34 + 54;
    g_menu = XCreateSimpleWindow(g_dpy, g_root, 6, g_sh - TASKBAR_H - mh - 2,
                                 230, (unsigned)mh, 0, 0, 0x111827UL);
    XSelectInput(g_dpy, g_menu, ExposureMask | ButtonPressMask);

    draw_wallpaper();
    draw_taskbar();
    XFlush(g_dpy);

    time_t last_clk = 0;
    while (!g_quit) {
        while (XPending(g_dpy)) {
            XEvent ev;
            XNextEvent(g_dpy, &ev);
            if (ev.type == MapRequest) {
                Window w = ev.xmaprequest.window;
                XMoveResizeWindow(g_dpy, w, 60, 40,
                                  (unsigned)(g_sw > 900 ? 820 : g_sw - 80),
                                  (unsigned)(g_sh > 620 ? 540 : g_sh - 120));
                XMapWindow(g_dpy, w);
                XRaiseWindow(g_dpy, g_bar);
                if (g_menu_open) XRaiseWindow(g_dpy, g_menu);
            } else if (ev.type == ConfigureRequest) {
                XWindowChanges wc;
                wc.x = ev.xconfigurerequest.x;
                wc.y = ev.xconfigurerequest.y;
                wc.width = ev.xconfigurerequest.width;
                wc.height = ev.xconfigurerequest.height;
                wc.border_width = 1;
                wc.sibling = ev.xconfigurerequest.above;
                wc.stack_mode = ev.xconfigurerequest.detail;
                XConfigureWindow(g_dpy, ev.xconfigurerequest.window,
                                 ev.xconfigurerequest.value_mask, &wc);
            } else if (ev.type == Expose) {
                if (ev.xexpose.window == g_bar) draw_taskbar();
                else if (ev.xexpose.window == g_menu) draw_menu();
                else if (ev.xexpose.window == g_root) draw_wallpaper();
            } else if (ev.type == ButtonPress) {
                if (ev.xbutton.window == g_bar) {
                    int bx = ev.xbutton.x;
                    if (bx >= 6 && bx <= 98) {
                        g_menu_open = !g_menu_open;
                        if (g_menu_open) { XMapRaised(g_dpy, g_menu); draw_menu(); }
                        else XUnmapWindow(g_dpy, g_menu);
                        draw_taskbar();
                    } else if (bx >= 112 && bx <= 180) launch_cmd(g_apps[0].cmd);
                    else if (bx >= 188 && bx <= 256) launch_cmd(g_apps[1].cmd);
                    else if (bx >= 264 && bx <= 332) launch_cmd(g_apps[2].cmd);
                } else if (ev.xbutton.window == g_menu) {
                    int row = (ev.xbutton.y - 38) / 34;
                    if (row >= 0 && row < ICON_COUNT) {
                        launch_cmd(g_apps[row].cmd);
                        g_menu_open = 0;
                        XUnmapWindow(g_dpy, g_menu);
                        draw_taskbar();
                    }
                } else if (ev.xbutton.window == g_root) {
                    if (g_menu_open) {
                        g_menu_open = 0;
                        XUnmapWindow(g_dpy, g_menu);
                        draw_taskbar();
                    }
                    for (int i = 0; i < ICON_COUNT; i++) {
                        int ix = 24 + (i / 6) * 110;
                        int iy = 24 + (i % 6) * 92;
                        if (ev.xbutton.x >= ix && ev.xbutton.x <= ix + 82 &&
                            ev.xbutton.y >= iy && ev.xbutton.y <= iy + 70) {
                            launch_cmd(g_apps[i].cmd);
                            break;
                        }
                    }
                }
            }
        }
        time_t now = time(NULL);
        if (now / 30 != last_clk / 30) {
            last_clk = now;
            draw_taskbar();
            XFlush(g_dpy);
        }
        usleep(20000);
    }

    XCloseDisplay(g_dpy);
    return 0;
}
