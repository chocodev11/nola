<img src="assets/icons/riurit.svg" alt="" width="96">

# Ríu Rít

[English](README.md)

Ứng dụng Zalo không chính thức cho Linux và Windows, viết bằng C++20 và Qt 6 QML. Đây là bản tách từ
[Zalos](https://github.com/cpfriend1721994/zalos) 1.7.1, không liên quan đến VNG hay Zalo.

> **Tài khoản của bạn có thể bị khóa.** Zalo không cho dùng ứng dụng bên thứ ba chưa được chấp thuận và có thể
> khóa hoặc hủy tài khoản. Hãy dùng thử bằng tài khoản phụ.

## Hiện dùng được

- Nhắn tin riêng và nhóm, nhãn dán, thả cảm xúc, bình chọn, gửi tệp và ảnh, lịch sử lưu trên máy bạn.
- Gọi thoại và gọi video trên Linux.
- Xuất và nhập bản sao lưu (`.zbak`, `.zl.zip`).
- Tự động sao lưu có mã hóa tin nhắn và media đã lưu lên kho loại S3 của riêng bạn ([chi tiết, tiếng Anh](docs/BACKUP.md)).
- Cài chung máy với Zalos được. Hai ứng dụng không dùng chung cài đặt hay tin nhắn.

Chưa có: bản cài sẵn để tải về, bản cho macOS, gọi thoại và gọi video trên Windows. Bản Windows chưa được dùng thử với tài khoản thật.

## Tự build

Build chạy trong container (Docker hoặc Podman kèm plugin Compose):

```bash
docker compose run --rm build
docker compose run --rm test
```

Tệp chạy là `build/riurit`. Xem thêm [CONTRIBUTING.md](CONTRIBUTING.md).

## Qt và FFmpeg: thay thế thư viện

Qt 6.12.1 và FFmpeg 9.1 là thư viện LGPL. Đây là các file thư viện dùng chung riêng biệt, nên bạn có thể thay bằng bản tự build của đúng phiên bản (Qt 6.12.x, FFmpeg ABI 9). Mã QML biên dịch AOT phụ thuộc phiên bản minor của Qt, nên bản thay thế phải là Qt 6.12.x.

* `.deb`: thư viện nằm ở `/usr/lib/riurit/qt6/lib/`, plugin ở `/usr/lib/riurit/qt6/plugins/` (cần quyền root để ghi)
* `.rpm`: thư viện nằm ở `/usr/lib64/riurit/qt6/lib/`
* `.pkg.tar.zst` (Arch): thư viện nằm ở `/usr/lib/riurit/qt6/lib/`
* AppImage: chạy `./RiuRit-<phiên-bản>-x86_64.AppImage --appimage-extract`, thay các file trong `squashfs-root/usr/lib/qt6-fallback/lib/`, rồi khởi động bằng `squashfs-root/AppRun`

Mã nguồn: [Qt 6.12.1](https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/) và [FFmpeg 9.1](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz).

## Giấy phép

MIT, xem [LICENSE](LICENSE). Phần gọi trong `engines/zcall-cpp` theo BSD-3-Clause, các thành phần đi kèm ghi trong
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Cách theo dõi thay đổi từ Zalos: [UPSTREAM.md](UPSTREAM.md).
