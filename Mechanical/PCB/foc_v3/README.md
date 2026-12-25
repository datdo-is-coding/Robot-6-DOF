# FOC v3

Mở foc_v3.kicad_pro bằng KiCad 10. Các sheet con và thư viện foc_v3 nằm cùng thư mục. Thư viện 3D tiêu chuẩn dùng KICAD10_3DMODEL_DIR. Mô hình XT30 nằm trong 3dmodels. File foc_v3.step dùng để kiểm tra gá lắp. Hình học USB-C dùng model GCT USB4105 kế thừa, cần so với đầu cắm mua thực tế.

## Cơ khí

- Bo vuông 66 × 66 mm, bo tròn bốn góc R4 mm đồng tâm với H5–H8. Tâm encoder U2 trùng tâm bo, tọa độ KiCad (100, 100) mm, mặt B.Cu.
- H5–H8 là lỗ không mạ Ø3,2 mm cho M3. Tâm cách hai cạnh 4 mm, bước 58 × 58 mm. Vùng cấm đồng quanh mỗi lỗ có đường kính 7 mm.
- Giữ các lỗ cũ trên vòng chia Ø44 mm. H1, H3, H4 khoan Ø3,2 mm, H2 khoan Ø2,7 mm theo PCB gốc.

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

Hai lớp đồng F.Cu và B.Cu 70 µm, FR4 danh định 1,6 mm. Xác nhận khả năng làm mạch 2 oz với đường mạch và khe hở nhỏ nhất 0,15 mm, via 0,60/0,30 mm và via trong pad trước khi đặt hàng. Yêu cầu nhà máy xác nhận công nghệ lấp nhựa và mạ phẳng via trong pad (VIPPO). VIPPO_REQUIRED.csv liệt kê bảo thủ 129 vị trí via có mép khoan chạm hoặc cách pad SMD cùng net dưới 0,10 mm. Một via có thể xuất hiện ở nhiều hàng. Tọa độ tuyệt đối KiCad, đơn vị mm. Lỗ tản nhiệt tích hợp trực tiếp trong footprint IC1 cần được nhà máy xem xét riêng.

Báo cáo ERC, DRC và ảnh hai mặt ở review/. Đã kiểm tra parity sau khi đổ đồng, so sánh netlist với v2 cho thấy 451 chân cũ giữ net, thêm 6 chân J14. Chưa xác nhận nhiệt, dòng tải, tính toàn vẹn tín hiệu, nhiễu đo dòng, độ vừa cơ khí và khoảng cách nam châm trên mẫu thật.
