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

## Bản đi dây tránh pad

- 185 via xuyên hai lớp, giảm 160 so với bản 345 via. Mỗi pha có bốn via 24 V nằm ở khoảng giữa MOSFET và tụ bus. Vùng đồng GND hai mặt vẫn cần đánh giá dòng hồi tiếp dưới tải.
- Đã đối chiếu biên đồng thật của các pad trên cả hai lớp, kể cả pad cùng net. Khoảng cách nhỏ nhất từ mép đồng via tới đồng pad là 0,075 mm, từ mép lỗ khoan tới pad là 0,225 mm. Chi tiết trong [VIA_CHECK.csv](review/VIA_CHECK.csv). VIPPO_REQUIRED.csv chỉ còn hàng tiêu đề.
- IC1 dùng footprint SolidEP_V3, bỏ 25 lỗ xuyên tích hợp trước đây và nối pad đáy với các chân GND trên mặt linh kiện. Đường tản nhiệt thay đổi. Phải kiểm tra nhiệt độ IC1, MOSFET và shunt khi tăng tải trên mẫu thật. Kiểm tra cả điện áp nguồn, nhiễu đo dòng, USB, SPI và khoảng hở nam châm. Chưa xác nhận khả năng chịu dòng hoặc nhiệt bằng thử nghiệm.
- [Kiểm tra DRC](review/DRC.rpt), [ERC](review/ERC.rpt), [sơ đồ PDF](review/schematic.pdf) và [ảnh PCB](review/PCB.png).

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
