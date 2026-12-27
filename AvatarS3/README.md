# AvatarS3 0.1 cho ESP32-S3 N16R8

Bản thử nghiệm chạy một MIDlet J2ME trên bo có flash QIO 16 MiB và PSRAM Octal 8 MiB. Điện thoại hoặc máy tính chỉ cần trình duyệt. Không cần LCD, âm thanh, microSD hoặc máy chủ video. Bản có kèm Avatar LAPRO 26.11.8 dùng tệp JAR do người dùng cung cấp. Bản mã nguồn không chứa game.

Đã kiểm tra biên dịch, cấu trúc ảnh nạp và giao diện với API mô phỏng. Cần thử trên bo thật để xác nhận khởi động, đăng nhập, lưu dữ liệu và độ ổn định khi chạy lâu. Không dùng với bo có Secure Boot hoặc mã hóa flash đã bật.

## Nạp lần đầu

**Sao lưu trước.** Ảnh gộp ở địa chỉ 0x0 thay bootloader, bảng phân vùng, vùng cấu hình NVS và ứng dụng. Xóa toàn bộ flash sẽ mất cả game và dữ liệu đã lưu. Không nạp nếu còn cần dữ liệu mà chưa sao lưu. Chỉ xóa khi chuyển từ firmware khác và đã chấp nhận mất dữ liệu, hoặc khi chủ động khôi phục cài đặt gốc. Firmware chỉ tự định dạng phân vùng game còn trắng.

1. Nối bo với máy tính bằng cáp USB có dữ liệu. Chọn cổng COM của bo. Nếu không kết nối được, giữ BOOT, nhấn rồi thả RESET, sau đó thả BOOT.
2. Có thể dùng Espressif Flash Download Tool, chọn ESP32-S3 và đúng một tệp gộp có đuôi `-0x0.bin`, địa chỉ `0x0`, giữ thông số trong tệp. Hoặc dùng esptool 4.9 như bên dưới. Đổi COM6 thành cổng thực tế. Trên Linux thay `py` bằng `python3`.
3. Nếu cần sao lưu 16 MiB và kiểm tra đúng bo, chạy lần lượt

```bat
py -m pip install esptool==4.9.0
py -m esptool --chip esp32s3 --port COM6 flash_id
py -m esptool --chip esp32s3 --port COM6 read_flash 0x0 0x1000000 backup-N16R8.bin
```

Giữ tệp sao lưu riêng tư. Chỉ khi đã sao lưu và cần làm sạch bo, dùng `py -m esptool --chip esp32s3 --port COM6 erase_flash`. Với bo mới còn trắng có thể bỏ qua bước xóa.

4. Đứng trong thư mục chứa tệp nạp. Đổi tên tệp trong lệnh nếu dùng bản không kèm game.

```bat
py -m esptool --chip esp32s3 --port COM6 --baud 460800 write_flash 0x0 AvatarS3-LAPRO-N16R8-0x0.bin
```

Nếu cáp không ổn định, thử 115200. Không nạp tệp gộp tại 0x10000. Khi cập nhật trên cùng bảng phân vùng, dùng `idf.py app-flash` với bản tự biên dịch để giữ NVS và dữ liệu. Bản đã lưu trên flash được ưu tiên so với JAR nhúng.

## Kết nối và chạy

1. Nhấn RESET rồi thả. Mở Serial Monitor ở 115200 baud trên UART0 hoặc USB Serial/JTAG. Chờ tên mạng `AvatarS3-xxxxxx` xuất hiện. Khi bo đã chạy, nhấn BOOT khoảng nửa giây rồi thả, không nhấn RESET cùng lúc. Dòng `Wi-Fi + Web key` chứa mã riêng của bo. Không chia sẻ dòng này hoặc nhật ký chứa mã.
2. Kết nối điện thoại với mạng vừa hiện bằng mã đó. Chọn giữ kết nối khi điện thoại báo không có Internet. Mở `http://192.168.4.1/` và nhập lại mã.
3. Trong **Wi-Fi 2,4 GHz**, nhập tên và mật khẩu mạng nhà. Chờ hiện IP mạng nhà. Khi bo đổi kênh, điện thoại có thể phải kết nối lại. Sau đó có thể vào IP này từ thiết bị cùng mạng. Chỉ dùng LAN tin cậy vì HTTP không mã hóa. Không mở cổng ra Internet. Mật khẩu Wi-Fi và dữ liệu RMS được lưu cục bộ trên flash không mã hóa.
4. Với bản LAPRO, game sẽ mở sau khi có IP nếu tự chạy đang bật. Nếu chưa có game, dùng **Cài tệp JAR**, chọn JAR tin cậy tối đa 4 MiB rồi nhấn **Chạy**. Muốn thay JAR phải dừng game trước. Tệp khác có vùng lưu riêng theo CRC32. Có thể nạp lại đúng tệp cũ để sử dụng dữ liệu đã lưu của nó.
5. Bấm trên màn hình hoặc bàn phím ảo. Hai nút Trái và Phải ở hàng đầu là phím mềm. Nếu game sử dụng ô nhập chuẩn J2ME, trang sẽ hiện ô thay thế nội dung. Với ô nhập tự vẽ của game, dùng bàn phím số trong giao diện.
6. Đóng trang, thoát web hoặc tắt hình vẫn để game chạy. **Dừng** kết thúc máy ảo. **Chạy lại** yêu cầu dừng rồi mở lại. Tùy chọn tự chạy áp dụng cho lần bật nguồn sau khi bo nhận IP. Bo thử kết nối lại Wi-Fi khi mất mạng. Việc đăng nhập lại và giữ phiên do game và máy chủ của game quyết định.

## Kiểm tra trên bo thật

- Xác nhận 8 MiB PSRAM trong nhật ký. Kiểm tra trang quản lý, IP, ảnh đầu tiên và dòng `jar ... heap ...`. Nếu phân vùng game không gắn được, kiểm tra xem bo đã có dữ liệu từ firmware khác hay chưa trước khi cân nhắc xóa.
- Đăng nhập thủ công. Thử phím, nhập chữ, lưu thiết lập, đóng web 10 phút rồi mở lại. Kiểm tra thời gian bật không bị đặt lại. Thử ba chu kỳ dừng và chạy lại.
- Thử mất Wi-Fi và cấp nguồn lại. Xác nhận JAR, dữ liệu lưu và tùy chọn tự chạy. Theo dõi RAM, lỗi máy ảo và trạng thái phiên vài giờ trước khi sử dụng lâu dài. Dùng nguồn USB ổn định.

## Biên dịch riêng

Dùng ESP-IDF 5.4.1, kích hoạt `export.sh` rồi chạy từ thư mục `AvatarS3`. Không chạy từ gốc dự án điện thoại. Bản này chỉ cần các thành phần có sẵn trong ESP-IDF và thư viện nano_j2me cục bộ. Không cần tải cjson, LVGL, codec hoặc esp-sr từ kho thành phần Espressif.

```bash
export IDF_TARGET=esp32s3
idf.py -DAVATAR_JAR="/đường/dẫn/Avatar_LAPRO.jar" build
(cd build && esptool.py --chip esp32s3 merge_bin -o AvatarS3-N16R8-0x0.bin @flash_args)
python3 tests/check_image.py build --jar "/đường/dẫn/Avatar_LAPRO.jar"
```

Dùng `-DAVATAR_JAR=` để bỏ JAR nhúng, và bỏ `--jar` cùng đường dẫn khi kiểm tra bản đó. JAR nhúng phải vừa phân vùng chương trình 5 MiB cùng mã firmware. Tệp `build/AvatarS3-N16R8-0x0.bin` là ảnh gộp. Đừng đưa bản có JAR riêng lên kho công khai. Để kiểm tra trang web, chạy `python3 tests/test_web.py` bằng Python có Playwright và Chromium. Có thể đặt biến CHROMIUM thành đường dẫn trình duyệt.

Mã dùng lại các tệp J2ME của SMARTPHONEMINI cùng thư viện nano_j2me được cung cấp sẵn. Xem LICENSE, LICENSE-EXCEPTION.txt, THIRD_PARTY_NOTICES.txt và thông báo bản quyền trong components/nano_j2me.
