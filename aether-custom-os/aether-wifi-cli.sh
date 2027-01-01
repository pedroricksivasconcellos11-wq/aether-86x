#!/usr/bin/env bash
# Aether OS Custom v4.0 - Wi-Fi CLI (wpa_supplicant + udhcpc direto no kernel)
set -euo pipefail

echo "=========================================="
echo "   Aether OS Wi-Fi (Compaq C700 / PCs)    "
echo "=========================================="

WLAN="$(ls -1 /sys/class/net 2>/dev/null | grep -E '^wl' | head -n 1 || true)"
if [[ -z "$WLAN" ]]; then
  echo "Nenhuma placa Wi-Fi detectada em /sys/class/net."
  echo "Interfaces disponiveis:"
  ls -1 /sys/class/net 2>/dev/null || true
  echo ""
  echo "Pressione ENTER para sair."
  read -r _
  exit 1
fi

echo "Placa detectada: $WLAN"
ip link set "$WLAN" up || true
rfkill unblock wifi 2>/dev/null || true

echo "Escaneando redes Wi-Fi..."
iw dev "$WLAN" scan 2>/dev/null | grep -E 'SSID:|signal:' | head -n 30 || \
  iwlist "$WLAN" scan 2>/dev/null | grep -E 'ESSID:|Quality=' | head -n 30 || true

echo ""
read -r -p "Digite o nome da rede (SSID): " SSID
read -r -s -p "Digite a senha Wi-Fi (vazio se aberta): " PASS
echo ""

mkdir -p /etc/aether
if [[ -z "$PASS" ]]; then
  cat > /etc/aether/wifi.conf <<EOF
network={
    ssid="$SSID"
    key_mgmt=NONE
}
EOF
else
  wpa_passphrase "$SSID" "$PASS" > /etc/aether/wifi.conf
fi

pkill wpa_supplicant 2>/dev/null || true
wpa_supplicant -B -i "$WLAN" -c /etc/aether/wifi.conf
sleep 2
udhcpc -q -i "$WLAN" || dhclient "$WLAN" || true

echo ""
echo "Status final:"
ip addr show "$WLAN" | grep -E 'inet |state ' || true
echo "Pressione ENTER para fechar."
read -r _
