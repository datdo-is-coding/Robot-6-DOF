# Dọn chân dự phòng và khôi phục symbol — 29/11/2026

Đã cập nhật trực tiếp project Junction foc_v2, PCB chính foc_v2.

## Đã xử lý

- Khôi phục 48 định nghĩa symbol bị mất trong bốn sheet MCU, GATE_DRV, HALL, COMMUNICATION. Ảnh người dùng gửi là trạng thái các instance không tải được thư viện, không phải các linh kiện/chân đó thừa.
- Nạp lại hình symbol cho các instance. Đã xem lại MCU, MA730 và USB/CAN: các ô ?? được thay bằng hình linh kiện. Các field nhận diện thư viện được lưu ẩn để cập nhật lại liên kết symbol; không thay đổi điện trở, tụ, chân hay vị trí.
- Bỏ sáu hierarchical port không dùng khỏi sheet gốc và MCU: IO_PB2, IO_PC5, IO_PC15, IO_PD2, UART1_TX, UART1_RX.
- Bỏ các wire stub của sáu port trên, đặt no-connect trực tiếp trên chân MCU.
- Khôi phục khổ A3 cho GATE_DRV vì bản online đã chuyển thành A4 trong khi mạch còn nằm ngoài khung A4.
- Giữ J13/SPI2, R64 và các test point; chưa có yêu cầu xác nhận bỏ chức năng encoder ngoài.

## Chân MCU không dùng

STM32F405RGTx vẫn giữ đủ 64 chân trong symbol theo IC thực. Chỉ bỏ các port/wire không dùng; không xóa chân vật lý khỏi pinout hoặc footprint.

| Nhóm | Chân |
| --- | --- |
| Sáu port vừa dọn | PB2 (28), PC5 (25), PC15 (4), PD2 (54), PB6/UART TX (58), PB7/UART RX (59) |
| Đã không dùng từ trước | PC1 (9), PA2 (16), PA7 (23), PB0 (26), PB1 (27), PC6 (37), PC7 (38), PC8 (39) |

Cả 14 GPIO trên hiện có no-connect ở MCU. Nguồn VDD/VDDA/VBAT, VSS/VSSA, VCAP, reset/boot, thạch anh, SWD, PWM, sense dòng, SPI1/DRV8323, SPI3/MA730, CAN và USB đều được giữ.

MA730: A/B/Z, PWM và SSI đang không dùng nên để NC theo mạch hiện tại. SSCK có pull-down nội; TEST phải nối GND và chân NC phải để hở theo [datasheet MPS, bảng Pin Functions, trang 8](https://www.monolithicpower.com/media/document/m/a/ma730_r1.01.pdf). TEST, GND và exposed pad vẫn giữ nối GND; các chân này không phải phần thừa để xóa. MGH/MGL vẫn tới TP2/TP3.

Nếu chắc chắn chỉ cần MA730 onboard, có thể bỏ tiếp J13 và R64 để không dùng PC2/PC3/PB10/PB12 cho SPI2/CS ngoài. Việc đó cần sửa đồng thời schematic, PCB và cấu hình SPI2 trong src.ioc; chưa thực hiện ở lượt này.

## Kiểm chứng

- ERC KiCad 10.0.7 toàn hierarchy trên bản online tải lại, dùng project/thư viện kèm theo: 0 lỗi, 0 cảnh báo.
- Junction ERC từng sheet: 0 lỗi; còn bốn cảnh báo isolated_pin_label tại các nhánh pull-up/pull-down đã có từ bản trước.
- Vẫn đủ 148 linh kiện và 451 gán chân.
- Toàn bộ nhóm chân nối với nhau giữ nguyên, so với bản sửa đã được đối chiếu PCB ở lượt trước.
- Chỉ đổi tên sáu net chỉ có một chân MCU sang tên unconnected. Không có thay đổi nhóm kết nối điện nào.
- Giá trị và footprint của linh kiện giữ nguyên.
- J13 và SWD J5 được giữ. Không sửa firmware hoặc đồng PCB.

Bốn cảnh báo label được netlist xác nhận vẫn nối đúng:
- IC1.34–R50.1–U1.24 (CSA_CAL1).
- IC1.29–R51.2–U1.56 (SPI1_MISO).
- IC1.32–R52.2–U1.51 (SPI1_SS0).
- R61.2–U1.50–U2.5 (HALL_CS).

## Điểm còn phải làm khi kiểm thử hệ thống

Phần schematic của đường điều khiển một motor và MA730 đã được kiểm tra kết nối. Chưa xác nhận phần cứng chạy ổn định, tải/nhiệt, dạng sóng nguồn/CAN/USB hoặc tương thích firmware khi chạy.

Trong src.ioc hiện tại, PC0/ADC2 chưa được khai báo, trong khi schematic có MOTOR_TEMP_ADC vào PC0. Nếu dùng J12/NTC để đọc nhiệt, cần bổ sung cấu hình và xử lý ADC tương ứng trong firmware. Chưa sửa phần mềm ở lượt này.

## File

- final-online/: năm schematic mới nhất và các thư viện/project để mở bằng KiCad.
- final-online-erc.json, final-online-netlist.xml, verification.json: bằng chứng ERC và kết nối.
- before-online/: trạng thái cache bị mất trước khi sửa lượt này.
- repair_symbol_caches.py, remove_unused_ports.py: thao tác đã thực hiện qua MCP.
- junction-after-erc.json: kiểm tra từng sheet của Junction.

