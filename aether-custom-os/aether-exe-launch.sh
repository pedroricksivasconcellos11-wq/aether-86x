#!/usr/bin/env bash
# Aether OS Custom v4.0 - Lancador automatico de executaveis Windows (.EXE / .MSI) via Wine
set -euo pipefail

FILE="${1:-}"
if [[ -z "$FILE" || ! -f "$FILE" ]]; then
  FILE="$(zenity --file-selection --title="Aether OS - Escolha um arquivo .EXE ou .MSI" --file-filter="Windows (*.exe *.msi) | *.exe *.EXE *.msi *.MSI" 2>/dev/null || true)"
  [[ -z "$FILE" ]] && exit 0
fi

export WINEPREFIX="${WINEPREFIX:-/root/.aether-wine}"
export WINEDEBUG="-all"

if [[ ! -d "$WINEPREFIX" ]]; then
  zenity --info --timeout=4 --title="Aether Wine" --text="Preparando ambiente Windows (.EXE) pela primeira vez..." 2>/dev/null || true
  wineboot --init || true
fi

DIR="$(dirname "$FILE")"
EXT_LC="$(echo "${FILE##*.}" | tr '[:upper:]' '[:lower:]')"
cd "$DIR"
if [[ "$EXT_LC" == "msi" ]]; then
  exec wine msiexec /i "$FILE"
else
  exec wine "$FILE"
fi
