# Porting to Windows and macOS

Linux is the released platform. Windows builds, links and passes its test suite, but has not been released. macOS
does not build.

## How platform code is chosen

Platform code is selected at build time. Headers are shared and there is no virtual layer. Small differences stay in
the Linux file behind `Q_OS_WIN`; whole backends go in `src/core/platform/win/` and `src/core/platform/mac/` under
the same names, and `CMakeLists.txt` adds them to the matching per-OS source list.

`ZALOS_WITH_CALLS` and `ZALOS_USE_MIMALLOC` default to `ON` only on Linux. With calls off, `engines/zcall-cpp`
(which holds the PulseAudio code) and Wayland screen sharing are not built, call buttons are hidden through
`TextUtils.callsSupported` and an incoming call shows a notice.

## Windows

Toolchain: MSYS2 UCRT64 (GCC 16.2, Qt 6.12.1, OpenSSL 4.1.1), linked with lld, calls and mimalloc off. Every part
must come from one C runtime: the official Qt MinGW package links `msvcrt.dll` and cannot be mixed with a UCRT
compiler. GNU ld needs several gigabytes for each link; lld does not.

The build copies `libcurl-4.dll` and its dependencies next to the program, which loads them only from there. Tests
need the toolchain's `bin` directory on `PATH` for the Qt libraries. Each test process gets its own user profile
(`tests/test_isolation_win.cpp`).

`scripts/package_windows.py` builds the installer and the portable zip; see `packaging/windows/README.md`.

The secret store uses DPAPI for the current user, so a saved backup unlocks without a passphrase after a restart.

### Still a stub

| File under `src/core/platform/win/` | Planned replacement |
| --- | --- |
| `system_tray.cpp` | `QSystemTrayIcon`; unread count through `QGuiApplication::setBadgeNumber` |
| `media_controls.cpp` | Stays empty in the first release |
| `background_portal.cpp` | Autostart through the registry `Run` key |
| `print_portal.cpp` | Qt PrintSupport |
| `vulkan_probe.cpp`, `browser_session_reader.cpp` | Nothing: Qt picks the renderer, sign-in is by QR only |

Notifications, the file dialog and screen capture compile without their D-Bus parts and have no Windows
implementation of their own yet. Theme detection follows `QStyleHints::colorScheme`.

### Limits

- SQLite databases at paths longer than 260 characters open only where Windows long paths are enabled. The program
  declares itself long path aware in `cmake/win_app.manifest`.
- File permissions cannot restrict other users through Qt; the user profile's access list does.
- Tests of D-Bus, portals, AppImage, XDG autostart and the call engine are compiled out. `cppcheck_core` runs on
  Linux only.

## macOS (from reading, unverified)

Nothing here has been compiled. Expected compile failures:

| File under `src/core/` | Reason | Planned replacement |
| --- | --- | --- |
| `network/secret_store.cpp` (built on Linux only) | QtDBus Secret Service | A macOS file for `secret_store.h` with Keychain |
| `network/session_vault.cpp` | `unistd.h` `fsync` | Keep; POSIX |
| `platform/desktop_notifications.cpp` | QtDBus | `UNUserNotificationCenter` |
| `platform/file_picker.cpp` | QtDBus file chooser portal | `QFileDialog` |
| `platform/screenshot_service.cpp` | QtDBus screenshot portal | `QScreen::grabWindow`, needs the screen recording permission |
| `platform/browser_session_reader.cpp` | QtDBus, reads browser cookies | Removed; sign in with QR only |

Likely to compile but misbehave:

- `call/h264_codec.cpp` and `network/curl_runtime.cpp` load `.so` names; both libraries need `.dylib` names and
  must ship in the bundle.
- `platform/render_profile.cpp` uses `syscall(SYS_gettid)` and reads `/proc`.
- `platform/vulkan_probe.cpp` reads `/proc/self/exe` and loads `libvulkan.so.1`. It should not be built.
- `main.cpp` quits gracefully on `SIGTERM` only on Linux.
- The user agent, image plugin filter and call button points under Windows apply here too.
