/*
 * Aether-x86 OS - Phase 5 Unified Syscall Dispatch Implementation
 */
#include "syscall.h"
#include "posix_fs.h"
#include "kheap.h"
#include "timer.h"
#include "dyn_sym.h"
#include "sdl_lite.h"
#include "cpu.h"
#include "vga.h"

#define SYS_MAX_SLOTS 16

static AETHER_FILE *g_fd_map[SYS_MAX_SLOTS];
static uint32_t     g_call_count = 0;

void syscall_init(void) {
    for (int i = 0; i < SYS_MAX_SLOTS; i++) g_fd_map[i] = NULL;
    g_call_count = 0;
}

static int alloc_fd_slot(AETHER_FILE *fp) {
    /* Reserve 0=stdin, 1=stdout, 2=stderr */
    for (int i = 3; i < SYS_MAX_SLOTS; i++) {
        if (!g_fd_map[i]) {
            g_fd_map[i] = fp;
            return i;
        }
    }
    return -1;
}

int32_t aether_syscall(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3) {
    g_call_count++;
    switch (num) {
        case SYS_EXIT:
            return (int32_t)a1;

        case SYS_OPEN: {
            const char *path = (const char *)(uintptr_t)a1;
            const char *mode = (const char *)(uintptr_t)a2;
            if (!path) return -1;
            AETHER_FILE *fp = aether_fopen(path, mode ? mode : "rb");
            if (!fp) return -1;
            int fd = alloc_fd_slot(fp);
            if (fd < 0) {
                aether_fclose(fp);
                return -1;
            }
            return fd;
        }

        case SYS_CLOSE: {
            int fd = (int)a1;
            if (fd < 3 || fd >= SYS_MAX_SLOTS || !g_fd_map[fd]) return -1;
            int rc = aether_fclose(g_fd_map[fd]);
            g_fd_map[fd] = NULL;
            return rc;
        }

        case SYS_READ: {
            int fd = (int)a1;
            void *buf = (void *)(uintptr_t)a2;
            uint32_t len = a3;
            if (fd < 3 || fd >= SYS_MAX_SLOTS || !g_fd_map[fd] || !buf) return -1;
            return (int32_t)aether_fread(buf, 1U, len, g_fd_map[fd]);
        }

        case SYS_WRITE: {
            int fd = (int)a1;
            const uint8_t *buf = (const uint8_t *)(uintptr_t)a2;
            uint32_t len = a3;
            if (!buf) return -1;
            if (fd == 1 || fd == 2) {
                for (uint32_t i = 0; i < len; i++) vga_putc((char)buf[i]);
                return (int32_t)len;
            }
            if (fd < 3 || fd >= SYS_MAX_SLOTS || !g_fd_map[fd]) return -1;
            return (int32_t)aether_fwrite(buf, 1U, len, g_fd_map[fd]);
        }

        case SYS_LSEEK: {
            int fd = (int)a1;
            long offset = (long)(int32_t)a2;
            int whence = (int)a3;
            if (fd < 3 || fd >= SYS_MAX_SLOTS || !g_fd_map[fd]) return -1;
            if (aether_fseek(g_fd_map[fd], offset, whence) != 0) return -1;
            return (int32_t)aether_ftell(g_fd_map[fd]);
        }

        case SYS_BRK:
        case SYS_ALLOC:
            return (int32_t)(uintptr_t)kzalloc(a1);

        case SYS_FREE:
            kfree((void *)(uintptr_t)a1);
            return 0;

        case SYS_GET_TICKS_MS:
        case SYS_SDL_TICKS:
            return (int32_t)timer_get_ms();

        case SYS_SYM_FIND:
            return (int32_t)(uintptr_t)dyn_sym_find((const char *)(uintptr_t)a1);

        case SYS_SDL_POLL:
            return asdl_poll_event((asdl_event_t *)(uintptr_t)a1) ? 1 : 0;

        case SYS_FPU_INFO: {
            const cpu_info_t *ci = cpu_get_info();
            return (ci->fpu_enabled ? 1 : 0) | (ci->sse_enabled ? 2 : 0);
        }

        default:
            return -1;
    }
}

uint32_t syscall_get_count(void) {
    return g_call_count;
}

int syscall_table_size(void) {
    return 14;
}

void syscall_int80_handler(int_frame_t *frame) {
    if (!frame) return;
    frame->eax = (uint32_t)aether_syscall(frame->eax, frame->ebx, frame->ecx, frame->edx);
}

int32_t aether_int80_call(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3) {
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a1), "c"(a2), "d"(a3)
        : "memory"
    );
    return ret;
}
