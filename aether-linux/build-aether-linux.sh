#!/usr/bin/env bash
# Aether OS (Linux + Wine Edition) - Builder real de ISO bootavel BIOS + UEFI64
# Baseado em Debian 12 (Bookworm) com multiarch i386 + Wine + drivers Wi-Fi reais
# (ath5k/ath9k para Compaq Presario C700, b43 Broadcom, Realtek, Intel) + Aero 7.
set -euo pipefail

if [[ "${EUID:-$(id -u)}" -ne 0 ]]; then
  echo "Execute como root: sudo bash build-aether-linux.sh"
  exit 1
fi

# Resolver SCRIPT_DIR ANTES de qualquer cd!
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="${WORK_DIR:-$(pwd)/build-work}"
OUT_ISO="${OUT_ISO:-$(pwd)/aether-linux-wine-amd64.iso}"

echo "[1/5] Instalando ferramentas de build (live-build + keyring Debian)..."
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
  live-build debootstrap debian-archive-keyring xorriso squashfs-tools \
  grub-pc-bin grub-efi-amd64-bin mtools dosfstools ca-certificates

mkdir -p "$WORK_DIR"
cd "$WORK_DIR"
rm -rf config auto local .build binary chroot

echo "[2/5] Configurando Debian 12 Bookworm (BIOS + UEFI64, main contrib non-free non-free-firmware)..."
lb config \
  --mode debian \
  --distribution bookworm \
  --architecture amd64 \
  --linux-flavours amd64 \
  --archive-areas "main contrib non-free non-free-firmware" \
  --mirror-bootstrap "http://deb.debian.org/debian/" \
  --mirror-chroot "http://deb.debian.org/debian/" \
  --mirror-binary "http://deb.debian.org/debian/" \
  --mirror-chroot-security "http://security.debian.org/debian-security/" \
  --mirror-binary-security "http://security.debian.org/debian-security/" \
  --keyring-packages debian-archive-keyring \
  --binary-images iso-hybrid \
  --bootloaders "syslinux,grub-efi" \
  --bootappend-live "boot=live components quiet splash locales=pt_BR.UTF-8 keyboard-layouts=br" \
  --iso-application "Aether OS Linux + Wine" \
  --iso-volume "AETHER_WINE" \
  --debian-installer false \
  --memtest none \
  --apt-recommends false \
  --apt-indices false

mkdir -p config/package-lists config/hooks/live \
         config/includes.chroot/usr/local/bin \
         config/includes.chroot/usr/share/applications

echo "[3/5] Definindo pacotes (Kernel + Wi-Fi C700 + Wine32/64 + Navegador + DOOM)..."
cat > config/package-lists/aether.list.chroot <<'EOF'
linux-image-amd64
live-boot
systemd-sysv
sudo
locales
# Wi-Fi e Rede reais (Compaq C700 Atheros AR5007EG/AR2425, Broadcom, Realtek, Intel)
firmware-linux-free
firmware-linux-nonfree
firmware-atheros
firmware-realtek
firmware-iwlwifi
firmware-brcm80211
network-manager
network-manager-gnome
wpasupplicant
wireless-tools
rfkill
# Interface grafica leve (estilo Aether Aero 7)
xorg
lightdm
lightdm-gtk-greeter
xfce4
xfce4-goodies
arc-theme
papirus-icon-theme
# Navegador real (YouTube HD + tudo moderno)
firefox-esr
# Wine para rodar programas e jogos .EXE do Windows (32-bit e 64-bit)
wine
wine64
winetricks
cabextract
p7zip-full
unzip
# Jogos e multimidia
crispy-doom
freedoom
ristretto
guvcview
pulseaudio
pavucontrol
vlc
# Utilitarios
zenity
curl
wget
EOF

echo "[4/5] Configurando multiarch i386 (wine32 + Vulkan) e atalho automatico de .EXE..."
cat > config/hooks/live/010-aether-wine.hook.chroot <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
dpkg --add-architecture i386
apt-get update
apt-get install -y --no-install-recommends wine32:i386 libgl1-mesa-dri:i386 mesa-vulkan-drivers mesa-vulkan-drivers:i386 || true
systemctl enable NetworkManager || true
if ! id aether >/dev/null 2>&1; then
  useradd -m -s /bin/bash -G sudo,audio,video,netdev,plugdev aether
  echo "aether:aether" | chpasswd
fi
sed -i 's/^# *pt_BR.UTF-8/pt_BR.UTF-8/' /etc/locale.gen || true
locale-gen || true
EOF
chmod +x config/hooks/live/010-aether-wine.hook.chroot

cp "$SCRIPT_DIR/aether-exe-launch.sh" config/includes.chroot/usr/local/bin/aether-exe-launch
chmod +x config/includes.chroot/usr/local/bin/aether-exe-launch

cat > config/includes.chroot/usr/share/applications/aether-wine.desktop <<'EOF'
[Desktop Entry]
Type=Application
Name=Aether Wine (.EXE)
Comment=Executar aplicativos e jogos Windows (.exe / .msi)
Exec=/usr/local/bin/aether-exe-launch %f
Icon=application-x-ms-dos-executable
Terminal=false
MimeType=application/x-ms-dos-executable;application/x-msdownload;application/vnd.microsoft.portable-executable;
Categories=Utility;Game;
EOF

echo "[5/5] Compilando ISO bootavel (pode levar 10-25 minutos dependendo da internet)..."
lb build

ISO_BUILT="$(ls -1 live-image-*.hybrid.iso 2>/dev/null | head -n 1 || true)"
if [[ -n "$ISO_BUILT" && -f "$ISO_BUILT" ]]; then
  mkdir -p "$(dirname "$OUT_ISO")"
  mv "$ISO_BUILT" "$OUT_ISO"
  echo "=============================================================="
  echo "SUCESSO! ISO gerada em: $OUT_ISO"
  echo "Grave no pendrive com Rufus / BalenaEtcher / Ventoy e de boot!"
  echo "Login padrao: aether / aether"
  echo "=============================================================="
else
  echo "Erro: ISO nao encontrada em $WORK_DIR. Verifique o log acima."
  exit 1
fi
