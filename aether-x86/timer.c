/*
 * Aether-x86 OS v2.0 - 8254 PIT Timer & CMOS RTC Implementation
 */
#include "timer.h"
#include "idt.h"
#include "io.h"
#include "sched.h"
#include "string.h"

static volatile uint32_t g_ticks = 0;

static void timer_irq_cb(int_frame_t *frame) {
    (void)frame;
    g_ticks++;
    sched_tick();
}

void timer_init(void) {
    uint32_t divisor = 1193182U / PIT_HZ;
    outb(0x43, 0x36); /* Channel 0, lo/hi byte, square wave */
    outb(0x40, (uint8_t)(divisor & 0xFF));
    outb(0x40, (uint8_t)((divisor >> 8) & 0xFF));
    irq_register_handler(0, timer_irq_cb);
    pic_clear_mask(0);
}

void timer_restore_bios_18hz(void) {
    outb(0x43, 0x36);
    outb(0x40, 0x00);
    outb(0x40, 0x00);
}

uint32_t timer_get_ticks(void) {
    return g_ticks;
}

uint32_t timer_get_ms(void) {
    return g_ticks * (1000U / PIT_HZ);
}

uint32_t timer_get_seconds(void) {
    return g_ticks / PIT_HZ;
}

void timer_sleep_ms(uint32_t ms) {
    uint32_t wait_ticks = (ms + (1000U / PIT_HZ) - 1) / (1000U / PIT_HZ);
    if (wait_ticks == 0) wait_ticks = 1;
    uint32_t target = g_ticks + wait_ticks;
    while ((int32_t)(target - g_ticks) > 0) {
        cpu_hlt();
    }
}

static uint8_t cmos_read(uint8_t reg) {
    outb(0x70, (uint8_t)(0x80 | reg));
    io_wait();
    return inb(0x71);
}

static int rtc_updating(void) {
    outb(0x70, 0x0A);
    return (inb(0x71) & 0x80) != 0;
}

static uint8_t bcd_to_bin(uint8_t v) {
    return (uint8_t)((v & 0x0F) + ((v / 16) * 10));
}

void rtc_read(rtc_time_t *out) {
    while (rtc_updating()) { cpu_pause(); }
    uint8_t sec   = cmos_read(0x00);
    uint8_t min   = cmos_read(0x02);
    uint8_t hour  = cmos_read(0x04);
    uint8_t day   = cmos_read(0x07);
    uint8_t month = cmos_read(0x08);
    uint8_t year  = cmos_read(0x09);
    uint8_t regb  = cmos_read(0x0B);

    if (!(regb & 0x04)) {
        sec   = bcd_to_bin(sec);
        min   = bcd_to_bin(min);
        hour  = (uint8_t)(((hour & 0x0F) + (((hour & 0x70) / 16) * 10)) | (hour & 0x80));
        day   = bcd_to_bin(day);
        month = bcd_to_bin(month);
        year  = bcd_to_bin(year);
    }
    if (!(regb & 0x02) && (hour & 0x80)) {
        hour = (uint8_t)(((hour & 0x7F) + 12) % 24);
    }
    out->sec   = sec;
    out->min   = min;
    out->hour  = hour;
    out->day   = day;
    out->month = month;
    out->year  = (uint16_t)(2000 + year);
}

static void put2(char *dst, uint8_t v) {
    dst[0] = (char)('0' + (v / 10));
    dst[1] = (char)('0' + (v % 10));
}

void rtc_format_time(const rtc_time_t *t, char *buf) {
    put2(buf + 0, t->hour);
    buf[2] = ':';
    put2(buf + 3, t->min);
    buf[5] = ':';
    put2(buf + 6, t->sec);
    buf[8] = '\0';
}

void rtc_format_date(const rtc_time_t *t, char *buf) {
    put2(buf + 0, t->day);
    buf[2] = '/';
    put2(buf + 3, t->month);
    buf[5] = '/';
    k_utoa(t->year, buf + 6, 10);
}
