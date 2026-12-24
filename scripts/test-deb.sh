#!/usr/bin/env bash
set -eo pipefail

. /workspace/packaging/common/shell-lib.sh

. /etc/os-release
zalos_banner
echo "🧪 Testing RiuRit .deb on clean ${PRETTY_NAME}"
zalos_banner

DEB_FILE=$(ls -v /workspace/dist/riurit_*.ubuntu24.04_amd64.deb 2>/dev/null | tail -n 1)
if [ -z "${DEB_FILE}" ]; then
    echo "❌ No .deb found in dist/. Build it first: podman compose run --rm package-deb"
    exit 1
fi
cp "${DEB_FILE}" /tmp/riurit.deb

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq /tmp/riurit.deb xvfb xauth >/dev/null
dpkg -s riurit | grep -E '^(Version|Depends)'
ldd /usr/bin/riurit | grep -i "not found" && { echo "❌ missing libraries"; exit 1; } || true
grep -aEq "Qt_6\.8_PRIVATE_API|AOTCompiledContext" /usr/bin/riurit || { echo "❌ QML AOT symbols missing!"; exit 1; }
/usr/bin/riurit --check-deps | grep -Eq "^qt +6\.12\.1.*\(bundled\)" || { echo "❌ Expected bundled Qt 6.12.1 in --check-deps!"; exit 1; }

echo "==> Headless GUI check of /usr/bin/riurit..."
set +e
OUT=$(HOME=/tmp xvfb-run -a env QT_QPA_PLATFORM=xcb /usr/bin/riurit --test-gui 2>&1)
RC=$?
set -e
echo "${OUT}" | grep -v -E "propertyCache|XDG_RUNTIME" | tail -8
if [ ${RC} -ne 0 ] || echo "${OUT}" | grep -q -E "Failed to load|is not installed|unavailable|ReferenceError|TypeError"; then
    echo "❌ GUI check failed (exit ${RC})"
    exit 1
fi
echo "✅ ${PRETTY_NAME}: .deb installs and starts"
