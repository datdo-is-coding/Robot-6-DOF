# FOC v3

Mở foc_v3.kicad_pro bằng KiCad 10. Các sheet con và thư viện foc_v3 nằm cùng thư mục. Thư viện 3D tiêu chuẩn dùng KICAD10_3DMODEL_DIR. Mô hình XT30 nằm trong 3dmodels. File foc_v3.step dùng để kiểm tra gá lắp. Hình học USB-C dùng model GCT USB4105 kế thừa, cần so với đầu cắm mua thực tế.

## Cơ khí

- Bo vuông 66 × 66 mm, bo tròn bốn góc R4 mm đồng tâm với H5–H8. Tâm encoder U2 trùng tâm bo, tọa độ KiCad (100, 100) mm, mặt B.Cu.
- H5–H8 là lỗ không mạ Ø3,2 mm cho M3. Tâm cách hai cạnh 4 mm, bước 58 × 58 mm. Vùng cấm đồng quanh mỗi lỗ có đường kính 7 mm.
- Đã bỏ H1–H4 và các vùng chừa đầu vít phía trong. Đầu pha cách nhau 14 mm. J8/J9 bên trái, J12 bên phải, J13, USB-C và SWD dọc cạnh dưới.

## Encoder

U2 dùng MA732, thay cho MA730 của v2. J14 là hàng pad hàn mặt trên F.Cu, dọc mép trái ngay dưới CAN2 khi nhìn từ mặt linh kiện chính với các đầu pha ở phía trên. Pad 1 ở trên cùng. Kích thước pad 1,6 × 2 mm, bước 2,2 mm, không mở kem hàn.

| J14 | Tín hiệu | STM32F405 | U2 |
|---|---|---|---|
| 1 | 3V3 | nguồn | 13 |
| 2 | GND | mass | 8, 10, EP |
| 3 | SCK | PB3 | 12 |
| 4 | MOSI | PC12 | 4 |
| 5 | MISO | PC11 | 7 |
| 6 | CS | PA15 | 5 |

Chọn một encoder trên SPI3. Khi nối encoder ngoài qua J14, để trống U2 vì hai vị trí dùng chung CS. Giữ R61 kéo CS lên. Kiểm tra điện áp, dòng cấp và giao thức encoder ngoài. J13 vẫn dùng SPI2 riêng. File src.ioc được giữ nguyên. Chưa thử firmware với MA732 hay cáp ngoài.

## Chế tạo và kiểm tra

Hai lớp đồng 70 µm, FR4 1,6 mm. Xác nhận với nhà máy khả năng làm đường và khe hở 0,15 mm trên đồng 2 oz, via 0,60/0,30 mm và 0,80/0,40 mm, độ lệch khoan và cửa sổ mask. Yêu cầu che mask via hai mặt. Kiểm tra bản CAM trước khi đặt.

## Đồng công suất và tản nhiệt

Xem [bản đồ hai lớp cùng hướng](review/THERMAL_LAYOUT.png) và [diện tích từng vùng đồng sau khi đổ](review/COPPER.csv). Đây là kiểm tra hình học, chưa mô phỏng hay đo nhiệt.

- [Ảnh trước và sau khi ẩn vùng phủ đồng](review/GND_COMPARE.png). Đã xóa toàn bộ 256 đoạn GND dài tổng cộng 456,51 mm. GND nối qua vùng đồng hai mặt và lỗ mạ. Giữ nguyên 238 via, trong đó cả 56 via GND tiếp xúc với vùng GND ở hai mặt.
- Q1, Q3, Q5 có 7 via VS 0,80/0,40 mm mỗi pha gồm 3 via cạnh drain và 4 via phía tụ bus. Vùng VS ở mặt trước khoảng 46,2 mm² mỗi pha, mặt sau liên tục khoảng 639,6 mm².
- Q2, Q4, Q6 có vùng đồng pha ở cả hai lớp, khoảng 40 mm² mỗi pha ở mặt sau. Ba via nối đồng pha cạnh mỗi MOSFET, tách khỏi điểm lấy tín hiệu SH. Cần kiểm tra nhiễu chuyển mạch và độ quá điều chỉnh khi chạy tải.
- R47–R49 giữ các điểm đo Kelvin và ba via ở đầu GND mỗi shunt. Đã chỉnh biên VS mặt sau gần R47, C12 và C17 để mở rộng GND. Vùng đồng mặt sau nối ba shunt, vùng đồng mặt trước nối về J11. Giữ ba via GND mỗi bên gần hàng tụ C66–C71.
- IC1 giữ pad 49 liền, hàn kín tiếp xúc nhiệt theo [hướng dẫn TI](https://www.ti.com/lit/ds/symlink/drv8323.pdf). Bốn via GND 0,60/0,30 mm cạnh các chân 2, 27, 35 và 43 dẫn xuống lớp dưới. Đồng quanh chân GND vẫn hẹp. Cần so sánh hiệu quả với phương án có lỗ tản nhiệt dưới pad trên mẫu thật.
- Thêm vùng +5 V khoảng 38 mm², 2 via GND cạnh D4 và 2 cạnh D6. Dời C12 xuống 0,97 mm để đi lại đường cấp IC1. Giữ nguyên giá trị, footprint và kết nối của cả 159 vị trí.
- Đã kiểm tra [từng via trên hai mặt](review/VIA_CHECK.csv), kể cả pad cùng net. Khoảng cách nhỏ nhất từ mép đồng via tới pad là 0,075 mm và từ mép lỗ khoan tới pad là 0,225 mm. VIPPO_REQUIRED.csv chỉ còn hàng tiêu đề.
- [DRC](review/DRC.rpt), [ERC](review/ERC.rpt), [sơ đồ PDF](review/schematic.pdf) và [ảnh PCB](review/PCB.png). Trước khi chốt tải, đo nhiệt độ IC1, MOSFET, shunt, diode, sụt áp trên đường công suất và nhiễu đo dòng khi tăng tải. Chưa xác nhận dòng tải, nhiệt độ, EMI và độ vừa cơ khí bằng mẫu thật.

## Tổ hợp linh kiện

Có 83 tụ và trở 0603, gồm 49 trở và 34 tụ. Năm giá trị trở thường dùng là 2,2 Ω, 100 Ω, 1 kΩ, 10 kΩ và 100 kΩ. Hai ngoại lệ là 60,4 Ω cho CAN và shunt 5 mΩ 2512. Bảy trị số tụ 0603 gồm 33 pF, 1 nF, 4,7 nF, 47 nF, 100 nF, 1 µF và 2,2 µF. Giữ tụ nguồn 10 µF và 22 µF theo đúng vỏ và điện áp trong BOM.

| Mạch | Ghép linh kiện | Kết quả danh định |
|---|---|---|
| Nguồn buck | R65 + R6 và R9 + R66 | 11 kΩ / 2 kΩ. Với VFB 0,765 V được 4,9725 V, trước đây 4,9377 V. Đo lại điện áp và quá độ tải. |
| Chia áp bus | R53 nối tiếp cặp R67, R68 song song, cả ba 100 kΩ | 150 kΩ trên, 10 kΩ dưới, giữ tỷ lệ 1/16 |
| Lọc PV_SENSE | C64 và C72 song song, mỗi tụ 4,7 nF | 9,4 nF so với 10 nF, tần số cắt tăng khoảng 6,4% |
| Kéo lên SPI1 MISO | R51 song song R69 | 5 kΩ so với 5,1 kΩ |
| SPI2 SCK | R64, R70, R71 song song | 33,33 Ω so với 33 Ω |
| USB-C CC1 và CC2 | R40 song song R72, R41 song song R73 | 5 kΩ mỗi chân so với 5,1 kΩ. Dùng trở 1%. |

Lắp đủ các phần tử ghép. Giữ nguyên tụ bơm điện tích 47 nF, tụ thạch anh, lọc dòng, VCAP, điện trở cổng và shunt. Với C58, kiểm tra điện dung hiệu dụng còn ít nhất 1 µF ở 3,3 V. Link mua tham khảo trong [BOM](BOM.html), chưa xác nhận tồn kho từng cửa hàng.

Tham khảo [TI DRV8323R, mục 8.3.5.3](https://www.ti.com/lit/ds/symlink/drv8323.pdf) và [AP2112](https://www.diodes.com/part/view/AP2112).
