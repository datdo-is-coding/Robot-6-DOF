"""One explicit RAM-only bench session. No motor command at import or launch."""
import os
import queue
import select
import struct
import subprocess
import threading
import time
from pathlib import Path

BASE=Path(__file__).resolve().parent
ELF='build/servo24.elf'
EXTRA=['pos_deg','pos_ref_deg','iq_ref_ma','iq_limit_ma','mode','goal','hold_s','move_dps']
MODES=('Ghim trục','Vị trí + ghim','Tốc độ')
ERRORS=('OK BUS SPI DRIVER ADC_TIMEOUT OFFSET CURRENT SENSOR DEADLINE STOP NO_CURRENT '
        'POLARITY DIVIDER CLOCK HARDWARE_LOCK SUM_ERROR LINK_LOST TRAVEL PWM_WINDOW PWM_LEVEL').split()


def error_name(code):
    return ERRORS[code] if 0<=code<len(ERRORS) else f'ERR_{code}'


def validate(cfg):
    mode,goal,seconds,cap,dps=cfg
    if not 20<=dps<=60:
        raise ValueError('Tốc độ quỹ đạo góc 20–60 °/s.')
    if not 2<=seconds<=10 or (cap!=0 and not 30<=cap<=2500):
        raise ValueError('Thời gian giữ 2–10 s.')
    if not (mode==1 and goal==0 or mode==2 and -90<=goal<=90 or mode==3 and 1<=goal<=300):
        raise ValueError('Góc từ −90 đến +90°, tốc độ thử tải 1–300 RPM.')


def decode(rows,words,cfg,index=None):
    mode,goal,seconds,cap,dps=cfg
    a,mv,amp,peak,speed,d,q,total,ref,iqref,pos,path,goal=struct.unpack('<4H6hi2h',struct.pack('<7I',*words))
    ms=(len(rows) if index is None else index)*10
    degrees=pos*360/65536
    rpm=None
    for prev in reversed(rows[-12:]):
        dt=ms-prev[0]
        if dt>=100:
            if dt<=120:
                rpm=(degrees-prev[12])*1000/(6*dt)
            break
    target=None
    if mode!=3 and ms>=1060:
        target=path*360/65536
    return [ms,ref/10,rpm,-degrees,a,mv,peak,amp,speed/10,d,q,total,
            degrees,target,iqref,cap,mode,goal,seconds,dps]


def symbols():
    out=subprocess.check_output(['arm-none-eabi-nm','-S',ELF],cwd=BASE,text=True)
    syms={}
    for line in out.splitlines():
        fields=line.split()
        if len(fields)==4:
            syms[fields[3]]=(int(fields[0],16),int(fields[1],16))
    sizes={'goal_word':4,'goal_ack':4,'rotor':36+1600*28,'command':4,'heartbeat':4,'abort_test':4,'report':108,'bench_input':20}
    for name,size in sizes.items():
        addr,length=syms[name]
        if size!=length or addr<0x20010000 or addr+size>0x2001e000:
            raise ValueError('Sai bố trí RAM servo24')
    return {k:v[0] for k,v in syms.items()}


class Probe:
    def __init__(self):
        self.addr=symbols()
        # Private stdin/stdout only. The debugger receives no network connections.
        loop='while {[gets stdin cmd] >= 0} {if {$cmd eq "quit"} {break}; set rc [catch {eval $cmd} val]; echo "@reply $rc $val"}; shutdown'
        args=['openocd','-f','interface/stlink.cfg','-c','transport select hla_swd; set WORKAREASIZE 0',
              '-f','target/stm32f4x.cfg','-c','adapter speed 1000; gdb_port disabled; tcl_port disabled; telnet_port disabled; init; '+loop]
        self.proc=subprocess.Popen(args,cwd=BASE,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT,bufsize=0)
        self.buffer=b''

    def call(self,cmd,timeout=.32):
        self.proc.stdin.write((cmd+'\n').encode())
        deadline=time.monotonic()+timeout
        while True:
            if b'\n' in self.buffer:
                line,self.buffer=self.buffer.split(b'\n',1)
                if line.startswith(b'@reply '):
                    answer=line.decode(errors='replace').strip()[7:]
                    code,_,value=answer.partition(' ')
                    if code!='0':
                        raise RuntimeError(value or 'OpenOCD báo lỗi')
                    return value
                continue
            if not select.select([self.proc.stdout],[],[],max(0,deadline-time.monotonic()))[0]:
                raise TimeoutError('ST-LINK không phản hồi')
            data=os.read(self.proc.stdout.fileno(),8192)
            if not data:
                raise RuntimeError('Mất kết nối OpenOCD. Kiểm tra ST-LINK.')
            self.buffer+=data

    def read(self,addr,count):
        values=[int(z,0) for z in self.call(f'read_memory {addr} 32 {count}').split()]
        if len(values)!=count:
            raise ValueError('Dữ liệu SWD thiếu')
        return values

    def off(self):
        return not (self.read(0x40020814,1)[0]&512 or self.read(0x40010044,1)[0]&32768)

    def prepare(self):
        self.call('expr 1',4)
        if not self.off():
            raise RuntimeError('Cầu công suất đang bật. Không nạp.')
        reset=self.addr['Reset_Handler']
        self.call(f'reset halt; load_image {ELF}; verify_image {ELF}; reg msp 0x20020000; resume {reset}; sleep 550; expr 1',6)
        self.call(f"mww {self.addr['command']} 0x4348454b")
        for _ in range(40):
            time.sleep(.05)
            r=self.read(self.addr['report'],27)
            if r[0] in (2,5):
                break
        if r[0]!=2 or r[1] or r[3]!=1 or not 23000<=r[2]<=25000 or not self.off():
            raise RuntimeError(f'CHECK {error_name(r[1])} · {r[2]/1000:.2f} V · Kiểm tra lại bo')
        return r[2]

    def close(self):
        try:
            self.proc.stdin.write(b'quit\n')
            self.proc.wait(timeout=.6)
        except (OSError,subprocess.TimeoutExpired):
            self.proc.kill()
            self.proc.wait()
        self.proc.stdin.close()
        self.proc.stdout.close()


class Session:
    def __init__(self):
        self.events=queue.SimpleQueue()
        self.start_request=queue.Queue(1)
        self.updates=queue.Queue(1)
        self.cancel=threading.Event()
        self.ui_time=time.monotonic()
        self.thread=threading.Thread(target=self.run,daemon=True)

    def run(self):
        probe=None
        driving=False
        try:
            probe=Probe()
            mv=probe.prepare()
            a=probe.addr
            self.events.put(('ready',mv))
            deadline=time.monotonic()+45
            while not self.cancel.is_set() and time.monotonic()<deadline:
                try:
                    cfg=self.start_request.get(timeout=.05)
                    break
                except queue.Empty:
                    continue
            else:
                self.events.put(('end','Đã hủy hoặc hết hạn CHECK'))
                return
            validate(cfg)
            if self.cancel.is_set() or time.monotonic()-self.ui_time>.25:
                raise RuntimeError('Đã hủy')
            values=[x&0xffffffff for x in cfg]
            words=' '.join(map(str,values))
            probe.call(f"write_memory {a['bench_input']} 32 {{{words}}}")
            if probe.read(a['bench_input'],5)!=values or not probe.off():
                raise RuntimeError('Cấu hình chưa được xác nhận')
            if self.cancel.is_set() or time.monotonic()-self.ui_time>.25:
                raise RuntimeError('Đã hủy')
            rows=[]
            beat=1
            driving=True
            begin=time.monotonic()
            probe.call(f"mww {a['heartbeat']} 1; mww {a['command']} 0x53525631")
            sent_stop=None
            pending=seq=0
            while True:
                now=time.monotonic()
                if now-self.ui_time>.25 or now-begin>91:
                    self.cancel.set()
                if self.cancel.is_set():
                    if sent_stop is None:
                        probe.call(f"mww {a['abort_test']} 1")
                        sent_stop=now
                    if now-sent_stop>1:
                        raise RuntimeError('Chưa xác nhận ngắt')
                else:
                    beat+=1
                    probe.call(f"mww {a['heartbeat']} {beat}")
                report=probe.read(a['report'],11)
                state,error=report[:2]
                if state==2 and now-begin>.5 or state not in (1,2,3,4,5):
                    raise RuntimeError('Firmware không nhận lệnh')
                count,_,_,_,_,stage=probe.read(a['rotor'],6)
                if state==3 and stage>=2 and not self.cancel.is_set():
                    if pending:
                        if probe.read(a['goal_ack'],1)[0]==pending:
                            self.events.put(('accepted',goal))
                            pending=0
                        elif now-sent>.35:
                            raise RuntimeError('STM32 chưa xác nhận lệnh')
                    elif not self.updates.empty():
                        goal=self.updates.get_nowait()
                        validate((cfg[0],goal,*cfg[2:]))
                        seq=(seq%255)+1
                        pending=0x5a000000 | (seq<<16) | (goal&0xffff)
                        sent=now
                        probe.call(f"mww {a['goal_word']} {pending}")
                if not len(rows)<=count<=9000 or count-len(rows)>=1600:
                    raise RuntimeError('Lỗi bộ đệm SWD')
                slot=len(rows)%1600
                n=min(count-len(rows),24,1600-slot)
                if n:
                    data=probe.read(a['rotor']+36+slot*28,n*7)
                    for i in range(n):
                        rows.append(decode(rows,data[i*7:i*7+7],cfg))
                    self.events.put(('rows',(stage,rows[-n:])))
                if state in (4,5) and len(rows)==count:
                    if not probe.off():
                        raise RuntimeError('Chưa xác nhận tắt PWM')
                    if pending or not self.updates.empty():
                        self.events.put(('error','Lượt đã dừng trước xác nhận lệnh mới'))
                    driving=False
                    self.events.put(('end',f'{error_name(error)}   ·   {report[9]/20000:.2f} s   ·   Đỉnh {report[8]} mA   ·   PWM tắt'))
                    return
                if not self.cancel.wait(.045):
                    continue
                time.sleep(.01)
        except Exception as exc:
            self.events.put(('error',str(exc)+(' · Ngắt nguồn, chưa xác nhận PWM tắt' if driving else '')))
        finally:
            if probe:
                if driving:
                    try:
                        probe.call(f"mww {probe.addr['abort_test']} 1")
                    except Exception:
                        pass
                probe.close()
            self.events.put(('closed',None))
