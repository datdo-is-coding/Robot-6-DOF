#!/usr/bin/env python3
"""FOC v2 scope and explicitly armed RAM-only servo bench."""
import bisect
import csv
import math
import queue
import struct
import threading
import time
import tkinter as tk
from collections import deque
from pathlib import Path
from tkinter import filedialog, messagebox

import serial
import capture
from servo_link import ERRORS, EXTRA, MODES, error_name, validate
from servo_usb import USBSession as Session

BASE = Path(__file__).resolve().parent
LIVE = BASE / 'build/center500.live'
FIELDS = 'ms ref_rpm rpm_100ms deg angle_raw bus_mv peak_ma amp_ticks rpm_40ms id_ma iq_ma sum_ma'.split()
FAULT_CODES = tuple(e for e in ERRORS if e not in ('OK', 'STOP'))
STATES = ['Chờ', 'Kiểm tra', 'Sẵn sàng', 'Đang chạy', 'Hoàn tất', 'Đã ngắt']
BG, PANEL, GRID, WHITE, DIM = '#0a1019','#121d2b','#253448','#edf5ff','#9caec5'
MINT, BLUE, GOLD, RED = '#47e2bc','#70adff','#ffc570','#ff8089'
FONT = 'DejaVu Sans'


def read_csv(path):
    with open(path, encoding='utf-8-sig', newline='') as f:
        reader = csv.DictReader(f)
        if not set(FIELDS).issubset(reader.fieldnames or []):
            raise ValueError('Chọn CSV của FOC Scope hoặc sweep500.')
        keys=FIELDS+EXTRA[:-1] if set(EXTRA[:-1]).issubset(reader.fieldnames) else FIELDS
        if len(keys)>12 and EXTRA[-1] in reader.fieldnames:
            keys=FIELDS+EXTRA
        rows = []
        for item in reader:
            r = [float(item[k]) if item[k] else None for k in keys]
            if (r[0] is None or r[4] is None or not 0 <= r[4] < 65536 or
                    any(not math.isfinite(v) for v in r if v is not None) or
                    (rows and r[0] <= rows[-1][0])):
                raise ValueError('Mốc thời gian hoặc mẫu không hợp lệ.')
            if len(r)==19:
                r.append(30)
            if len(r)>12 and (any(r[j] is None for j in (5,6,7,9,10,12,14,15,16,17,18)) or r[16] not in (1,2,3)):
                raise ValueError('Bản ghi servo không hợp lệ.')
            rows.append(r)
    if not rows:
        raise ValueError('CSV trống.')
    return rows


def report_text(report):
    state, error = report[:2]
    st = STATES[state] if 0 <= state < len(STATES) else str(state)
    return (f'{st}  ·  {error_name(error)}     {report[9]/20000:.3f} s'
            f'     Đỉnh {report[8]} mA   /   {report[10]/84:.2f}%')


def notice_color(status):
    if not status:
        return DIM
    parts = [p.strip() for p in status.split('·')]
    if any(tok in FAULT_CODES for part in parts[:2] for tok in part.split()):
        return RED
    low = status.lower()
    if any(k in low for k in ('ngắt nguồn', 'chưa xác nhận', 'mất luồng', 'mất tín hiệu',
                              'mất phản hồi', 'không chạy', 'không nhận', 'cần đúng',
                              'lỗi', 'thiếu mẫu', 'đang bận', 'đã đổi', 'kiểm tra lại',
                              'kiểm tra cáp', 'kiểm tra firmware', 'kiểm tra st-link')):
        return RED
    if any(tok == 'OK' for part in parts[:2] for tok in part.split()) or 'đã kết nối' in low:
        return MINT
    if parts[0] == 'STOP' or 'đã ngắt' in low or 'đã hủy' in low:
        return GOLD
    return DIM


def saved_report(path, rows):
    # Only associate local captures whose every logged angle matches.
    if path.parent == BASE/'align' and path.stem.startswith(('sweep500','hold300')):
        p = BASE/'build'/(path.stem+'.bin')
        if p.is_file() and p.stat().st_size == 0x8288:
            b = p.read_bytes()
            if (len(rows) == struct.unpack_from('<I', b, 0x140)[0] and
                    all(r[4] == struct.unpack_from('<H', b, 0x164+i*16)[0]
                        for i,r in enumerate(rows))):
                return report_text(struct.unpack_from('<11I', b, 0x821c))
    if rows and len(rows[0]) > 12:
        note = path.with_suffix('.txt')
        if note.is_file():
            text = note.read_text(encoding='utf-8', errors='replace').strip()
            if text:
                return text.splitlines()[0].strip()
    return ''


def swd_row(rows, values, target=500):
    a,mv,amp,peak,speed,d,q,total = struct.unpack('<4H4h', struct.pack('<4I', *values))
    ms = len(rows)*50
    deg = rows[-1][3] if rows else 0
    if rows:
        deg += ((a-rows[-1][4]+32768)%65536-32768)*360/65536
    rpm = round((rows[-2][3]-deg)/.6, 2) if len(rows)>=2 else None
    ref = min(target,10+max(ms-1560,0)*.005) if ms>=1060 else 0
    return [ms,ref,rpm,deg,a,mv,peak,amp,speed/10,d,q,total]


def usb_reader(stop, out):
    try:
        devices = capture.ports()
        if len(devices)!=1:
            raise ValueError('Cần đúng một cổng FOC v2 MA732 Fast qua USB-C.')
        decoder = capture.Decoder()
        ticks_total = 0
        last = None
        angle = 0
        history = deque()
        next_tick = 0
        with serial.Serial(devices[0], 115200, timeout=.025, exclusive=True) as port:
            while not stop.is_set():
                for seq,lost,ticks,fw,field,mismatch,errors,raw in decoder.feed(port.read(16320)):
                    if last is not None and seq != last:
                        gap = (seq-last)&0xffffffff
                        if gap > 84000000//ticks:
                            raise ValueError('Luồng encoder bị gián đoạn. Hãy kết nối lại.')
                        ticks_total += gap*ticks
                        history.clear()
                        next_tick = max(next_tick, ticks_total)
                    last = (seq+len(raw))&0xffffffff
                    end = ticks_total+ticks*len(raw)
                    while next_tick < end:
                        a = int(raw[(next_tick-ticks_total)//ticks])
                        if history:
                            angle += ((a-history[-1][4]+32768)%65536-32768)*360/65536
                        rpm = (history[-10][3]-angle)/.6 if len(history)>=10 else None
                        short = (history[-4][3]-angle)/.24 if len(history)>=4 else None
                        row = [next_tick//84000,None,rpm,angle,a,None,None,None,short,None,None,None]
                        history.append(row)
                        if len(history)>10:
                            history.popleft()
                        out.put((row, f'{devices[0]}   •   FW {fw}   •   Mất {decoder.gaps} mẫu   •   SPI {errors}   •   Gói lỗi {decoder.bad}   •   Cấu hình {mismatch}'))
                        next_tick += 840000
                    ticks_total = end
    except (OSError,ValueError,serial.SerialException) as e:
        out.put((None,str(e)))


class Scope:
    def __init__(self, root):
        self.root = root
        root.title('FOC Scope   /   USB-C Servo24')
        root.geometry('1210x930')
        root.minsize(1000,780)
        root.configure(bg=BG)
        root.protocol('WM_DELETE_WINDOW',self.close)
        self.rows, self.stop, self.usb_thread = [], None, None
        self.mode, self.playing, self.status = 'CSV', False, ''
        self.pos = self.cursor = 0
        self.last_rx = self.drawn = 0
        self.dirty = True
        self._syncing_slider = False
        head = tk.Frame(root,bg=BG)
        head.pack(fill='x',padx=23,pady=(19,12))
        self.label(head,'◉  FOC Scope',17,MINT,True).pack(side='left')
        self.label(head,'  /  USB-C   ·   R015',11,DIM).pack(side='left')
        self.show_duty=tk.BooleanVar(value=False)
        tk.Checkbutton(head,text='Duty',variable=self.show_duty,command=self.redraw,
                       bg=BG,fg=DIM,activebackground=BG,selectcolor=BG,activeforeground=WHITE,
                       font=(FONT,10)).pack(side='left',padx=12)
        self.top_buttons=[]
        for title,cmd in [('Xuất CSV',self.save),('Mở CSV',self.open_csv),
                          ('Log SWD',self.swd),('MA732 Fast',self.usb)]:
            button=self.button(head,title,cmd)
            button.pack(side='right',padx=4)
            self.top_buttons.append(button)
            if title=='MA732 Fast':
                self.usb_button=button
            elif title=='Xuất CSV':
                self.save_button=button
        bar=tk.Frame(root,bg=BG)
        bar.pack(fill='x',padx=24,pady=(0,13))
        self.source=self.label(bar,'',10,BLUE,True)
        self.source.pack(side='left')
        self.notice=self.label(bar,'',10,DIM)
        self.notice.pack(side='right')
        self.build_bench()
        cards=tk.Frame(root,bg=BG)
        cards.pack(fill='x',padx=19)
        self.cards=[]
        for i,(name,color) in enumerate(zip(['Tốc độ · RPM','Góc · °','Id · mA','Iq · mA','Bus · V','Duty · %'],
                                            [MINT,WHITE,BLUE,GOLD,WHITE,MINT])):
            cards.columnconfigure(i,weight=1,uniform='a')
            box=tk.Frame(cards,bg=PANEL)
            box.grid(row=0,column=i,sticky='ew',padx=5)
            self.label(box,name,10,DIM).pack(anchor='w',padx=13,pady=(10,1))
            v=self.label(box,'—',19,color,True)
            v.pack(anchor='w',padx=13,pady=(0,10))
            self.cards.append(v)
        self.chart=tk.Canvas(root,bg=PANEL,highlightthickness=0)
        self.chart.pack(fill='both',expand=True,padx=24,pady=(14,8))
        self.chart.bind('<Configure>',lambda e:self.redraw())
        self.chart.bind('<Motion>',self.hover)
        self.chart.bind('<Leave>',lambda e:self.seek(self.pos,False))
        self.chart.bind('<Button-1>',lambda e:self.hover(e,True))
        controls=tk.Frame(root,bg=BG)
        controls.pack(fill='x',padx=24,pady=(3,8))
        self.play=self.button(controls,'▶  Phát lại',self.toggle)
        self.play.pack(side='left')
        self.clock=self.label(controls,'',10,WHITE)
        self.clock.pack(side='right')
        self.slider=tk.Scale(controls,from_=0,to=1,showvalue=False,orient='horizontal',
                             bg=BG,troughcolor=GRID,activebackground=MINT,highlightthickness=0,
                             sliderrelief='flat',bd=0,width=9,sliderlength=14,command=self.slide)
        self.slider.pack(side='left',fill='x',expand=True,padx=15)
        self.footer=self.label(root,'',10,DIM)
        self.footer.pack(anchor='w',padx=24,pady=(0,15))
        initial=max((p for pattern in ('sweep500*.csv','hold300*.csv') for p in (BASE/'align').glob(pattern)),key=lambda p:p.stat().st_mtime_ns,default=BASE/'align/sweep500f.csv')
        if initial.exists():
            self.load(initial)
        else:
            self.swd()
        self.tick()

    @staticmethod
    def label(parent,text,size,color,bold=False):
        return tk.Label(parent,text=text,bg=parent['bg'],fg=color,font=(FONT,size,'bold' if bold else 'normal'))

    @staticmethod
    def button(parent,text,cmd):
        return tk.Button(parent,text=text,command=cmd,fg=WHITE,bg=GRID,activebackground=MINT,
                         activeforeground=BG,font=(FONT,10,'bold'),relief='flat',bd=0,
                         padx=15,pady=8,cursor='hand2',highlightthickness=0)

    def build_bench(self):
        self.session=None
        self.preview=None
        self.idle_connected=False
        self.starting=False
        self.closing=False
        self.root.bind('<Escape>',lambda _:self.stop_test())
        self.panel=tk.Frame(self.root,bg=PANEL)
        self.panel.pack(fill='x',padx=24,pady=(0,9))
        top=tk.Frame(self.panel,bg=PANEL)
        top.pack(fill='x',padx=11,pady=(9,3))
        self.mode_buttons=[]
        for i,title in enumerate(MODES,1):
            b=self.button(top,title,lambda m=i:self.select_mode(m))
            b.config(padx=10)
            b.pack(side='left',padx=2)
            self.mode_buttons.append(b)
        self.halt=self.button(top,'■  DỪNG   Esc',self.stop_test)
        self.halt.config(bg='#b83248',activebackground=RED)
        self.halt.pack(side='right',padx=3)
        self.start_btn=self.button(top,'▶  Chạy',self.start_test)
        self.start_btn.config(bg=MINT,fg=BG,disabledforeground=DIM)
        self.start_btn.pack(side='right',padx=4)
        self.prepare_btn=self.button(top,'Kết nối USB-C',self.prepare_test)
        self.prepare_btn.pack(side='right',padx=3)
        options=tk.Frame(self.panel,bg=PANEL)
        options.pack(fill='x',padx=10,pady=4)
        self.fields=[]
        self.wait_ack=False
        for caption,val in [('Góc °','0'),('Giữ (s)','10'),('°/s','30')]:
            title=self.label(options,caption,10,DIM)
            title.pack(side='left',padx=(5,4))
            if not self.fields:
                self.goal_label=title
            entry=tk.Entry(options,width=5,bg=BG,fg=WHITE,insertbackground=WHITE,disabledbackground=GRID,
                           disabledforeground=DIM,font=(FONT,11),justify='center',relief='flat')
            entry.insert(0,val)
            entry.pack(side='left',padx=(0,9),ipady=3)
            self.fields.append(entry)
            if len(self.fields)==1:
                self.send_btn=self.button(options,'Gửi lệnh ↵',self.send_goal)
                self.send_btn.config(state='disabled',padx=7,pady=4,activebackground=BLUE)
                self.send_btn.pack(side='left',padx=(0,7))
                entry.bind('<Return>',lambda _:self.send_goal())
        entry=self.fields[0]
        entry.bind('<KP_Enter>',lambda _:self.send_goal())
        self.hint=self.label(self.panel,'',9,GOLD)
        self.hint.pack(anchor='w',padx=13,pady=(0,7))
        self.select_mode(3)

    def select_mode(self,m):
        self.request_mode=m
        self.send_btn.config(state='normal' if m in (2,3) else 'disabled')
        if self.idle_connected:
            self.source.config(text='USB-C   /   '+MODES[m-1])
            self.redraw()
        for i,b in enumerate(self.mode_buttons,1):
            b.config(bg=BLUE if i==m else GRID,fg=BG if i==m else WHITE)
        e=self.fields[0]
        e.config(state='normal')
        e.delete(0,'end')
        e.insert(0,['0','10','30'][m-1])
        self.goal_label.config(text=['Mốc (°)','Góc ±90°','RPM 1–300'][m-1])
        self.fields[2].config(state='normal' if m==2 else 'disabled')
        if m==1:
            e.config(state='disabled')
        self.hint.config(text=['Ghim tại góc trước căn. Trục có thể giật khi căn. Không dùng để treo tải.',
                               'Enter để gửi góc tương đối, 20–60°/s. Tới đích ±1° trong 100 ms rồi ghim.',
                               'Enter để chạy hoặc đổi RPM · 0 để dừng · 25 RPM/s'][m-1]
                         +'   •   Giữ 2–10 s')

    def send_goal(self):
        if (self.request_mode==3 and self.session and not self.idle_connected and
                str(self.fields[0]['state'])=='normal'):
            try:
                if int(self.fields[0].get())==0:
                    self.stop_test()
                    return
            except ValueError:
                pass
        if str(self.send_btn['state'])!='normal' or self.wait_ack:
            return
        if self.request_mode in (2,3) and (not self.session or self.idle_connected):
            self.start_test()
            return
        if not self.session:
            return
        try:
            goal=int(self.fields[0].get())
            if self.request_mode==3 and goal==0:
                self.stop_test()
                return
            validate((self.request_mode,goal,*self.cfg[2:]))
        except ValueError:
            self.hint.config(text='Nhập số nguyên từ −90 đến 90° hoặc 1–300 RPM theo chế độ.')
            return
        self.wait_ack=True
        self.send_btn.config(state='disabled')
        self.session.updates.put_nowait(goal)
        self.hint.config(text=f'Đã gửi {goal}, chờ STM32 xác nhận…')

    def run_button(self,enabled):
        self.start_btn.config(state='normal' if enabled else 'disabled',
                              bg=MINT if enabled else GRID,
                              text='▶  Chạy' if enabled else 'Đang xử lý…')

    def lock_bench(self,locked):
        self.send_btn.config(state='disabled')
        self.wait_ack=False
        state='disabled' if locked else 'normal'
        for widget in self.top_buttons+self.mode_buttons+self.fields+[self.prepare_btn,self.play]:
            widget.config(state=state)
        if self.request_mode!=2:
            self.fields[2].config(state='disabled')
        if self.request_mode==1:
            self.fields[0].config(state='disabled')
        if not locked and self.request_mode in (2,3):
            self.send_btn.config(state='normal')
        self.run_button(not locked)

    def prepare_test(self):
        if self.session:
            if self.idle_connected:
                self.stop_test()
            return
        self.reset('BENCH','USB-C   /   '+MODES[self.request_mode-1])
        self.preview=None
        self.session=Session()
        self.lock_bench(True)
        self.hint.config(text='Đang tìm FOC v2 Servo24 qua USB-C…')
        self.status='Đang kết nối…'
        self.session.thread.start()

    def start_test(self):
        if self.session and not self.idle_connected:
            return
        try:
            dps=int(self.fields[2].get()) if self.request_mode==2 else 30
            self.cfg=(self.request_mode,int(self.fields[0].get()),int(self.fields[1].get()),0,dps)
            if self.request_mode==3 and self.cfg[1]==0:
                self.hint.config(text='0 RPM · Đang dừng')
                return
            validate(self.cfg)
        except ValueError as exc:
            self.hint.config(text=str(exc) if 'invalid literal' not in str(exc) else 'Nhập số nguyên.')
            return
        if not self.session:
            self.prepare_test()
        self.starting=True
        self.idle_connected=False
        self.preview=None
        self.lock_bench(True)
        self.status='Kiểm tra bo trước khi căn rotor…'
        self.hint.config(text='Tránh xa trục. DỪNG hoặc Esc để ngắt. Mỗi phiên tối đa 90 s.')
        self.session.start_request.put_nowait(self.cfg)
        self.redraw()

    def stop_test(self):
        if self.session:
            self.idle_connected=False
            self.preview=None
            self.session.cancel.set()
            self.lock_bench(True)
            self.status='Đã yêu cầu dừng, chờ xác nhận…'
            self.redraw()

    def poll_test(self,now):
        s=self.session
        s.ui_time=now
        while not s.events.empty():
            event,value=s.events.get()
            if event=='ready' and not self.starting and not s.cancel.is_set():
                self.idle_connected=True
                self.status='●  Đã kết nối USB-C    /    PWM tắt'
                self.preview=(None,value,0,0)
                for w in self.mode_buttons+self.fields:
                    w.config(state='normal')
                if self.request_mode==1:
                    self.fields[0].config(state='disabled')
                if self.request_mode!=2:
                    self.fields[2].config(state='disabled')
                self.prepare_btn.config(text='Ngắt USB-C',state='normal')
                for w in self.top_buttons:
                    if w is not self.save_button:
                        w.config(state='normal')
                self.run_button(True)
                if self.request_mode in (2,3):
                    self.send_btn.config(state='normal')
                self.hint.config(text='Nhập RPM rồi nhấn Enter để chạy. 0 hoặc Esc để dừng.' if self.request_mode==3 else 'Nhập góc rồi nhấn Enter.' if self.request_mode==2 else 'Bấm Chạy để ghim.')
            elif event=='preview' and self.idle_connected:
                self.preview=value
            elif event=='accepted' and not s.cancel.is_set():
                self.cfg=(self.request_mode,value,*self.cfg[2:])
                self.wait_ack=False
                self.send_btn.config(state='normal')
                unit='RPM' if self.request_mode==3 else '°'
                self.hint.config(text=f'STM32 đã nhận {value} {unit}   •   Gửi tiếp bằng Enter   •   Phiên tối đa 90 s')
            elif event=='rows':
                stage,samples=value
                self.start_btn.config(text='Đang chạy' if stage>=2 else 'Đang căn')
                self.rows.extend(samples)
                if not s.cancel.is_set():
                    if stage>=2 and self.request_mode!=1 and self.fields[0]['state']=='disabled':
                        self.fields[0].config(state='normal')
                        self.send_btn.config(state='normal')
                        self.hint.config(text='Đổi góc hoặc RPM rồi nhấn Enter để gửi lệnh mới. Mỗi phiên tối đa 90 s.')
                    self.status=('Căn rotor' if stage<2 else 'Đang ghim' if stage==3 and self.request_mode!=3 else
                                 'Đi đến góc' if self.request_mode!=3 else 'Giữ tốc độ' if
                                 stage==3 else 'Đổi tốc độ')
                    self.status+=f'   •   {self.rows[-1][0]/1000:.2f} s   •   Iq đặt {self.rows[-1][14]} mA'
            elif event in ('end','error'):
                self.status=value
                self.lock_bench(True)
            elif event=='closed':
                self.session=None
                self.starting=False
                self.idle_connected=False
                self.preview=None
                self.prepare_btn.config(text='Kết nối USB-C')
                self.lock_bench(False)
                if not self.rows:
                    self.hint.config(text=self.status.split('  ·  ')[0]+'   •   '+('Nhập RPM rồi nhấn Enter để thử lại.' if self.request_mode==3 else 'Bấm Chạy để thử lại.'))
                if self.rows:
                    self.cfg=(self.request_mode,int(self.rows[-1][17]),*self.cfg[2:])
                    self.mode='CSV'
                    self.source.config(text='BẢN GHI   /   '+MODES[self.request_mode-1])
                    self.slider.config(state='normal')
                    self.seek(len(self.rows)-1)
                    try:
                        folder=BASE/'runs'
                        folder.mkdir(exist_ok=True)
                        path=folder/time.strftime('servo_%Y%m%d_%H%M%S.csv')
                        self.write_csv(path)
                        path.with_suffix('.txt').write_text(self.status+'\n',encoding='utf-8')
                        summary=''
                        if self.status.startswith('OK'):
                            hold=[r for r in self.rows if r[0]>self.rows[-1][0]-1000*self.cfg[2] and r[2 if self.request_mode==3 else 12] is not None] or [self.rows[-1]]
                            rms=math.sqrt(sum(r[10]**2 for r in hold)/len(hold))
                            signal=(2 if hold[0][2] is not None else 8) if self.request_mode==3 else 12
                            unit='RPM' if self.request_mode==3 else '°'
                            error=sum(abs(r[signal]-self.cfg[1]) for r in hold)/len(hold)
                            summary=f'   •   Sai số TB tuyệt đối {error:.2f} {unit}   •   Iq RMS {rms:.1f} mA'
                        elif self.rows[-1][0]<1060 or (self.request_mode!=3 and self.rows[-1][13] is None):
                            summary='   •   Dừng khi căn, chưa vào vòng '+('tốc độ' if self.request_mode==3 else 'vị trí')
                        self.hint.config(text=f'Đã lưu runs/{path.name}'+summary)
                    except OSError as exc:
                        self.hint.config(text='Chưa lưu được CSV: '+str(exc))
                if self.closing:
                    self.root.destroy()
                    return
            self.redraw()

    def write_csv(self,path):
        with open(path,'w',encoding='utf-8',newline='') as f:
            writer=csv.writer(f)
            writer.writerow(FIELDS+EXTRA if len(self.rows[0])>12 else FIELDS)
            writer.writerows(self.rows)

    def detach_idle(self):
        if not self.session or not self.idle_connected:
            return
        old=self.session
        self.session=None
        self.idle_connected=False
        self.preview=None
        self.prepare_btn.config(text='Kết nối USB-C')
        old.cancel.set()
        old.thread.join(1.0)
        self.lock_bench(False)

    def close(self):
        if self.session:
            self.closing=True
            self.stop_test()
            return
        if self.stop:
            self.stop.set()
            if self.usb_thread and self.usb_thread.is_alive():
                self.usb_thread.join(.2)
        self.root.destroy()

    def reset(self,mode,title):
        if self.stop:
            self.stop.set()
            if self.usb_thread and self.usb_thread.is_alive():
                self.usb_thread.join(.2)
        self.stop=self.usb_thread=None
        self.rows=[]
        self.mode,self.status,self.playing=mode,'',False
        self.pos=self.cursor=self.last_rx=0
        self.source.config(text=title)
        self.usb_button.config(text='Ngắt USB' if mode=='USB' else 'MA732 Fast')
        self.play.config(text='▶  Phát lại' if mode=='CSV' else 'Ⅱ  Giữ hình')
        self.slider.config(state='normal' if mode=='CSV' else 'disabled')
        self.redraw()

    def load(self,path):
        try:
            rows=read_csv(path)
            status=saved_report(path,rows)
        except (OSError,ValueError,csv.Error,struct.error,IndexError) as e:
            messagebox.showerror('FOC Scope',str(e))
            return
        self.detach_idle()
        self.reset('CSV','BẢN GHI    /    '+path.name)
        self.rows,self.status=rows,status
        self.seek(len(rows)-1,False)

    def open_csv(self):
        path=filedialog.askopenfilename(initialdir=BASE/'runs' if (BASE/'runs').is_dir() else BASE/'align',filetypes=[('CSV','*.csv')])
        if path:
            self.load(Path(path))

    def save(self):
        if not self.rows:
            return
        path=filedialog.asksaveasfilename(defaultextension='.csv',initialfile=time.strftime('FOC_%Y%m%d_%H%M%S.csv'))
        if path:
            try:
                self.write_csv(path)
            except OSError as e:
                messagebox.showerror('CSV',str(e))

    def usb(self):
        if self.mode=='USB' and self.stop and not self.stop.is_set():
            self.stop.set()
            if self.usb_thread and self.usb_thread.is_alive():
                self.usb_thread.join(.2)
            self.usb_button.config(text='MA732 Fast')
            self.status='Đã ngắt USB-C'
            self.last_rx=0
            self.redraw()
            return
        self.detach_idle()
        self.reset('USB','USB-C    /    MA732')
        self.stop,self.inbox=threading.Event(),queue.SimpleQueue()
        self.status='Chờ encoder…'
        self.usb_thread=threading.Thread(target=usb_reader,args=(self.stop,self.inbox),daemon=True)
        self.usb_thread.start()

    def swd(self):
        self.detach_idle()
        self.reset('SWD','ST-LINK    /    FOC 24 V')
        self.status='Chờ phiên OpenOCD có monitor500.tcl…'
        self.offset=0
        self.header=''
        self.done=False

    def poll_swd(self):
        if not LIVE.exists():
            return
        with LIVE.open() as f:
            header=f.readline()
            if not header.endswith('\n') or not header.startswith('CENTER500 '):
                return
            if header!=self.header:
                self.swd()
                self.header=header
                self.target=int(header.split()[2]) if len(header.split())==3 else 500
                self.offset=f.tell()
            f.seek(self.offset)
            while True:
                line=f.readline()
                if not line.endswith('\n'):
                    break
                key,*args=line.split()
                nums=[int(x,0) for x in args]
                if key=='STATE':
                    self.status=report_text(nums)
                    self.done=nums[0] in (4,5)
                elif key=='DATA':
                    if nums[0]!=len(self.rows):
                        raise ValueError('Thiếu mẫu ST-LINK')
                    for j in range(1,len(nums),4):
                        self.rows.append(swd_row(self.rows,nums[j:j+4],self.target))
                self.offset=f.tell()
                self.last_rx=time.monotonic()-max(0,time.time()-LIVE.stat().st_mtime)
                self.redraw()

    def redraw(self):
        self.dirty=True

    def seek(self,index,stop=True):
        if stop:
            self.playing=False
            self.play.config(text='▶  Phát lại')
        self.pos=max(0,min(index,len(self.rows)-1))
        self.cursor=self.pos
        self.redraw()

    def slide(self,value):
        if not self._syncing_slider and self.mode=='CSV' and int(value)!=self.pos:
            self.seek(int(value))

    def hover(self,event,click=False):
        if self.mode!='CSV' or not self.rows or self.playing:
            return
        span=self.chart.winfo_width()-94
        if span<=0:
            return
        if len(self.rows)==1:
            i=0
        else:
            t0,t1=self.rows[0][0],self.rows[-1][0]
            frac=min(1.0,max(0.0,(event.x-68)/span))
            target=t0+frac*(t1-t0)
            i=bisect.bisect_left(self.rows,target,key=lambda r:r[0])
            if i>=len(self.rows):
                i=len(self.rows)-1
            elif i>0 and target-self.rows[i-1][0]<self.rows[i][0]-target:
                i-=1
        if click:
            self.seek(i)
        else:
            self.cursor=i
            self.redraw()

    def toggle(self):
        if not self.rows:
            return
        if self.mode!='CSV':
            self.playing=not self.playing
            self.play.config(text='▶  Tiếp tục' if self.playing else 'Ⅱ  Giữ hình')
        elif self.playing:
            self.seek(self.pos)
        else:
            if self.pos==len(self.rows)-1:
                self.seek(0)
            self.playing=True
            self.epoch=time.monotonic()-self.rows[self.pos][0]/1000
            self.play.config(text='Ⅱ  Tạm dừng')
        self.redraw()

    def tick(self):
        now=time.monotonic()
        if self.session:
            self.poll_test(now)
            if self.closing and not self.session:
                return
        if self.mode=='USB' and self.stop and not self.stop.is_set():
            while not self.inbox.empty():
                row,self.status=self.inbox.get()
                self.redraw()
                if row is None:
                    self.usb_button.config(text='MA732 Fast')
                    self.stop.set()
                    self.last_rx=0
                    break
                self.rows.append(row)
                self.last_rx=now
            if len(self.rows)>360000 and not self.playing:
                self.rows=self.rows[-359000:]
        if self.mode=='SWD':
            try:
                self.poll_swd()
            except (OSError,ValueError,IndexError,struct.error) as e:
                self.status=str(e)
                self.last_rx=0
                self.redraw()
        if self.mode!='CSV':
            if self.last_rx and now-self.last_rx>1 and not (self.mode=='SWD' and self.done):
                self.status='Mất luồng dữ liệu   •   Mẫu cuối'
                self.last_rx=0
                self.redraw()
            if not self.playing and self.rows:
                self.pos=self.cursor=len(self.rows)-1
        elif self.playing:
            while self.pos+1<len(self.rows) and self.rows[self.pos+1][0]<=(now-self.epoch)*1000:
                self.seek(self.pos+1,False)
            if self.pos==len(self.rows)-1:
                self.seek(self.pos)
        if self.dirty and now-self.drawn>.049:
            self.drawn=now
            self.dirty=False
            self.draw()
        self.root.after(20,self.tick)

    def draw(self):
        c=self.chart
        c.delete('all')
        w,h=c.winfo_width(),c.winfo_height()
        if w<100 or h<100:
            return
        label=self.status
        if self.session and self.session.rx_hz is not None:
            label=f'USB-C  {self.session.rx_hz:.1f} Hz    /    '+label
        if self.mode=='SWD' and self.done:
            label='Bản ghi   /   '+label
        if self.mode!='CSV' and self.playing:
            label='Đang giữ hình   /   '+label
        self.notice.config(text=label,fg=notice_color(self.status))
        text=lambda x,y,s,col=DIM,anchor='w',bold=False:c.create_text(x,y,text=s,fill=col,anchor=anchor,font=(FONT,10,'bold' if bold else 'normal'))
        if not self.rows:
            for v in self.cards:
                v.config(text='—')
            self.footer.config(text='')
            self.clock.config(text='')
            if self.idle_connected and self.preview:
                angle,mv,state,err=self.preview
                if angle is not None:
                    self.cards[1].config(text=f'{angle*360/65536:.2f}')
                self.cards[4].config(text=f'{mv/1000:.2f}' if state==0 else f'≈ {mv/1000:.2f}')
                self.cards[5].config(text='0.00')
                text(w/2,h*.32,'ĐÃ KẾT NỐI   /   SERVO24',MINT,'center',True)
                text(w/2,h*.43,'Nhập RPM rồi nhấn Enter để chạy' if self.request_mode==3 else 'Nhập góc rồi nhấn Enter' if self.request_mode==2 else 'Bấm Chạy để ghim',WHITE,'center',True)
                text(w/2,h*.54,'Sau khi căn, đổi RPM hoặc góc bằng Enter. Dừng bằng Esc.',DIM,'center')
                text(w/2,h*.64,'PWM đang tắt. Biểu đồ dòng sẽ hiện khi chạy.',DIM,'center')
                self.footer.config(text='Không tự chạy. Điện áp hiển thị là lần đo gần nhất. CHECK sẽ đo lại trước khi chạy.')
            else:
                text(w/2,h/2,self.status,WHITE,'center')
            return
        r=self.rows[self.cursor]
        speed_card=r[2] if r[2] is not None else r[8]
        for label,num in zip(self.cards,[speed_card,r[4]*360/65536,r[9],r[10],None if r[5] is None else r[5]/1000,
                                         None if r[7] is None else r[7]/84]):
            label.config(text='—' if num is None else f'{num:.2f}')
        self.clock.config(text=f'{r[0]/1000:.2f}  /  {self.rows[-1][0]/1000:.2f} s')
        self._syncing_slider=True
        try:
            self.slider.config(to=max(0,len(self.rows)-1))
            self.slider.set(self.pos)
        finally:
            self._syncing_slider=False
        motor=r[5] is not None
        first=0 if self.mode=='CSV' else max(0,self.pos-(1000 if self.mode=='USB' else 400))
        last=len(self.rows) if self.mode=='CSV' else self.pos+1
        data=self.rows[first:last]
        t0=data[0][0]
        duration=max(1,data[-1][0]-t0)
        x=lambda a:68+(w-94)*(a-t0)/duration
        speed=[(2,'Đo 100 ms',MINT,1),(1,'Đặt',GOLD,1)]
        plots=[('Tốc độ   /   RPM',speed)]
        if motor:
            bench=len(r)>12
            if bench and r[16]!=3:
                plots[0]=('Vị trí   /   °',[(12,'Đo',MINT,1),(13,'Đặt',GOLD,1)])
            plots.append(('Dòng d   /   mA',[(9,'Id',BLUE,1),(11,'Tổng',DIM,1)]))
            qlines=[(10,'Iq',GOLD,1)]
            if bench:
                qlines.append((14,'Iq đặt',MINT,1))
            plots.append(('Dòng q   /   mA',qlines))
            if self.show_duty.get():
                plots.append(('Điều chế   /   %',[(7,'Duty',MINT,1/84)]))
        else:
            plots.append(('Góc   /   °',[(4,'MA732',BLUE,360/65536)]))
            speed[1]=(8,'Đo 40 ms',GOLD,1)
        size=(h-31)/len(plots)
        skip=max(1,len(data)//max(1,2*w))
        sampled=data[::skip]
        if sampled[-1] is not data[-1]:
            sampled=sampled+[data[-1]]
        for i,(title,lines) in enumerate(plots):
            top=40+size*i
            bottom=(i+1)*size-8
            text(21,top-20,title,WHITE,'w',True)
            values=[a[k]*scale for k,_,_,scale in lines for a in data if a[k] is not None]
            bound=max([10]+[abs(v) for v in values])
            step=5 if bound<=25 else 20 if bound<=120 else 50
            hi=math.ceil(bound/step)*step
            mn=min(values,default=0)
            if (i==1 and motor) or i==2 or mn<-hi*.05:
                lo=-hi
            elif mn<0:
                sub=1 if hi<=25 else 5 if hi<=120 else 10
                lo=-math.ceil(-mn/sub)*sub
            else:
                lo=0
            if i==3:
                lo,hi=0,100
            if i==1 and not motor:
                lo,hi=0,360
            y=lambda val:bottom-(bottom-top)*(val-lo)/(hi-lo)
            for j in range(3):
                v=lo+(hi-lo)*j/2
                if abs(v)<1e-9:
                    v=0.0
                c.create_line(68,y(v),w-26,y(v),fill=GRID)
                text(56,y(v),f'{v:.0f}',DIM,'e')
            for j in range(6):
                t=t0+duration*j/5
                c.create_line(x(t),top,x(t),bottom,fill=GRID)
                if i==len(plots)-1:
                    text(x(t),bottom+19,f'{t/1000:.1f}s',DIM,'center')
            rx=w-26
            for k,name,color,scale in reversed(lines):
                val='—' if r[k] is None else f'{r[k]*scale:.1f}'
                item=text(rx,top-20,f'●  {name}   {val}',color,'e')
                bb=c.bbox(item)
                if bb:
                    rx=bb[0]-18
            for k,name,color,scale in lines:
                seg=[]
                for a in sampled:
                    if a[k] is None:
                        if len(seg)>=4:
                            c.create_line(*seg,fill=color,width=1 if k==1 else 2,dash=(6,4) if k in (1,13,14) else None)
                        seg=[]
                    else:
                        seg.extend((x(a[0]),y(a[k]*scale)))
                if len(seg)>=4:
                    c.create_line(*seg,fill=color,width=1 if k==1 else 2,dash=(6,4) if k in (1,13,14) else None)
            cx=x(r[0])
            c.create_line(cx,top,cx,bottom,fill=WHITE,dash=(3,4))
            for k,_,color,scale in lines:
                if r[k] is not None:
                    cy=y(r[k]*scale)
                    c.create_oval(cx-4,cy-4,cx+4,cy+4,fill=color,outline=PANEL)
        speeds=[a[2] for a in data if a[2] is not None]
        peak=max(speeds,key=abs) if speeds else 0
        extra=f'Đỉnh dòng đến mốc chọn  {r[6]:.0f} mA' if motor else 'USB-C chỉ gửi góc encoder   •   RPM tính từ góc'
        if len(r)>12:
            extra+='   /   '+(f'Iq giới hạn {r[15]:.0f} mA' if r[15]>0 else 'Không giới hạn Iq')
            if r[13] is not None:
                extra+=f'   /   Sai số {r[13]-r[12]:+.2f}°'
        self.footer.config(text=f'{len(self.rows):,} mẫu    /    Đỉnh 100 ms trên đồ thị  {peak:.2f} RPM    /    {extra}')

if __name__=='__main__':
    root=tk.Tk()
    app=Scope(root)
    app.prepare_test()
    root.mainloop()
