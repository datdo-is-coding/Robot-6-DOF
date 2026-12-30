# FOC Scope · PM6010 trên foc_v2, R015, 24 V

## Trước khi thử

Chỉ dùng với bo STM32F405, ba shunt 15 mΩ, MA732 và cụm motor 14 đôi cực đã kiểm tra chiều. Bù góc phụ thuộc vị trí encoder. Firmware mới đã được kiểm tra bằng mô hình và truyền thông giả lập. Vòng vị trí và đáp ứng khi có tải chưa được xác nhận trên động cơ thật.

Cố định motor và gá tải. Để trục có thể xoay cả hai chiều khi căn. Không treo tải phụ thuộc vào mô-men giữ, không dùng tay tạo tải. Chuẩn bị ngắt nguồn công suất độc lập và tránh xa bộ phận quay. Hết thời gian, khi có lỗi hoặc khi mất kết nối, cầu công suất ngắt và trục được thả tự do. Esc là yêu cầu dừng qua phần mềm.

## Chạy một lượt

1. Dùng firmware **FOC v2 Servo24** và cáp dữ liệu USB-C J7. Chạy **FOC Scope / USB-C Servo24**. Nút **MA732 Fast** chỉ dùng cho firmware encoder cũ. Không mở hai app cùng cổng.
2. App tự kết nối khi mở, không tự chạy. Chọn **Tốc độ**, nhập RPM. Có thể giữ mặc định 10 s và 60 mA. **Kết nối USB-C** tìm đúng thiết bị CDC 0483:5740 có tên FOC v2 Servo24, gửi PING và giữ kết nối khi bạn sửa thông số. App không nạp lại firmware.
3. Trong chế độ Tốc độ hoặc Vị trí + ghim, nhấn **Enter** ngay trong ô RPM hoặc góc hoặc bấm **Gửi lệnh**. Mọi chế độ đều có thể bấm **Chạy** khi đã cố định tải và tránh xa trục. Có thể bấm trực tiếp từ màn hình mở app, không cần kết nối trước. App sẽ gửi CHECK mới và chỉ chạy nếu bo trả về trạng thái đạt. Bước căn khoảng 1,06 s có thể làm trục giật. Thử không tải trước.
4. Khi ô nhập mở lại, nhập RPM hoặc góc mới rồi bấm **Gửi lệnh** hoặc Enter. Chờ thông báo STM32 đã nhận. Có thể gửi nhiều lần trong cùng phiên, không cần nạp hay căn lại. Xác nhận chỉ cho biết MCU nhận lệnh. Xem đường đo để biết tốc độ thực.
5. Trong chế độ tốc độ, nhập 0 rồi Enter để dừng và nhả trục. **DỪNG** hoặc **Esc** dùng được cho mọi chế độ. Ngắt nguồn độc lập nếu không xác nhận được PWM tắt. Đợi trục dừng hẳn trước khi thay gá. Iq không phải số đo mô-men tải.

| Chế độ | Lệnh và phản hồi |
|---|---|
| Tốc độ | 1–300 RPM, một chiều, tăng giảm 25 RPM/s. Đoạn 10 → 300 RPM theo lệnh mất 11,6 s sau 0,5 s khởi động. Chưa đo đáp ứng thật ở gia tốc mới. |
| Vị trí + ghim | −90° tới +90° theo mốc ngay trước căn, tốc độ quỹ đạo 20–60°/s. Có thể gửi góc mới cùng cách với RPM. Khi sai số trong ±1° và tốc độ không quá 1 RPM liên tục 100 ms, bắt đầu tính thời gian ghim. Vòng vị trí tiếp tục điều chỉnh dòng hai chiều. |
| Ghim trục | Trở về vị trí ngay trước căn và giữ. Muốn đổi góc trực tiếp, chọn Vị trí + ghim. |

Mỗi lệnh giữ 2–10 s sau khi quỹ đạo tốc độ tới đích hoặc khi góc đã ổn định. Gửi lệnh mới trước khi hết thời gian để thay đổi đích. Tổng phiên tối đa 90 s. Iq đặt 30–150 mA sau căn. Mẫu pha ngắt ở 350 mA. Firmware giữ bảo vệ nguồn 23–25 V, tổng dòng, driver, PWM, hành trình và mất heartbeat 450 ms. Không tự khởi động lại.

## Đọc kết quả

Biểu đồ vị trí dùng mốc tương đối của lượt chạy. Thẻ góc luôn là góc encoder tuyệt đối 0–360°. Biểu đồ Id, Iq và Iq đặt lấy một mẫu mỗi 10 ms từ vòng dòng 1 kHz. Chọn **Duty** để hiện thêm đồ thị PWM. Dữ liệu hiển thị không phản ánh mọi đỉnh giữa hai mẫu. Đỉnh pha tích lũy trong báo cáo được kiểm tra riêng. Sau lượt hoàn tất, dòng tóm tắt hiển thị sai số tuyệt đối trung bình và Iq RMS ở đoạn giữ. Mã kết thúc lưu cạnh CSV trong tệp .txt cùng tên. CSV lưu trong `runs/` khi có mẫu, kể cả lượt dừng sớm. Rê chuột lên biểu đồ hoặc kéo thanh thời gian để xem lại.

## Build và kiểm tra không cần kết nối bo

App sử dụng Python 3, Tk, NumPy và pyserial. Kết nối USB-C trực tiếp, không gọi OpenOCD lúc điều khiển. Build từ thư mục blink_ma730 với công cụ ARM và STM32Cube như README.

```sh
make -B build/servo_usb.bin build/servo_usb_ram.elf build/servo24.elf
python3 -m unittest test_foc_scope test_servo_link test_servo_usb
python3 foc_scope.py
```

Bản `servo_usb_ram.elf` chỉ chạy tới khi mất nguồn hoặc reset. Bản lưu lâu dài là `build/servo_usb.bin` tại 0x08000000 hoặc `build/servo_usb.elf`. Ghi bản này sẽ thay firmware MA732 Fast trong flash. Tệp `servo24.elf` riêng chỉ dành cho SWD và kiểm thử host cũ.

## Giao thức CDC

Hàm `packet` trong servo_usb.py đóng khung 20 byte little-endian, magic S24C, mã lệnh, số thứ tự, phiên, chế độ, đích, thời gian, giới hạn Iq, tốc độ góc và tổng byte. Phản hồi S24T 60 byte chứa trạng thái, lỗi, số mẫu, đỉnh dòng, bus, duty, xác nhận lệnh và số đo. Mã SET thay giá trị đích sau khi căn, không đổi chế độ hoặc giới hạn bảo vệ. Giữ app hoạt động để gửi heartbeat.


## Tốc độ phản hồi USB-C

Mỗi khung S24T dài 60 byte. Khi chờ, firmware gửi mỗi 20 ms (50 Hz). Khi chạy, cứ 200 chu kỳ PWM 20 kHz gửi một khung (100 Hz). Góc trên bên phải hiển thị tần số khung thực nhận trên máy tính theo khoảng đo một giây. Trong lúc CHECK có thể ngắt quãng. Đồ thị vẽ lại khoảng 20 lần/s.
