/*
 * Aether-x86 OS v2.5 - Built-in Apps, Games, Tools & Normal OS Suites
 */
#ifndef AETHER_APPS_H
#define AETHER_APPS_H

#include "types.h"

void app_calc(const char *expr);
void app_calc_gui(void);
void app_matrix(void);
void app_snake(void);
void app_pong(void);
void app_paint(void);
void app_piano(void);
void app_bench(void);
void app_memhex(uint32_t addr, uint32_t len);
void app_base_conv(const char *arg);

/* Normal OS Apps added in v2.5 */
void app_calendar(void);
void app_minesweeper(void);
void app_tictactoe(void);
void app_file_manager(void);
void app_sys_monitor(void);
void app_browser(const char *initial_url);

#endif
