# Porting to Windows and macOS

Linux is the only platform that builds and runs. This page records what stops the other two.

## How platform code is chosen

Platform code is selected at build time. Headers are shared and there is no virtual layer. Linux files stay where
they are; replacements go in `src/core/platform/win/` and `src/core/platform/mac/` under the same names, and
`CMakeLists.txt` adds them to the matching per-OS source list.

| Linux-only source | What a replacement needs |
| --- | --- |
| `platform/system_tray.cpp` | `QSystemTrayIcon`; unread count through `QGuiApplication::setBadgeNumber` |
| `platform/media_controls.cpp` | An empty implementation in the first release |
| `platform/theme_system.cpp` | `QStyleHints::colorScheme`, plus the `ThemeManager` parsing functions defined there |
| `platform/portal_request.cpp` | Nothing: only portal callers use it |
| `platform/background_portal.cpp` | Autostart: registry `Run` key, `SMAppService` |
| `platform/print_portal.cpp` | Qt PrintSupport |
| `call/portal_screen_cast.cpp` | Nothing: left out when `ZALOS_WITH_CALLS` is off |

`ZALOS_WITH_CALLS` and `ZALOS_USE_MIMALLOC` default to `ON` only on Linux. With calls off, `engines/zcall-cpp`
(which holds the PulseAudio code) and Wayland screen sharing are not built.

## Windows trial build

Toolchain: MSYS2 UCRT64 (GCC 16.2, Qt 6.12.1, OpenSSL 4.1.1), Debug, calls and mimalloc off. Every part must come
from one C runtime: the official Qt MinGW package links `msvcrt.dll` and cannot be mixed with a UCRT compiler.

`ninja -k 0` stops early because everything depends on the core library, so each of the 420 translation units was
compiled separately. 30 fail: 12 in the app and 18 in tests. A missing header ends a file at its first error, so
these files can hold more errors. Nothing was linked or run.

### App sources

| File under `src/core/` | Needs | Planned replacement |
| --- | --- | --- |
| `call/h264_codec.cpp` | `dlfcn.h` | `QLibrary`, with the Windows DLL name |
| `network/curl_runtime.cpp` | `dlfcn.h` | `QLibrary`; ship `libcurl.dll` |
| `network/session_vault.cpp` | `fsync` | `FlushFileBuffers` |
| `network/secret_store.cpp` (built on Linux only) | QtDBus Secret Service | A Windows file for `secret_store.h` with DPAPI |
| `platform/single_instance.cpp` | `getuid` | User SID |
| `platform/storage_manager.cpp` | `getuid` | User SID |
| `platform/render_profile.cpp` | `sys/syscall.h`, `unistd.h`, `/proc` | `GetCurrentThreadId`, `GlobalMemoryStatusEx` |
| `platform/vulkan_probe.cpp` | `dlfcn.h`, `posix_spawn` | Not built; use Qt's default renderer |
| `platform/app_updater.cpp` | `fsync`, `O_DIRECTORY` | `FlushFileBuffers`, or leave out while updates are off |
| `platform/desktop_notifications.cpp` | QtDBus | `QSystemTrayIcon::showMessage`, WinRT toast later |
| `platform/file_picker.cpp` | QtDBus | `QFileDialog` |
| `platform/screenshot_service.cpp` | QtDBus | `QScreen::grabWindow` |
| `platform/browser_session_reader.cpp` | QtDBus | Removed; sign in with QR only |

`offline/pc_backup.cpp` and `fs/file_utils.cpp` include `unistd.h` and compile with MinGW. MSVC would reject them.

### Tests

| File under `tests/` | Needs | Planned change |
| --- | --- | --- |
| `test_system*.cpp` (17 files) | QtDBus through `test_system_support.h` | Keep the D-Bus and portal cases Linux-only |
| `test_realtime_socket.cpp` | OpenSSL 4 returns `const X509_NAME*` | Build the name separately and set it; also affects Linux with OpenSSL 4 |

`test_mpris_bus` and `test_identity` (`getuid`) are built on Linux only. `test_system_call` refers to
`PortalScreenCast`, so `test_system` will not link with calls off.

### Expected after compiling

- Link errors for the Linux-only sources listed above until the `win/` files exist.
- `network/user_agent.cpp` always reports Linux, which shows up in the account's device list.
- `main.cpp` filters Qt image plugins by `.so` file name.
- The call buttons in `ChatHeaderBar`, `ChatCallCard`, `ContactsView` and `UserProfileModal` still show; they need a
  `callsSupported` property.
- Tests need the toolchain's `bin` directory on `PATH` to find the DLLs.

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
