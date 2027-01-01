#!/usr/bin/env bash
# Aether OS Custom v4.0 - Builder de ISO propria (Kernel Linux + NOSSO init + NOSSO Aero 7)
# ZERO Debian! ZERO Ubuntu! ZERO systemd! ZERO XFCE! ZERO GNOME! ZERO LightDM!
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="${WORK_DIR:-/tmp/aether-custom-work}"
OUT_ISO="${OUT_ISO:-/out/aether-custom-v4-amd64.iso}"
ALPINE_VER="3.21"
ALPINE_FULL="3.21.3"
ALPINE_URL="https://dl-cdn.alpinelinux.org/alpine/v${ALPINE_VER}/releases/x86_64/alpine-minirootfs-${ALPINE_FULL}-x86_64.tar.gz"

echo "=== [1/6] Preparando workspace do Aether OS Custom v4.0 ==="
rm -rf "$WORK_DIR"
ROOTFS="$WORK_DIR/rootfs"
ISO_DIR="$WORK_DIR/iso"
INITRD_DIR="$WORK_DIR/initrd"
mkdir -p "$ROOTFS" "$ISO_DIR/boot/grub" "$ISO_DIR/aether" "$INITRD_DIR" "$(dirname "$OUT_ISO")"

echo "=== [2/6] Baixando minirootfs minimo (apenas base musl/apk p/ kernel e drivers) ==="
curl -fsSL "$ALPINE_URL" -o "$WORK_DIR/minirootfs.tar.gz"
tar -xzf "$WORK_DIR/minirootfs.tar.gz" -C "$ROOTFS"

echo "=== [3/6] Instalando Kernel Linux, drivers Wi-Fi (C700), Xorg e Wine ==="
cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf"
mount --bind /proc "$ROOTFS/proc"
mount --bind /sys "$ROOTFS/sys"
mount --bind /dev "$ROOTFS/dev"

cleanup() {
  umount -l "$ROOTFS/dev" 2>/dev/null || true
  umount -l "$ROOTFS/sys" 2>/dev/null || true
  umount -l "$ROOTFS/proc" 2>/dev/null || true
}
trap cleanup EXIT

chroot "$ROOTFS" /bin/sh -c '
  set -e
  apk update
  apk add --no-cache \
    linux-lts \
    busybox \
    kmod \
    iproute2 \
    iw \
    wpa_supplicant \
    wireless-tools \
    util-linux-misc \
    linux-firmware-ath9k_htc \
    linux-firmware-ath10k \
    linux-firmware-rtw88 \
    linux-firmware-intel \
    linux-firmware-brcm \
    xorg-server \
    xf86-video-fbdev \
    xf86-video-vesa \
    xf86-input-libinput \
    mesa-dri-gallium \
    font-misc-misc \
    xterm \
    wine \
    firefox \
    zenity \
    gcc \
    musl-dev \
    libx11-dev \
    linux-headers \
    bash
  apk add --no-cache linux-firmware-ath11k linux-firmware-ath12k linux-firmware-cypress linux-firmware-rtl_nic linux-firmware-rtl8192 linux-firmware-rtl8xxxu linux-firmware-other || true
'

# Pacotes multimidia opcionais (nao interrompem build se ausentes no repo)
chroot "$ROOTFS" /bin/sh -c 'apk add --no-cache ristretto guvcview chocolate-doom || true'

echo "=== [4/6] Compilando NOSSO PID 1 (aether-init) e NOSSO Aero 7 Desktop ==="
mkdir -p "$ROOTFS/usr/src/aether" "$ROOTFS/usr/local/bin" "$ROOTFS/etc/aether"
cp "$SCRIPT_DIR/aether-init.c" \
   "$SCRIPT_DIR/aether-desktop-fb.c" \
   "$SCRIPT_DIR/aether-desktop-x11.c" \
   "$ROOTFS/usr/src/aether/"

chroot "$ROOTFS" /bin/sh -c '
  set -e
  gcc -O2 -Wall -Wextra /usr/src/aether/aether-init.c -o /sbin/aether-init
  gcc -O2 -Wall -Wextra /usr/src/aether/aether-desktop-fb.c -o /usr/local/bin/aether-desktop-fb
  gcc -O2 -Wall -Wextra /usr/src/aether/aether-desktop-x11.c -o /usr/local/bin/aether-desktop-x11 -lX11
  chmod 755 /sbin/aether-init /usr/local/bin/aether-desktop-fb /usr/local/bin/aether-desktop-x11
  # Remove headers/compilador pesados da imagem final para ficar rapida e leve
  apk del gcc musl-dev libx11-dev linux-headers || true
'

cp "$SCRIPT_DIR/aether-session.sh" "$ROOTFS/usr/local/bin/aether-session"
cp "$SCRIPT_DIR/aether-wifi-cli.sh" "$ROOTFS/usr/local/bin/aether-wifi-cli"
cp "$SCRIPT_DIR/aether-exe-launch.sh" "$ROOTFS/usr/local/bin/aether-exe-launch"
chmod 755 "$ROOTFS/usr/local/bin/aether-session" \
          "$ROOTFS/usr/local/bin/aether-wifi-cli" \
          "$ROOTFS/usr/local/bin/aether-exe-launch"

# Identidade 100% propria: Aether OS Custom v4.0
cat > "$ROOTFS/etc/os-release" <<'EOF'
NAME="Aether OS"
PRETTY_NAME="Aether OS Custom v4.0 (Aero 7 + Linux Kernel + Wine)"
ID=aether
VERSION_ID="4.0.0"
HOME_URL="https://github.com/pedroricksivasconcellos11-wq/aether-86x"
EOF
echo "aether-os" > "$ROOTFS/etc/hostname"
cat > "$ROOTFS/etc/motd" <<'EOF'
Bem-vindo ao Aether OS Custom v4.0 (Aero 7 + Kernel Linux + Wine)
Zero Debian / Zero XFCE / Zero systemd — PID 1 proprio (/sbin/aether-init)
EOF

# Copiar kernel antes de desmontar
cp "$ROOTFS/boot/vmlinuz-lts" "$ISO_DIR/boot/vmlinuz"

cleanup
trap - EXIT

echo "=== [5/6] Empacotando SquashFS (aether.sfs) e Initramfs proprio ==="
mksquashfs "$ROOTFS" "$ISO_DIR/aether/aether.sfs" -comp zstd -Xcompression-level 9 -noappend

mkdir -p "$INITRD_DIR/bin" "$INITRD_DIR/sbin" "$INITRD_DIR/proc" "$INITRD_DIR/sys" \
         "$INITRD_DIR/dev" "$INITRD_DIR/mnt/iso" "$INITRD_DIR/mnt/ro" \
         "$INITRD_DIR/mnt/rw" "$INITRD_DIR/newroot"

# Copia busybox estatico do Debian builder p/ montar overlayfs rapido no boot
if [[ -x /bin/busybox ]]; then
  cp /bin/busybox "$INITRD_DIR/bin/busybox"
else
  cp "$ROOTFS/bin/busybox" "$INITRD_DIR/bin/busybox"
fi
chmod 755 "$INITRD_DIR/bin/busybox"
for cmd in sh mount umount mkdir switch_root sleep echo cat ls mknod blkid findfs modprobe insmod; do
  ln -sf /bin/busybox "$INITRD_DIR/bin/$cmd"
done

# Copia modulos de storage/ISO/overlay do proprio kernel
KVER="$(ls -1 "$ROOTFS/lib/modules" | head -n 1)"
mkdir -p "$INITRD_DIR/lib/modules/$KVER"
cp -a "$ROOTFS/lib/modules/$KVER/kernel" "$INITRD_DIR/lib/modules/$KVER/" || true
cp -a "$ROOTFS/lib/modules/$KVER/modules."* "$INITRD_DIR/lib/modules/$KVER/" || true
# Garante compatibilidade caso o kernel use modulos .ko.zst ou .ko.xz com busybox-static modprobe
if find "$INITRD_DIR/lib/modules/$KVER" -name '*.ko.zst' -print -quit | grep -q .; then
  find "$INITRD_DIR/lib/modules/$KVER" -name '*.ko.zst' -exec zstd -dq --rm {} +
  for mfile in "$INITRD_DIR/lib/modules/$KVER"/modules.dep "$INITRD_DIR/lib/modules/$KVER"/modules.builtin*; do
    [ -f "$mfile" ] && sed -i 's/\.ko\.zst/.ko/g' "$mfile" || true
  done
  rm -f "$INITRD_DIR/lib/modules/$KVER"/modules.*.bin
fi
if find "$INITRD_DIR/lib/modules/$KVER" -name '*.ko.xz' -print -quit | grep -q .; then
  find "$INITRD_DIR/lib/modules/$KVER" -name '*.ko.xz' -exec xz -dq {} +
  for mfile in "$INITRD_DIR/lib/modules/$KVER"/modules.dep "$INITRD_DIR/lib/modules/$KVER"/modules.builtin*; do
    [ -f "$mfile" ] && sed -i 's/\.ko\.xz/.ko/g' "$mfile" || true
  done
  rm -f "$INITRD_DIR/lib/modules/$KVER"/modules.*.bin
fi

cat > "$INITRD_DIR/init" <<'EOF'
#!/bin/sh
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev
echo "=== Aether OS Custom v4.0: carregando modulos de boot ==="
for m in loop iso9660 squashfs overlay ahci sd_mod sr_mod usbcore ehci-hcd ehci-pci xhci-hcd xhci-pci ohci-hcd ohci-pci uhci-hcd usb-storage uas; do
  modprobe "$m" 2>/dev/null || true
done
echo "=== Procurando midia AETHER_V4 ==="

DEV=""
for i in 1 2 3 4 5 6 7 8 9 10; do
  DEV="$(blkid -L AETHER_V4 2>/dev/null || findfs LABEL=AETHER_V4 2>/dev/null || true)"
  [ -n "$DEV" ] && break
  sleep 1
done

if [ -z "$DEV" ]; then
  echo "Midia AETHER_V4 nao encontrada. Abrindo shell de emergencia..."
  exec /bin/sh
fi

mount -o ro "$DEV" /mnt/iso
mount -t squashfs -o loop,ro /mnt/iso/aether/aether.sfs /mnt/ro
mount -t tmpfs tmpfs /mnt/rw
mkdir -p /mnt/rw/upper /mnt/rw/work
mount -t overlay overlay -o lowerdir=/mnt/ro,upperdir=/mnt/rw/upper,workdir=/mnt/rw/work /newroot

exec switch_root /newroot /sbin/aether-init
EOF
chmod 755 "$INITRD_DIR/init"

(cd "$INITRD_DIR" && find . -print0 | cpio --null -ov --format=newc | gzip -9 > "$ISO_DIR/boot/initrd.img")

echo "=== [6/6] Gerando ISO bootavel hibrida BIOS + UEFI64 (AETHER_V4) ==="
cat > "$ISO_DIR/boot/grub/grub.cfg" <<'EOF'
set timeout=3
set default=0

menuentry "Aether OS Custom v4.0 (Aero 7 + Wine + Wi-Fi)" {
    linux /boot/vmlinuz quiet root=LABEL=AETHER_V4 modules=squashfs,overlay,iso9660,loop,sd_mod,sr_mod,usb_storage
    initrd /boot/initrd.img
}

menuentry "Aether OS Custom v4.0 (Modo Texto / Diagnostico)" {
    linux /boot/vmlinuz root=LABEL=AETHER_V4 nomodeset
    initrd /boot/initrd.img
}
EOF

grub-mkrescue -o "$OUT_ISO" "$ISO_DIR" -- -volid AETHER_V4
ls -lh "$OUT_ISO"
echo "=============================================================="
echo "SUCESSO! Aether OS Custom v4.0 ISO pronta: $OUT_ISO"
echo "Zero Debian / Zero XFCE / Zero systemd — 100% nosso boot!"
echo "=============================================================="
