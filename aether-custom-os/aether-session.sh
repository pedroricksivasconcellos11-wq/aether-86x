#!/usr/bin/env bash
# Aether OS Custom v4.0 - Launcher de sessao Aero 7 (Xorg + nosso Window Manager)
set -euo pipefail

export DISPLAY=":0"
export WINEPREFIX="/root/.aether-wine"
export WINEDEBUG="-all"

if command -v Xorg >/dev/null 2>&1; then
  Xorg :0 -keeptty -nolisten tcp >/tmp/aether-xorg.log 2>&1 &
  X_PID=$!
  for _ in $(seq 1 30); do
    [[ -S /tmp/.X11-unix/X0 ]] && break
    sleep 0.2
  done
  /usr/local/bin/aether-desktop-x11 || true
  kill "$X_PID" 2>/dev/null || true
else
  exec /usr/local/bin/aether-desktop-fb
fi
