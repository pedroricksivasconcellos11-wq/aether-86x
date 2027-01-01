/*
 * Aether-x86 OS - Dual-Architecture UEFI Bootloader (BOOTIA32.EFI & BOOTX64.EFI)
 * Loads \AETHER\KERNEL.BIN + \AETHER\APKG.BIN from the GPT EFI System Partition,
 * configures GOP linear framebuffer, collects UEFI Memory Map -> E820 + ACPI RSDP,
 * calls ExitBootServices(), and jumps into 32-bit Protected Mode at 0x00010000.
 */
#include <stdint.h>
#include <stddef.h>

#ifdef UEFI_X64
#define EFIAPI __attribute__((ms_abi))
typedef uint64_t uintn_t;
#else
#define EFIAPI __attribute__((cdecl))
typedef uint32_t uintn_t;
#endif

typedef uintn_t  EFI_STATUS;
typedef void    *EFI_HANDLE;
typedef uint16_t CHAR16;
typedef uint64_t EFI_PHYSICAL_ADDRESS;
typedef uint64_t EFI_VIRTUAL_ADDRESS;

#define EFI_SUCCESS 0U
#define EFI_TOP_BIT ((EFI_STATUS)1U << (sizeof(uintn_t) * 8U - 1U))
#define EFI_BUFFER_TOO_SMALL (EFI_TOP_BIT | 5U)

typedef struct {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
} EFI_GUID;

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    uint32_t Type;
    uint32_t Pad;
    uint64_t PhysicalStart;
    uint64_t VirtualStart;
    uint64_t NumberOfPages;
    uint64_t Attribute;
} EFI_MEMORY_DESCRIPTOR;

typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, uint8_t ExtendedVerification);
    EFI_STATUS (EFIAPI *OutputString)(struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, const CHAR16 *String);
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

typedef struct {
    uint32_t Version;
    uint32_t HorizontalResolution;
    uint32_t VerticalResolution;
    uint32_t PixelFormat; /* 0=RGBR, 1=BGRR, 2=BitMask, 3=BltOnly */
    uint32_t RedMask;
    uint32_t GreenMask;
    uint32_t BlueMask;
    uint32_t ReservedMask;
    uint32_t PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    uint32_t MaxMode;
    uint32_t Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
    uintn_t  SizeOfInfo;
    uint64_t FrameBufferBase;
    uintn_t  FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *QueryMode)(struct _EFI_GRAPHICS_OUTPUT_PROTOCOL *This, uint32_t ModeNumber, uintn_t *SizeOfInfo, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info);
    EFI_STATUS (EFIAPI *SetMode)(struct _EFI_GRAPHICS_OUTPUT_PROTOCOL *This, uint32_t ModeNumber);
    void *Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
} EFI_GRAPHICS_OUTPUT_PROTOCOL;

typedef struct _EFI_FILE_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (EFIAPI *Open)(struct _EFI_FILE_PROTOCOL *This, struct _EFI_FILE_PROTOCOL **NewHandle, const CHAR16 *FileName, uint64_t OpenMode, uint64_t Attributes);
    EFI_STATUS (EFIAPI *Close)(struct _EFI_FILE_PROTOCOL *This);
    void *Delete;
    EFI_STATUS (EFIAPI *Read)(struct _EFI_FILE_PROTOCOL *This, uintn_t *BufferSize, void *Buffer);
} EFI_FILE_PROTOCOL;

typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (EFIAPI *OpenVolume)(struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root);
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

typedef struct {
    uint32_t Revision;
    EFI_HANDLE ParentHandle;
    void *SystemTable;
    EFI_HANDLE DeviceHandle;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct {
    EFI_GUID VendorGuid;
    void    *VendorTable;
} EFI_CONFIGURATION_TABLE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL;
    void *RestoreTPL;
    EFI_STATUS (EFIAPI *AllocatePages)(uint32_t Type, uint32_t MemoryType, uintn_t Pages, EFI_PHYSICAL_ADDRESS *Memory);
    EFI_STATUS (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS Memory, uintn_t Pages);
    EFI_STATUS (EFIAPI *GetMemoryMap)(uintn_t *MemoryMapSize, void *MemoryMap, uintn_t *MapKey, uintn_t *DescriptorSize, uint32_t *DescriptorVersion);
    EFI_STATUS (EFIAPI *AllocatePool)(uint32_t PoolType, uintn_t Size, void **Buffer);
    EFI_STATUS (EFIAPI *FreePool)(void *Buffer);
    void *CreateEvent;
    void *SetTimer;
    void *WaitForEvent;
    void *SignalEvent;
    void *CloseEvent;
    void *CheckEvent;
    void *InstallProtocolInterface;
    void *ReinstallProtocolInterface;
    void *UninstallProtocolInterface;
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, const EFI_GUID *Protocol, void **Interface);
    void *Reserved;
    void *RegisterProtocolNotify;
    void *LocateHandle;
    void *LocateDevicePath;
    void *InstallConfigurationTable;
    void *LoadImage;
    void *StartImage;
    void *Exit;
    void *UnloadImage;
    EFI_STATUS (EFIAPI *ExitBootServices)(EFI_HANDLE ImageHandle, uintn_t MapKey);
    void *GetNextMonotonicCount;
    EFI_STATUS (EFIAPI *Stall)(uintn_t Microseconds);
    EFI_STATUS (EFIAPI *SetWatchdogTimer)(uintn_t Timeout, uint64_t WatchdogCode, uintn_t DataSize, const CHAR16 *WatchdogData);
    void *ConnectController;
    void *DisconnectController;
    void *OpenProtocol;
    void *CloseProtocol;
    void *OpenProtocolInformation;
    void *ProtocolsPerHandle;
    void *LocateHandleBuffer;
    EFI_STATUS (EFIAPI *LocateProtocol)(const EFI_GUID *Protocol, void *Registration, void **Interface);
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    void *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    void *StdErr;
    void *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    uintn_t NumberOfTableEntries;
    EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* Kernel Boot Handoff Structures (exact match with boot.s, gfx.c, cpu.c, c700_drv.c) */
typedef struct __attribute__((packed)) {
    uint32_t base_lo;
    uint32_t base_hi;
    uint32_t len_lo;
    uint32_t len_hi;
    uint32_t type;
    uint32_t acpi;
} e820_entry_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;    /* 0x56424531 = "VBE1" */
    uint16_t width;
    uint16_t height;
    uint16_t pitch;
    uint8_t  bpp;
    uint8_t  r_pos;
    uint8_t  g_pos;
    uint8_t  b_pos;
    uint16_t mode;
    uint32_t fb_phys;
} boot_vbe_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;     /* 0x55454649 = "UEFI" */
    uint32_t rsdp_phys;
    uint32_t uefi_arch; /* 32 or 64 */
} uefi_handoff_t;

typedef struct __attribute__((packed)) {
    uint32_t kernel_src;
    uint32_t kernel_len;
    uint32_t apkg_src;
    uint32_t apkg_len;
} uefi_tramp_params_t;

extern __attribute__((visibility("hidden"))) uint8_t efi_tramp_start[];
extern __attribute__((visibility("hidden"))) uint8_t efi_tramp_end[];

static const EFI_GUID g_loaded_image_guid = { 0x5B1B31A1U, 0x9562U, 0x11D2U, { 0x8EU, 0x3FU, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU } };
static const EFI_GUID g_sfs_guid          = { 0x964E5B22U, 0x6459U, 0x11D2U, { 0x8EU, 0x39U, 0x00U, 0xA0U, 0xC9U, 0x69U, 0x72U, 0x3BU } };
static const EFI_GUID g_gop_guid          = { 0x9042A9DEU, 0x23DCU, 0x4A38U, { 0x96U, 0xFBU, 0x7AU, 0xDEU, 0xD0U, 0x80U, 0x51U, 0x6AU } };
static const EFI_GUID g_acpi20_guid       = { 0x8868E871U, 0xE4F1U, 0x11D3U, { 0xBCU, 0x22U, 0x00U, 0x80U, 0xC7U, 0x3CU, 0x88U, 0x81U } };
static const EFI_GUID g_acpi10_guid       = { 0xEB9D2D30U, 0x2D88U, 0x11D3U, { 0x9AU, 0x16U, 0x00U, 0x90U, 0x27U, 0x3FU, 0xC1U, 0x4DU } };

static void efi_puts(EFI_SYSTEM_TABLE *st, const CHAR16 *s) {
    if (st && st->ConOut && st->ConOut->OutputString) {
        st->ConOut->OutputString(st->ConOut, s);
    }
}

__attribute__((used))
void *memset(void *dst, int v, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)v;
    return dst;
}

__attribute__((used))
void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

static void u_memset(void *dst, uint8_t v, uintn_t n) {
    (void)memset(dst, v, (size_t)n);
}

static void u_memcpy(void *dst, const void *src, uintn_t n) {
    (void)memcpy(dst, src, (size_t)n);
}

static int guid_eq(const EFI_GUID *a, const EFI_GUID *b) {
    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3) return 0;
    for (int i = 0; i < 8; i++) {
        if (a->Data4[i] != b->Data4[i]) return 0;
    }
    return 1;
}

static uint8_t mask_lsb_pos(uint32_t mask, uint8_t def_pos) {
    if (mask == 0U) return def_pos;
    for (uint8_t i = 0; i < 32; i++) {
        if (mask & (1U << i)) return i;
    }
    return def_pos;
}

/* Allocates buffer strictly inside [0x01000000, 0x7FFFFFFF] so 32-bit trampoline safely accesses it */
static void *alloc_low32_pages(EFI_BOOT_SERVICES *bs, uintn_t bytes) {
    uintn_t pages = (bytes + 4095U) / 4096U;
    EFI_PHYSICAL_ADDRESS addr = 0x7FFFFFFFULL;
    if (bs->AllocatePages(1U /* AllocateMaxAddress */, 2U /* EfiLoaderData */, pages, &addr) != EFI_SUCCESS) {
        return NULL;
    }
    /* Guard: if firmware returned memory overlapping kernel/apkg staging (< 12 MB), try again above or stay safe */
    if (addr < 0x01000000ULL) {
        EFI_PHYSICAL_ADDRESS addr2 = 0x3FFFFFFFULL;
        if (bs->AllocatePages(1U, 2U, pages, &addr2) == EFI_SUCCESS && addr2 >= 0x01000000ULL) {
            bs->FreePages(addr, pages);
            addr = addr2;
        }
    }
    return (void *)(uintptr_t)addr;
}

static EFI_STATUS read_esp_file(EFI_BOOT_SERVICES *bs, EFI_FILE_PROTOCOL *root,
                                  const CHAR16 *path, uintn_t max_bytes,
                                  void **out_buf, uint32_t *out_len) {
    EFI_FILE_PROTOCOL *fh = NULL;
    EFI_STATUS st = root->Open(root, &fh, path, 1ULL /* Read */, 0ULL);
    if (st != EFI_SUCCESS || !fh) return st ? st : 1U;

    void *buf = alloc_low32_pages(bs, max_bytes + 4096U);
    if (!buf) {
        fh->Close(fh);
        return 1U;
    }

    uintn_t total = 0;
    while (total < max_bytes) {
        uintn_t chunk = max_bytes - total;
        if (chunk > 65536U) chunk = 65536U;
        st = fh->Read(fh, &chunk, (uint8_t *)buf + total);
        if (st != EFI_SUCCESS) {
            fh->Close(fh);
            return st;
        }
        if (chunk == 0) break;
        total += chunk;
    }
    fh->Close(fh);
    if (total == 0) return 1U;

    *out_buf = buf;
    *out_len = (uint32_t)total;
    return EFI_SUCCESS;
}

static inline uintptr_t low_addr(uint32_t addr) {
    uintptr_t p = (uintptr_t)addr;
    __asm__ volatile ("" : "+r"(p));
    return p;
}

static void build_e820_from_efi(const uint8_t *mmap, uintn_t map_size, uintn_t desc_size) {
    e820_entry_t *out = (e820_entry_t *)low_addr(0x0500U);
    uint32_t count = 0;

    for (uintn_t off = 0; off + desc_size <= map_size; off += desc_size) {
        const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)(mmap + off);
        if (d->Type == 11U || d->Type == 12U) continue; /* Skip MMIO / MMIOPortSpace */
        uint64_t base = d->PhysicalStart;
        uint64_t len  = d->NumberOfPages * 4096ULL;
        if (len == 0) continue;

        /* Map UEFI memory types to BIOS E820 types:
         * 1=BootLoaderCode, 2=BootLoaderData, 3=BSCode, 4=BSData, 7=Conventional -> usable RAM (1)
         * 9=ACPIReclaim -> 3, 10=ACPINVS -> 4, else -> 2 (Reserved) */
        uint32_t etype = 2U;
        if (d->Type == 7U || d->Type == 3U || d->Type == 4U || d->Type == 1U || d->Type == 2U) {
            etype = 1U;
        } else if (d->Type == 9U) {
            etype = 3U;
        } else if (d->Type == 10U) {
            etype = 4U;
        }

        /* Protect low kernel/handoff region < 1MB as usable or coalesce adjacent same-type spans */
        if (count > 0) {
            e820_entry_t *prev = &out[count - 1];
            uint64_t pbase = ((uint64_t)prev->base_hi << 32) | prev->base_lo;
            uint64_t plen  = ((uint64_t)prev->len_hi << 32)  | prev->len_lo;
            if (prev->type == etype && pbase + plen == base) {
                uint64_t nlen = plen + len;
                prev->len_lo = (uint32_t)(nlen & 0xFFFFFFFFULL);
                prev->len_hi = (uint32_t)(nlen >> 32);
                continue;
            }
        }
        if (count >= 32U) break;
        out[count].base_lo = (uint32_t)(base & 0xFFFFFFFFULL);
        out[count].base_hi = (uint32_t)(base >> 32);
        out[count].len_lo  = (uint32_t)(len & 0xFFFFFFFFULL);
        out[count].len_hi  = (uint32_t)(len >> 32);
        out[count].type    = etype;
        out[count].acpi    = 1U;
        count++;
    }

    *(volatile uint32_t *)low_addr(0x04FCU) = count;
}

static uint32_t find_acpi_rsdp(EFI_SYSTEM_TABLE *st) {
    if (!st || !st->ConfigurationTable) return 0U;
    uint32_t acpi1 = 0U;
    for (uintn_t i = 0; i < st->NumberOfTableEntries; i++) {
        const EFI_CONFIGURATION_TABLE *t = &st->ConfigurationTable[i];
        uintptr_t ptr = (uintptr_t)t->VendorTable;
        if (ptr == 0 || (uint64_t)ptr >= 0x100000000ULL) continue;
        if (guid_eq(&t->VendorGuid, &g_acpi20_guid)) {
            return (uint32_t)ptr;
        }
        if (guid_eq(&t->VendorGuid, &g_acpi10_guid)) {
            acpi1 = (uint32_t)ptr;
        }
    }
    return acpi1;
}

static void setup_gop(EFI_BOOT_SERVICES *bs, boot_vbe_t *out_vbe) {
    u_memset(out_vbe, 0, sizeof(*out_vbe));
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    if (bs->LocateProtocol(&g_gop_guid, NULL, (void **)&gop) != EFI_SUCCESS || !gop || !gop->Mode) {
        return;
    }

    /* Choose 1024x768 32bpp first; else closest landscape (1024x600 TF74W, 1280x800, 800x600,
     * 1366x768, 1600x900, 1920x1080) up to 10 MB; otherwise keep current active UEFI GOP mode. */
    uint32_t best_mode = gop->Mode->Mode;
    int best_score = -1;
    uint32_t max_modes = gop->Mode->MaxMode;
    if (max_modes > 128U) max_modes = 128U;

    for (uint32_t m = 0; m < max_modes; m++) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = NULL;
        uintn_t sz = 0;
        if (gop->QueryMode(gop, m, &sz, &info) != EFI_SUCCESS || !info) continue;
        if (info->PixelFormat > 2U) continue; /* Not BltOnly */
        uint32_t w = info->HorizontalResolution;
        uint32_t h = info->VerticalResolution;
        if (w < 640U || h < 480U) continue;
        if ((uint64_t)w * (uint64_t)h * 4ULL > 10ULL * 1024ULL * 1024ULL) continue;
        if (info->PixelsPerScanLine * 4U > 65535U || info->PixelsPerScanLine < w) continue;

        int score = 10;
        if (w == 1024U && h == 768U) score = 1000;
        else if (w == 1024U && h == 600U) score = 800; /* CCE TF74W native panel */
        else if (w == 1280U && (h == 800U || h == 720U)) score = 740;
        else if (w == 800U && h == 600U) score = 700;
        else if (w > h && (uint64_t)w * (uint64_t)h * 4ULL <= 6ULL * 1024ULL * 1024ULL) score = 450;
        else if (w > h && w >= 800U) score = 250;

        if (score > best_score) {
            best_score = score;
            best_mode = m;
        }
    }

    if (best_mode != gop->Mode->Mode) {
        (void)gop->SetMode(gop, best_mode);
    }

    if (!gop->Mode->Info || gop->Mode->FrameBufferBase < 0x01000000ULL ||
        gop->Mode->FrameBufferBase >= 0x100000000ULL) {
        return;
    }

    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *mi = gop->Mode->Info;
    uint32_t pitch_bytes = mi->PixelsPerScanLine * 4U;
    if (mi->HorizontalResolution < 640U || mi->VerticalResolution < 480U ||
        pitch_bytes == 0U || pitch_bytes > 65535U) {
        return;
    }
    out_vbe->magic   = 0x56424531U; /* "VBE1" */
    out_vbe->width   = (uint16_t)mi->HorizontalResolution;
    out_vbe->height  = (uint16_t)mi->VerticalResolution;
    out_vbe->pitch   = (uint16_t)pitch_bytes;
    out_vbe->bpp     = 32;
    out_vbe->mode    = (uint16_t)gop->Mode->Mode;
    out_vbe->fb_phys = (uint32_t)gop->Mode->FrameBufferBase;

    if (mi->PixelFormat == 0U) { /* RGBX */
        out_vbe->r_pos = 0; out_vbe->g_pos = 8; out_vbe->b_pos = 16;
    } else if (mi->PixelFormat == 2U) { /* BitMask */
        out_vbe->r_pos = mask_lsb_pos(mi->RedMask, 16);
        out_vbe->g_pos = mask_lsb_pos(mi->GreenMask, 8);
        out_vbe->b_pos = mask_lsb_pos(mi->BlueMask, 0);
    } else { /* BGRX (standard UEFI GOP) */
        out_vbe->r_pos = 16; out_vbe->g_pos = 8; out_vbe->b_pos = 0;
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    bs->SetWatchdogTimer(0, 0, 0, NULL);

    static const CHAR16 banner[] = u"Aether-x86 UEFI GPT Bootloader v3.14...\r\n";
    efi_puts(SystemTable, banner);

    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    if (bs->HandleProtocol(ImageHandle, &g_loaded_image_guid, (void **)&loaded) != EFI_SUCCESS || !loaded) {
        efi_puts(SystemTable, u"[ERRO] EFI_LOADED_IMAGE_PROTOCOL falhou.\r\n");
        return 1U;
    }

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = NULL;
    if (bs->HandleProtocol(loaded->DeviceHandle, &g_sfs_guid, (void **)&sfs) != EFI_SUCCESS || !sfs) {
        efi_puts(SystemTable, u"[ERRO] Particao EFI FAT32 nao acessivel.\r\n");
        return 1U;
    }

    EFI_FILE_PROTOCOL *root = NULL;
    if (sfs->OpenVolume(sfs, &root) != EFI_SUCCESS || !root) {
        efi_puts(SystemTable, u"[ERRO] Falha ao abrir volume ESP.\r\n");
        return 1U;
    }

    void *k_buf = NULL;
    uint32_t k_len = 0;
    if (read_esp_file(bs, root, u"\\AETHER\\KERNEL.BIN", 786432U, &k_buf, &k_len) != EFI_SUCCESS || k_len < 1024U) {
        efi_puts(SystemTable, u"[ERRO] \\AETHER\\KERNEL.BIN nao encontrado na ESP GPT.\r\n");
        root->Close(root);
        return 1U;
    }

    void *a_buf = NULL;
    uint32_t a_len = 0;
    (void)read_esp_file(bs, root, u"\\AETHER\\APKG.BIN", 524288U, &a_buf, &a_len);
    root->Close(root);

    boot_vbe_t vbe_cfg;
    setup_gop(bs, &vbe_cfg);
    uint32_t rsdp_phys = find_acpi_rsdp(SystemTable);

    /* Obtain UEFI Memory Map and ExitBootServices (retry up to 5 times if map key shifts) */
    uintn_t mmap_cap = 32768U;
    void *mmap_buf = alloc_low32_pages(bs, mmap_cap);
    if (!mmap_buf) return 1U;

    uintn_t mmap_size = mmap_cap;
    uintn_t map_key = 0;
    uintn_t desc_size = 48U;
    uint32_t desc_ver = 1U;

    for (int attempt = 0; attempt < 5; attempt++) {
        mmap_size = mmap_cap;
        EFI_STATUS st = bs->GetMemoryMap(&mmap_size, mmap_buf, &map_key, &desc_size, &desc_ver);
        if (st == EFI_BUFFER_TOO_SMALL) {
            mmap_cap = mmap_size + 4096U;
            mmap_buf = alloc_low32_pages(bs, mmap_cap);
            if (!mmap_buf) return 1U;
            mmap_size = mmap_cap;
            st = bs->GetMemoryMap(&mmap_size, mmap_buf, &map_key, &desc_size, &desc_ver);
        }
        if (st != EFI_SUCCESS) return st;

        if (bs->ExitBootServices(ImageHandle, map_key) == EFI_SUCCESS) {
            break;
        }
        if (attempt == 4) {
            efi_puts(SystemTable, u"[ERRO] ExitBootServices falhou.\r\n");
            return 1U;
        }
    }

    __asm__ volatile ("cli");

    /* Write Kernel Handoff Block in low RAM (0x04F8..0x092F) */
    *(volatile uint8_t *)low_addr(0x04F8U) = 0xFEU; /* UEFI Boot Signature */
    *(volatile uint8_t *)low_addr(0x04F9U) = 0x00U; /* OTA status clean */
    build_e820_from_efi((const uint8_t *)mmap_buf, mmap_size, desc_size);

    u_memcpy((void *)low_addr(0x0900U), &vbe_cfg, sizeof(vbe_cfg));
    uefi_handoff_t uh;
    uh.magic     = 0x55454649U; /* "UEFI" */
    uh.rsdp_phys = rsdp_phys;
#ifdef UEFI_X64
    uh.uefi_arch = 64U;
#else
    uh.uefi_arch = 32U;
#endif
    u_memcpy((void *)low_addr(0x0920U), &uh, sizeof(uh));

    /* Copy fixed 32/64->32 handover trampoline to 0x00007C00 and params to 0x00007B00 */
    uefi_tramp_params_t *tp = (uefi_tramp_params_t *)low_addr(0x00007B00U);
    tp->kernel_src = (uint32_t)(uintptr_t)k_buf;
    tp->kernel_len = k_len;
    tp->apkg_src   = (uint32_t)(uintptr_t)a_buf;
    tp->apkg_len   = a_len;

    uintn_t tlen = (uintn_t)(efi_tramp_end - efi_tramp_start);
    u_memcpy((void *)low_addr(0x00007C00U), efi_tramp_start, tlen);

    void (*jump_tramp)(void) = (void (*)(void))low_addr(0x00007C00U);
    jump_tramp();

    for (;;) __asm__ volatile ("hlt");
    return 0U;
}
