import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path
import foc_scope as fs


class ScopeTests(unittest.TestCase):
    def test_hold(self):
        rows=[]
        for i in range(1392):
            rows.append(fs.swd_row(rows,[0,0,0,0],300))
        self.assertEqual(rows[1191][1],299.95)
        self.assertTrue(all(r[1]==300 for r in rows[1192:]))

    def test_wrap(self):
        rows=[]
        for a in [20,0,65516]:
            rows.append(fs.swd_row(rows,[a,0,0,0]))
        self.assertAlmostEqual(rows[-1][2],.37)
        self.assertEqual(rows[-1][9],0)

    def test_csv(self):
        data=fs.read_csv(fs.BASE/'align/sweep500f.csv')
        self.assertEqual(len(data),1187)
        self.assertEqual(max(r[2] or 0 for r in data),294.43)
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'bad.csv'
            p.write_text('wrong,data\n0,1\n')
            with self.assertRaises(ValueError):
                fs.read_csv(p)

    def test_saved_report_and_status_colors(self):
        self.assertEqual(fs.notice_color('TRAVEL  ·  Đỉnh 126 mA  ·  Thiếu 0 mẫu  ·  PWM tắt'),fs.RED)
        self.assertEqual(fs.notice_color('Đã ngắt  ·  CURRENT     59.320 s'),fs.RED)
        self.assertEqual(fs.notice_color('Mất phản hồi USB-C · Ngắt nguồn, chưa xác nhận PWM tắt'),fs.RED)
        self.assertEqual(fs.notice_color('OK  ·  Đỉnh 120 mA  ·  Thiếu 0 mẫu  ·  PWM tắt'),fs.MINT)
        self.assertEqual(fs.notice_color('●  Đã kết nối USB-C    /    PWM tắt'),fs.MINT)
        self.assertEqual(fs.notice_color('STOP  ·  Đỉnh 125 mA  ·  Thiếu 0 mẫu  ·  PWM tắt'),fs.GOLD)
        self.assertEqual(fs.notice_color('Đã ngắt kết nối USB-C'),fs.GOLD)
        self.assertEqual(fs.notice_color('Kiểm tra bo trước khi căn rotor…'),fs.DIM)
        self.assertIn('ERR_99',fs.report_text([9,99,0,0,0,0,0,0,10,20000,840]))
        with tempfile.TemporaryDirectory() as tmp:
            csv_path=Path(tmp)/'servo_test.csv'
            csv_path.write_text(
                ','.join(fs.FIELDS+fs.EXTRA)+'\n'
                '0,0.0,,0.0,1000,24400,10,0,0.0,0,0,0,0.0,,0,60,3,60,5,30\n',
                encoding='utf-8'
            )
            csv_path.with_suffix('.txt').write_text('TRAVEL  ·  Đỉnh 10 mA  ·  PWM tắt\n',encoding='utf-8')
            rows=fs.read_csv(csv_path)
            self.assertEqual(fs.saved_report(csv_path,rows),'TRAVEL  ·  Đỉnh 10 mA  ·  PWM tắt')

    @unittest.skipUnless((fs.BASE/'build/sweep500f.bin').exists(),'local capture not present')
    def test_openocd(self):
        # Replay real SRAM through the Tcl hook, without attaching to a probe.
        raw=(fs.BASE/'build/sweep500f.bin').read_bytes()
        values=struct.unpack('<8354I',raw)
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'test.live'
            script=Path(tmp)/'test.tcl'
            script.write_text('source align/monitor500.tcl\nset monitor_file '+str(path)+
                '\nset ram {'+' '.join(map(str,values))+'}\n'+'''
proc mock_read {addr bits count} {
    global ram
    set first [expr {($addr-0x20010000)/4}]
    return [lrange $ram $first [expr {$first+$count-1}]]
}
monitor_start
for {set i 0} {$i < 297} {incr i} {monitor_poll}
shutdown
''')
            tcl=(fs.BASE/'align/monitor500.tcl').read_text().replace('read_memory','mock_read')
            script.write_text(script.read_text().replace('source align/monitor500.tcl',tcl))
            subprocess.run(['openocd','-f',str(script)],check=True,timeout=8)
            obj=fs.Scope.__new__(fs.Scope)
            obj.header=''
            def reset():
                obj.rows=[]
                obj.offset=0
            obj.swd=reset
            with patch.object(fs,'LIVE',path):
                obj.poll_swd()
                obj.poll_swd()
            expected=fs.read_csv(fs.BASE/'align/sweep500f.csv')
            self.assertEqual(len(obj.rows),len(expected))
            self.assertIn('CURRENT',obj.status)
            self.assertIn('351 mA',obj.status)
            for row,ref in zip(obj.rows,expected):
                self.assertEqual(row[4:],ref[4:])
                self.assertEqual(row[2],ref[2])
                self.assertAlmostEqual(row[1],ref[1])
