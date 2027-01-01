/*
 * Aether-x86 OS v3.6 - Intel HDA Audio Driver & Non-Blocking Synth Engine
 * Supports Compaq Presario C700 (Intel ICH8M HDA / Conexant) + QEMU intel-hda
 * + Non-blocking PC Speaker melody fallback. Zero external libraries.
 */
#ifndef AETHER_HDA_H
#define AETHER_HDA_H

#include "types.h"

typedef enum {
    AUDIO_MODE_AUTO = 0,  /* Intel HDA if active, else PC Speaker */
    AUDIO_MODE_BOTH,      /* Both Intel HDA + PC Speaker */
    AUDIO_MODE_HDA,       /* Intel HDA only */
    AUDIO_MODE_BEEP,      /* PC Speaker only */
} audio_mode_t;

void hda_init(void);
bool hda_is_present(void);
bool hda_is_running(void);
const char *hda_get_status(void);
void hda_print_info(void);

/* Audio mixer & mode controls */
void hda_set_volume(int pct);         /* 0..100 */
int  hda_get_volume(void);
void hda_set_mute(bool mute);
bool hda_is_muted(void);
void hda_set_mode(audio_mode_t mode);
audio_mode_t hda_get_mode(void);
const char *hda_get_mode_name(void);

/* Playback controls (called by Windows Media Player & apps) */
void hda_play_track(int track_idx);   /* 0..3 */
void hda_stop(void);
void hda_shutdown(void);
bool hda_is_playing(void);
void hda_play_sfx(uint32_t freq_hz, uint32_t duration_ms);
void hda_play_noise(uint32_t duration_ms);
void hda_play_test_tone(void);

bool hda_hdmi_found(void);
const char *hda_hdmi_get_status(void);

/* Non-blocking audio pump: call regularly from GUI loop */
void hda_tick(uint32_t now_ms);

/* Mix external 11025 Hz 16-bit stereo PCM buffer (e.g. DOOM SFX) cleanly into HDA */
void hda_mix_pcm_11k(const int16_t *stereo_frames, uint32_t frame_count);

#endif
