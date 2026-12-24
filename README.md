<img src="assets/icons/riurit.svg" alt="" width="96">

# Ríu Rít

[Tiếng Việt](README.vi.md)

An unofficial Zalo client for Linux and Windows, built with C++20 and Qt 6 QML. It is a fork of
[Zalos](https://github.com/cpfriend1721994/zalos) 1.7.1 and is not affiliated with VNG or Zalo.

> **Your account can be locked.** Zalo does not allow unapproved third-party clients and may lock or delete an
> account that uses one. Try it with a secondary account.

## What works today

- One-to-one and group chats, stickers, reactions, polls, files and photos, with history kept on your computer.
- Voice and video calls on Linux.
- Export and import of backups (`.zbak`, `.zl.zip`).
- Encrypted automatic backup of messages and saved media to your own S3-compatible storage ([details](docs/BACKUP.md)).
- It installs next to Zalos. The two apps share no settings or messages.

Not available yet: ready-made downloads, macOS builds, and voice and video calls on Windows. The Windows build has not been
tried with a real account.

## Build

Builds run inside containers (Docker or Podman with the Compose plugin):

```bash
docker compose run --rm build
docker compose run --rm test
```

The binary is `build/riurit`. See [CONTRIBUTING.md](CONTRIBUTING.md) for details.

## Qt and FFmpeg: replace the libraries

Qt 6.12.1 and FFmpeg 9.1 are LGPL libraries. They are separate shared-library files, so you can replace them with your own builds of the same versions (Qt 6.12.x, FFmpeg 9 ABI). QML AOT code depends on the Qt minor version, so a replacement must be Qt 6.12.x.

* `.deb`: libraries in `/usr/lib/riurit/qt6/lib/`, plugins in `/usr/lib/riurit/qt6/plugins/` (root needed to write)
* `.rpm`: libraries in `/usr/lib64/riurit/qt6/lib/`
* `.pkg.tar.zst` (Arch): libraries in `/usr/lib/riurit/qt6/lib/`
* AppImage: run `./RiuRit-<version>-x86_64.AppImage --appimage-extract`, replace the files in `squashfs-root/usr/lib/qt6-fallback/lib/`, then start the app with `squashfs-root/AppRun`

Sources: [Qt 6.12.1](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/) and [FFmpeg 9.1](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz).

## License

MIT, see [LICENSE](LICENSE). The call engine in `engines/zcall-cpp` is BSD-3-Clause, and bundled components are
listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). How upstream changes are followed: [UPSTREAM.md](UPSTREAM.md).
