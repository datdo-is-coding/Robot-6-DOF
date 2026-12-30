import time
import unittest
from unittest.mock import patch
from servo_usb import USBSession, CHECK, START, BEAT, SET, STOP, STATUS, packet


class Device:
    token=71
    def __init__(self):
        self.state=0
        self.n=self.goal=self.ack=0
        self.commands=[]
    def ping(self):
        return [0]*7+[24400]+[0]*9
    def send(self,op,cfg=None,seq=0):
        self.commands.append(op)
        if op==CHECK:
            self.state=2
        if op==START:
            self.state=3
            self.goal=cfg[1]
        if op==SET:
            self.goal=cfg[1]
            self.ack=0x5a000000|(seq<<16)|(self.goal&65535)
        if op==STOP:
            self.state=5
    def read(self):
        time.sleep(.01)
        if self.state==3:
            self.n+=1
        frame=STATUS.pack(b'S24T',self.state,9 if self.state==5 else 0,2,
                          int(self.state==3),self.token,self.n,125,24400,3200,self.ack,
                          0x5f5000ff,0x00640100,0xfffe0014,0x0000000f,0x000a0010,
                          0xfffffff0,(self.goal&65535)<<16)
        return STATUS.unpack(frame)[1:]
    def close(self):pass


class USBTests(unittest.TestCase):
    def test_packet(self):
        p=packet(SET,71,(2,-45,10,60,30),2)
        self.assertEqual(len(p),20)
        self.assertEqual(p[:6],b'S24C\x04\x02')
        self.assertEqual(sum(p[:18]),int.from_bytes(p[18:],'little'))
    def test_idle_has_no_arm_timeout(self):
        device=Device()
        clock=time.monotonic
        with patch('servo_usb.CDC',return_value=device):
            s=USBSession()
            s.thread.start()
            try:
                self.assertEqual(s.events.get(timeout=1)[0],'ready')
                self.assertEqual(s.events.get(timeout=1)[0],'preview')
                with patch('servo_usb.time.monotonic',side_effect=lambda:clock()+61):
                    for _ in range(3):
                        self.assertEqual(s.events.get(timeout=1)[0],'preview')
                self.assertNotIn(CHECK,device.commands)
                self.assertNotIn(START,device.commands)
            finally:
                s.cancel.set()
                s.thread.join(1)

    def test_send(self):
        for mode,goal in [(3,300),(2,-90)]:
            device=Device()
            with patch('servo_usb.CDC',return_value=device):
                s=USBSession()
                s.thread.start()
                try:
                    self.assertEqual(s.events.get(timeout=1),('ready',24400))
                    self.assertNotIn(START,device.commands)
                    s.start_request.put((mode,25,5,60,30))
                    while True:
                        ev=s.events.get(timeout=1)
                        if ev[0]!='preview':break
                    self.assertEqual(ev[0],'rows')
                    s.updates.put(goal)
                    while True:
                        kind,arg=s.events.get(timeout=1)
                        if kind!='rows':break
                    self.assertEqual((kind,arg),('accepted',goal))
                    self.assertEqual(device.goal,goal)
                    self.assertIn(BEAT,device.commands)
                finally:
                    s.cancel.set()
                    s.thread.join(1)
                self.assertIn(STOP,device.commands)
                self.assertFalse(s.thread.is_alive())

    def test_cdc_read_drains_buffer_without_blocking(self):
        from servo_usb import CDC
        frame1=STATUS.pack(b'S24T',3,0,2,1,71,1,100,24400,1000,0,0,0,0,0,0,0,0)
        frame2=STATUS.pack(b'S24T',3,0,2,1,71,2,100,24400,1000,0,0,0,0,0,0,0,0)
        class FakePort:
            def __init__(self):
                self.in_waiting=len(frame1)+len(frame2)
                self.reads=0
                self.data=bytearray(frame1+frame2)
            def read(self,n):
                self.reads+=1
                out=bytes(self.data[:n])
                del self.data[:n]
                self.in_waiting=len(self.data)
                return out
        cdc=CDC.__new__(CDC)
        cdc.port=FakePort()
        cdc.buf=bytearray()
        f1=cdc.read()
        f2=cdc.read()
        self.assertEqual((f1[5],f2[5]),(1,2))
        self.assertEqual(cdc.port.reads,1)

    def test_stop_ignores_stale_checked_frame(self):
        class StaleDevice(Device):
            def __init__(self):
                super().__init__()
                self.stop_reads=0
            def send(self,op,cfg=None,seq=0):
                self.commands.append(op)
                if op==CHECK:
                    self.state=2
                elif op==STOP:
                    self.stop_reads=1
            def read(self):
                time.sleep(.01)
                if self.stop_reads==1:
                    self.stop_reads=2
                    # Stale pre-STOP CHECKED frame still carrying token
                    tok=self.token
                    st=2
                elif self.stop_reads>=2:
                    # Confirmed STOP: session_id cleared to 0
                    tok=0
                    st=2
                else:
                    tok=self.token
                    st=self.state
                frame=STATUS.pack(b'S24T',st,0,0,0,tok,0,0,24400,0,0,0,0,0,0,0,0,0)
                return STATUS.unpack(frame)[1:]
        device=StaleDevice()
        with patch('servo_usb.CDC',return_value=device):
            s=USBSession()
            s.thread.start()
            try:
                self.assertEqual(s.events.get(timeout=1),('ready',24400))
                s.start_request.put((3,60,5,60,30))
                time.sleep(.03)
                s.cancel.set()
                events=[]
                while True:
                    ev=s.events.get(timeout=2)
                    events.append(ev)
                    if ev[0]=='closed':
                        break
                self.assertEqual(device.stop_reads,2)
                self.assertTrue(any(k=='end' and v.startswith('STOP') for k,v in events))
            finally:
                s.cancel.set()
                s.thread.join(1)
