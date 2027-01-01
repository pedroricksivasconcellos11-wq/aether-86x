/*
 * Aether-x86 OS v2.0 - 8254 PIT Timer & CMOS RTC Real-Time Clock
 */
#ifndef AETHER_TIMER_H
#define AETHER_TIMER_H

#include "types.h"

#define PIT_HZ 500

typedef struct {
    uint8_t sec;
    uint8_t min;
    uint8_t hour;
    uint8_t day;
    uint8_t month;
    uint16_t year;
} rtc_time_t;

void timer_init(void);
void timer_restore_bios_18hz(void);
uint32_t timer_get_ticks(void);
uint32_t timer_get_ms(void);
uint32_t timer_get_seconds(void);
void timer_sleep_ms(uint32_t ms);
void rtc_read(rtc_time_t *out);
void rtc_format_time(const rtc_time_t *t, char *buf);
void rtc_format_date(const rtc_time_t *t, char *buf);

#endif
