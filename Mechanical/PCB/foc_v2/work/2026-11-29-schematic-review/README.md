# Kiểm tra schematic foc_v2 — 29/11/2026

Đã kết nối Junction MCP và kiểm tra project [foc_v2](https://junctioneda.com/p/19a8da7b-0008-4f65-89bd-1bf7f59ee26f/edit), ID 19a8da7b-0008-4f65-89bd-1bf7f59ee26f. Phạm vi là PCB chính foc_v2, gồm sheet gốc và MCU, GATE_DRV, HALL, COMMUNICATION; không kiểm tra các bản scratch, before, candidate hoặc backup.

Đây là review bản online lấy trực tiếp qua MCP. Chưa sửa schematic, PCB, rule hoặc tạo comment trên thiết kế. Các highlight chỉ là đánh dấu tạm thời. File trong junction-snapshot là bản chụp phục vụ kiểm chứng, không thay thế file thiết kế đang làm.

## Các lỗi cần ưu tiên

### 1. [P1] Rail +3V3 chưa có nguồn cấp trong schematic

Net +3V3 cấp cho U1.19/32/48/64, U2.13, U9.5 và IC1.26. Đã duyệt toàn bộ linh kiện trên bốn sheet con và netlist toàn hierarchy: không có regulator hoặc đầu nối nguồn vào +3V3. DVDD của DRV8323 là net riêng, chỉ nối IC1.36 và C20; không nối với +3V3. Buck hiện có tạo net +5V.

Hậu quả: MCU, encoder và VIO của CAN không có đường cấp nguồn 3.3 V được thể hiện trong thiết kế. Bổ sung nguồn 3.3 V phù hợp tải hoặc đầu vào 3.3 V ngoài thực sự được nối vào rail. Việc thêm PWR_FLAG đơn thuần không khắc phục thiếu nguồn vật lý.

Bằng chứng: junction-nets.json, junction-netlist.xml, danh sách linh kiện trong các snapshot; ERC báo hai power_pin_not_driven trong sheet MCU, cần phân biệt với thiếu ký hiệu nguồn driving ở GND.

### 2. [P1] Tụ VCAP của STM32F405 sai giá trị

MCU: U1.31 (VCAP_1) nối C10 = 100 nF xuống GND; U1.47 (VCAP_2) nối C11 = 100 nF xuống GND. Cấu hình regulator hoạt động cần 2.2 µF ở mỗi chân. Sai giá trị có thể gây lỗi khởi động hoặc hoạt động không ổn định.

Hướng sửa: đổi C10 và C11 thành tụ gốm 2.2 µF đáp ứng ESR của datasheet; chọn footprint và mã linh kiện phù hợp.

Nguồn: [ST DS8626 Rev 12, mục 6.1.6, hình 21 và đặc tính VCAP](https://www.st.com/resource/en/datasheet/stm32f405rg.pdf).
Bằng chứng: MCU.kicad_sch trong snapshot, junction-nets.json và netlist.

### 3. [P1] CAN TX/RX bị nối đảo ở sheet gốc

Netlist toàn hierarchy xác nhận:

| Net hiện tại | Chân thực sự nối |
| --- | --- |
| /COMMUNICATION/CAN_TX | U1.61 PB8/CAN1_RX ↔ U9.1 TXD |
| /COMMUNICATION/CAN_RX | U1.62 PB9/CAN1_TX ↔ U9.4 RXD |

Với CAN1 phần cứng trên PB8/PB9, TX đang đi vào RXD và RX đang đi vào TXD. Không thể sửa bằng đổi tên net trong firmware.

Hướng sửa: nối U1.62 PB9/CAN1_TX → U9.1 TXD; nối U9.4 RXD → U1.61 PB8/CAN1_RX. Sửa hai wire tương ứng ở sheet gốc. Vị trí hiện tại: CAN1_TX tại (125.73, 66.802), CAN1_RX tại (125.73, 69.342); COMM CAN_TX tại (125.73, 54.61), CAN_RX tại (125.73, 57.15), đơn vị mm.

Nguồn đối chiếu chức năng MCU: [ST DS8626, bảng pin và alternate function](https://www.st.com/resource/en/datasheet/stm32f405rg.pdf).
Bằng chứng: sheet gốc render qua MCP và junction-netlist.xml.

### 4. [P1] SPI MOSI/MISO giữa MCU và DRV8323 bị nối đảo

| Net hiện tại | Chân thực sự nối |
| --- | --- |
| /GATE_DRV/SPI1_MISO | U1.57 PB5/SPI1_MOSI ↔ IC1.29 SDO |
| /GATE_DRV/SPI1_MOSI | U1.56 PB4/SPI1_MISO ↔ IC1.30 SDI |

Hậu quả: SPI1 phần cứng không giao tiếp đúng với DRV8323; MCU MOSI còn có thể tranh mức với SDO khi hoạt động.

Hướng sửa: U1.57 PB5/MOSI → IC1.30 SDI; IC1.29 SDO → U1.56 PB4/MISO. Hai wire ngang tại sheet gốc đang nối các pin ngược tên, ở y = 110.49 và y = 118.11 mm.

Nguồn: [ST DS8626, alternate function](https://www.st.com/resource/en/datasheet/stm32f405rg.pdf), [TI DRV832x, mục 8.3.1.2.1 SPI Interface](https://www.ti.com/lit/ds/symlink/drv8323r.pdf).
Bằng chứng: junction-netlist.xml và snapshot sheet gốc.

### 5. [P1] MA730 chưa nối vào MCU

Sáu sheet pin HALL_CS, HALL_MOSI, HALL_SCLK, HALL_SSCK, HALL_SSD, HALL_MISO ở sheet gốc đều không có wire nối MCU. Trong netlist, các net /HALL/HALL_* chỉ có chân U2 tương ứng; không có U1.

Hậu quả: MCU không đọc được encoder onboard theo các giao tiếp đang vẽ. ERC hierarchy cũng báo U2 MOSI/SCLK/CS/SSCK không được drive.

Hướng sửa: chọn giao tiếp cần sử dụng, nối CS/MOSI/MISO/SCLK tới bus SPI và chip select phù hợp; xử lý các chân giao tiếp còn lại theo chế độ được chọn. Không thể thay các đường cần dùng bằng cờ no-connect. Chưa chọn giúp một bus mới vì đây chỉ là review.

### 6. [P1] Termination CAN đang có tải tương đương 40 Ω trên một board

COMMUNICATION: R30 = 120 Ω nối trực tiếp CAN_P–CAN_N; đồng thời R29 = 30 Ω nối CAN_P tới điểm giữa, R31 = 30 Ω nối điểm giữa tới CAN_N. C49 từ điểm giữa xuống GND.

Ở DC: R_eq = 120 || (30 + 30) = 40 Ω. Đây là tải của riêng board, chưa tính các node khác.

Hướng sửa: nếu board là node cuối bus, dùng một termination 120 Ω, hoặc split termination 60 Ω + 60 Ω và bỏ nhánh 120 Ω song song. Nếu là node giữa, termination cần ngắt được. Xem lại C49 = 100 nF khi chốt cấu hình split; AH1014 nêu 4.7–47 nF cho mạch ví dụ.

Nguồn: [NXP AH1014 Rev 1.50, mục 8.5, hình 44](https://www.nxp.com/docs/en/supporting-information/AH1014.pdf).
Bằng chứng: junction-nets.json và render COMMUNICATION qua MCP.

### 7. [P1] USB-C CC1/CC2 bị đánh dấu no-connect

J7.A5 CC1 và J7.B5 CC2 chỉ có chính chân connector, đều đặt cờ no-connect. Không có Rd hoặc CC controller.

Nếu cổng dùng như USB device/sink như cách mạch đang đưa VBUS qua D5 vào +5V, nguồn USB-C có thể không nhận attach và không cấp VBUS khi dùng cáp C-to-C.

Hướng sửa: mỗi CC có một điện trở Rd 5.1 kΩ riêng xuống GND cho cấu hình sink cố định; không nối hai CC với nhau. Nếu cần role khác phải thiết kế CC theo role đó.

Nguồn: [TI An Engineer’s Guide to USB Type-C, phần CC](https://www.ti.com/lit/eb/slyy228/slyy228.pdf), [TI TUSB320, bảng Electrical Characteristics của CC1/CC2](https://www.ti.com/lit/ds/symlink/tusb320.pdf).
Bằng chứng: snapshot COMMUNICATION, no-connect tại (57.15,39.37) và (57.15,41.91) mm.

### 8. [P1] SDO của DRV8323 thiếu pull-up ngoài

Net tại IC1.29 SDO chỉ có IC1 và MCU; không có điện trở kéo lên trên sheet GATE_DRV, sheet MCU hoặc trong netlist toàn hierarchy.

SDO là open-drain và datasheet yêu cầu pull-up ngoài. Sau khi sửa MOSI/MISO, vẫn cần bổ sung pull-up SDO về rail logic phù hợp và chọn trị số theo tốc độ SPI/tải. Không thay thế kết luận này bằng giả định pull-up nội MCU đã được bật.

Nguồn: [TI DRV832x, bảng chức năng chân DRV8323R và mục 8.3.1.2.1](https://www.ti.com/lit/ds/symlink/drv8323r.pdf).

### 9. [P2] VBAT của MCU để hở

U1.1 VBAT có cờ no-connect, không có nguồn dự phòng.

Hướng sửa: khi không dùng pin dự phòng, nối VBAT với VDD theo hướng dẫn phần backup domain và thêm tụ 100 nF tại chân. Đây không phải cách xử lý chân nguồn bằng no-connect.

Nguồn: [ST RM0090, mục 5.1.2 Battery backup domain](https://www.st.com/resource/en/reference_manual/dm00031020-stm32f4xx-reference-manual-stmicroelectronics.pdf).

### 10. [P2] Annotation và các điểm nối chưa hoàn tất

Junction báo duplicate reference tại C1–C3, R1–R5 và J1 giữa MCU/GATE_DRV; R_SA còn bị báo unannotated. Netlist KiCad xuất ra cũng chứa hai bộ component cùng các reference trên và in cảnh báo annotation errors. Cần annotation duy nhất trên toàn hierarchy trước khi đồng bộ PCB/BOM. Không tự renumber vì có thể ảnh hưởng liên kết với PCB đang có.

Các sheet pin ENCD1_A/B/I, IO_PB2, IO_PC15, IO_PC4, IO_PC5, IO_PD2, PV_SENSE, SPI1_SS1 hiện chưa được nối hoặc xử lý ở sheet gốc. Các chân không dùng cần được xác nhận theo thiết kế trước khi đặt no-connect; PV_SENSE hiện không có mạch chia áp bus.

GATE_DRV có hai đầu wire hở tại (330.2, 50.8) và (330.2, 175.26) mm. Các cảnh báo off-grid cần được phân loại theo kết nối thực, không kết luận mọi điểm off-grid đều đứt mạch. SNA/SNB/SNC đang cùng net GND: cảnh báo nhiều tên net chưa chứng minh sai nguyên lý; cần rà Kelvin ở PCB khi làm layout review.

## Kết quả ERC và kiểm chứng

### Junction MCP, chạy riêng từng sheet

| Sheet | Errors | Warnings |
| --- | ---: | ---: |
| foc_v2.kicad_sch | 16 | 8 |
| MCU.kicad_sch | 6 | 0 |
| gatedrv.kicad_sch | 6 | 93 |
| hall.kicad_sch | 0 | 0 |
| communication.kicad_sch | 0 | 0 |
| Tổng lượt báo qua 5 sheet | 28 | 101 |

Đây là tổng kết quả các lượt kiểm tra từng sheet, không phải một lượt ERC toàn hierarchy. Junction ghi rõ các net qua hierarchical/global label được coi là drive từ sheet khác, nên riêng HALL/COMMUNICATION báo 0 không có nghĩa đường giao tiếp toàn mạch đã đúng.

### KiCad CLI 10.0.7, toàn hierarchy trên bản chụp Junction

Đã xuất netlist XML và chạy ERC với --severity-all: 16 errors, 120 warnings, tổng 136 mục. Netlist export thành công nhưng có cảnh báo annotation errors.

Hai kết quả ERC không được cộng gộp. Bản chụp không lấy được .kicad_pro qua API read_document nên CLI dùng cấu hình mặc định của môi trường; kiểm tra hierarchy, thư viện và severity cũng khác lượt kiểm tra từng sheet trên Junction. Có cảnh báo về thư viện/footprint cục bộ; chúng không tự chứng minh footprint trên dịch vụ bị mất.

Bằng chứng:
- [junction-erc.json](junction-erc.json): nguyên kết quả ERC của năm sheet từ MCP.
- [junction-nets.json](junction-nets.json): kết nối nội bộ bốn sheet con từ MCP.
- [junction-netlist.xml](junction-netlist.xml): netlist KiCad toàn hierarchy của bản chụp online.
- [kicad-hierarchy-erc.json](kicad-hierarchy-erc.json): ERC CLI toàn hierarchy.
- junction-snapshot/: nguyên năm schematic lấy từ MCP.

Các lỗi CAN/SPI được kết luận từ đường dây và netlist, không chỉ từ tên label. Symbol IC1 trong netlist đang khai báo các chân liên quan là passive; kết hợp GPIO MCU kiểu bidirectional làm ERC khó bắt lỗi chức năng này.

## Phạm vi chưa xác minh

Chưa chạy DRC PCB, chưa kiểm tra parity schematic–PCB, footprint/pinout đầy đủ của tất cả linh kiện, dòng tải/nhiệt, thông số và derating tụ bus, giá trị tải thạch anh theo mã chính xác, waveform USB/CAN, layout Kelvin/return path, firmware hay phần cứng. R26 kéo D+ và R27/R28 = 100 Ω cần được đối chiếu tiếp với hướng dẫn USB phần cứng STM32 khi sửa khối USB. Những mục này không phải kết luận lỗi đã xác nhận trong báo cáo.

Báo cáo này chỉ phản ánh bản Junction ở thời điểm review; ERC sạch sau khi sửa cũng không thay thế thử nghiệm phần cứng.

