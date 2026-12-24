#!/usr/bin/env bash
set -eo pipefail

BIN="${HOME}/.local/bin/tinnhan"
DESKTOP="${HOME}/.local/share/applications/tinnhan.desktop"
ICON="${HOME}/.local/share/icons/hicolor/scalable/apps/tinnhan.svg"
TRAY_ICON="${HOME}/.local/share/icons/hicolor/scalable/apps/tinnhan-symbolic.svg"

rm -f "${BIN}" "${DESKTOP}" "${ICON}" "${TRAY_ICON}"

if command -v update-desktop-database &>/dev/null; then
    update-desktop-database "${HOME}/.local/share/applications" 2>/dev/null || true
fi

echo "✅ TinNhan has been uninstalled from current user environment (~/.local)."

