"""FOC v2 Servo24 binary CDC transport. No debugger or port guessing."""
import queue
import secrets
import struct
import time

import serial
from serial.tools.list_ports import comports

from servo_link import Session, ERRORS, decode, error_name, validate

CHECK, START, BEAT, SET, STOP, PING = range(1,7)
STATUS=struct.Struct('<4s4B6I7I')


def ports():
    return [p.device for p in comports() if (p.vid,p.pid,p.product)==(0x0483,0x5740,'FOC v2 Servo24')]


def packet(op,token,cfg=(0,0,0,0,0),seq=0):
    data=struct.pack('<4sBBH5h',b'S24C',op,seq,token,*cfg)
    return data+struct.pack('<H',sum(data))


class CDC:
    def __init__(self):
        devices=ports()
        if len(devices)!=1:
            raise RuntimeError('Cần đúng một bo USB-C FOC v2 Servo24. Kiểm tra firmware và cáp J7.')
        self.port=serial.Serial(devices[0],115200,timeout=.012,write_timeout=.1,exclusive=True)
        self.token=1+secrets.randbelow(65535)
        self.buf=bytearray()

    def send(self,op,cfg=(0,0,0,0,0),seq=0):
        if self.port.write(packet(op,self.token,cfg,seq))!=20:
            raise IOError('Gửi USB-C không đủ dữ liệu')

    def _pop(self):
        while len(self.buf)>=STATUS.size:
            i=self.buf.find(b'S24T')
            if i<0:
                del self.buf[:-3]
                return None
            del self.buf[:i]
            if len(self.buf)<STATUS.size:
                return None
            frame=STATUS.unpack_from(self.buf)[1:]
            del self.buf[:STATUS.size]
            return frame
        return None

    def read(self):
        if self.port.in_waiting:
            self.buf.extend(self.port.read(min(self.port.in_waiting,4096)))
        frame=self._pop()
        if frame is not None:
            return frame
        self.buf.extend(self.port.read(max(1,min(self.port.in_waiting,4096))))
        return self._pop()

    def ping(self):
        end=time.monotonic()+2
        retry=0
        while time.monotonic()<end:
            if time.monotonic()>=retry:
                self.send(PING)
                retry=time.monotonic()+.2
            frame=self.read()
            if frame and frame[4]>>16==self.token:
                return frame
        raise TimeoutError('Không nhận phản hồi Servo24')

    def close(self):
        self.port.close()


class USBSession(Session):
    rx_hz=None

    def reset_rate(self):
        self.rx_hz=None
        self.rate_start=None
        self.intervals=0

    def received(self,now):
        if self.rate_start is None:
            self.rate_start=now
            return
        self.intervals+=1
        elapsed=now-self.rate_start
        if elapsed>=1:
            self.rx_hz=self.intervals/elapsed
            self.intervals=0
            self.rate_start=now


    def run(self):
        link=None
        active=False
        try:
            link=CDC()
            initial=link.ping()
            if initial[0] not in (0,2,4,5) or initial[3]:
                raise RuntimeError('Bo đang bận hoặc PWM chưa tắt')
            if self.cancel.is_set():
                return
            # A connected port is not an armed motor. CHECK is valid only for
            # 60 s in the MCU, so issue it on the explicit Start click.
            self.events.put(('ready',initial[7]))
            last=time.monotonic()
            self.reset_rate()
            last_preview=0
            while not self.cancel.is_set():
                try:
                    cfg=self.start_request.get_nowait()
                    break
                except queue.Empty:
                    f=link.read()
                    now=time.monotonic()
                    if f:
                        self.received(now)
                        last=now
                        if f[3] or f[0] in (1,3):
                            raise RuntimeError('Bo đang bận. Không phát lệnh.')
                        if now-last_preview>=.08:
                            # After DONE, the device repeats the last log row.
                            angle=(f[10]&65535) if f[5]==0 else None
                            self.events.put(('preview',(angle,f[7],f[0],f[1])))
                            last_preview=now
                    if now-last>1:
                        raise TimeoutError('Mất tín hiệu. Kiểm tra cáp rồi kết nối lại.')
            else:
                self.events.put(('end','Đã ngắt kết nối USB-C'))
                return
            validate(cfg)
            if self.cancel.is_set() or time.monotonic()-self.ui_time>.25:
                return
            link.send(CHECK)
            deadline=time.monotonic()+3
            while True:
                if self.cancel.is_set() or time.monotonic()-self.ui_time>.25:
                    self.events.put(('end','Đã hủy trước khi chạy'))
                    return
                if time.monotonic()>deadline:
                    raise TimeoutError('STM32 không trả kết quả CHECK. Kiểm tra lại USB-C.')
                f=link.read()
                if f and f[4]&65535==link.token and f[0] in (2,5):
                    if f[0]!=2 or f[1] or f[3] or not 23000<=f[7]<=25000:
                        raise RuntimeError(f'CHECK {error_name(f[1])} · {f[7]/1000:.2f} V · Không chạy')
                    break
            if self.cancel.is_set() or time.monotonic()-self.ui_time>.25:
                self.events.put(('end','Đã hủy trước khi chạy'))
                return
            active=True
            self.reset_rate()
            link.send(START,cfg)
            start=last=time.monotonic()
            beat=stop=stop_retry=seq=pending=prev=lost=0
            rows=[]
            while True:
                now=time.monotonic()
                if now-self.ui_time>.25 or now-start>91:
                    self.cancel.set()
                if self.cancel.is_set():
                    if not stop:
                        link.send(STOP)
                        stop=now
                        stop_retry=now+.2
                    elif now-stop>1:
                        raise TimeoutError('Chưa xác nhận dừng')
                    elif now>=stop_retry:
                        link.send(STOP)
                        stop_retry=now+.2
                elif now>=beat:
                    link.send(BEAT)
                    beat=now+.065
                if now-last>1 or pending and now-sent>.4:
                    raise TimeoutError('Mất phản hồi USB-C')
                f=link.read()
                if not f:
                    continue
                rx_now=time.monotonic()
                if f[0]==3:
                    self.received(rx_now)
                state,error,stage,flags,token,n,peak,mv,duty,ack,*data=f
                if token&65535!=link.token and not stop:
                    raise RuntimeError('Phiên USB-C đã đổi')
                last=rx_now
                if state==2 and rx_now-start>1:
                    raise RuntimeError('STM32 chưa nhận lệnh chạy')
                if state==3 and stage>=2 and not stop:
                    if pending and ack==pending:
                        self.events.put(('accepted',goal))
                        pending=0
                    if not pending and not self.updates.empty():
                        goal=self.updates.get_nowait()
                        updated=(cfg[0],goal,*cfg[2:])
                        validate(updated)
                        seq=seq%255+1
                        link.send(SET,updated,seq)
                        sent=rx_now
                        pending=0x5a000000|(seq<<16)|(goal&65535)
                if n>prev:
                    if n>9000:
                        raise ValueError('Số mẫu USB-C sai')
                    lost+=n-prev-1
                    row=decode(rows,data,cfg,index=n-1)
                    rows.append(row)
                    self.events.put(('rows',(stage,[row])))
                    prev=n
                if state in (4,5) or (stop and state in (0,2) and (token&65535)==0):
                    if flags:
                        raise RuntimeError('Chưa xác nhận PWM tắt')
                    active=False
                    result=error_name(error) if state!=2 else 'STOP'
                    if pending or not self.updates.empty():
                        result+=' · Lệnh mới chưa xác nhận'
                    self.events.put(('end',f'{result}  ·  Đỉnh {peak} mA  ·  Thiếu {lost} mẫu  ·  PWM tắt'))
                    return
        except Exception as exc:
            self.events.put(('error',str(exc)+(' · Ngắt nguồn, chưa xác nhận PWM tắt' if active else '')))
        finally:
            if link:
                if active:
                    try:
                        link.send(STOP)
                    except OSError:
                        pass
                link.close()
            self.events.put(('closed',None))
