<p align="center">
  <a href="https://nola-chat.github.io/nola/"><img src="docs/images/banner.png" alt="Nola, an unofficial Zalo client" width="100%"></a>
</p>

<p align="center">
  <a href="README.vi.md"><b>Tiếng Việt</b></a> ·
  <a href="https://nola-chat.github.io/nola/"><b>Try it in the browser</b></a> ·
  <a href="https://github.com/nola-chat/nola/releases/latest"><b>Download</b></a> ·
  <a href="CHANGELOG.md">What's new</a>
</p>

Nola is an unofficial Zalo client for Windows and Linux, built with C++20 and Qt 6. It is free, open source and a fork of
[Zalos](https://github.com/cpfriend1721994/zalos). It is not affiliated with VNG or Zalo.

> [!WARNING]
> **Your account can be locked.** Zalo does not allow unapproved third-party clients and may lock or delete an account
> that uses one. Try it with a secondary account.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/chat-dark.png">
  <img src="docs/images/chat-light.png" alt="Chat list, a group chat and group details in Nola">
</picture>

<sub>Taken from the real app, with invented names and messages.</sub>

## Easy on your disk

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/disk-en-dark.png">
  <img src="docs/images/disk-en-light.png" alt="Installed: Zalo PC 739 MB, Nola 212 MB. Next to Zalo PC, sample JPEG photos take 93% with shrinking off and 58% with it on, and sample videos 61% with it on.">
</picture>

Turn shrinking on in **Settings → Data**. Equal photos take up space once, with nothing to turn on.

## Features

- **Everyday chat:** one-to-one and group chats, stickers, reactions, polls, photos, files, and videos that play inside
  the conversation.
- **Voice and video calls,** with one person or a group. Share your screen, and change the microphone, speaker and camera
  during the call.
- **A look you can change:** light or dark, accent colour, corners, avatar shape, list width and text size.
- **Several accounts at once,** each in its own window with its own name and colour, like browser profiles.
- **Chats in their own windows,** several side by side next to the main one.
- **Copy text and tables from pictures:** open a picture and drag over its text. It is read on your computer, and tables
  keep their rows and columns when copied.
- **PDF files open inside the app,** with zoom, search and copy.
- **Screen recording** with the computer's sound, ready to trim and send (Windows 10 version 2004 or newer).
- **Send later** at a time you pick, or **undo send** within 5, 10 or 30 seconds.
- **Quiet hours** by time and day. Mentions, calls and chosen chats can still get through.
- **Message translation** right under the message, visible only to you. The text goes to Google, and the app asks first.
- **Encrypted backup** to Google Drive, the folder that OneDrive syncs on your computer, any other folder, or your own
  S3-compatible storage. Data is locked on your computer before it is sent ([details](docs/BACKUP.md)).
- **Privacy:** anti-peeking mode, an app lock, and chats hidden behind a PIN.
- **Installs next to Zalos.** The two apps share no settings or messages.
- **For organisations:** settings through Group Policy or a file ([guide, in Vietnamese](docs/DEPLOYMENT.md)).

<img src="docs/images/copy-table.png" alt="A price list in a picture, and the same table read into an editable grid with two doubtful cells in yellow">

<sub>A table read from a picture. Yellow cells are the ones worth checking before you copy.</sub>

| | Windows | Linux | macOS |
| --- | :---: | :---: | :---: |
| Messages, photos, files, videos | Yes | Yes | No |
| Encrypted backup | Yes | Yes | No |
| Shrinking saved photos and videos | Yes | With libavif at build time, and ffmpeg | No |
| Several accounts at once | Yes | Yes | No |
| Text and tables from pictures | Yes | With ONNX Runtime installed | No |
| PDF inside the app | Yes | With PDFium installed | No |
| Screen recording | Yes | No | No |
| Voice and video calls, screen sharing | Yes | Yes, video with OpenH264 installed | No |

## Install on Windows

1. Download the `-setup.exe` file from the [release page](https://github.com/nola-chat/nola/releases/latest). It needs
   64-bit Windows 10 or 11 and no administrator rights. Prefer not to install? Take the `.zip` and run `nola.exe`.
2. The installer is not signed, so Windows shows a warning. If the file came from the page above, choose **More info**
   and then **Run anyway**.
3. Open Nola and scan the QR code with Zalo on your phone.

The app does not update itself yet. Install a newer version over the old one; messages and settings stay.

## Use on Linux

There are no packages yet, so build it as described below.

## Build

```bash
git clone https://github.com/nola-chat/nola.git && cd nola
docker compose run --rm build
docker compose run --rm test
```

This builds the Linux version in a container (Docker or Podman with the Compose plugin). The binary is `build/nola`. For
Windows see [packaging/windows](packaging/windows/README.md). To contribute, read [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT, see [LICENSE](LICENSE). The call engine in `engines/zcall-cpp` is BSD-3-Clause, and bundled components are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). You can [replace Qt and FFmpeg](docs/REPLACING_LIBRARIES.md) with your
own builds. How upstream changes are followed: [UPSTREAM.md](UPSTREAM.md).
