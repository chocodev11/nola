#!/usr/bin/env bash
set -eo pipefail

. /workspace/packaging/common/shell-lib.sh

zalos_banner
echo "🧪 Testing TinNhan RPM on Clean Fedora Container"
zalos_banner

RPM_FILE=$(ls -v /workspace/dist/tinnhan-*.x86_64.rpm 2>/dev/null | tail -n 1)
if [ -z "${RPM_FILE}" ]; then
    echo "❌ No RPM found in dist/. Please build it first: podman compose run --rm package-rpm"
    exit 1
fi

echo "==> Found RPM: ${RPM_FILE}"
echo "==> Inspecting RPM metadata and dependencies..."
rpm -qip "${RPM_FILE}"

echo "==> Installing RPM via DNF on clean Fedora $(rpm -E %fedora)..."
dnf install -y --setopt=fastestmirror=True --setopt=zchunk=False "${RPM_FILE}" xorg-x11-server-Xvfb \
    || { dnf clean all && dnf install -y --setopt=fastestmirror=True --setopt=zchunk=False "${RPM_FILE}" xorg-x11-server-Xvfb; }

echo "==> Checking binary location and permissions..."
command -v tinnhan
ls -la /usr/bin/tinnhan

echo "==> Verifying dynamic library linking & QML AOT symbols..."
ldd /usr/bin/tinnhan | grep -Eq "lib(64)?/tinnhan/qt6/lib/libQt6Core\.so\.6" || { echo "❌ Missing bundled Qt 6.12.1 linking!"; exit 1; }
grep -aEq "Qt_6\.8_PRIVATE_API|AOTCompiledContext" /usr/bin/tinnhan || { echo "❌ QML AOT symbols missing!"; exit 1; }
/usr/bin/tinnhan --check-deps | grep -Eq "^qt +6\.12\.1.*\(bundled\)" || { echo "❌ Expected bundled Qt 6.12.1 in --check-deps!"; exit 1; }

echo "==> Verifying installed Desktop and Icon files..."
ls -la /usr/share/applications/tinnhan.desktop
ls -la /usr/share/icons/hicolor/scalable/apps/tinnhan.svg

echo "==> Running Headless GUI sanity check of installed binary (/usr/bin/tinnhan)..."
Xvfb :99 -screen 0 1024x768x24 -nolisten tcp &
XVFB_PID=$!
sleep 1
DISPLAY=:99 QT_QPA_PLATFORM=xcb /usr/bin/tinnhan --test-gui
kill ${XVFB_PID}

zalos_banner
echo "✅ Clean Fedora RPM Installation & Execution Passed!"
zalos_banner

