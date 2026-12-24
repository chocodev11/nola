%global debug_package %{nil}
%global _binary_payload w9T0.xzdio
%global __os_install_post %{nil}
%global _build_id_links none
%global __provides_exclude_from ^/usr/lib/riurit/(qt6)/.*$
%global __requires_exclude_from ^/usr/lib/riurit/(qt6)/.*$
%global __requires_exclude ^libQt6.*$|^libicu.*$|^libsodium.*$

Name:           riurit
Version:        %{zalos_version}
Release:        1%{?dist}
Summary:        Native Qt6 (C++/QML) messaging client for Zalo on Linux
License:        MIT AND BSD-3-Clause AND BSD-2-Clause AND Apache-2.0 AND OFL-1.1 AND LGPL-2.1-or-later AND LGPL-3.0-only AND Unicode-3.0

Requires:       mesa-libGL
Requires:       mesa-libEGL
Requires:       fontconfig
Requires:       freetype
Requires:       dbus-libs
Requires:       libxkbcommon
Requires:       libxkbcommon-x11
Requires:       libwayland-client
Requires:       libwayland-cursor
Requires:       libwayland-egl
Requires:       openssl-libs
Requires:       libcurl.so.4()(64bit)
Requires:       xz-libs
Requires:       zlib
Requires:       libzstd
Requires:       libbrotli
Requires:       libdrm
Requires:       libicu
Requires:       pulseaudio-libs
Requires:       libXext
Requires:       libXrandr
Requires:       krb5-libs
Recommends:     openh264

%description
Ríu Rít is an unofficial open-source native messaging client for Zalo on Linux built with
Qt6 (C++ and QML). It bundles a private Qt 6.12 runtime, supports Wayland
and Xorg, and runs calls on its own C++ call engine. OpenH264 is never bundled.

%install
cp -a %{zalos_stage}/. %{buildroot}/

%files
/usr/bin/riurit
/usr/libexec/riurit
/usr/lib/riurit
%license /usr/share/licenses/riurit/zcall-cpp.LICENSE
%license /usr/share/licenses/riurit/LICENSE
%license /usr/share/licenses/riurit/THIRD_PARTY_NOTICES.md
%license /usr/share/licenses/riurit/licenses/*
%license /usr/share/riurit/fonts/NotoSans-OFL.txt
%license /usr/share/riurit/fonts/TwemojiMozilla-CC-BY-4.0.txt
/usr/share/applications/riurit.desktop
/usr/share/icons/hicolor/scalable/apps/riurit.svg
/usr/share/metainfo/io.github.chocodev11.riurit.metainfo.xml
/usr/share/riurit/fonts/TwemojiMozilla.ttf
/usr/share/riurit/fonts/NotoSans-VF.ttf
