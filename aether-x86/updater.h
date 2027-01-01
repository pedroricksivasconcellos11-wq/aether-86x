/*
 * Aether-x86 OS v3.5 (Compaq Presario C700 Desktop Edition)
 * Real Persistent Online Auto-Updater (HTTPS TLS 1.2 + HTTP/1.1 + Redirects + Disk Persist)
 */
#ifndef AETHER_UPDATER_H
#define AETHER_UPDATER_H

#include "types.h"

#define AETHER_VERSION_STR  "3.20.0"
#define AETHER_VERSION_CODE 426

typedef enum {
    OTA_STATUS_IDLE = 0,
    OTA_STATUS_NO_NET,
    OTA_STATUS_UP_TO_DATE,
    OTA_STATUS_INTERNET_OK_NO_SERVER,
    OTA_STATUS_AVAILABLE,
    OTA_STATUS_ERROR,
    OTA_STATUS_SUCCESS,
} ota_status_t;

typedef struct {
    ota_status_t status;
    uint32_t     remote_code;
    char         remote_version[24];
    char         bin_url[160];
    char         apkg_url[160];
    char         changelog[128];
    uint32_t     expected_crc32;
    uint32_t     expected_apkg_crc32;
    uint32_t     downloaded_bytes;
    uint32_t     downloaded_apkg_bytes;
    int          last_http_status;
    char         last_msg[128];
} ota_info_t;

void updater_init(void);
bool updater_is_auto_enabled(void);
void updater_set_auto_enabled(bool enabled);
const char *updater_get_url(void);
void updater_set_url(const char *url);
void updater_reset_url(void);
const ota_info_t *updater_get_last(void);

/* Returns human-readable message for persistent disk write status from last OTA reboot */
const char *updater_get_disk_status_msg(void);
uint8_t updater_get_disk_status_code(void);
uint32_t updater_get_installed_crc32(void);
uint32_t updater_get_installed_apkg_crc32(void);

/* Check Internet + OTA manifest */
bool updater_check_only(bool verbose);
bool updater_apply_now(bool verbose, bool force);
bool updater_run(bool verbose, bool auto_apply);
bool updater_run_ex(bool verbose, bool auto_apply, bool force);
void updater_boot_autocheck(void);

#endif
