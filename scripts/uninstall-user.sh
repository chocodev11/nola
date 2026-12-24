#!/usr/bin/env bash
set -eo pipefail

BIN="${HOME}/.local/bin/riurit"
DESKTOP="${HOME}/.local/share/applications/riurit.desktop"
ICON="${HOME}/.local/share/icons/hicolor/scalable/apps/riurit.svg"
TRAY_ICON="${HOME}/.local/share/icons/hicolor/scalable/apps/riurit-symbolic.svg"

rm -f "${BIN}" "${DESKTOP}" "${ICON}" "${TRAY_ICON}"

if command -v update-desktop-database &>/dev/null; then
    update-desktop-database "${HOME}/.local/share/applications" 2>/dev/null || true
fi

echo "✅ RiuRit has been uninstalled from current user environment (~/.local)."

