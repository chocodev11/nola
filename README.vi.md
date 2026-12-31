<p align="center">
  <a href="https://nola-chat.github.io/nola/"><img src="docs/images/banner.png" alt="Nola: nhắn Zalo, nhẹ tênh" width="100%"></a>
</p>

<p align="center">
  <a href="https://nola-chat.github.io/nola/"><b>Dùng thử trên web</b></a> ·
  <a href="https://github.com/nola-chat/nola/releases/latest"><b>Tải về</b></a> ·
  <a href="CHANGELOG.md">Có gì mới</a> ·
  <a href="README.md">English</a>
</p>

Nola là ứng dụng Zalo không chính thức cho Windows và Linux, viết bằng C++20 và Qt 6. Miễn phí, mã nguồn mở, phát triển
từ [Zalos](https://github.com/cpfriend1721994/zalos). Dự án không liên quan đến VNG hay Zalo.

> [!WARNING]
> **Tài khoản của bạn có thể bị khóa.** Zalo không cho dùng ứng dụng bên thứ ba chưa được chấp thuận và có thể khóa hoặc
> hủy tài khoản. Hãy dùng thử bằng tài khoản phụ.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/chat-dark.png">
  <img src="docs/images/chat-light.png" alt="Danh sách hội thoại, khung chat nhóm và thông tin nhóm trong Nola">
</picture>

<sub>Ảnh chụp từ app thật, tên người và tin nhắn là bịa.</sub>

## Đỡ tốn ổ đĩa

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/disk-vi-dark.png">
  <img src="docs/images/disk-vi-light.png" alt="Cài vào máy: Zalo PC 739 MB, Nola 212 MB. So với Zalo PC, ảnh JPEG mẫu chiếm 93% khi tắt nén và 58% khi bật nén, video mẫu còn 61% khi bật nén.">
</picture>

Bật nén trong **Cài đặt → Dữ liệu**. Ảnh trùng nhau thì chỉ chiếm chỗ một lần, không cần bật gì.

## Có gì

- **Nhắn tin đủ món:** chat riêng và nhóm, nhãn dán, thả cảm xúc, bình chọn, ảnh, tệp, video phát ngay trong khung chat.
- **Gọi thoại và gọi hình,** một người hay cả nhóm. Chia sẻ màn hình, đổi mic, loa và camera ngay trong cuộc gọi.
- **Giao diện chỉnh được:** sáng hoặc tối, màu nhấn, góc bo, kiểu ảnh đại diện, độ rộng danh sách, cỡ chữ.
- **Mở nhiều tài khoản cùng lúc,** mỗi tài khoản một cửa sổ, có tên và màu riêng, giống hồ sơ trong trình duyệt.
- **Mở riêng từng cuộc trò chuyện** ra một cửa sổ, đặt cạnh nhau để theo dõi.
- **Chép chữ và bảng từ ảnh:** mở ảnh, kéo chuột qua chữ là chép được. Đọc ngay trên máy bạn, bảng chép ra vẫn giữ hàng
  và cột.
- **Xem PDF ngay trong app,** phóng to, tìm chữ và chép được.
- **Quay màn hình** kèm tiếng của máy tính, cắt gọn rồi gửi luôn (Windows 10 bản 2004 trở lên).
- **Hẹn giờ gửi** vào lúc bạn chọn, hoặc **hoãn gửi** 5, 10 hay 30 giây để kịp lấy lại tin.
- **Giờ yên lặng** theo giờ và theo ngày. Tin nhắc tên bạn, cuộc gọi và hội thoại bạn chọn vẫn báo được.
- **Dịch tin nhắn** ngay bên dưới, chỉ mình bạn thấy. Nội dung được gửi sang Google, app hỏi trước lần đầu.
- **Sao lưu có mã hóa** lên Google Drive, vào thư mục mà OneDrive đồng bộ trên máy, thư mục bất kỳ, hoặc kho loại S3 của
  riêng bạn. Dữ liệu được khóa trên máy trước khi gửi đi ([chi tiết, tiếng Anh](docs/BACKUP.md)).
- **Riêng tư:** chống nhìn trộm, mã khóa ứng dụng, ẩn hội thoại bằng mã PIN.
- **Cài chung máy với Zalos được.** Hai ứng dụng không dùng chung cài đặt hay tin nhắn.
- **Cho công ty:** đặt sẵn cài đặt bằng Group Policy hoặc một tệp ([hướng dẫn](docs/DEPLOYMENT.md)).

<img src="docs/images/copy-table.png" alt="Bảng giá trong ảnh và chính bảng đó đọc ra thành lưới sửa được, hai ô chưa chắc được tô vàng">

<sub>Bảng đọc từ ảnh. Ô tô vàng là ô nên xem lại trước khi chép.</sub>

| | Windows | Linux | macOS |
| --- | :---: | :---: | :---: |
| Nhắn tin, ảnh, tệp, video | Có | Có | Chưa |
| Sao lưu có mã hóa | Có | Có | Chưa |
| Nén ảnh, video đã lưu | Có | Cần libavif lúc build, và ffmpeg | Chưa |
| Nhiều tài khoản cùng lúc | Có | Có | Chưa |
| Chép chữ và bảng từ ảnh | Có | Cần cài ONNX Runtime | Chưa |
| Xem PDF trong app | Có | Cần cài PDFium | Chưa |
| Quay màn hình | Có | Chưa | Chưa |
| Gọi thoại, gọi hình, chia sẻ màn hình | Có | Có, gọi hình cần OpenH264 | Chưa |

## Cài trên Windows

1. Tải tệp `-setup.exe` ở [trang phát hành](https://github.com/nola-chat/nola/releases/latest). Cần Windows 10 hoặc 11,
   64 bit, không cần quyền quản trị. Không muốn cài thì tải tệp `.zip` và chạy `nola.exe`.
2. Installer chưa có chữ ký số nên Windows sẽ cảnh báo. Nếu bạn tải từ đúng trang trên, bấm **Thông tin thêm** rồi
   **Vẫn chạy**.
3. Mở Nola và quét mã QR bằng Zalo trên điện thoại.

App chưa tự cập nhật. Có bản mới thì tải lại và cài đè, tin nhắn và cài đặt vẫn còn.

## Dùng trên Linux

Chưa có gói cài sẵn, bạn tự build theo hướng dẫn bên dưới.

## Tự build

```bash
git clone https://github.com/nola-chat/nola.git && cd nola
docker compose run --rm build
docker compose run --rm test
```

Lệnh trên build bản Linux trong container (Docker hoặc Podman kèm plugin Compose), tệp chạy là `build/nola`. Cách build
bản Windows: [packaging/windows](packaging/windows/README.md). Muốn góp sức: [CONTRIBUTING.md](CONTRIBUTING.md).

## Giấy phép

MIT, xem [LICENSE](LICENSE). Phần gọi trong `engines/zcall-cpp` theo BSD-3-Clause, các thành phần đi kèm ghi trong
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Bạn có thể [thay Qt và FFmpeg](docs/REPLACING_LIBRARIES.md) bằng bản tự
build. Cách theo dõi thay đổi từ Zalos: [UPSTREAM.md](UPSTREAM.md).
