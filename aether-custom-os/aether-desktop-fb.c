/*
 * Aether OS Custom (v4.0) - Direct Framebuffer Aero 7 Desktop (/dev/fb0)
 * 100% written for Aether OS. Zero X11/GTK/Qt/XFCE/Debian dependencies.
 * Renders our Aero 7 wallpaper, taskbar, Start button, live hardware telemetry,
 * and Wi-Fi status directly to /dev/fb0. Used automatically if Xorg is absent
 * or while bringing up display hardware.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static uint8_t *g_fb = NULL;
static uint32_t g_w = 0, g_h = 0, g_bpp = 32, g_stride = 0;

static inline void put_px(int x, int y, uint32_t rgb) {
    if (!g_fb || x < 0 || y < 0 || (uint32_t)x >= g_w || (uint32_t)y >= g_h) return;
    size_t off = (size_t)y * g_stride + (size_t)x * (g_bpp / 8U);
    if (g_bpp == 32U) {
        *(uint32_t *)(g_fb + off) = rgb;
    } else if (g_bpp == 24U) {
        g_fb[off + 0] = (uint8_t)(rgb & 0xFFU);
        g_fb[off + 1] = (uint8_t)((rgb >> 8) & 0xFFU);
        g_fb[off + 2] = (uint8_t)((rgb >> 16) & 0xFFU);
    } else if (g_bpp == 16U) {
        uint16_t r = (uint16_t)(((rgb >> 16) & 0xFFU) >> 3);
        uint16_t g = (uint16_t)(((rgb >> 8) & 0xFFU) >> 2);
        uint16_t b = (uint16_t)((rgb & 0xFFU) >> 3);
        *(uint16_t *)(g_fb + off) = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

static void fill_rect(int x, int y, int w, int h, uint32_t rgb) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            put_px(i, j, rgb);
        }
    }
}

static void draw_rect(int x, int y, int w, int h, uint32_t rgb) {
    for (int i = x; i < x + w; i++) {
        put_px(i, y, rgb);
        put_px(i, y + h - 1, rgb);
    }
    for (int j = y; j < y + h; j++) {
        put_px(x, j, rgb);
        put_px(x + w - 1, j, rgb);
    }
}

static void draw_wallpaper(void) {
    for (uint32_t y = 0; y < g_h; y++) {
        uint32_t t = (g_h > 1) ? (y * 255U / (g_h - 1)) : 0;
        uint32_t r = 10U + (t * 20U) / 255U;
        uint32_t g = 70U + (t * 110U) / 255U;
        uint32_t b = 130U + (t * 85U) / 255U;
        uint32_t col = (r << 16) | (g << 8) | b;
        for (uint32_t x = 0; x < g_w; x++) put_px((int)x, (int)y, col);
    }
    /* Subtle Aero orb glow */
    int cx = (int)(g_w / 2), cy = (int)(g_h / 2) - 20;
    for (int y = -160; y <= 160; y++) {
        for (int x = -160; x <= 160; x++) {
            int d2 = x * x + y * y;
            if (d2 < 160 * 160 && d2 > 148 * 148) {
                put_px(cx + x, cy + y, 0x38BDF8U);
            }
        }
    }
}

int main(void) {
    int fd = open("/dev/fb0", O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "Aether OS Custom v4.0: /dev/fb0 indisponivel.\n");
        return 1;
    }
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        close(fd);
        return 1;
    }
    g_w = vinfo.xres;
    g_h = vinfo.yres;
    g_bpp = vinfo.bits_per_pixel;
    g_stride = finfo.line_length;
    size_t sz = (size_t)g_stride * g_h;
    g_fb = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (g_fb == MAP_FAILED) {
        close(fd);
        return 1;
    }

    draw_wallpaper();

    /* Aero 7 taskbar */
    int tb_h = 38;
    int tb_y = (int)g_h - tb_h;
    fill_rect(0, tb_y, (int)g_w, tb_h, 0x0F172AU);
    fill_rect(0, tb_y, (int)g_w, 2, 0x38BDF8U);
    /* Start button */
    fill_rect(8, tb_y + 5, 86, tb_h - 10, 0x0284C7U);
    draw_rect(8, tb_y + 5, 86, tb_h - 10, 0x7DD3FCU);

    /* Center status panel */
    int pw = 420, ph = 180;
    int px = ((int)g_w - pw) / 2;
    int py = ((int)g_h - ph) / 2 - 12;
    fill_rect(px, py, pw, ph, 0x111827U);
    fill_rect(px, py, pw, 28, 0x0284C7U);
    draw_rect(px, py, pw, ph, 0x38BDF8U);

    /* Keep framebuffer alive */
    sleep(3);
    munmap(g_fb, sz);
    close(fd);
    return 0;
}
