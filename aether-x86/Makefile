# Aether-x86 OS v3.14 (Compaq Presario C700 Graphical Desktop Edition)
# Bare-Metal x86 Kernel + Dynamic External .AEX Application Package (APKG / FAT32)

AS      = as
CC      = gcc
LD      = ld
OBJCOPY = objcopy

ASFLAGS = --32
CFLAGS  = -m32 -march=i486 -mtune=generic -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-pie \
          -fno-stack-protector -mno-sse -mno-mmx -Wall -Wextra -Os -I.
AEX_CFLAGS = $(CFLAGS) -DAEX_APP
LDFLAGS = -m elf_i386 -T linker.ld -nostdlib

C_SRCS = main.c string.c vga.c gfx.c idt.c timer.c keyboard.c mouse.c touch.c cpu.c \
         paging.c kheap.c sched.c pci.c ata.c disk.c fat32.c \
         power.c hda.c rtl8139.c rtl8169.c usb_net.c wifi_wpa2.c wifi_pci.c net.c http_codec.c tls.c ramfs.c editor.c apps.c libc_shim.c libm_fpu.c posix_fs.c elf_loader.c dyn_sym.c sdl_lite.c syscall.c pe_loader.c gpu_probe.c \
         updater.c c700_drv.c aex_loader.c gui.c desktop.c shell.c
OBJS   = kernel_entry.o isr.o switch.o $(C_SRCS:.c=.o)

AEX_APPS = apps_aex/CALC.AEX apps_aex/MINICRAF.AEX apps_aex/EXTRA.AEX apps_aex/MORE.AEX \
           apps_aex/CHROME.AEX apps_aex/XPAPPS.AEX apps_aex/STUDIO.AEX apps_aex/VIDA.AEX \
           apps_aex/PORT2.AEX apps_aex/WINRAR.AEX apps_aex/MPGAME.AEX apps_aex/TOOLS.AEX \
           apps_aex/ARCADE.AEX apps_aex/STORE.AEX apps_aex/APPS100.AEX apps_aex/CS.AEX \
           apps_aex/EXEPORTR.AEX apps_aex/FOTOS.AEX doom_data/DOOM.AEX

IMG      = aether-x86-c700.img
UEFI_IMG = aether-x86-uefi-gpt.img

UEFI_CFLAGS_COMMON = -ffreestanding -nostdlib -fno-builtin -fno-stack-protector -Wall -Wextra -Os -I.
UEFI32_CFLAGS      = -m32 -march=i486 -fno-pic -fno-pie $(UEFI_CFLAGS_COMMON)
UEFI64_CFLAGS      = -m64 -mabi=ms -fpic -mcmodel=small -mno-red-zone -fno-asynchronous-unwind-tables -DUEFI_X64 $(UEFI_CFLAGS_COMMON)

all: $(IMG) $(UEFI_IMG)

boot.o: boot.s
	$(AS) $(ASFLAGS) boot.s -o boot.o

boot.elf: boot.o boot.ld
	$(LD) -m elf_i386 -T boot.ld -nostdlib boot.o -o boot.elf

boot.bin: boot.elf
	$(OBJCOPY) -O binary boot.elf boot.bin

vbe_setup.o: vbe_setup.s
	$(AS) $(ASFLAGS) vbe_setup.s -o vbe_setup.o

vbe_setup.elf: vbe_setup.o vbe.ld
	$(LD) -m elf_i386 -T vbe.ld -nostdlib vbe_setup.o -o vbe_setup.elf

vbe_setup.bin: vbe_setup.elf
	$(OBJCOPY) -O binary vbe_setup.elf vbe_setup.bin

kernel_entry.o: kernel_entry.s
	$(CC) -m32 -x assembler-with-cpp -c kernel_entry.s -o kernel_entry.o

isr.o: isr.s
	$(AS) $(ASFLAGS) isr.s -o isr.o

switch.o: switch.s
	$(AS) $(ASFLAGS) switch.s -o switch.o

uefi_boot32.o: uefi_boot.c
	$(CC) $(UEFI32_CFLAGS) -c uefi_boot.c -o uefi_boot32.o

efi_stub32.o: efi_stub32.s
	$(CC) -m32 -x assembler-with-cpp -c efi_stub32.s -o efi_stub32.o

uefi32.elf: uefi_boot32.o efi_stub32.o efi32.ld
	$(LD) -m elf_i386 -T efi32.ld -nostdlib --no-warn-rwx-segments -q uefi_boot32.o efi_stub32.o -o uefi32.elf

BOOTIA32.EFI: uefi32.elf mkefi.py
	python3 mkefi.py uefi32.elf BOOTIA32.EFI

uefi_boot64.o: uefi_boot.c
	$(CC) $(UEFI64_CFLAGS) -c uefi_boot.c -o uefi_boot64.o

efi_stub64.o: efi_stub64.s
	$(CC) -m64 -x assembler-with-cpp -c efi_stub64.s -o efi_stub64.o

uefi64.elf: uefi_boot64.o efi_stub64.o efi64.ld
	$(LD) -m elf_x86_64 -T efi64.ld -nostdlib --no-warn-rwx-segments -q uefi_boot64.o efi_stub64.o -o uefi64.elf

BOOTX64.EFI: uefi64.elf mkefi.py
	python3 mkefi.py uefi64.elf BOOTX64.EFI

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

%.aex.o: %.c
	$(CC) $(AEX_CFLAGS) -c $< -o $@

aex_crt.o: aex_crt.c
	$(CC) $(CFLAGS) -c aex_crt.c -o aex_crt.o

apps_aex/CALC.AEX: app_calc_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_calc_ext.o aex_crt.o -o calc.elf
	$(OBJCOPY) -O binary calc.elf $@

apps_aex/MINICRAF.AEX: minicraft.aex.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib minicraft.aex.o aex_crt.o -o minicraf.elf
	$(OBJCOPY) -O binary minicraf.elf $@

apps_aex/EXTRA.AEX: extra_apps.aex.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib extra_apps.aex.o aex_crt.o -o extra.elf
	$(OBJCOPY) -O binary extra.elf $@

apps_aex/MORE.AEX: more_apps.aex.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib more_apps.aex.o aex_crt.o -o more.elf
	$(OBJCOPY) -O binary more.elf $@

apps_aex/CHROME.AEX: browser_gui.aex.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib browser_gui.aex.o aex_crt.o -o chrome.elf
	$(OBJCOPY) -O binary chrome.elf $@

apps_aex/XPAPPS.AEX: xp_apps.aex.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib xp_apps.aex.o aex_crt.o -o xpapps.elf
	$(OBJCOPY) -O binary xpapps.elf $@

apps_aex/STUDIO.AEX: app_studio_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_studio_ext.o aex_crt.o -o studio.elf
	$(OBJCOPY) -O binary studio.elf $@

apps_aex/VIDA.AEX: app_vida_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_vida_ext.o aex_crt.o -o vida.elf
	$(OBJCOPY) -O binary vida.elf $@

apps_aex/PORT2.AEX: app_port2_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_port2_ext.o aex_crt.o -o port2.elf
	$(OBJCOPY) -O binary port2.elf $@

apps_aex/WINRAR.AEX: app_winrar_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_winrar_ext.o aex_crt.o -o winrar.elf
	$(OBJCOPY) -O binary winrar.elf $@

apps_aex/MPGAME.AEX: app_mp_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_mp_ext.o aex_crt.o -o mpgame.elf
	$(OBJCOPY) -O binary mpgame.elf $@

apps_aex/TOOLS.AEX: app_tools_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_tools_ext.o aex_crt.o -o tools.elf
	$(OBJCOPY) -O binary tools.elf $@

apps_aex/ARCADE.AEX: app_arcade_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_arcade_ext.o aex_crt.o -o arcade.elf
	$(OBJCOPY) -O binary arcade.elf $@

apps_aex/STORE.AEX: app_store_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_store_ext.o aex_crt.o -o store.elf
	$(OBJCOPY) -O binary store.elf $@

app_100_ext.o: app_100_ext.c app100_core.h app100_cat0.h app100_cat1.h app100_cat2.h app100_cat3.h app100_cat4.h aex_abi.h
	$(CC) $(AEX_CFLAGS) -c app_100_ext.c -o app_100_ext.o

apps_aex/APPS100.AEX: app_100_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_100_ext.o aex_crt.o -o apps100.elf
	$(OBJCOPY) -O binary apps100.elf $@

app_cs_ext.o: app_cs_ext.c aex_abi.h keyboard.h string.h
	$(CC) $(AEX_CFLAGS) -c app_cs_ext.c -o app_cs_ext.o

apps_aex/CS.AEX: app_cs_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_cs_ext.o aex_crt.o -o cs.elf
	$(OBJCOPY) -O binary cs.elf $@

app_exeport_ext.o: app_exeport_ext.c aex_abi.h keyboard.h string.h
	$(CC) $(AEX_CFLAGS) -c app_exeport_ext.c -o app_exeport_ext.o

apps_aex/EXEPORTR.AEX: app_exeport_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_exeport_ext.o aex_crt.o -o exeportr.elf
	$(OBJCOPY) -O binary exeportr.elf $@

app_fotos_ext.o: app_fotos_ext.c aex_abi.h keyboard.h string.h
	$(CC) $(AEX_CFLAGS) -c app_fotos_ext.c -o app_fotos_ext.o

apps_aex/FOTOS.AEX: app_fotos_ext.o aex_crt.o aex.ld
	@mkdir -p apps_aex
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_fotos_ext.o aex_crt.o -o fotos.elf
	$(OBJCOPY) -O binary fotos.elf $@

app_doom_ext.o: app_doom_ext.c doom_src/PureDOOM.h aex_abi.h
	$(CC) $(AEX_CFLAGS) -w -c app_doom_ext.c -o app_doom_ext.o

doom_data/DOOM.AEX: app_doom_ext.o aex_crt.o aex.ld
	@mkdir -p doom_data
	$(LD) -m elf_i386 -T aex.ld -nostdlib app_doom_ext.o aex_crt.o -o doom.elf
	$(OBJCOPY) -O binary doom.elf $@

bin_elf/HELLO.ELF: hello_elf.c hello_elf.ld
	@mkdir -p bin_elf
	$(CC) -m32 -march=i486 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector -fPIE -Os -c hello_elf.c -o hello_elf.o
	$(LD) -m elf_i386 -T hello_elf.ld -nostdlib --no-warn-rwx-segments hello_elf.o -o $@

bin_elf/HELLO64.ELF: hello64_elf.c hello64_elf.ld
	@mkdir -p bin_elf
	$(CC) -m64 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector -mno-red-zone -Os -c hello64_elf.c -o hello64_elf.o
	$(LD) -m elf_x86_64 -T hello64_elf.ld -nostdlib --no-warn-rwx-segments hello64_elf.o -o $@

kernel.elf: $(OBJS) linker.ld
	$(LD) $(LDFLAGS) $(OBJS) -o kernel.elf

kernel.bin: kernel.elf
	$(OBJCOPY) -O binary kernel.elf kernel.bin

apkg.bin: $(AEX_APPS) mkapkg.py
	python3 mkapkg.py apkg.bin $(AEX_APPS)

$(IMG): boot.bin vbe_setup.bin kernel.bin apkg.bin doom_data/DOOM.AEX apps_aex/APPS100.AEX bin_elf/HELLO.ELF bin_elf/HELLO64.ELF
	@BSIZE=$$(wc -c < boot.bin); \
	if [ "$$BSIZE" -ne 512 ]; then echo "ERRO: boot.bin deve ter exatamente 512 bytes (tem $$BSIZE)"; exit 1; fi
	@VSIZE=$$(wc -c < vbe_setup.bin); \
	echo "VBE/Stage-2 size: $$VSIZE bytes (max 2048 bytes / 4 setores em LBA 2700)"; \
	if [ "$$VSIZE" -gt 2048 ]; then echo "ERRO: vbe_setup.bin excedeu 4 setores!"; exit 1; fi
	@KSIZE=$$(wc -c < kernel.bin); \
	echo "Kernel size: $$KSIZE bytes (max 786432 bytes / 1536 setores em 0x00A00000)"; \
	if [ "$$KSIZE" -gt 786432 ]; then echo "ERRO: kernel.bin excedeu 1536 setores!"; exit 1; fi
	@ASIZE=$$(wc -c < apkg.bin); \
	echo "APKG bundle size: $$ASIZE bytes (max 524288 bytes em LBA 1600)"; \
	if [ "$$ASIZE" -gt 524288 ]; then echo "ERRO: apkg.bin excedeu 512 KB!"; exit 1; fi
	dd if=/dev/zero of=$(IMG) bs=512 count=71680 status=none
	dd if=boot.bin of=$(IMG) bs=512 count=1 conv=notrunc status=none
	dd if=kernel.bin of=$(IMG) bs=512 seek=1 conv=notrunc status=none
	dd if=apkg.bin of=$(IMG) bs=512 seek=1600 conv=notrunc status=none
	dd if=vbe_setup.bin of=$(IMG) bs=512 seek=2700 conv=notrunc status=none
	python3 mkfat32.py $(IMG)
	python3 mkota_cfg.py $(IMG) kernel.bin apkg.bin updater.h
	@echo "=============================================================="
	@echo "  $(IMG) gerado com sucesso (35 MB: High-Mem 768KB Kernel + APKG + FAT32@4096 + OTA)!"
	@echo "=============================================================="

$(UEFI_IMG): BOOTIA32.EFI BOOTX64.EFI kernel.bin apkg.bin doom_data/DOOM.AEX apps_aex/APPS100.AEX mkgpt.py
	python3 mkgpt.py $(UEFI_IMG) BOOTIA32.EFI BOOTX64.EFI kernel.bin apkg.bin
	@echo "=============================================================="
	@echo "  $(UEFI_IMG) gerado com sucesso (36 MB: GPT + EFI IA32/X64)!"
	@echo "=============================================================="

run: $(IMG)
	qemu-system-i386 -drive file=$(IMG),format=raw,if=ide -m 128 \
	  -netdev user,id=n0 -device rtl8139,netdev=n0

clean:
	rm -f *.o *.elf *.bin BOOTIA32.EFI BOOTX64.EFI $(IMG) $(UEFI_IMG) apps_aex/*.AEX doom_data/DOOM.AEX

.PHONY: all run clean
