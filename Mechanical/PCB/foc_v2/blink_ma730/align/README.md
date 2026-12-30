# Căn rotor một lần trong RAM

Build bằng `make align` trong thư mục blink_ma730. Bản ELF dùng SRAM 0x20000000, giữ nguyên firmware flash. Dùng OpenOCD với WORKAREASIZE bằng 0 để tránh ghi đè vector khi verify. Bản này không phát USB. Reset trở về firmware flash cũ. Không dừng CPU trong lúc chạy PWM.

Thiết kế thử cho DRV8323RS, 6 PWM, shunt 2 mΩ, điện trở gate 3,3 Ω và nguồn thử 12 V có giới hạn dòng. Trước khi thử cần đối chiếu điện áp VS bằng đồng hồ với PA6, xác nhận đúng cầu chia R53/R54 và linh kiện bảo vệ nguồn. D6 theo PCB là SMBJ30A có điện áp làm việc 30 V. Không cấp liên tục 36 V với D6 này.

Khởi động ở IDLE với PC9 và MOE thấp. Kiểm tra qua SWD bằng biến report. Lệnh CMD_CHECK chỉ đánh thức driver sau kiểm tra bus, giữ 6 ngõ PWM thấp, đọc lại cấu hình, đo zero của ba kênh và tắt driver. CMD_ALIGN chỉ hợp lệ sau CHECKED trong 60 giây. Mỗi lần khởi động chỉ cho một lần phát PWM. Ghi abort_test khác 0 để yêu cầu dừng. Khi thử cần có thể cắt nguồn trực tiếp.

TIM1 20 kHz đặt vector A dương, B và C thấp. Dòng mục tiêu tăng trong 100 ms, giữ 200 ms, giảm trong 100 ms. Mỗi chu kỳ lấy mẫu ba shunt trong khoảng cả ba MOSFET dưới dẫn. Duty tối đa 5%. Ngưỡng 750 mA chỉ áp dụng cho mẫu đo, không giới hạn đỉnh xung giữa hai lần đo. Không dùng làm chế độ chạy liên tục.

report.state từ 0 đến 5 lần lượt là IDLE, CHECKING, CHECKED, DRIVING, DONE và FAULT. Xem enum trong align.c để giải mã report.error. Góc cơ tính bằng raw × 360 / 65536. before, held và after là góc trước, cuối khoảng giữ và ngay khi ngắt. report.angle tiếp tục cập nhật sau đó. avg_ma là trung bình trị tuyệt đối lớn nhất của ba dòng lúc giữ. DONE chỉ xác nhận chương trình đã hoàn tất. Cần kiểm tra rotor thật và độ lặp lại trước khi dùng góc làm mốc điện. Không ghi offset hay số đôi cực.

Bản mặc định vẫn khóa BOARD_VALIDATED. R53 và R54 đã lắp. Bản build/align12.elf dành riêng cho lần thử 12 V trên bo này, giữ kiểm tra điện áp, driver và offset trước khi chạy. Bản build/drv_check.elf chỉ kiểm tra SPI và ADC, không phát PWM.

Lần thử PM6010 ngày 23/12 kết thúc ở POLARITY sau 558 chu kỳ, peak_ma = 120, duty_max = 285, cả hai thanh ghi lỗi bằng 0. CSV lưu mẫu mỗi 1 ms, chưa có mẫu tại thời điểm ngắt. Bản build sau thử nghiệm bổ sung last_current để đọc cả ba dòng và tổng tại chu kỳ cuối.

## Kiểm tra sau sửa dấu, 23/12

Theo [TI DRV8323, hình 8-26 và phương trình 3](https://www.ti.com/lit/ds/symlink/drv8323.pdf#page=42), dòng qua shunt hướng xuống GND tỉ lệ với Vzero − VSO. Khi ba MOSFET dưới cùng dẫn, quy ước dòng dương đi vào cuộn dây cho phép dùng ADC − offset. Với vector đang thử, A dương, B và C âm. trip_mask dùng bit 0/1/2 cho A/B/C ngược dấu quá 100 mA và bit 3 cho tổng vượt ±200 mA. Giữ giới hạn mẫu 750 mA. Kênh B dùng PA3 trực tiếp.

Bản RAM align12 hoàn tất 8000 chu kỳ ở 12 V. Xem pm6010_fixed_20kHz.csv. Trong 200 ms giữ, A/B/C trung bình lần lượt +108/−22/−77 mA ở mức duty tối đa 5%. Cần kiểm tra thêm mức chênh B/C trước khi dùng làm phản hồi FOC. Góc thay đổi từ 110,36° tới 111,14° lúc giữ rồi trở về gần vị trí cũ. Chưa xác nhận mốc điện. Đã reset về bản MA732.

## Đối chiếu pha B, 23/12

Bản align đọc A/B/C lần lượt bằng ADC1/ADC3/ADC2, khởi động sát nhau. Đọc lại B trên ADC1 sau A và trên ADC3 để so sánh. Mỗi phép đo có offset riêng. Không đảo dấu B. Trong [808 mẫu ở 12 V](pm6010_B_adc_compare.csv), 64 mẫu cuối có trung bình A/B/C khoảng +47/−1/−55 mA. B đọc lại trên ADC1 và ADC3 đều gần 0. Đây là dòng ước tính từ ADC.

Bản RAM giới hạn duty 6% dừng ở chu kỳ 807 (40,35 ms) với NO_CURRENT. Mẫu đó là +30/−10/−30 mA, cả ba dưới 60 mA về trị tuyệt đối. Ngưỡng này xét một mẫu khi đã chạm trần duty. Không có POLARITY hay lỗi driver trong lần này. Chưa xác nhận align.

Bản drv_check bổ sung report.ref_test gồm ba lượt đo A/B/C khi giữ sáu đầu vào PWM thấp, lần lượt VREF_DIV = 1, 0, 1. Mỗi giá trị là trung bình 64 mẫu ADC1. Phép này kiểm tra đáp ứng ngõ ra khuếch đại tới ADC, không kiểm tra dòng qua shunt.

### Kết quả đo tĩnh 23/12, nguồn 12 V

SWD đọc CHECKED, error = 0, Vbus 12494 mV theo hệ số danh định. Hai thanh ghi lỗi driver đều bằng 0. Không phát PWM.

| VREF_DIV | A | B (PA3) | C |
|---|---:|---:|---:|
| 1 ban đầu | 1975 | 1987 | 1995 |
| 0 | 3627 | 3637 | 3648 |
| 1 khôi phục | 1985 | 1997 | 2003 |

Biên độ bước đầu A/B/C là 1652/1650/1653 count. Kênh B bám thay đổi tham chiếu tương tự hai kênh còn lại. Chưa xác minh được độ lợi vi sai từ R48 đến SPB/SNB khi có dòng. Reset về MA732, PC9 và TIM1.MOE đều bằng 0.

### Một xung B → A, ngày 23/12

Bản RAM build/pulse_b.elf dùng TIM1 OPM, cửa sổ 420 tick (2,5 µs trước dead time), C để hở. Kiểm tra chân đã chặn hai lần trước khi timer chạy vì PB13 thấp. Bật cặp CC1E/CC1NE với PA8 vẫn GPIO thấp đã cho PB13 lên cao. Lần sau ghi nhận đúng một chu kỳ, PA9 lên cao, Vbus danh định 12,546 V, không có lỗi driver. Đây là quan sát tại MCU.

Chín mẫu sau xung có A = 0 mA, B trên ADC3 từ −10 đến +10 mA, B trên ADC1 từ −20 đến 0 mA, C từ −10 đến +30 mA. Chưa phân biệt được dòng B với nhiễu. Không đo trong lúc xung đang cao. Đã reset về MA732 và kiểm tra PC9 cùng MOE đều thấp.

### Chuỗi B → A, ngày 23/12

Bản RAM build/burst_b.elf dùng TIM1 OPM từng xung. TIM1 TRGO tại update kích ADC1/3/2 đo A/B/C. Khi tắt cầu, lấy 64 mẫu cùng kiểu kích để tính offset. Mẫu 0 đo khi bật hai nhánh dưới A/B trước xung. Ngưỡng dừng dòng nền 60 mA, giới hạn mẫu 750 mA. Lần đầu dùng offset ADC thường đã bị chặn do nền A 80 mA, chưa phát xung.

[CSV đo thật](pm6010_burst_b.csv) ghi 8 xung ở 12,52 V, cửa sổ 2,5 µs trước dead time, khoảng cách 8474 tick (50,44 µs). PA9 đọc cao cả 8 lần, không có lỗi driver. Mẫu A âm, B không có đáp ứng dương tương ứng. C để hở. Không suy ra dòng đỉnh, điện áp tại MOSFET hay lỗi phần cứng cụ thể từ mẫu cuối xung. Đã reset về MA732 và kiểm tra PC9, MOE tắt.

### Đảo chiều A → B

Bản RAM build/burst_a.elf giữ nguyên chu kỳ 8474 tick và cách đo, đổi kênh phát sang PA8 và kiểm tra dấu theo chiều mới. [CSV A → B](pm6010_burst_a.csv) có mẫu nền ở dòng xung 0. Vbus 12,52 V. PA8 được đọc cao cả 8 lần. Hai thanh ghi lỗi driver bằng 0. Đã reset về MA732 và kiểm tra PC9, MOE đều tắt.

Trừ mẫu nền riêng của mỗi lượt, chiều A → B cho trung bình A 0 mA, B −60 mA. Chiều B → A cho A −55 mA, B −20 mA. Cả hai lượt đều thiếu đáp ứng dương ở pha phát. Cần kiểm tra thời điểm lấy mẫu so với chuyển mạch trước khi kết luận lỗi riêng pha B.

### Độ trễ ADC 4 và 12 µs

build/scan_a.elf và build/scan_b.elf dùng TIM1 update → TIM2 ITR0 → TIM2 update → ADC injected. [CSV](pm6010_adc_delay.csv) có mẫu nền 0 và 8 mẫu cho mỗi chiều. Độ trễ tính từ cuối xung TIM1, không đo trực tiếp tại MOSFET. Cột estimated_eoc_poll_after_update_us lấy thời gian DWT tới khi phần mềm thấy đủ ba cờ JEOC trừ 12,5 µs thời gian chạy TIM1. Đây không phải thời điểm lấy mẫu analog. Khoảng cách hai lần bắt đầu trung bình 50,49 µs, Vbus 12,52 V. Hai lần đủ 8 xung, driver không báo lỗi, đã reset về MA732.

Trung bình A/B/C sau trừ mẫu nền, mỗi ô 4 xung, đơn vị mA.

| Chiều | 4 µs | 12 µs |
|---|---|---|
| A → B | −35 / −55 / −5 | −40 / −60 / −5 |
| B → A | −35 / −15 / −10 | −40 / −15 / −10 |

Cả hai độ trễ đều không cho dòng A và B trái dấu. Chưa chọn độ trễ cho align.

### Đối chứng A ↔ C, B không kích

Bản RAM scan_ac và scan_ca dùng TIM1 CH1/CH3, giữ PA9 và PB14 thấp. [Dữ liệu](pm6010_adc_delay_ac.csv) cùng quy ước với phép thử A ↔ B. Hai lượt ở 12,52 V, mỗi lượt 8 xung rộng 2,5 µs trước dead time, khoảng cách trung bình 50,46 và 50,47 µs. Driver không báo lỗi, đã reset về MA732 và xác nhận PC9, MOE thấp.

| Chiều | Nền A/B/C (mA) | Trung bình trừ nền 4 µs | Trung bình trừ nền 12 µs |
|---|---|---|---|
| A → C | −10 / 0 / 0 | 0 / 0 / −20 | −30 / 0 / −20 |
| C → A | −50 / 0 / −10 | +10 / −15 / +10 | −10 / −30 / +5 |

B đọc −60 mA ở xung 5–7 chiều C → A dù không kích B. Một mẫu nền mỗi lượt và biên độ nhỏ khiến kết quả nhạy với nhiễu. Chưa xác định nguyên nhân.

### Đối chứng B ↔ C, A không kích

scan_bc và scan_cb dùng TIM1 CH2/CH3, giữ PA8 và PB13 thấp. [CSV B ↔ C](pm6010_adc_delay_bc.csv) ghi đủ 8 xung mỗi chiều ở 12,52 V, cửa sổ 2,5 µs trước dead time, chu kỳ trung bình 50,48 và 50,49 µs. Không có lỗi driver. Sau reset về MA732, PC9 và MOE đều thấp.

[Đối chiếu 6 chiều](pm6010_pairs.csv) dùng 4 mẫu cho mỗi độ trễ sau trừ mẫu nền riêng từng lượt. Với C → B, nền A là +30 mA, từ xung 4 đến 8 A đọc −50 mA dù không kích pha này. Cần kiểm tra độ lặp lại của nền và nhiễu chuyển mạch trước khi diễn giải dòng nhỏ.

### Open-loop 6-step, thử ngắn 12 V

Bản RAM build/six12.elf không tự chạy sau reset. Thứ tự AB, AC, BC, BA, CA, CB. Mỗi bước có 50 khoảng 1 ms, mỗi khoảng phát 8 xung 2,5 µs trước dead time rồi tắt MOE. Một lượt tối đa một vòng điện, giới hạn thời gian 320 ms. MA732 ghi góc, không quyết định chuyển pha. Kiểm tra từng mẫu và sau mỗi nhóm 8 xung. Dòng trung bình theo offset khi tắt cầu phải đạt ít nhất +60 mA ở pha cấp và tối đa −60 mA ở pha hồi, tổng hai pha và pha không kích đều trong ±40 mA. Đây là điều kiện kiểm tra tín hiệu, không giới hạn đỉnh dòng giữa các mẫu.

[Lượt thử 12,52 V](pm6010_six12.csv) dừng NO_CURRENT ở nhóm đầu AB sau 1558 µs gồm cả thời gian chuẩn bị bộ định thời và đo offset. Mẫu 0 khi hai nhánh dưới bật là +20/0/0 mA. Trung bình 8 mẫu tiếp theo −10/−60/−5 mA, chưa trừ mẫu 0. Không có lỗi DRV. Chưa kiểm chứng chuyển bước hay quay cơ. Đã reset về MA732 và xác nhận PC9, MOE thấp.

## PM6010, chẩn đoán khi không có oscilloscope

**Dừng thử công suất vì GDF / VGS_HB.** Lượt 9% trả về DRV8323RS 0x500 / 0x008. Xem [TI, bảng trạng thái 8.6](https://www.ti.com/lit/ds/symlink/drv8323.pdf#page=57). Kiểm tra khi đã ngắt nguồn và bus hết điện. Đường GHB của IC1 chân 17 đi qua R3 tới Q3 chân 4. R57 nối từ gate tới source Q3 (chân 1–3), cùng net SHB với IC1 chân 16. [Sơ đồ vị trí](gate_b.png). So sánh với Q1, Q5. Chưa kết luận linh kiện nào hỏng. Đã reset về firmware MA732, xác minh PC9 và MOE tắt.

* [ADC tĩnh](adc_compare.csv) so sánh 12 cấu hình. Trường odd là số mã lẻ trong 256 mẫu. Auto trim khiến nhiều mẫu tập trung tại mã 2047. Chưa xác định nguyên nhân. ADC1 đọc lần lượt các kênh 1, 3, 4 được chọn để đo dòng cho bản vector.
* [DMA khi CAL](pm6010_cal_dma.csv) và [DMA khi phát xung](pm6010_wave_dma.csv) là số đếm ADC thô. Tốc độ danh định 525 kS/s mỗi kênh. Chuyển đổi injected ngắt quãng luồng regular, mốc sự kiện gần đúng. VREFINT đo 1509 so với mã hiệu chuẩn 1499. Không đo trực tiếp điện áp G–S.
* Các bản vector trong RAM dùng sáu trạng thái 100, 110, 010, 011, 001, 101 theo thứ tự ABC. Mỗi bước tối đa 60 ms, PWM 20 kHz. Bản cuối lấy 64 mẫu nền khi ba nhánh dưới dẫn, kiểm tra dòng từng chu kỳ, dấu và mức tín hiệu theo 8 mẫu, cân bằng theo 64 mẫu tại đoạn giữ. Giới hạn 350 mA áp dụng cho mẫu ADC, không bảo đảm giới hạn dòng giữa các mẫu. Dòng ước tính theo 2 mΩ và gain 40. Chưa xác minh quay đủ vòng điện.

| Lượt | Trần duty | Mẫu 20 kHz | Kết quả |
|---|---|---:|---|
| [1](vector_run1.csv) | 5% | 488 | NO_CURRENT trước khi thêm đo nền khi ba nhánh dưới dẫn |
| [2](vector_run2.csv) | 5% | 488 | NO_CURRENT |
| [3](vector_run3.csv) | 6% | 2904 | NO_CURRENT ở bước 3 |
| [4](vector_run4.csv) | 9% | 1670 | DRIVER ở bước 2, GDF / VGS_HB, đỉnh mẫu 161 mA |

Sau thử nghiệm đã dọn hai vị trí ADC phụ không dùng trong bản vector và đưa kiểm tra ngưỡng 350 mA lên trước kiểm tra dấu. Chỉ build và kiểm thử host sau thay đổi này.

## Đo tổng dòng 9% và thử chuyển bước

Bản thử trong RAM build/stepzero.elf lấy sáu mẫu A B C C B A mỗi chu kỳ, dùng điểm 0 riêng của từng kênh. Trước khi kích, đo 40 khối khi cầu tắt, bỏ 8 khối đầu. Giữa các bước tắt MOE và đo lại 8 khối. Mỗi khối có 20 cặp mẫu mỗi pha. Mốc khi ba nhánh dưới dẫn chỉ dùng kiểm tra chéo. Xem [hai lượt tĩnh](zero_drift.csv). Thời gian active_ms trong CSV không tính thời gian tắt cầu. Dòng mA là ước tính dùng shunt 2 mΩ và gain 40.

Mỗi bước có 480 chu kỳ tăng, 384 chu kỳ giữ và 336 chu kỳ giảm ở 20 kHz. Vẫn kiểm tra dòng từng mẫu, giới hạn 350 mA, kiểm tra dấu và dòng sau 8 chu kỳ giữ. Mỗi 64 chu kỳ giữ, kiểm tra riêng trị tuyệt đối của tổng trung bình không quá 40 mA (SUM_ERROR = 15) và dòng cấp, dòng hồi mỗi bên tối thiểu 60 mA (NO_CURRENT = 10). Không dựng lại pha nào từ hai pha kia.

| Log | Cấu hình | Kết quả |
|---|---|---|
| [1](paired_run1.csv) | paired9 | B, tổng −74,9 mA |
| [2](paired_run2.csv) | adc2v | B, tổng −73,2 mA |
| [3](paired_run3.csv) | two9 | B sang A, C hở, tổng −73,1 mA |
| [4](paired_run4.csv) | offbase | B và BC đạt, dừng NO_CURRENT ở C |
| [5](paired_run5.csv) | stepzero | B và BC đạt, dừng NO_CURRENT ở C |
| [6](paired_run6.csv) | clead | C đầu tiên, PA10 được đọc cao ở 8 chu kỳ tại 9%, dừng NO_CURRENT |

Ở lượt 5 tổng trung bình khi giữ lần lượt −6,9 và −1,4 mA cho B và BC. Bước C chỉ có 64 mẫu ở mức giữ, A −27,1, B −4,7, C +71,5 mA. Tổng +39,75 mA đạt sát ngưỡng, dòng hồi chưa đủ. Lượt 6, C trung bình +47,8 mA, A+B −22,8 mA. Kiểm tra đường IC1 GHC chân 18 qua R5 đến Q5 chân 4, R59 nối gate với SHC, và đường đo R49. Chưa kết luận hỏng linh kiện. Không ghi flash. Đã reset về MA732 và xác nhận PC9 cùng MOE thấp.

## Kiểm tra C trước ở duty 9%

[Log sáu bước khi PC9 tắt](pincheck.csv) ghi mức GPIO phía MCU ở 20 kHz. Bản pincheck.elf dùng chung PWM và thứ tự C, CA, A, AB, B, BC. PC9 bị giữ thấp, không chạy prepare(). Đã chạy đủ 1800 chu kỳ, 128 chu kỳ đạt trần mỗi bước. Cột mean_first_tick và mean_last_tick là trung bình lần đọc thấy mức cao đầu và cuối trong mỗi chu kỳ đạt trần, không phải đo cạnh gate MOSFET. Các mốc xấp xỉ 105 và 707 tick cho cả sáu bước. Đã kiểm tra cả trạng thái bù của ba chân thấp.

[Log khi bật công suất](phase_c_check.csv) chỉ có bước C. Tất cả các lượt sau đều ngắt NO_CURRENT trước bước CA, không ghi nhận fault DRV. Mỗi lượt tăng lên 9% trong 4 ms. Giữ ngưỡng quá dòng từng mẫu 350 mA, tổng tức thời 200 mA và tổng trung bình 40 mA trên 64 chu kỳ giữ. Dòng mA là ước tính theo shunt 2 mΩ và gain 40. Chỉ có cresponse và match9 thu đủ cửa sổ 64 mẫu ở trần duty.

| Bản RAM | Số mẫu ở 9% | A / B / C trung bình (mA) | Tổng (mA) |
|---|---:|---|---:|
| cresponse | 64 | +12 / −37,2 / +64,1 | +38,9 |
| earlyc | 8 | −17,3 / −24,8 / +53,5 | +11,5 |
| c10k | 8 | −16,5 / −37,1 / +43 | −10,6 |
| load9 | 48 | −5,7 / −22,8 / +60,4 | +32,0 |
| match9 | 64 | −18,4 / −47,3 / +35,8 | −29,9 |

earlyc và các bản sau quét C A B B A C. c10k dùng 10 kHz, các bản còn lại 20 kHz. load9 và match9 là thử nghiệm, chưa đủ điều kiện dùng để chạy liên tục. Hai bản này thay điều kiện nhận tải 60 mA bằng kiểm tra mỗi phía ít nhất 15 mA trên 8 mẫu và trên 64 mẫu yêu cầu tối thiểu một nửa dòng lý tưởng theo mô hình sao 10,58 Ω mỗi pha, ít nhất 35 mA và cao hơn nhiễu nền đo được 10 mA. Ngưỡng thực tế 36 mA. Không xác nhận kiểu đấu dây chỉ từ điện trở ghi trên tem. match9 bù riêng chênh lệch giữa cầu hở và ba nhánh dưới dẫn tại điểm 0 trước khi chạy. Không dùng tổng dòng để điều chỉnh số đo.

Chưa xác định lỗi cụ thể sau chân MCU. Khi ngắt nguồn và tụ đã xả, có thể so sánh đường IC1 chân 18 → R5 → Q5 chân 4 và R59 với các pha khác. Đường đo gồm shunt R49, NT5, NT6, IC1 chân 21/22/23, R39 và PA4. Không có bằng chứng xác nhận hỏng Q5. Sau thử nghiệm đã reset về MA732 và đọc lại PC9, TIM1.MOE thấp.

## PM6010 sau khi gắn sáu tụ 472, bus 24 V

Các lượt sau dùng SRAM, duty tối đa 378/8400 (4,5%), 20 kHz, dải bus danh định 23–25 V. Chỉ thử có giám sát. Giữ bảo vệ 350 mA từng mẫu, tổng tức thời ±200 mA, tổng trung bình ±40 mA trên 64 chu kỳ giữ và kiểm tra dòng cấp/hồi tối thiểu 36 mA. Mỗi bước vẫn giảm duty về 0 và ngắt cầu để đo nền giữa các bước. Các số đo mA giả định shunt 2 mΩ và gain 40. Không dùng các bản này để chạy liên tục.

| Log | Mốc lấy mẫu từ đầu chu kỳ | Kết quả |
|---|---|---|
| [Ban đầu](bench24_472.csv) | 8 µs | BC −44,02 mA, SUM_ERROR |
| [Thử trễ](late24.csv) | 17,86 µs | DEADLINE khi vào BC, đã thay cấu hình này |
| [bench24](mid24.csv) | 12,5 µs | DONE, đủ 1.800 chu kỳ. BC −15,59 và −13,09 mA |
| [bench24slow](slow24.csv) | 12,5 µs | 60 ms mỗi bước, NO_CURRENT ở A, dòng hồi trung bình −32,78 mA |
| [bench24repeat](repeat24.csv) | 12,5 µs | 15 ms mỗi bước, dự kiến 3 vòng điện. BC đạt, ngắt ở A vòng thứ hai, tổng +40,17 mA |
| [bench24parallel](parallel24.csv) | 12,5 µs | ADC1/3/2 khởi động nối tiếp sát nhau, POLARITY ở C khi hạ duty, A +131 mA |

Trong log, cycle bắt đầu từ 0, một chu kỳ là 50 µs khi PWM chạy. Không tính thời gian đo nền giữa các bước. angle_raw và vbus_mv chỉ ghi mỗi 20 chu kỳ. DONE xác nhận chuỗi lệnh điện hoàn tất, chưa chứng minh trục quay đồng bộ. Hiện chưa phân biệt được sai lệch gain, nhiễu và dòng khi rotor chuyển động. Đã reset về flash và đọc lại PC9, MOE đều thấp.

### Open-loop 24 V, 4,5 %, ba vòng điện

`make build/open24.elf` tạo bản thử riêng trong SRAM. Chỉ bản OPEN24 ghi POLARITY (gồm cả kiểm tra tổng tức thời), NO_CURRENT và SUM_ERROR dưới dạng bộ đếm thay vì dừng. Vẫn dừng khi bất kỳ mẫu pha đạt 350 mA, nFAULT, lỗi bus, offset, ADC, SPI hoặc quá thời gian. Dòng giữa các mẫu không được đảm bảo. Không dùng để vận hành liên tục.

Lượt thử 18 bước C, CA, A, AB, B, BC lặp ba lần hoàn tất 21.600 chu kỳ PWM 20 kHz. Mỗi bước 60 ms gồm tăng 4 ms, giữ 51,2 ms và giảm 4,8 ms. [Góc và dòng](open24.csv) ghi mỗi 1 ms PWM, không tính khoảng tắt cầu đo nền giữa bước. MA732 từ 90,56° tới 25,64° ngay khi kết thúc. Sau bước đầu, góc cuối từng bước giảm liên tiếp. Đỉnh mẫu 219 mA, không có lỗi driver. [Cảnh báo](open24_warnings.csv) ghi 1 chu kỳ POLARITY, 249 nhóm 8 và 78 nhóm 64 mẫu thiếu dòng, 29 nhóm 64 mẫu lệch tổng. Các nhóm có thể chồng nhau. Reset về flash, PC9 và MOE đều thấp.

### Chạy nhiều vòng có giám sát ở 24 V

`make build/run24.elf` dùng SRAM. Mỗi lượt tối đa 24 nhóm 18 bước, 60 ms PWM mỗi bước, ngắt cầu giữa bước để đo nền như OPEN24. Giới hạn 31 giây, yêu cầu heartbeat SWD thay đổi trong 450 ms. Sau mỗi sáu bước, kiểm tra góc giảm khoảng 8–45° cơ, có tính tràn 16 bit. Mã lỗi 16 mất heartbeat, 17 sai hành trình, 18 mất cửa sổ đọc chân, 19 sai mức PWM. Đọc bộ đếm TIM1 trước và sau hai cổng GPIO để kiểm tra cả hai nằm trong cửa sổ giữa xung. Chưa thử ngắt kết nối giữa lúc chạy.

Lượt đầu dừng do góc giảm khoảng 6° sau 6 bước. Lượt kế tiếp dừng DRIVER sau 4 vòng điện, fault1 và fault2 đều 0. Sau thay đổi kiểm tra GPIO, [lượt hoàn tất](run24.csv) đạt 518.400 chu kỳ PWM, 432 bước, 72 vòng điện. MA732 từ mã 51294 đến 41967 sau khi tính qua các lần tràn, 5,1423 vòng cơ theo chiều giảm trong 29,525 s. Mốc log ở lần lấy mẫu cuối mỗi 6 bước. Đỉnh mẫu 230 mA. Ghi nhận 15 chu kỳ cảnh báo POLARITY, 4189 nhóm 8 và 1820 nhóm 64 mẫu NO_CURRENT, 208 nhóm 64 mẫu SUM_ERROR. Các bộ đếm có thể chồng nhau. Không dùng kết quả này để xác nhận độ chính xác đo dòng. Đã reset về flash, PC9 và MOE thấp.

### Thử tăng tốc đến 200 RPM

`make build/ramp200.elf` chạy kiểm thử lịch chuyển bước và tạo bản SRAM 24 V riêng. Giả định 14 đôi cực dựa trên lượt 72 vòng điện. Đo điểm 0 lúc khởi động, tần số PWM 20 kHz, duty tăng trong 4 ms đến 4,5%. Không tắt cầu đo nền giữa các bước. Lịch lệnh gồm 0,5 s ở 10 RPM, tăng 38 RPM/s trong 5 s rồi giữ 200 RPM trong 1 s. Theo dõi góc mỗi ms, kiểm tra tiến độ sau sáu lần chuyển bước rồi dừng nếu lệch trên 10° cơ so với vị trí dự kiến tính từ mốc đó. Giữ ngắt 350 mA trên từng mẫu, giám sát nFAULT, Vbus, thời gian, heartbeat và watchdog. Không dùng làm chế độ chạy tự động.

[Lượt thử](ramp200.csv) ngắt TRAVEL ở 932 ms theo lịch PWM. Tốc độ thực là độ lớn theo chiều giảm của góc MA732 trong 100 ms trước đó. Đỉnh 18,99 RPM ở 862 ms. Khi ngắt, lệnh 26,416 RPM, đo 11,79 RPM, góc trễ 10,307°. Đỉnh mẫu 233 mA, hai thanh ghi lỗi DRV8323 đều 0. Cảnh báo tổng dòng 10 nhóm 64 mẫu, cảnh báo dấu hoặc tổng tức thời 5 chu kỳ. Đã reset về flash và đọc lại PC9, MOE đều thấp. Chưa xác định tốc độ cực đại ở trạng thái ổn định.

### Thử lại với duty tăng theo lệnh tốc độ

Bản hiện tại của `build/ramp200.elf` giữ 10 RPM trong 0,5 s, tăng 19 RPM/s trong 10 s, dự kiến giữ 200 RPM trong 1 s. Duty 4,5% ở 10 RPM, 5,5% ở 30 RPM và 6% ở 200 RPM, nội suy tuyến tính theo từng đoạn. Đây là lịch thử do phần mềm đặt. MA732 kiểm tra hành trình mỗi 1 ms, chưa điều chỉnh pha theo rotor.

[Log thử lần hai](ramp200b.csv) ghi mỗi 2 ms. Tốc độ cao nhất trên cửa sổ 100 ms đạt 21,34 RPM lúc 1.228 ms. Bảo vệ TRAVEL ngắt ở 1.375 ms theo lịch PWM, sau hàng cuối CSV 1 ms. Lệnh 26,625 RPM, duty 447/8400 (5,32%), dòng đỉnh mẫu 239 mA. Có 77 nhóm 64 mẫu lệch tổng và 8 cảnh báo dấu hoặc tổng tức thời. Hai thanh ghi lỗi driver bằng 0. Đã reset về flash, PC9 và MOE thấp.

Đối chiếu [SF-Motion, FOC_utils.c](https://github.com/sirojudinMunir/sf-motion/blob/2e58c941620b2fbd82c751d390fcecee27f16ece/lib/FOC/FOC_utils.c#L104-L112), vòng PI tốc độ cập nhật dòng đặt, sau đó gọi vòng dòng. Muốn áp dụng trên bo này cần xác minh chiều, mốc góc điện của MA732 và kiểm tra lại phép đo dòng. Không dùng trực tiếp tham số điều khiển của bo tham khảo.

### Vòng tốc độ MA732 và điều khiển vector điện áp

`make build/rotor.elf` tạo bản RAM 24 V. Bản này căn lần lượt CA và A trong 400 ms mỗi vị trí. Lấy trung bình góc trong 50 ms trước khi hạ điện áp. Khi chiều và độ dịch chuyển đạt, dùng góc điện (mốc A − MA732) × 14 theo modulo một vòng, cập nhật vector mỗi 1 ms. Vòng PI tốc độ chạy 100 Hz, lấy chênh lệch góc trong 40 ms, điều khiển biên độ điện áp trục q. Trục d đặt 0. PWM kẹp pha thấp nhất, trần 504/8400. Tự dừng nếu sai số tốc độ trên 20 RPM kéo dài 150 ms sau khoảng khởi động, trục không tiến, quá tốc, mất heartbeat hoặc vi phạm bảo vệ. Trần kiểm tra dòng từng mẫu 350 mA.

Lần đầu dừng DEADLINE. Sau khi tách thời điểm lấy góc, tính dòng d/q và đọc bus, [lượt 2](rotor2.csv) đo được 11822 → 11114 mã khi căn (3,89° cơ). Vòng tốc độ đạt đỉnh 21,67 RPM trên cửa sổ 100 ms. Firmware dừng TRAVEL sau 3,06 s, gồm 0,8 s căn. Tại thời điểm dừng, lệnh 43,4 RPM, đo 19,7 RPM trong 40 ms. Dòng đỉnh mẫu 238 mA, so sánh PWM lớn nhất 464/8400. Không có fault driver. Đã reset về flash, PC9 và MOE đều thấp. Log mỗi 4 ms, dấu tốc độ dương ứng với MA732 giảm. amp_ticks là độ lớn vector lệnh, không phải duty của từng MOSFET.

`make test-rotor` kiểm tra góc, PWM và PI trên máy. `make test-current-pi` kiểm thử bộ PI d/q thử nghiệm độc lập, không liên kết vào firmware. Thử dấu và hội tụ với mô hình đơn giản, dùng log để kiểm tra điều kiện hợp lệ dữ liệu. Có 81/565 mẫu sau căn vượt ±40 mA tức thời theo log thưa. Đây là phép kiểm tra riêng, khác với 92 cửa sổ trung bình 64 mẫu vượt ±40 mA trong toàn bộ lượt trên MCU. Chưa xác nhận độ chính xác của dòng d/q hoặc chỉnh định PI dòng trên động cơ.

### PI dòng d/q trên bo 24 V

`make build/dq24.elf` tạo bản SRAM riêng. Bản `rotor.elf` vẫn dùng vòng điện áp. `make test-current-pi test-rotor` kiểm tra trên máy. Chạy `python3 align/check_gain.py` để tái tính hệ số tương đối. Bản này chưa đủ điều kiện chạy liên tục.

* ADC1 quét C A B B A C, bắt đầu 12,5 µs sau đầu chu kỳ. Đo lại điểm 0 với cả ba nhánh dưới dẫn sau căn, chờ 10 ms rồi lấy 640 mẫu mỗi pha khi trục đứng yên. Không trừ tổng dòng khi đo có tải.
* Hệ số A/B/C là 0,858 / 1,169 / 0,973, ước tính theo ràng buộc tổng dòng bằng 0 trên mid24, slow24 và repeat24. Chỉ dùng cho cấu hình quét của bo này. Với late24 và bench24_472 để riêng, RMS tổng dòng theo khối 20 chu kỳ lần lượt đổi từ 13,47 xuống 9,06 mA và từ 20,31 xuống 20,01 mA. Đây là kiểm tra nhất quán tương đối. Chưa đo bằng nguồn dòng chuẩn để xác minh gain tuyệt đối. Không dùng hệ số này cho chế độ ADC song song.
* Giữ bảo vệ 350 mA từng mẫu trước và sau hiệu chỉnh. PI tốc độ 100 Hz tạo Iq đặt từ 0 đến 100 mA. PI dòng 1 kHz dùng 20 chu kỳ PWM mỗi lần cập nhật, Id đặt 0. Kiểm tra dòng d và q khi căn trước khi chạy. Giới hạn vector theo căn bậc hai của tổng bình phương, không vượt 6% PWM. Khi chạy PI kiểm tra tổng dòng trượt 64 chu kỳ ở 20 kHz, ngắt khi trị tuyệt đối trung bình vượt 40 mA.
* CSV ghi mỗi 4 ms. Dòng, góc và PWM có thể khác thời điểm ngắt do lấy mẫu thưa. Log thử trước dùng sum_ma của 20 chu kỳ. Bản dq7 ghi giá trị 64 chu kỳ. amp_ticks trong dq7 ở giai đoạn PI là CCR lớn nhất. Tốc độ dương theo chiều MA732 giảm, rpm_100ms là tốc độ tính lại từ log trong 100 ms.

| Lượt | Kết quả |
|---|---|
| [dq1](dq1.csv) | Đọc song song, CA lệch +74,14 mA, không cấp quyền điều khiển cho PI |
| [dq2](dq2.csv) | ADC1, PI 68 ms, tổng −42 mA |
| [dq3](dq3.csv) | Đo nền sau căn, PI 183 ms, tổng −42 mA |
| [dq4](dq4.csv) | Hiệu chỉnh gain, PI 2,15 s, tốc độ đỉnh 18,48 RPM, ngắt TRAVEL do sai số tốc độ kéo dài |
| dq5 | Giới hạn điện áp tròn, DEADLINE khi bắt đầu PI, đã chuyển tính PI sang chu kỳ sau lấy góc |
| [dq6](dq6.csv) | PI 273 ms, tổng 1 ms +48 mA |
| [dq7](dq7.csv) | PI 1,352 s, tốc độ đỉnh 20,52 RPM, SUM_ERROR ở −41 mA (làm tròn), hai thanh ghi lỗi driver bằng 0 |

Ở dq7, CA và A có tổng trung bình −1,14 và −8,96 mA trong 100 ms cuối giữ. Cửa sổ 64 chu kỳ trượt phát hiện lệch khi đang chạy, dù bộ đếm các khối 64 không chồng nhau bằng 0. Mẫu đỉnh 243 mA. Lệnh dừng ở khoảng 26,2 RPM. Không đạt 200 RPM. Reset về flash, PC9 và MOE thấp.

### R002 với ADC1 kích bằng timer, DMA2 Stream 0

Bản hiện tại của `make build/dq24.elf` giữ shunt 2 mΩ, gain 40, PWM cạnh 20 kHz. TIM1 update đồng bộ TIM2, CC2 kích ADC1 sau 12,5 µs. ADC quét C A B B A C rồi PA6. DMA hoàn thành trước khi tính PI. Nếu dữ liệu chưa đủ, tràn ADC, lỗi DMA hoặc sai cửa sổ đọc thì dừng. Kiểm tra đỉnh trên từng mẫu, trước và sau hệ số hiệu chỉnh. Ngưỡng 350 mA và tổng 64 chu kỳ ±40 mA được giữ nguyên.

Mỗi pha có 4096 mẫu tĩnh khi cầu tắt. Đo lại với ba nhánh dưới dẫn, không điều chế từ 950 ms đến 1052,4 ms sau khi bắt đầu căn, 4096 mẫu mỗi pha ở bản hai mẫu. Bắt đầu PI lúc 1060 ms nếu góc ổn định và các kiểm tra đạt. `make build/dq4x.elf` là thử nghiệm riêng, quét hai lần CABBAC rồi PA6 từ 8,5 µs, 4096 mẫu tĩnh và 8192 mẫu sau căn. Không suy ra độ chính xác tuyệt đối từ việc tăng số mẫu.

* [Lượt kiểm tra góc](sync4.csv) bị ngắt trước PI do trục dịch sai chiều giữa hai mốc căn. Đã thay đoạn nhả rotor giữa hai mốc bằng dịch vector liên tục 100 ms.
* [Hai mẫu](sync5.csv) đạt đỉnh 21,10 RPM trong cửa sổ 100 ms, PI 1634 ms, đỉnh mẫu 248 mA. [Bốn mẫu](sync7.csv) đạt 18,40 RPM, PI 1065 ms, đỉnh mẫu 253 mA sau tối ưu kiểm tra đỉnh. Hai lượt khác nhau cả thời điểm ADC và thời gian lấy mẫu nên chưa tách được riêng ảnh hưởng của số mẫu.
* [Kiểm tra lại bản hai mẫu](sync8.csv) PI 561 ms. Tổng dòng trung bình khi căn CA và A lần lượt +0,88 và −1,14 mA. Các lượt chạy PI trên đều dừng SUM_ERROR. So sánh tổng 64 mẫu trước làm tròn, vì vậy giá trị báo cáo đã làm tròn có thể là −40 mA ngay cả khi đã vượt giới hạn. CSV mỗi 4 ms không nhất thiết có mẫu gây ngắt. Chưa đạt 200 RPM, chưa kiểm định hệ số gain theo dòng chuẩn. Đã reset về flash, PC9 và MOE đều thấp.

### PI từ hai pha A và B trên R002

`make build/dqab.elf` tạo bản RAM riêng (lệnh 0x41425049 sau CHECK và heartbeat). Park dùng trung bình 1 ms của A và B, tính Ic = −Ia − Ib. Kiểm tra thêm |Ic tính| ≥ 350 mA. ADC vẫn đo C độc lập để bảo vệ đỉnh và kiểm tra tổng ba dòng đo. Tổng này chính là sai lệch giữa C đo và C suy ra khi xét cùng cửa sổ. Không thể xác định kênh nào sai chỉ từ tổng.

[Lượt A+B](ab1.csv) ở 24,43 V qua căn, PI hoạt động 1349 ms. MA732 ghi nhận khoảng 104° từ đầu lượt, đỉnh 20,35 RPM trên 100 ms. Đỉnh dòng ghi nhận 231 mA. Dừng SUM_ERROR khoảng 2409 ms khi lệnh đạt 26,1 RPM. Tổng trượt 64 chu kỳ vượt ngưỡng phía âm, làm tròn thành −40 mA. Hai thanh ghi lỗi driver bằng 0. Đã reset về flash và kiểm tra PC9, MOE đều thấp.

### Kiểm tra A+B theo góc điện ở 24,4 V

Bản dqab hiện tại tương ứng lượt 5 và 8. ADC1 bắt đầu 9 µs, lấy mẫu 56 chu kỳ, CABBAC rồi Vbus. Sau căn, đặt ba CCR bằng 378 để có chuyển mạch với điện áp dây đặt bằng 0. Lấy 4096 mẫu mỗi pha từ 950 ms, kiểm tra trục và giới hạn thay đổi offset trước khi dùng. Từ 10 đến 30 RPM lệnh, PI có trần tăng từ 378 tới 504 tick. Giữ kiểm tra đỉnh 350 mA, tổng trượt 64 mẫu ±40 mA và TRAVEL.

| Lượt | Bắt đầu ADC (µs) | Mốc PI | RPM đỉnh 100 ms | Ngắt |
|---|---|---|---:|---|
| 1 | 12,5 | ba nhánh dưới | 21,57 | SUM_ERROR |
| 2 | 18 | cầu tắt | 21,96 | TRAVEL khi chạy |
| 3 | 18 | cầu tắt | 16,83 | SUM_ERROR |
| 4 | 18 | PWM bằng nhau | 21,32 | SUM_ERROR |
| 5 | 9 | PWM bằng nhau | 24,19 | SUM_ERROR |
| 6 | 12,5 | PWM bằng nhau | 23,83 | SUM_ERROR |
| 7 | 12,5 và 18 xen kẽ | PWM bằng nhau | 23,57 | SUM_ERROR |
| 8 | 9 | chưa tới bước đo lại | — | TRAVEL khi căn, dịch −1482 mã |

Từ lượt 3 thay lịch trần PI. Chỉ lượt 5 và 8 dùng 56 chu kỳ, còn lại 28. [Bảng 12 vùng góc](angle_summary.csv) tạo lại bằng `python3 align/phase_angles.py angle{1..8} > align/angle_summary.csv` từ thư mục blink_ma730. Trace tại 0x20008000 giữ 2048 ms cuối. Mỗi hàng là trung bình 20 chu kỳ với góc Park, CCR là lệnh cuối khoảng đo. Cột even là nửa tổng dòng cùng pha ở hai vùng đối diện. Có thể có khác biệt tải, tốc độ và lệch góc. Không dùng làm hiệu chỉnh ADC. Lượt 8 chưa vào PI nên bảng không có hàng nào cho lượt này.

[Trace 5](angle5.csv) và [tốc độ 5](angle5_speed.csv) cho thấy tổng trung bình vùng từ −10,74 đến +1,03 mA nhưng cửa sổ 3,2 ms vẫn vượt ngưỡng. Lệnh khoảng 44,8 RPM khi ngắt, PI đã yêu cầu 100 mA, vd/vq = 122/489 tick, đỉnh mẫu 241 mA. Không đạt 200 RPM. Không tăng trần PWM khi phản hồi chưa được xác minh. Cả tám lượt reset về flash, kiểm tra PC9 và MOE thấp.

### Open-loop 6 bước R002, tăng 5 RPM/s ở 24 V

Các target RAM dùng MA732 kiểm tra hành trình mỗi ms, ghi CSV mỗi 10 ms. Sau 0,5 s ở 10 RPM, tăng lệnh 5 RPM/s. Ngắt nếu lệch hơn 10° cơ so với mốc sau sáu bước, mất heartbeat, lỗi driver hoặc mẫu dòng từ 350 mA. Tổng dòng theo khối 64 mẫu và dấu dòng là cảnh báo trong chế độ open-loop này. Dòng hiển thị theo shunt danh định.

* [slowrpm](slowrpm1.csv) trần 6%, đỉnh 25,97 RPM trong 100 ms, ngắt TRAVEL khi lệnh 27,26 RPM. [hold24](hold24.csv) hụt hành trình khởi động. [Thử lại 24](hold24b.csv) và [hold25](hold25.csv) hoàn thành giữ lệnh 3 s, trung bình MA732 trong 2,99 s cuối lần lượt 24,06 và 24,89 RPM. Bản hold26 chỉ kiểm tra tĩnh.
* Build bằng `make build/slow20.elf`. Lệnh RAM riêng 0x4F4C3230. Trần 1680/8400, 4,5% lúc bắt đầu tăng tốc, 6% ở 25 RPM, thêm 16 tick/RPM sau đó. ADC bắt đầu từ 16 µs. Lần đầu ngắt DEADLINE, đã tách lịch đọc Vbus và góc. Lần hai hụt hành trình khởi động.
* [Lần ba](slow20c.csv) đỉnh 28,20 RPM trong 100 ms, 27,37 RPM trong 500 ms. TRAVEL ở 4,332 s, lệnh 29,16 RPM, sai lệch −10,01° cơ, duty 570/8400. Đỉnh mẫu 330 mA, 179 cửa sổ cảnh báo tổng và 180 cảnh báo dấu hoặc tổng tức thời. Không có lỗi driver. Chưa thử tới 20% thực tế. Đã reset về flash, PC9 và MOE thấp.

### R015 trên R47, R48 và R49

Dùng `make build/slow20r015.elf` cho open-loop RAM (lệnh riêng 0x4F4C3135) hoặc `make build/dqab15.elf` cho PI A+B. Cả hai dùng 15 mΩ, gain 40, 1100/819 mA mỗi mã ADC tại 3,3 V. Bản slow20.elf cũ vẫn dùng R002. Không dùng hệ số hiệu chỉnh pha của bộ shunt cũ. Ngưỡng mẫu 350 mA là giá trị danh định, chưa hiệu chuẩn dung sai. Open-loop vẫn tăng 5 RPM/s, trần duty 20%.

Kiểm tra tĩnh slow20r015 trên bo sau khi cấp 24 V đạt 4/4 lần. Bus 24,408–24,434 V. Offset A 1975, B 1986–1988, C 1995–1997. Biên độ đỉnh-đỉnh tối đa trên 128 cặp mỗi lần lần lượt 6, 8, 6 mã. Không lỗi driver. Không phát PWM, chưa xác minh hệ số từng pha bằng dòng chuẩn.

### Đo riêng dòng R015 trước khi thử vòng tốc độ

`make build/sense15.elf` tạo bản RAM có lệnh riêng 0x534E3135. Sau CHECK và heartbeat, đặt lần lượt A+, A−, B+, B−, C+, C−, mỗi vector 80 ms gồm 10 ms tăng, 40 ms giữ, 10 ms giảm và 20 ms nghỉ. Không vào vòng tốc độ. Trục có thể giật. Kiểm tra từng mẫu với ngưỡng 350 mA, kiểm tra tổng ba dòng ADC độc lập trên cửa sổ trượt 64 chu kỳ với ngưỡng ±40 mA ngay trong lúc phát vector. Dùng hệ số danh định R015, gain 40.

Dùng `python3 align/check_sense15.py sense15a` sau khi lưu trace và báo cáo RAM tương ứng của build này vào build/sense15a.raw và build/sense15a.bin. Vùng trace 0x20008000 dài 0x8000 byte và vùng dữ liệu 0x20010000 đến _ebss. Xác nhận vị trí report 0x2001c8ac với nm trước khi giải mã. Cột theta là góc vector đặt. Phân tích 25 ms cuối đoạn giữ, đối chiếu dấu ba pha và sai lệch tổng. Không xác nhận được sai số tuyệt đối nếu thiếu nguồn dòng chuẩn.

### PI d/q R015, tăng 5 RPM/s với MA732

Hai bản RAM cho R015 dùng A và B tính d/q, C đo độc lập cho bảo vệ. Căn 1060 ms, đặt 10 RPM trong 500 ms rồi tăng 5 RPM/s đến 200 RPM, dự kiến giữ 1 s nếu đủ điều kiện. Vòng dòng 1 kHz, vòng tốc độ 100 Hz, kiểm tra đỉnh 350 mA và tổng trượt 64 chu kỳ ±40 mA ở 20 kHz. Dừng TRAVEL khi tốc độ tụt sau lệnh hơn 20 RPM trong 15 lần kiểm tra liên tiếp. CSV mỗi 20 ms, rpm_100ms tính từ MA732, sum_ma là giá trị cửa sổ 3,2 ms tại thời điểm ghi. Bảng kiểm tra host in 81/565 là phát lại rotor2.csv cũ.

* [pi15a](pi15a.csv) từ build/pi15slow.elf, lệnh RAM 0x50493135. Trần 6%, PI 7600 ms, đỉnh 24,31 RPM trong 100 ms. Đỉnh dòng 134 mA, trị tuyệt đối lớn nhất của tổng trung bình 1 ms là 10 mA.
* [pi15b](pi15b.csv) từ build/pi15wide.elf, lệnh RAM 0x50323035. Trần 6% ở 25 RPM rồi thêm 20 tick/RPM tới 20%. ADC CABBAC bắt đầu 16 µs, 28 chu kỳ lấy mẫu dòng. PI 17490 ms, đỉnh 78,85 RPM trong 100 ms và 75,99 RPM trong 1 s. Đỉnh dòng 193 mA, tổng trung bình 1 ms lệch tối đa 19 mA. CCR lớn nhất 1678/8400. Khi ngắt, lệnh 94,95 RPM, MA732 72,1 RPM trên 40 ms, Id đặt 0, Iq đặt 100 mA, vd/vq −420/1626 tick.

Cả hai dừng TRAVEL khi tụt tốc, không SUM_ERROR hoặc lỗi driver. Không đạt 200 RPM. Đã reset về flash, PC9 và MOE thấp. Địa chỉ report của hai bản thử là 0x2001832c, khác với bản dqab15.

[pi15c](pi15c.csv) dùng pi15wide.elf sau khi bỏ trần Iq đặt 100 mA cho R015, giữ tốc độ thay đổi Iq và chặn tích phân dương khi bão hòa. PI hoạt động 17,87 s. Đỉnh MA732 79,10 RPM trên 100 ms và 76,85 RPM trên 1 s. Dừng TRAVEL ở 18,93 s khi đặt 96,85 RPM và đo 73,1 RPM trên 40 ms. Iq đặt cuối 183 mA, vd/vq 139/1674 tick. Đỉnh mẫu pha 133 mA, CCR tối đa 1678/8400. Tổng dòng trung bình 1 ms lệch tối đa 20 mA. Không SUM_ERROR, không lỗi driver. Đã reset về flash và kiểm tra PC9, MOE đều thấp.

### pi15wide sau lượt pi15c

Bản RAM mới dùng lệnh 0x50415731. Sau 500 ms bắt tốc độ, bỏ trần 20% và lịch giới hạn điện áp theo RPM. Giới hạn vector còn lại tính theo cửa sổ đo shunt dưới. ADC bắt đầu 23 µs, dành 6 µs sau cạnh PWM, còn 2856/8400 tick (34%). Thời gian lấy mẫu mỗi kênh dòng đổi từ 28 xuống 15 chu kỳ ADC, Vbus giữ 56 chu kỳ. Thời điểm hoàn thành danh định 33,95 µs. Kiểm tra bằng make test-pi-wide. Chưa đo lại nhiễu, thời gian DMA hoặc đáp ứng khi có tải trên bo với cấu hình này. Log pi15a–c thuộc các bản trước.

[Lượt pi15d](pi15d.csv) với cửa sổ ADC mới, R015 và gia tốc 5 RPM/s. MA732 đạt đỉnh 134,05 RPM trong 100 ms tại 27,34 s và 130,48 RPM trong 1 s tại 30,08 s. PI hoạt động 29,19 s. Dừng TRAVEL ở 30,25 s khi lệnh 153,45 RPM, đo 129,3 RPM trong 40 ms. CCR tối đa 2853/8400 (33,96%), đỉnh mẫu 233 mA, tổng dòng trung bình 1 ms lệch tối đa 20 mA. Không SUM_ERROR hoặc lỗi driver. Không đạt 200 RPM. Đã reset về flash, PC9 và MOE thấp.

### PWM đối xứng, R015 và ba ADC injected

Dùng `make build/centerprobe.elf build/center15.elf` và `make test-center15`. Hai bản RAM có lệnh riêng 0x43503135 cho kiểm tra sáu vector và 0x434E3135 cho PI. TIM1 20 kHz, ARR 4200, RCR 1, cập nhật ở đáy. OC4REF lên ở tick 4140 kích đồng thời ADC1 PA1 (A), ADC3 PA3 (B), ADC2 PA4 (C). Hai mẫu mỗi pha rồi ADC1 lấy thêm Vbus. Dùng cùng cấu hình khi đo trôi offset. Giữ giá trị điều khiển theo thang 8400 tick, chia đôi khi ghi CCR. Giới hạn tính theo cửa sổ đo là 6720/8400, chưa thử tới 80% thực. PI suy ra dòng pha có xung dài nhất từ hai pha còn lại. Ngắt đỉnh và kiểm tra tổng dòng vẫn dùng đủ ba ADC độc lập.

Các lượt đầu ngắt OFFSET khi dùng mốc lấy mẫu khác ADC. Sau khi dùng cùng mốc và tăng thời gian giữ vector lên 300 ms, [centerprobe5](centerprobe5.csv) đạt đủ 6 dấu trên trung bình 25 ms cuối đoạn giữ. Đỉnh mẫu 130 mA. Ba lượt PI đầu ngắt PWM_WINDOW hoặc PWM_LEVEL. Chuyển kiểm tra mức GPIO sang ngay sau deadtime tại đáy PWM. Hai chân đối nghịch vẫn được kiểm tra.

[center4](center4.csv) ở 24 V với tốc độ tăng 5 RPM/s. Đỉnh MA732 191,73 RPM trong 100 ms và 184,56 RPM trong 1 s. Dừng CURRENT lúc 38,232 s khi đặt 193,36 RPM, đo 176,4 RPM trong 40 ms. Đỉnh mẫu 352 mA trong báo cáo cuối, sau mẫu cuối CSV lúc 38,220 s. Duty lớn nhất 49,45%. Không có SUM_ERROR hay fault driver. Tổng đo trung bình 1 ms lệch tới 44 mA, ngưỡng ±40 mA áp dụng cho cửa sổ 3,2 ms. Từ sau giây 36, Id trong log 20 ms dao động −217 đến +219 mA. Chưa xác định nguyên nhân. Chưa đạt 200 RPM. Đã reset về flash, PC9 và MOE đều thấp.

### Bù góc và chỉnh PI trên center15

[center5](center5.csv) dùng R015, bus khoảng 24,4 V. Sau căn trục, dự đoán góc điện từ tốc độ MA732 trong 40 ms với 14 đôi cực. Mốc thời gian ước tính theo lịch lấy mẫu là +465 µs cho Park và +565 µs cho điều chế, tương ứng 7,81° và 9,49° điện ở 200 RPM. PI 1 kHz dùng Kp/Ki trục d 1,50/0,22 và trục q 1,25/0,12 (tick/mA và tick/mA mỗi lần cập nhật). Trước đó cả hai trục dùng 1,00/0,04.

Trong đoạn đặt 150–190 RPM, mỗi lượt có 401 mẫu cách nhau 20 ms. RMS Id giảm từ 120,5 xuống 75,2 mA. Hai thay đổi được thử cùng lúc nên chưa tách được tác dụng riêng. Chạy đủ 40,56 s ở gia tốc 5 RPM/s, DONE, dòng pha đỉnh 258 mA, duty tối đa 52,90%, không lỗi driver hay SUM_ERROR. Tốc độ cao nhất 204,28 RPM trên 100 ms và 194,38 RPM trên 1 s. Khi đặt 200 RPM, giây cuối có dữ liệu từ 39,54 tới 40,54 s đạt trung bình 193,76 RPM, còn dao động. Đã reset về flash cũ và đọc lại PC9, MOE đều tắt.

### Thử tăng tốc tối đa 500 RPM

Bản RAM riêng `make -B build/center500.elf` dùng lệnh 0x434E3530 sau CHECK và heartbeat. Giữ PI của center5, gia tốc 5 RPM/s, giới hạn tốc độ đo 500 RPM trên 40 ms, kiểm tra bước encoder 546 count/ms và giám sát sai lệch tốc độ. Log mỗi 50 ms để vừa RAM. Bản center15 vẫn đặt 200 RPM.

[sweep500a](sweep500a.csv) dừng CURRENT sau 45,508 s, đặt 229,7 RPM, tốc độ đo 40 ms cuối 210,5 RPM. MA732 cao nhất 227,87 RPM trên 100 ms và 220,52 RPM trên 1 s. Báo cáo cuối ghi 357 mA sau dòng CSV cuối lúc 45,500 s. Duty đỉnh 59,42% trên trần 80%. Vd cuối −1680 tick đã chạm giới hạn riêng trục d, Vq 4494 tick. Chưa xác định nguyên nhân dòng tăng. Không có SUM_ERROR hay lỗi driver. Đã reset về flash và kiểm tra PC9, MOE đều tắt.

[sweep500b](sweep500b.csv) bỏ trần riêng ±1680 tick cho Vd trên bản SWEEP_500. PI ưu tiên d trong vòng tròn điện áp chung bán kính 6720 tick, q dùng phần còn lại. Giữ nguyên gia tốc 5 RPM/s và ngắt dòng 350 mA. MA732 đạt tối đa 245,57 RPM trên 100 ms và 238,14 RPM trên 1 s. Sau 49,475 s, lệnh khoảng 249,6 RPM, đo 233,9 RPM trên 40 ms cuối. CURRENT ở 352 mA sau mẫu CSV cuối lúc 49,450 s. Duty tối đa 64,24%. Lệnh cuối Vd = −376, Vq = 5226 tick, chưa bão hòa điện áp chung. Không SUM_ERROR hay lỗi driver. Đã reset về flash và kiểm tra PC9, MOE đều tắt.

### Giảm dao động dòng theo tốc độ đặt

Bản SWEEP_500 tăng Ki d từ 0,22 lên 0,55 và Ki q từ 0,12 lên 0,25 theo tốc độ đặt 100–180 RPM, giữ Kp và giới hạn chung. Tích phân lưu theo đơn vị đầu ra để đổi Ki không nhân lại phần đã tích lũy. Phổ Id của 2048 mẫu 1 ms cuối sweep500b có đỉnh 7,81 Hz, gần hai lần tần số quay cơ. Chưa xác định nguồn gây dao động.

sweep500c ngắt TRAVEL khi lấy mốc lúc 308 ms. Sau kiểm tra tĩnh, [sweep500d](sweep500d.csv) chạy 55,727 s. Chọn các dòng CSV có rpm_100ms từ 200 tới 235, độ lệch chuẩn Id/Iq từ 117,5/28,5 mA (sweep500b, 147 mẫu) giảm còn 68,0/16,8 mA (141 mẫu). CSV cách 50 ms nên chỉ dùng để so sánh thống kê, không đo phổ cao tần.

MA732 đạt tối đa 284,79 RPM trên 100 ms và 270,16 RPM trên 1 s. TRAVEL khi tốc độ 40 ms đạt 300,9 RPM so với lệnh 280,8 RPM, vượt biên +20 RPM. Báo cáo cuối sau mẫu CSV cuối 27 ms ghi đỉnh dòng 331 mA, duty lớn nhất 76,60%, không lỗi driver, CURRENT hay SUM_ERROR. Đã reset về flash và xác nhận PC9, MOE tắt.

[sweep500f](sweep500f.csv) giảm Kp vòng tốc độ từ 5 xuống 2,5 mA/RPM trong khoảng đặt 150–250 RPM. Từ 200 RPM, dùng thêm tốc độ 15 ms để giảm lệnh mô-men sớm khi vượt tốc. Bảo vệ vẫn dùng 40 ms. Trước lượt này có hai lần OFFSET, một lần lệch kênh C 5,07 count khi so hai cách lấy mẫu. Lần kiểm tra tiếp theo đạt với ngưỡng cũ.

Trong dải đo 100 ms từ 200 tới 235 RPM, độ lệch chuẩn Id/Iq là 62,9/25,4 mA (138 mẫu). Đỉnh 294,43 RPM trên 100 ms, 287,72 RPM trên 1 s. CURRENT sau 59,320 s ở 351 mA, đặt 298,8 RPM, đo 295,6 RPM trên 40 ms cuối. Duty đỉnh 79,80% trên trần 80%. Không SUM_ERROR hay lỗi driver. Reset về flash, PC9 và MOE đều tắt.

### Bù sai lệch góc theo vị trí trục

[sweep500g](sweep500g.csv) dùng bù góc thực nghiệm riêng cho cụm động cơ đang thử. Từ 2048 mẫu cuối của mỗi lượt a, b, d, f, thành phần bậc hai của góc điện áp sau khi trừ sụt áp ước tính có pha gần nhau. Dùng 0,20 sin(2a) + 0,78 cos(2a) độ cơ, trừ giá trị tại góc căn, nhân 14 đôi cực khi tính góc điều khiển. Không hiệu chỉnh số đo tốc độ và bảo vệ. Chưa phân lập sai lệch của cảm biến với các nguồn khác. Cần đo lại nếu đổi vị trí nam châm hoặc encoder.

Trong đoạn RPM đo 100 ms từ 250 đến 285, độ lệch chuẩn Id/Iq từ 91,36/36,71 mA (138 mẫu lượt f) xuống 33,93/15,71 mA (145 mẫu lượt g). Tốc độ trung bình hai nhóm lần lượt 267,61 và 267,68 RPM. Ở 24,4 V, đỉnh tốc độ 307,65 RPM trên 100 ms và 306,43 RPM trên 1 s. Ngắt TRAVEL sau 66,34 s vì chậm hơn lệnh trên 20 RPM trong 15 lần kiểm tra liên tiếp. Đặt 333,9 RPM, đo 300,9 RPM trong 40 ms cuối. Vd/Vq cuối 713/6682 tick, biên độ 6720 tick sau làm tròn. Duty đỉnh 79,93%, dòng đỉnh 292 mA. Không CURRENT, SUM_ERROR hay lỗi driver. FOC Scope nhận 1327 mẫu qua monitor500.tcl. Sau reset PC9 và MOE đều tắt.

### Giữ 300 RPM ở 24 V

Bản riêng `make -B build/center300.elf` dùng RAM, lệnh 0x48323430 sau CHECK và heartbeat. Dùng `monitor_start 300` trong phiên OpenOCD. Bus 23–25 V, R015, ngắt 350 mA, tối đa 80% duty, giới hạn tốc độ đo 320 RPM và kiểm tra sai lệch như center500. Từ 220 đến 280 RPM tăng dần trọng số tốc độ trung bình 100 ms tới 100% cho tích phân và 50% cho tỉ lệ. Giữ kiểm tra tốc độ trên 40 ms. Mục tiêu chọn theo thử nghiệm sweep500g, dành một phần điện áp cho vòng dòng.

[hold300a](hold300a.csv) tăng 5 RPM/s tới 300 RPM, giữ lệnh từ 59,56 tới 69,56 s. Kết thúc DONE, không fault. Trong 200 mẫu từ 59,60 tới 69,55 s, tốc độ theo tổng góc trong 9,95 s là 299,82 RPM. Các cửa sổ 1 s nằm trọn trong đoạn này đo 299,35–300,33 RPM. Duty trung bình các mẫu giữ 75,55%. Đỉnh toàn bài 79,20% và 261 mA. Đã đối chiếu 1392 mẫu FOC Scope với bản ghi SRAM, reset về flash cũ, PC9 và MOE đều tắt. Kết quả cho một lượt không tải, chưa thử tải hoặc độ bền nhiệt.
