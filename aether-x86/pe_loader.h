/*
 * Aether-x86 OS - Phase 6 PE32 (Windows .EXE/.DLL) Inspector
 * Reads and validates DOS MZ + PE32 headers and reports required Windows DLLs
 * and missing runtime subsystems (Win32, Direct3D, OpenGL, DirectSound).
 */
#ifndef AETHER_PE_LOADER_H
#define AETHER_PE_LOADER_H

#include "types.h"

#define PE_MAX_DLLS 16

typedef struct {
    bool     valid;
    uint16_t machine;       /* 0x014C = i386, 0x8664 = AMD64 */
    uint16_t num_sections;
    uint32_t entry_rva;
    uint32_t image_base;
    uint32_t image_size;
    uint16_t subsystem;     /* 2 = GUI, 3 = Console */
    bool     needs_d3d;
    bool     needs_opengl;
    bool     needs_dsound;
    bool     needs_win32;
    bool     needs_network;
    int      dll_count;
    char     dlls[PE_MAX_DLLS][24];
    char     error[64];
} pe32_info_t;

bool pe32_inspect_mem(const void *buf, uint32_t len, pe32_info_t *out);
bool pe32_inspect_file(const char *fat32_path, pe32_info_t *out);

#endif
