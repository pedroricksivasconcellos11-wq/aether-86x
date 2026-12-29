/*
 * Aether-x86 OS v2.0 - Interactive Shell
 */
#ifndef AETHER_SHELL_H
#define AETHER_SHELL_H

void shell_init(void);
void shell_exec(const char *raw_line);
void shell_run(void);

#endif
