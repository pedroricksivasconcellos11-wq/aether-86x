/*
 * Aether-x86 OS v2.0 - Power Management (HLT Idle, Reboot, Shutdown, PC Speaker)
 */
#ifndef AETHER_POWER_H
#define AETHER_POWER_H

#include "types.h"

void power_idle_hlt(void);
uint32_t power_get_hlt_count(void);
void power_reboot(void);
void power_shutdown(void);
void speaker_beep(uint32_t freq_hz, uint32_t duration_ms);
void speaker_tone_on(uint32_t freq_hz);
void speaker_tone_off(void);
void speaker_boot_chime(void);

#endif
