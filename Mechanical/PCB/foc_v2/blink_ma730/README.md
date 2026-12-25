# FOC v2 · MA730 qua USB-C
**Bản tốc độ cao** dùng `make fast` và `python3 fast_monitor.py`. Xem [hướng dẫn MA732](fast/README.md).


Chạy `python3 monitor.py` trên Ubuntu với `python3-tk` và `python3-serial`.
App chỉ tự mở thiết bị USB CDC có tên **FOC v2 MA730** và VID/PID 0483:5740.
Nếu có nhiều bo, chọn cổng ở góc trên. Nhấn **Ghi CSV** để lưu từng bản ghi.
Khi mất dữ liệu hơn một giây, app ẩn góc. Đồ thị hiển thị 10 giây gần nhất.

## Firmware

- `make usb` tạo `build/ma730_usb.elf` và `build/ma730_usb.bin` cho STM32F405RG, địa chỉ flash 0x08000000. `make` giữ bản blink chỉ xem qua SWD.
- Dùng arm-none-eabi-gcc và STM32Cube_FW_F4_V1.28.3. Có thể chỉ định thư mục bằng `make usb CUBE=/đường/dẫn/STM32Cube_FW_F4_V1.28.3`. Phần USB dùng thư viện ST và mã điều chỉnh từ ví dụ STM324xG_EVAL/CDC_Standalone. Dự án Makefile độc lập với việc generate từ src.ioc.
- HSE 8 MHz, SYSCLK 168 MHz, USB 48 MHz. PC9 giữ thấp. SPI3 lấy mẫu 1 kHz. CDC gửi tối đa 100 dòng/giây khi máy tính mở cổng với DTR. Dòng ASCII có dạng `MA730,ms,frame16,samples,spi_errors` kết thúc bằng LF. Góc bằng frame16 × 360 / 65536. Lỗi SPI đếm timeout, không xác nhận nam châm hay dây MISO.
- Cấp nguồn riêng cho bo, giữ BOOT0 thấp khi reset. Dùng cáp dữ liệu vào J7. D− và D+ đi qua U8 tới PA11 và PA12. Q7 kéo PA0 xuống khi có VBUS. Cổng serial của ST-LINK không truyền góc.
- Nếu chỉ thấy ST-LINK, kiểm tra firmware đang chạy từ flash, cáp J7, U8 và PA0. Xem thêm `clock_fault`, `usb_fault`, `usb_sent`, `samples` qua SWD.
- `python3 test_monitor.py` kiểm tra app trên Linux bằng cặp PTY ngay trong phiên đồ họa, không sử dụng cổng thật.
