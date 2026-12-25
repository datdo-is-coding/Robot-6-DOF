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
