/*
 * Aether-x86 OS v3.6 - Real Bare-Metal Intel HDA Audio Driver & Melody Synth
 * 100% Original Freestanding C. Supports:
 *  - Intel ICH8M HDA (Compaq Presario C700 8086:284B + Conexant CX20549/CX20551)
 *  - Intel ICH9 / generic PCI class 0x0403 HDA controllers & QEMU intel-hda
 *  - Non-blocking CORB/RIRB codec setup + EAPD speaker amp power-up
 *  - 48 kHz 16-bit Stereo PCM DMA ring buffer (0x0018A000..0x0018FFFF)
 *  - Non-blocking PC Speaker fallback melody synth (PIT Channel 2)
 */
#include "hda.h"
#include "pci.h"
#include "paging.h"
#include "power.h"
#include "timer.h"
#include "string.h"
#include "vga.h"
#include "io.h"

/* HDA Controller MMIO Register Offsets */
#define HDA_GCAP       0x00
#define HDA_GCTL       0x08
#define HDA_STATESTS   0x0E
#define HDA_CORBLBASE  0x40
#define HDA_CORBUBASE  0x44
#define HDA_CORBWP     0x48
#define HDA_CORBRP     0x4A
#define HDA_CORBCTL    0x4C
#define HDA_CORBSIZE   0x4E
#define HDA_RIRBLBASE  0x50
#define HDA_RIRBUBASE  0x54
#define HDA_RIRBWP     0x58
#define HDA_RINTCNT    0x5A
#define HDA_RIRBCTL    0x5C
#define HDA_RIRBSIZE   0x5E

/* Output Stream Descriptor Register Offsets (relative to stream base) */
#define SD_CTL         0x00
#define SD_STS         0x03
#define SD_LPIB        0x04
#define SD_CBL         0x08
#define SD_LVI         0x0C
#define SD_FMT         0x12
#define SD_BDPL        0x18
#define SD_BDPU        0x1C

/* Physical DMA Buffers (safely above kernel & staging area 0x100000..0x160000) */
#define HDA_CORB_ADDR  0x00188000U
#define HDA_RIRB_ADDR  0x00189000U
#define HDA_BDL_ADDR   0x0018A000U
#define HDA_PCM_ADDR   0x0018C000U
#define HDA_PCM_BYTES  32768U        /* 8192 stereo 16-bit frames (~170 ms @ 48kHz) */
#define HDA_PCM_FRAMES (HDA_PCM_BYTES / 4U)
#define HDA_SAMPLE_RATE 48000U

typedef struct {
    uint64_t addr;
    uint32_t len;
    uint32_t flags;
} __attribute__((packed)) hda_bdl_entry_t;

static volatile uint8_t *g_mmio = NULL;
static volatile uint8_t *g_osd  = NULL;
static volatile uint32_t *g_corb = NULL;
static volatile uint32_t *g_rirb = NULL;
static uint16_t g_corb_wp = 0;
static uint16_t g_rirb_rp = 0;
static uint8_t  g_codec = 0;
static uint16_t g_vid = 0, g_did = 0;
static bool     g_hda_present = false;
static bool     g_hda_running = false;
static uint32_t g_codec_vid = 0;
static int      g_dac_count = 0;
static int      g_pin_count = 0;
static char     g_status[64] = "Audio: PC Speaker (HDA nao init)";

/* Secondary NVIDIA / GPU HDMI HD Audio probe state */
static bool     g_hdmi_found = false;
static uint16_t g_hdmi_vid = 0, g_hdmi_did = 0;
static uint16_t g_hdmi_codecs = 0;
static char     g_hdmi_status[48] = "HDMI Audio: nao detectado";

/* Synth / Playback State */
static audio_mode_t g_mode = AUDIO_MODE_AUTO;
static int      g_volume = 90;
static bool     g_muted = false;
static bool     g_playing = false;
static int      g_track = 0;
static int      g_note_idx = 0;
static uint32_t g_note_start_ms = 0;
static uint32_t g_sfx_freq = 0;
static uint32_t g_sfx_end_ms = 0;
static uint32_t g_noise_end_ms = 0;
static uint32_t g_noise_rng = 0xD00A1234U;
static uint32_t g_cur_freq = 0;
static uint32_t g_cur_bass = 0;
static uint32_t g_phase_lead = 0;
static uint32_t g_phase_bass = 0;
static uint32_t g_write_frame = 0;
static bool     g_beep_active = false;

/* Secondary 11025 Hz stereo PCM FIFO (resamples cleanly to 48 kHz inside hda_tick) */
#define EXT_PCM_CAP 4096U
static int16_t  g_ext_pcm_l[EXT_PCM_CAP];
static int16_t  g_ext_pcm_r[EXT_PCM_CAP];
static uint32_t g_ext_wp = 0;
static uint32_t g_ext_rp = 0;
static uint32_t g_ext_frac = 0; /* 16.16 fixed-point step: 11025/48000 = 15053 */

/* 4 Complete Melodies (frequency in Hz, 0 = rest) */
static const uint16_t g_melody[4][16] = {
    /* 0: Aether Boot Chime */
    { 523, 659, 784, 1047, 784, 659, 523, 0, 587, 740, 880, 1175, 880, 740, 587, 0 },
    /* 1: Synthwave C700 Mix (A minor arpeggio) */
    { 440, 523, 659, 880, 659, 523, 392, 494, 587, 784, 587, 494, 349, 440, 523, 698 },
    /* 2: Space Cadet Pinball Theme */
    { 330, 330, 440, 554, 659, 554, 440, 392, 494, 587, 740, 587, 494, 440, 523, 659 },
    /* 3: Windows XP Welcome inspired */
    { 622, 466, 392, 523, 622, 0, 466, 392, 349, 466, 523, 622, 784, 622, 466, 0 },
};

static const uint16_t g_bass[4][16] = {
    { 131, 131, 196, 196, 131, 131, 196, 196, 147, 147, 220, 220, 147, 147, 220, 220 },
    { 110, 110, 110, 110, 98,  98,  98,  98,  87,  87,  87,  87,  110, 110, 131, 131 },
    { 165, 165, 110, 110, 165, 165, 196, 196, 147, 147, 147, 147, 110, 110, 131, 131 },
    { 156, 156, 156, 156, 131, 131, 131, 131, 117, 117, 117, 117, 156, 156, 117, 117 },
};

static inline uint32_t mmio_r32(uint32_t off) { return *(volatile uint32_t *)(g_mmio + off); }
static inline uint16_t mmio_r16(uint32_t off) { return *(volatile uint16_t *)(g_mmio + off); }
static inline uint8_t  mmio_r8(uint32_t off)  { return *(volatile uint8_t *)(g_mmio + off); }
static inline void mmio_w32(uint32_t off, uint32_t v) { *(volatile uint32_t *)(g_mmio + off) = v; }
static inline void mmio_w16(uint32_t off, uint16_t v) { *(volatile uint16_t *)(g_mmio + off) = v; }
static inline void mmio_w8(uint32_t off, uint8_t v)   { *(volatile uint8_t *)(g_mmio + off) = v; }

static uint32_t hda_verb(uint8_t codec, uint8_t nid, uint16_t verb, uint16_t param) {
    if (!g_corb || !g_rirb) return 0;
    uint32_t cmd = ((uint32_t)(codec & 0x0F) << 28) |
                   ((uint32_t)(nid & 0x7F) << 20) |
                   (((uint32_t)verb & 0xFFFU) << 8) |
                   ((uint32_t)param & 0xFFU);
    if (verb <= 0x00FU) {
        /* 4-bit verb with 16-bit payload (e.g. 0xF00/0x700 vs 0x2/0x3) */
        cmd = ((uint32_t)(codec & 0x0F) << 28) |
              ((uint32_t)(nid & 0x7F) << 20) |
              (((uint32_t)verb & 0x0FU) << 16) |
              ((uint32_t)param & 0xFFFFU);
    }

    uint16_t next_wp = (uint16_t)((g_corb_wp + 1U) & 0xFFU);
    g_corb[next_wp] = cmd;
    g_corb_wp = next_wp;
    mmio_w16(HDA_CORBWP, g_corb_wp);

    for (uint32_t t = 0; t < 20000; t++) {
        uint16_t wp = (uint16_t)(mmio_r16(HDA_RIRBWP) & 0xFFU);
        if (wp != g_rirb_rp) {
            g_rirb_rp = (uint16_t)((g_rirb_rp + 1U) & 0xFFU);
            return g_rirb[g_rirb_rp * 2U];
        }
        cpu_pause();
    }
    return 0;
}

static uint32_t hda_verb12(uint8_t codec, uint8_t nid, uint16_t verb12, uint8_t param8) {
    if (!g_corb || !g_rirb) return 0;
    uint32_t cmd = ((uint32_t)(codec & 0x0F) << 28) |
                   ((uint32_t)(nid & 0x7F) << 20) |
                   (((uint32_t)verb12 & 0xFFFU) << 8) |
                   ((uint32_t)param8);
    uint16_t next_wp = (uint16_t)((g_corb_wp + 1U) & 0xFFU);
    g_corb[next_wp] = cmd;
    g_corb_wp = next_wp;
    mmio_w16(HDA_CORBWP, g_corb_wp);

    for (uint32_t t = 0; t < 20000; t++) {
        uint16_t wp = (uint16_t)(mmio_r16(HDA_RIRBWP) & 0xFFU);
        if (wp != g_rirb_rp) {
            g_rirb_rp = (uint16_t)((g_rirb_rp + 1U) & 0xFFU);
            return g_rirb[g_rirb_rp * 2U];
        }
        cpu_pause();
    }
    return 0;
}

static uint32_t hda_get_param(uint8_t codec, uint8_t nid, uint8_t param_id) {
    return hda_verb12(codec, nid, 0xF00, param_id);
}

static void hda_setup_corb_rirb(void) {
    mmio_w8(HDA_CORBCTL, 0);
    mmio_w8(HDA_RIRBCTL, 0);
    timer_sleep_ms(2);

    g_corb = (volatile uint32_t *)(uintptr_t)HDA_CORB_ADDR;
    g_rirb = (volatile uint32_t *)(uintptr_t)HDA_RIRB_ADDR;
    memset((void *)g_corb, 0, 1024);
    memset((void *)g_rirb, 0, 2048);

    mmio_w32(HDA_CORBLBASE, HDA_CORB_ADDR);
    mmio_w32(HDA_CORBUBASE, 0);
    mmio_w8(HDA_CORBSIZE, 0x02); /* 256 entries */
    mmio_w16(HDA_CORBWP, 0);
    mmio_w16(HDA_CORBRP, 0x8000);
    for (int i = 0; i < 1000 && !(mmio_r16(HDA_CORBRP) & 0x8000); i++) cpu_pause();
    mmio_w16(HDA_CORBRP, 0);
    for (int i = 0; i < 1000 && (mmio_r16(HDA_CORBRP) & 0x8000); i++) cpu_pause();
    g_corb_wp = 0;

    mmio_w32(HDA_RIRBLBASE, HDA_RIRB_ADDR);
    mmio_w32(HDA_RIRBUBASE, 0);
    mmio_w8(HDA_RIRBSIZE, 0x02); /* 256 entries */
    mmio_w16(HDA_RIRBWP, 0x8000);
    mmio_w16(HDA_RINTCNT, 1);
    g_rirb_rp = 0;

    mmio_w8(HDA_CORBCTL, 0x02); /* Run CORB DMA */
    mmio_w8(HDA_RIRBCTL, 0x02); /* Run RIRB DMA */
    timer_sleep_ms(2);
}

static uint8_t hda_safe_amp_gain(uint8_t codec, uint8_t nid, uint8_t afg) {
    /* Read Output Amplifier Capabilities (param 0x12). If zero, inherit AFG. */
    uint32_t caps = hda_get_param(codec, nid, 0x12);
    if (caps == 0U) caps = hda_get_param(codec, afg, 0x12);
    uint8_t num_steps = (uint8_t)((caps >> 8) & 0x7FU);
    uint8_t offset    = (uint8_t)(caps & 0x7FU);
    if (num_steps == 0U) return 0x3FU; /* Safe fallback for Realtek/Conexant */
    uint8_t target = (offset > 0U && offset <= num_steps) ? offset : num_steps;
    if (target > 0x7FU) target = 0x7FU;
    /* Slightly below 0dB or full 0dB offset without wrapping out of range */
    return target;
}

static void hda_configure_codec(uint8_t codec) {
    g_codec_vid = hda_get_param(codec, 0, 0x00); /* Vendor/Device ID */
    uint32_t sub = hda_get_param(codec, 0, 0x04);
    uint8_t start_fg = (uint8_t)((sub >> 16) & 0xFF);
    uint8_t cnt_fg   = (uint8_t)(sub & 0xFF);

    uint8_t afg = 1;
    for (uint8_t i = 0; i < cnt_fg; i++) {
        uint8_t nid = (uint8_t)(start_fg + i);
        uint32_t fg_type = hda_get_param(codec, nid, 0x05) & 0xFF;
        if (fg_type == 0x01) { afg = nid; break; }
    }

    /* Power up Audio Function Group to D0 */
    hda_verb12(codec, afg, 0x705, 0x00);
    timer_sleep_ms(12);

    uint32_t wsub = hda_get_param(codec, afg, 0x04);
    uint8_t wstart = (uint8_t)((wsub >> 16) & 0xFF);
    uint8_t wcnt   = (uint8_t)(wsub & 0xFF);

    g_dac_count = 0;
    g_pin_count = 0;

    for (uint8_t i = 0; i < wcnt; i++) {
        uint8_t nid = (uint8_t)(wstart + i);
        uint32_t wcap = hda_get_param(codec, nid, 0x09);
        uint8_t wtype = (uint8_t)((wcap >> 20) & 0x0F);

        /* Power up widget to D0 */
        hda_verb12(codec, nid, 0x705, 0x00);

        if (wtype == 0x00) {
            /* Audio Output (DAC): bind stream 1, ch 0, 48kHz 16-bit stereo */
            uint8_t gain = hda_safe_amp_gain(codec, nid, afg);
            hda_verb12(codec, nid, 0x706, 0x10);
            hda_verb(codec, nid, 0x2, 0x0011);
            hda_verb(codec, nid, 0x3, (uint16_t)(0xB000U | gain));
            g_dac_count++;
        } else if (wtype == 0x02 || wtype == 0x03) {
            /* Audio Mixer (0x02) or Audio Selector (0x03): essential on Realtek ALC887/888/662 & VIA */
            uint8_t gain = hda_safe_amp_gain(codec, nid, afg);
            hda_verb12(codec, nid, 0x701, 0x00);
            hda_verb(codec, nid, 0x3, (uint16_t)(0xB000U | gain));
            for (uint8_t idx = 0; idx < 4; idx++) {
                hda_verb(codec, nid, 0x3, (uint16_t)(0x7000U | ((uint16_t)idx << 8) | gain));
            }
        } else if (wtype == 0x04) {
            /* Pin Complex: enable Speakers / Headphones / Line-Out / SPDIF */
            uint32_t cfg = hda_verb12(codec, nid, 0xF1C, 0x00);
            uint8_t dev  = (uint8_t)((cfg >> 20) & 0x0F); /* 0=LineOut, 1=Speaker, 2=HP, 5=SPDIF */
            uint8_t conn = (uint8_t)((cfg >> 30) & 0x03);
            if (conn != 1 && (dev == 0 || dev == 1 || dev == 2 || dev == 5)) {
                uint8_t gain = hda_safe_amp_gain(codec, nid, afg);
                /* Enable Output (+ HP amp if headphone jack) */
                hda_verb12(codec, nid, 0x707, dev == 2 ? 0xC0 : 0x40);
                /* Enable EAPD (External Amplifier Power Down = 0 -> ON) */
                hda_verb12(codec, nid, 0x70C, 0x02);
                /* Unmute output & input amps with hardware-valid gain */
                hda_verb(codec, nid, 0x3, (uint16_t)(0xB000U | gain));
                hda_verb(codec, nid, 0x3, (uint16_t)(0x7000U | gain));
                /* Select first connection */
                hda_verb12(codec, nid, 0x701, 0x00);
                g_pin_count++;
            }
        }
    }
}

static void hda_probe_secondary_hdmi(const pci_device_t *dev) {
    g_hdmi_found = true;
    g_hdmi_vid = dev->vendor_id;
    g_hdmi_did = dev->device_id;
    g_hdmi_codecs = 0;

    uint32_t bar0 = dev->bar[0] & ~0xFU;
    if (bar0 == 0 || (dev->bar[0] & 1U)) {
        k_strcpy(g_hdmi_status, "NVIDIA HDMI HDA (BAR0 invalido)");
        return;
    }
    uint16_t cmd = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x04);
    pci_cfg_write16(dev->bus, dev->slot, dev->func, 0x04, (uint16_t)(cmd | 0x06));
    if (paging_is_enabled() && !paging_map_mmio(bar0, 0x4000U)) {
        k_strcpy(g_hdmi_status, "NVIDIA HDMI HDA (PCI OK)");
        return;
    }
    volatile uint8_t *m = (volatile uint8_t *)(uintptr_t)bar0;
    uint32_t gctl = *(volatile uint32_t *)(m + HDA_GCTL);
    if ((gctl & 1U) == 0U) {
        *(volatile uint32_t *)(m + HDA_GCTL) = gctl | 1U;
        timer_sleep_ms(5);
    }
    g_hdmi_codecs = *(volatile uint16_t *)(m + HDA_STATESTS);
    k_strcpy(g_hdmi_status, g_hdmi_codecs ? "NVIDIA HDMI HDA ativo (codec OK)" : "NVIDIA HDMI HDA detectado");
}

void hda_init(void) {
    g_hda_present = false;
    g_hda_running = false;
    g_hdmi_found  = false;
    const pci_device_t *dev = NULL;
    const pci_device_t *fallback = NULL;

    /* Prefer analog PCH HDA (Intel 8086 / AMD) over GPU HDMI audio (NVIDIA 10DE) */
    for (int i = 0; i < pci_get_count(); i++) {
        const pci_device_t *d = pci_get_device(i);
        if (!d || d->class_code != 0x04 || d->subclass != 0x03) continue;
        if (d->vendor_id == 0x10DEU) {
            if (!g_hdmi_found) hda_probe_secondary_hdmi(d);
            if (!fallback) fallback = d;
            continue;
        }
        if (d->vendor_id == 0x8086U && !dev) {
            dev = d;
        } else if (!fallback) {
            fallback = d;
        }
    }
    if (!dev) dev = fallback;

    if (!dev) {
        k_strcpy(g_status, "PC Speaker ativo (sem Intel HDA PCI)");
        return;
    }

    g_vid = dev->vendor_id;
    g_did = dev->device_id;
    uint32_t bar0 = dev->bar[0] & ~0xFU;
    if (bar0 == 0) {
        k_strcpy(g_status, "PC Speaker (HDA BAR0 invalido)");
        return;
    }

    /* Enable PCI Bus Master + Memory Space */
    uint16_t cmd = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x04);
    pci_cfg_write16(dev->bus, dev->slot, dev->func, 0x04, (uint16_t)(cmd | 0x06));
    /* Intel ICH/5-Series PCH fix: clear TCSEL (0x44 bits 2:0) to TC0 for reliable DMA */
    if (dev->vendor_id == 0x8086U) {
        uint16_t tcsel = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x44);
        if (tcsel & 0x07U) {
            pci_cfg_write16(dev->bus, dev->slot, dev->func, 0x44, (uint16_t)(tcsel & ~0x07U));
        }
    }

    if (paging_is_enabled()) {
        if (!paging_map_mmio(bar0, 0x4000U)) {
            k_strcpy(g_status, "PC Speaker (falha MMIO HDA)");
            return;
        }
    }
    g_mmio = (volatile uint8_t *)(uintptr_t)bar0;

    /* Reset HDA controller */
    mmio_w32(HDA_GCTL, mmio_r32(HDA_GCTL) & ~1U);
    timer_sleep_ms(10);
    mmio_w32(HDA_GCTL, mmio_r32(HDA_GCTL) | 1U);
    bool crst = false;
    for (int i = 0; i < 100; i++) {
        if (mmio_r32(HDA_GCTL) & 1U) { crst = true; break; }
        timer_sleep_ms(2);
    }
    if (!crst) {
        k_strcpy(g_status, "PC Speaker (timeout reset HDA)");
        return;
    }

    timer_sleep_ms(10);
    uint16_t states = mmio_r16(HDA_STATESTS);
    if (states == 0) {
        k_strcpy(g_status, "PC Speaker (nenhum codec HDA)");
        return;
    }

    g_codec = 0;
    for (uint8_t c = 0; c < 15; c++) {
        if (states & (1U << c)) { g_codec = c; break; }
    }

    g_hda_present = true;
    hda_setup_corb_rirb();
    /* Try all discovered codecs until we find one with active DACs (e.g. Realtek/VIA at addr 0..3) */
    bool configured = false;
    for (uint8_t c = 0; c < 15; c++) {
        if ((states & (1U << c)) == 0U) continue;
        g_codec = c;
        hda_configure_codec(c);
        if (g_dac_count > 0 && g_pin_count > 0) {
            configured = true;
            break;
        }
    }
    if (!configured) {
        for (uint8_t c = 0; c < 15; c++) {
            if (states & (1U << c)) { g_codec = c; hda_configure_codec(c); break; }
        }
    }

    /* Find first Output Stream Descriptor offset */
    uint16_t gcap = mmio_r16(HDA_GCAP);
    uint8_t iss = (uint8_t)((gcap >> 8) & 0x0F);
    g_osd = g_mmio + 0x80 + ((uint32_t)iss * 0x20U);

    /* Reset output stream 0 */
    g_osd[SD_CTL] = 0x01;
    timer_sleep_ms(2);
    g_osd[SD_CTL] = 0x00;
    timer_sleep_ms(2);
    g_osd[SD_STS] = 0x1C; /* Clear status bits */

    /* Clear PCM buffer and setup 2-entry BDL (16 KB total) */
    memset((void *)(uintptr_t)HDA_PCM_ADDR, 0, HDA_PCM_BYTES);
    hda_bdl_entry_t *bdl = (hda_bdl_entry_t *)(uintptr_t)HDA_BDL_ADDR;
    bdl[0].addr = HDA_PCM_ADDR;
    bdl[0].len  = HDA_PCM_BYTES / 2U;
    bdl[0].flags = 0;
    bdl[1].addr = HDA_PCM_ADDR + (HDA_PCM_BYTES / 2U);
    bdl[1].len  = HDA_PCM_BYTES / 2U;
    bdl[1].flags = 0;

    *(volatile uint32_t *)(g_osd + SD_BDPL) = HDA_BDL_ADDR;
    *(volatile uint32_t *)(g_osd + SD_BDPU) = 0;
    *(volatile uint32_t *)(g_osd + SD_CBL)  = HDA_PCM_BYTES;
    *(volatile uint16_t *)(g_osd + SD_LVI)  = 1;
    *(volatile uint16_t *)(g_osd + SD_FMT)  = 0x0011; /* 48 kHz, 16-bit, 2 ch */

    /* Start DMA with Stream ID = 1 (bits 23:20) | RUN (bit 1) */
    *(volatile uint32_t *)(g_osd + SD_CTL) = (1U << 20) | 0x02U;
    g_hda_running = true;
    g_write_frame = 0;

    k_strcpy(g_status, "Intel HDA OK (48kHz Stereo + EAPD)");
}

bool hda_is_present(void) { return g_hda_present; }
bool hda_is_running(void) { return g_hda_running; }
const char *hda_get_status(void) { return g_status; }

bool hda_hdmi_found(void) { return g_hdmi_found; }
const char *hda_hdmi_get_status(void) { return g_hdmi_status; }

void hda_print_info(void) {
    vga_puts("[AUDIO] "); vga_puts(g_status); vga_putc('\n');
    if (g_hda_present) {
        vga_puts("        PCI "); vga_print_hex(g_vid, 4); vga_putc(':'); vga_print_hex(g_did, 4);
        vga_puts(" | Codec "); vga_print_hex(g_codec_vid, 8);
        vga_puts(" | DACs: "); vga_print_dec((uint32_t)g_dac_count);
        vga_puts(" | Pins: "); vga_print_dec((uint32_t)g_pin_count);
        vga_putc('\n');
    }
    if (g_hdmi_found) {
        vga_puts("        "); vga_puts(g_hdmi_status);
        vga_puts(" ("); vga_print_hex(g_hdmi_vid, 4); vga_putc(':'); vga_print_hex(g_hdmi_did, 4);
        vga_puts(")\n");
    }
}

void hda_set_volume(int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_volume = pct;
}
int hda_get_volume(void) { return g_volume; }
void hda_set_mute(bool mute) {
    g_muted = mute;
    if (mute && g_beep_active) {
        speaker_tone_off();
        g_beep_active = false;
    }
}
bool hda_is_muted(void) { return g_muted; }

void hda_set_mode(audio_mode_t mode) {
    g_mode = mode;
    if ((mode == AUDIO_MODE_HDA) && g_beep_active) {
        speaker_tone_off();
        g_beep_active = false;
    }
}
audio_mode_t hda_get_mode(void) { return g_mode; }

const char *hda_get_mode_name(void) {
    if (g_mode == AUDIO_MODE_BOTH) return "HDA+Beep";
    if (g_mode == AUDIO_MODE_HDA)  return "HDA";
    if (g_mode == AUDIO_MODE_BEEP) return "PC Beep";
    return "Auto";
}

void hda_play_track(int track_idx) {
    if (track_idx < 0 || track_idx > 3) track_idx = 0;
    g_track = track_idx;
    g_note_idx = 0;
    g_note_start_ms = timer_get_ms();
    g_playing = true;
}

void hda_stop(void) {
    g_playing = false;
    g_cur_freq = 0;
    g_cur_bass = 0;
    g_ext_rp = g_ext_wp;
    g_ext_frac = 0;
    if (g_beep_active) {
        speaker_tone_off();
        g_beep_active = false;
    }
}

void hda_shutdown(void) {
    hda_stop();
    speaker_tone_off();
    g_beep_active = false;
    if (g_osd) {
        *(volatile uint32_t *)(g_osd + SD_CTL) = 0U;
        g_osd[SD_STS] = 0x1CU;
        g_osd = NULL;
    }
    if (g_mmio) {
        mmio_w8(HDA_CORBCTL, 0U);
        mmio_w8(HDA_RIRBCTL, 0U);
        mmio_w32(HDA_GCTL, mmio_r32(HDA_GCTL) & ~1U);
    }
    g_hda_running = false;
    g_hda_present = false;
}

bool hda_is_playing(void) { return g_playing; }

void hda_play_sfx(uint32_t freq_hz, uint32_t duration_ms) {
    if (g_muted || g_volume <= 0) return;
    g_sfx_freq = freq_hz;
    g_sfx_end_ms = timer_get_ms() + duration_ms;
}

void hda_play_noise(uint32_t duration_ms) {
    if (g_muted || g_volume <= 0) return;
    g_noise_end_ms = timer_get_ms() + duration_ms;
    g_sfx_freq = 160;
    g_sfx_end_ms = timer_get_ms() + (duration_ms > 90U ? 90U : duration_ms);
}

void hda_play_test_tone(void) {
    if (g_muted) g_muted = false;
    if (g_volume < 50) g_volume = 80;
    hda_play_sfx(659, 260); /* E5 */
    /* Always emit one brief audible PC speaker chirp on explicit Test button */
    speaker_beep(659, 120);
    speaker_beep(880, 140);
}

static bool use_beep(void) {
    if (g_mode == AUDIO_MODE_BEEP || g_mode == AUDIO_MODE_BOTH) return true;
    if (g_mode == AUDIO_MODE_AUTO && !g_hda_running) return true;
    return false;
}

static int16_t triangle_sample(uint32_t phase) {
    /* Smooth triangle wave in [-16384..+16383] from 32-bit phase accumulator */
    uint32_t top = phase >> 16;
    int32_t s = (top < 32768U) ? (int32_t)top - 16384 : 49151 - (int32_t)top;
    return (int16_t)s;
}

void hda_mix_pcm_11k(const int16_t *stereo_frames, uint32_t frame_count) {
    if (!stereo_frames || frame_count == 0U || !g_hda_running) return;
    /* Keep FIFO latency bounded so old audio never piles up */
    uint32_t queued = (g_ext_wp - g_ext_rp) & (EXT_PCM_CAP - 1U);
    if (queued > 2048U) {
        g_ext_rp = (g_ext_wp - 512U) & (EXT_PCM_CAP - 1U);
        g_ext_frac = 0;
    }
    for (uint32_t i = 0; i < frame_count; i++) {
        uint32_t nxt = (g_ext_wp + 1U) & (EXT_PCM_CAP - 1U);
        if (nxt == g_ext_rp) break;
        g_ext_pcm_l[g_ext_wp] = stereo_frames[i * 2U];
        g_ext_pcm_r[g_ext_wp] = stereo_frames[i * 2U + 1U];
        g_ext_wp = nxt;
    }
    hda_tick(timer_get_ms());
}

void hda_tick(uint32_t now_ms) {
    /* 1. Update active note frequency */
    uint32_t lead = 0, bass = 0;
    if (!g_muted && g_volume > 0) {
        if (g_sfx_freq > 0 && (int32_t)(g_sfx_end_ms - now_ms) > 0) {
            lead = g_sfx_freq;
        } else {
            g_sfx_freq = 0;
            if (g_playing) {
                if ((now_ms - g_note_start_ms) >= 240U) {
                    g_note_start_ms = now_ms;
                    g_note_idx = (g_note_idx + 1) & 15;
                }
                lead = g_melody[g_track][g_note_idx];
                bass = g_bass[g_track][g_note_idx];
            }
        }
    }
    g_cur_freq = lead;
    g_cur_bass = bass;

    /* 2. Drive non-blocking PC Speaker fallback if enabled */
    if (use_beep() && lead > 0) {
        speaker_tone_on(lead);
        g_beep_active = true;
    } else if (g_beep_active) {
        speaker_tone_off();
        g_beep_active = false;
    }

    /* 3. Fill Intel HDA 48 kHz stereo PCM ring buffer ahead of hardware LPIB */
    if (!g_hda_running || !g_osd) return;
    uint32_t hw_bytes = *(volatile uint32_t *)(g_osd + SD_LPIB);
    uint32_t hw_frame = (hw_bytes / 4U) % HDA_PCM_FRAMES;
    int16_t *pcm = (int16_t *)(uintptr_t)HDA_PCM_ADDR;

    /* Keep ~4096 frames (85 ms) ahead so game frame spikes never underrun HDA DMA */
    uint32_t ahead = (g_write_frame + HDA_PCM_FRAMES - hw_frame) % HDA_PCM_FRAMES;
    uint32_t target = 4096U;
    if (ahead > target + 2048U) {
        g_write_frame = (hw_frame + 768U) % HDA_PCM_FRAMES;
        ahead = 768U;
    }
    if (ahead >= target) return;

    uint32_t todo = target - ahead;
    uint32_t step_lead = lead * 89478U;
    uint32_t step_bass = bass * 89478U;
    int32_t gain = (g_muted || g_volume <= 0) ? 0 : g_volume;

    bool noise_on = (!g_muted && g_volume > 0 && (int32_t)(g_noise_end_ms - now_ms) > 0);
    for (uint32_t i = 0; i < todo; i++) {
        int32_t mix_l = 0, mix_r = 0;
        if (step_lead) {
            int32_t s_lead = (int32_t)triangle_sample(g_phase_lead);
            mix_l += s_lead;
            mix_r += s_lead;
            g_phase_lead += step_lead;
        }
        if (step_bass) {
            int32_t s_bass = (int32_t)triangle_sample(g_phase_bass) / 2;
            mix_l += s_bass;
            mix_r += s_bass;
            g_phase_bass += step_bass;
        }
        if (noise_on) {
            g_noise_rng = g_noise_rng * 1664525U + 1013904223U;
            int32_t ns = ((int32_t)(g_noise_rng >> 18) - 8192);
            mix_l += ns;
            mix_r += ns;
        }
        if (g_ext_rp != g_ext_wp) {
            mix_l += (int32_t)g_ext_pcm_l[g_ext_rp];
            mix_r += (int32_t)g_ext_pcm_r[g_ext_rp];
            g_ext_frac += 15053U; /* 11025 / 48000 in 16.16 */
            while (g_ext_frac >= 65536U && g_ext_rp != g_ext_wp) {
                g_ext_frac -= 65536U;
                g_ext_rp = (g_ext_rp + 1U) & (EXT_PCM_CAP - 1U);
            }
        }
        mix_l = (mix_l * gain) / 80;
        mix_r = (mix_r * gain) / 80;
        if (mix_l > 31000) mix_l = 31000;
        if (mix_l < -31000) mix_l = -31000;
        if (mix_r > 31000) mix_r = 31000;
        if (mix_r < -31000) mix_r = -31000;
        pcm[g_write_frame * 2U]      = (int16_t)mix_l;
        pcm[g_write_frame * 2U + 1U] = (int16_t)mix_r;
        g_write_frame++;
        if (g_write_frame >= HDA_PCM_FRAMES) g_write_frame = 0;
    }
}
