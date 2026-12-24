#!/usr/bin/env bash
set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

SOURCE_INPUT="${1:-}"

if [ -z "${SOURCE_INPUT}" ]; then
    if [ -f "${ROOT_DIR}/build/tinnhan" ]; then
        SOURCE_INPUT="${ROOT_DIR}/build/tinnhan"
    else
        SOURCE_INPUT="$(ls -1v "${ROOT_DIR}"/dist/TinNhan-*-x86_64.AppImage 2>/dev/null | tail -n 1 || true)"
    fi
fi

if [ -z "${SOURCE_INPUT}" ] || [ ! -f "${SOURCE_INPUT}" ]; then
    echo "❌ Executable binary or AppImage not found."
    echo "Please build it first via podman compose or specify path: ./scripts/install-user.sh <path>"
    exit 1
fi

BIN_DIR="${HOME}/.local/bin"
APP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"

mkdir -p "${BIN_DIR}" "${APP_DIR}" "${ICON_DIR}"

echo "==> Installing TinNhan executable from ${SOURCE_INPUT} to ${BIN_DIR}/tinnhan..."
cp -f "${SOURCE_INPUT}" "${BIN_DIR}/tinnhan"
chmod +x "${BIN_DIR}/tinnhan"

echo "==> Installing icon to ${ICON_DIR}/tinnhan.svg..."
if [ -f "${ROOT_DIR}/assets/icons/tinnhan.svg" ]; then
    cp -f "${ROOT_DIR}/assets/icons/tinnhan.svg" "${ICON_DIR}/tinnhan.svg"
fi
if [ -f "${ROOT_DIR}/assets/icons/tinnhan-symbolic.svg" ]; then
    cp -f "${ROOT_DIR}/assets/icons/tinnhan-symbolic.svg" "${ICON_DIR}/tinnhan-symbolic.svg"
fi

echo "==> Creating desktop entry at ${APP_DIR}/tinnhan.desktop..."
EXEC_FIELD=$(printf '%s' "${BIN_DIR}/tinnhan" | sed -e 's/[\\"`$]/\\&/g' -e 's/%/%%/g')
cat << EOF > "${APP_DIR}/tinnhan.desktop"
[Desktop Entry]
Name=Tin Nhạn
Comment=Native Qt6 (C++/QML) messaging client for Zalo on Linux
Exec="${EXEC_FIELD}" %u
Icon=tinnhan
Terminal=false
Type=Application
Categories=Network;InstantMessaging;Chat;Qt;
MimeType=x-scheme-handler/zalo;
StartupWMClass=tinnhan
Keywords=zalo;chat;im;messaging;
EOF
chmod +x "${APP_DIR}/tinnhan.desktop"

if command -v update-desktop-database &>/dev/null; then
    update-desktop-database "${APP_DIR}" 2>/dev/null || true
fi

echo "==> Verifying installed executable..."
if "${BIN_DIR}/tinnhan" --help &>/dev/null; then
    echo "✅ Execution self-test verified: ${BIN_DIR}/tinnhan is operational."
else
    echo "⚠️ Note: Host dependencies check warning. You can test run via container if system Qt libraries differ."
fi

echo "=========================================================="
echo "✅ TinNhan installed successfully for current user!"
echo "📍 Binary: ${BIN_DIR}/tinnhan"
echo "📍 Desktop Entry: ${APP_DIR}/tinnhan.desktop"
echo "You can launch TinNhan from your application launcher or terminal:"
echo "    ${BIN_DIR}/tinnhan"
echo "=========================================================="
