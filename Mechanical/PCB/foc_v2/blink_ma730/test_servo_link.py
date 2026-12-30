"""Host tests. Run OpenOCD with mocked memory, no probe or target configuration."""
import subprocess
import unittest
import time
from unittest.mock import patch
from servo_link import Session, decode, validate, symbols
from foc_scope import read_csv, BASE

SPAWN=subprocess.Popen
MOCK='''
set running 0
set stop 0
set n 0
set config {}
set ack 0
proc fake_read {addr bits count} {
    global running stop n config
    if {$addr == @report} {
        if {$stop} {set state 5} elseif {$running} {set state 3} else {set state 2}
        set r [list $state [expr {9*$stop}] 24400 1 120 0 0 0 130 2000 378]
        while {[llength $r] < $count} {lappend r 0}
        return $r
    }
    if {$addr == @goal_ack} {return $::ack}
    if {$addr == @bench_input} {return $config}
    if {$addr == @rotor} {if {$running && !$stop} {incr n};return [list $n 0 0 0 0 2]}
    if {$addr >= @rotor+36 && $addr < @rotor+43236} {
        set data {}
        for {set i 0} {$i<$count} {incr i 7} {
            lappend data 0x5f5000ff 0x00640100 0xfffe0014 0x0000000f 0x000a0010 0xfffffff0 0
        }
        return $data
    }
    return 0
}
proc fake_mww {addr val} {
    global running stop
    if {$addr == @command && $val == 0x53525631} {set running 1}
    if {$addr == @goal_word} {set ::ack $val}
    if {$addr == @abort_test} {set stop 1}
}
proc fake_write {a b vals} {global config;set config $vals}
'''
def fake_openocd(args,**opts):
    # No adapter commands. Exercise the real Jim Tcl loop and private pipes.
    if args[0]=="arm-none-eabi-nm":return SPAWN(args,**opts)
    assert 'interface/stlink.cfg' in args
    mocks=MOCK
    for k,v in symbols().items():
        if k in ('report','bench_input','rotor','command','abort_test','goal_ack','goal_word'):
            mocks=mocks.replace('@'+k,str(v))
    loop=args[-1][args[-1].index('while {[gets'):]
    bootstrap='set rc [catch {eval $cmd} val]'
    loop=loop.replace(bootstrap,'''if {[string match "reset halt*" $cmd]} {set cmd "expr 1"}
        set cmd [string map {read_memory fake_read write_memory fake_write mww fake_mww} $cmd]
        '''+bootstrap)
    return SPAWN(['openocd','-c',mocks+'\n'+loop],**opts)


class HostTests(unittest.TestCase):
    def test_limits(self):
        for cfg in [(1,10,4,40),(2,91,3,100),(3,0,3,100),(3,10,30,100),(1,0,2,2600)]:
            with self.assertRaises(ValueError):
                validate((*cfg,30))
        validate((3,300,10,0,30))
        validate((2,-45,5,0,40))

    def test_rows(self):
        data=[]
        for i in range(250):
            data.append(decode(data,[0,0,0xfffe0014,0x0000fff1,0xffff0000,0xfffffff0,0xffecf1c7],(2,-20,4,60,30)))
        self.assertEqual(data[-1][9:11],[-2,-15])
        self.assertAlmostEqual(data[-1][13],-20,places=2)
        self.assertEqual(data[-1][14],-1)
        self.assertLess(data[-1][12],0)

    def test_decode_survives_single_drop(self):
        from servo_link import error_name
        self.assertEqual(error_name(99),'ERR_99')
        data=[]
        # Constant 60 RPM => 360 deg/s => 3.6 deg per 10 ms => 655.36 counts per 10 ms
        for idx in range(25):
            if idx==10:
                continue  # Simulate one dropped USB frame at 100 ms
            pos=round(idx*655.36)
            words=[0,0,0,0,0,pos&0xffffffff,0]
            data.append(decode(data,words,(3,60,5,60,30),index=idx))
        # Rows after the drop should keep computing ~60 RPM instead of None
        for row in data[11:]:
            self.assertIsNotNone(row[2])
            self.assertAlmostEqual(row[2],60.0,delta=0.2)

    def test_session(self):
        for stale in (False,True):
            with patch('servo_link.subprocess.Popen',fake_openocd):
                s=Session()
                s.thread.start()
                try:
                    self.assertEqual(s.events.get(timeout=3),('ready',24400))
                    self.assertTrue(s.events.empty())
                    s.ui_time=time.monotonic()
                    s.start_request.put((2,-30,5,60,30))
                    self.assertEqual(s.events.get(timeout=2)[0],'rows')
                    if not stale:
                        s.updates.put(45)
                        while True:
                            kind,value=s.events.get(timeout=2)
                            if kind!='rows':break
                        self.assertEqual((kind,value),('accepted',45))
                        s.cancel.set()
                    events=[]
                    while True:
                        e=s.events.get(timeout=2)
                        events.append(e)
                        if e[0]=='closed':
                            break
                    self.assertIn('PWM tắt',events[-2][1])
                    self.assertIn('STOP',events[-2][1])
                finally:
                    s.cancel.set()
                    s.thread.join(2)
