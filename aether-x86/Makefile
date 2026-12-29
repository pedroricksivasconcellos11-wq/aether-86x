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
         power.c hda.c rtl8139.c rtl8169.c usb_net.c wifi_wpa2.c net.c http_codec.c tls.c ramfs.c editor.c apps.c \
         updater.c c700_drv.c aex_loader.c gui.c desktop.c shell.c
OBJS   = kernel_entry.o isr.o switch.o $(C_SRCS:.c=.o)

AEX_APPS = apps_aex/CALC.AEX apps_aex/MINICRAF.AEX apps_aex/EXTRA.AEX apps_aex/MORE.AEX \
           apps_aex/CHROME.AEX apps_aex/XPAPPS.AEX apps_aex/STUDIO.AEX apps_aex/VIDA.AEX \
           apps_aex/PORT2.AEX apps_aex/WINRAR.AEX apps_aex/MPGAME.AEX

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

kernel.elf: $(OBJS) linker.ld
	$(LD) $(LDFLAGS) $(OBJS) -o kernel.elf

kernel.bin: kernel.elf
	$(OBJCOPY) -O binary kernel.elf kernel.bin

apkg.bin: $(AEX_APPS) mkapkg.py
	python3 mkapkg.py apkg.bin $(AEX_APPS)

$(IMG): boot.bin vbe_setup.bin kernel.bin apkg.bin
	@BSIZE=$$(wc -c < boot.bin); \
	if [ "$$BSIZE" -ne 512 ]; then echo "ERRO: boot.bin deve ter exatamente 512 bytes (tem $$BSIZE)"; exit 1; fi
	@VSIZE=$$(wc -c < vbe_setup.bin); \
	echo "VBE setup size: $$VSIZE bytes (max 2048 bytes / 4 setores em LBA 1900)"; \
	if [ "$$VSIZE" -gt 2048 ]; then echo "ERRO: vbe_setup.bin excedeu 4 setores!"; exit 1; fi
	@KSIZE=$$(wc -c < kernel.bin); \
	echo "Kernel size: $$KSIZE bytes (max 393216 bytes / 768 setores)"; \
	if [ "$$KSIZE" -gt 393216 ]; then echo "ERRO: kernel.bin excedeu 768 setores!"; exit 1; fi
	@ASIZE=$$(wc -c < apkg.bin); \
	echo "APKG bundle size: $$ASIZE bytes (max 524288 bytes em LBA 800)"; \
	if [ "$$ASIZE" -gt 524288 ]; then echo "ERRO: apkg.bin excedeu 512 KB!"; exit 1; fi
	dd if=/dev/zero of=$(IMG) bs=512 count=69632 status=none
	dd if=boot.bin of=$(IMG) bs=512 count=1 conv=notrunc status=none
	dd if=kernel.bin of=$(IMG) bs=512 seek=1 conv=notrunc status=none
	dd if=apkg.bin of=$(IMG) bs=512 seek=800 conv=notrunc status=none
	dd if=vbe_setup.bin of=$(IMG) bs=512 seek=1900 conv=notrunc status=none
	python3 mkfat32.py $(IMG)
	python3 mkota_cfg.py $(IMG) kernel.bin apkg.bin updater.h
	@echo "=============================================================="
	@echo "  $(IMG) gerado com sucesso (34 MB: Boot + APKG + FAT32 + OTA)!"
	@echo "=============================================================="

$(UEFI_IMG): BOOTIA32.EFI BOOTX64.EFI kernel.bin apkg.bin mkgpt.py
	python3 mkgpt.py $(UEFI_IMG) BOOTIA32.EFI BOOTX64.EFI kernel.bin apkg.bin
	@echo "=============================================================="
	@echo "  $(UEFI_IMG) gerado com sucesso (36 MB: GPT + EFI IA32/X64)!"
	@echo "=============================================================="

run: $(IMG)
	qemu-system-i386 -drive file=$(IMG),format=raw,if=ide -m 128 \
	  -netdev user,id=n0 -device rtl8139,netdev=n0

clean:
	rm -f *.o *.elf *.bin BOOTIA32.EFI BOOTX64.EFI $(IMG) $(UEFI_IMG) apps_aex/*.AEX

.PHONY: all run clean
