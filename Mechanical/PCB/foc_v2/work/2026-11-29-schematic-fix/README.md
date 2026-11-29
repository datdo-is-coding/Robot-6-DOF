# Schematic foc_v2 đã sửa — 29/11/2026

Đã cập nhật trực tiếp [project Junction foc_v2](https://junctioneda.com/p/19a8da7b-0008-4f65-89bd-1bf7f59ee26f/edit), PCB chính foc_v2, đủ năm schematic. Các thay đổi được áp dụng qua MCP với change ID 488–492. Có checkpoint trước sửa và bản chụp đầy đủ trong before-online/.

## Cách sửa

Schematic online trước sửa chỉ có 84 linh kiện, còn PCB hiện tại có 148. Bản đã lưu work/encoder-spi2-pads có đủ 148 linh kiện và khớp toàn bộ các kết nối chân của PCB. Đã dùng bản này để phục hồi các phần schematic bị mất bằng cập nhật item, giữ UUID từ thiết kế đã lưu. Không tạo lại PCB hoặc chạy autoroute.

Hai điều chỉnh so với bản đã lưu:
- H2 dùng footprint lỗ 2.7 mm theo PCB hiện tại.
- J7 dùng bản sao symbol USB-C có chân shield SH, cùng hình vẽ và pinout của bản đã lưu, để khớp footprint hiện tại. Symbol nằm trong thư viện Generated.kicad_sym của gói tải xuống; sym-lib-table đã kèm đường dẫn tương đối cho thư viện này. Junction lưu definition của symbol ngay trong schematic.

## Những lỗi đã xử lý

- Có U10 AP2112K-3.3 cấp +3V3 từ +5V, kèm tụ đầu vào/đầu ra.
- C10/C11 tại VCAP_1/VCAP_2 là 2.2 µF; VBAT nối +3V3.
- CAN1: U1.62/PB9 nối U9.TXD; U9.RXD nối U1.61/PB8.
- SPI1: PB5/MOSI nối IC1.SDI, PB4/MISO nối IC1.SDO; SDO có R51 4.7 kΩ kéo lên.
- MA730 nối SPI3 và CS theo đúng pin allocation trên PCB; các chân SSI không dùng được đánh dấu no-connect.
- USB-C có hai Rd 5.1 kΩ độc lập; đã bỏ nhánh USB cấp ngược vào +5V và bỏ các điện trở dữ liệu/pull-up rời của bản schematic cũ, theo thiết kế đang có trên PCB.
- Termination CAN dùng R45/R46 = 60.4 Ω + 60.4 Ω, C62 = 4.7 nF và hai jumper JP1/JP2; loại bỏ tải 40 Ω cũ.
- Reference được khôi phục duy nhất; các đầu dây, chân bỏ trống, mạch đo điện áp/dòng và các phần hỗ trợ còn thiếu được phục hồi theo PCB.

USB ở bản này là cổng self-powered: board lấy nguồn từ bus 24 V. Cắm riêng cáp USB không cấp nguồn hoạt động cho toàn board. Chỉ đóng cả JP1 và JP2 khi board ở cuối bus CAN.

## Kiểm chứng trên dữ liệu tải lại sau khi áp dụng

| Kiểm tra | Kết quả |
| --- | --- |
| KiCad CLI 10.0.7, ERC toàn hierarchy trên bản online tải lại cùng project/thư viện kèm theo | 0 lỗi, 0 cảnh báo |
| Junction ERC đủ 5 sheet | 0 lỗi, 4 cảnh báo label |
| Linh kiện | 148, khớp bản ứng viên đã kiểm tra |
| Kết nối chân | 451, không có sai khác với PCB hiện tại |
| Giá trị và footprint | Khớp bản ứng viên, gồm điều chỉnh H2 |
| Vị trí, pad/net của linh kiện và outline PCB trước/sau | Giữ nguyên |

Bốn cảnh báo Junction là isolated_pin_label tại các nhánh dùng tên net trùng hierarchical label trên cùng sheet. Netlist toàn hierarchy xác nhận mỗi nhánh đều nối đầy đủ ba chân:
- CSA_CAL1: IC1.34, R50.1, U1.24.
- SPI1_MISO: IC1.29, R51.2, U1.56.
- SPI1_SS0: IC1.32, R52.2, U1.51.
- HALL_CS: R61.2, U1.50, U2.5.

Không tắt rule để bỏ các cảnh báo này. Đã xem hình sheet gốc, MCU/nguồn và USB/CAN sau sửa.

## File bằng chứng

- after-online/: năm schematic tải lại từ Junction, cùng file project và các thư viện để mở/kiểm tra bằng KiCad.
- after-online-erc.json: kết quả ERC hierarchy sau sửa.
- after-online-netlist.xml: netlist sau sửa.
- verification.json: số linh kiện, số chân, kết quả đối chiếu.
- junction-after-erc.json: ERC từng sheet từ Junction.
- before-board-geometry.json, after-board-geometry.json: đối chiếu PCB.
- applied-changes.json: các change ID đã áp dụng.
- restoration-payload.json, restore_on_junction.py: nội dung phục hồi và script đã dùng.

Chưa thử firmware/phần cứng, chưa đo nguồn hoặc tín hiệu và chưa chạy lại DRC đồng. ERC và pin-net parity không xác nhận khả năng chịu tải, nhiệt hay độ chính xác encoder.

