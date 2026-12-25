#!/usr/bin/env python3
"""MA730 live monitor for foc_v2. Only opens the board's CDC interface."""
import csv
import math
import re
import time
import tkinter as tk
from collections import deque
from tkinter import filedialog, messagebox, ttk

import serial
from serial.tools import list_ports

BG, PANEL, INK, DIM = '#101720', '#192431', '#eff6fb', '#9db1c6'
TEAL, GOLD, GRID = '#42e0bf', '#ffbd69', '#314253'
PRODUCT = 'FOC v2 MA730'


def ports():
    return sorted(p.device for p in list_ports.comports()
                  if (p.vid, p.pid, p.product) == (0x0483, 0x5740, PRODUCT))


def parse(line):
    if not re.fullmatch(rb'MA730,\d{1,10},\d{1,5},\d{1,10},\d{1,10}\r?', line):
        return None
    ms, frame, count, errors = map(int, line.split(b',')[1:])
    if frame > 65535 or max(ms, count, errors) > 0xffffffff:
        return None
    return ms, frame, count, errors


class Monitor:
    sensor = 'MA730'
    poll_ms = 10

    def devices(self):
        return ports()

    def read_serial(self):
        return self.port.read(4096)

    def __init__(self, root):
        self.root = root
        root.title(self.sensor + '  •  FOC v2')
        root.geometry('960x540')
        root.minsize(800, 490)
        root.configure(bg=BG)
        root.protocol('WM_DELETE_WINDOW', self.close)
        self.port = self.file = self.last = None
        self.history = deque(maxlen=1200)
        self.buffer = b''
        self.next_scan = self.next_draw = self.last_time = 0
        self.active = True

        def label(parent, text, size=11, color=INK, bold=False):
            return tk.Label(parent, text=text, bg=parent['bg'], fg=color,
                            font=('DejaVu Sans', size, 'bold' if bold else 'normal'))

        def row():
            frame = tk.Frame(root, bg=BG)
            frame.pack(fill='x', padx=24, pady=(18, 0))
            return frame

        def button(parent, text, command):
            b = tk.Button(parent, text=text, command=command, bg=TEAL, fg=BG,
                          font=('DejaVu Sans', 10, 'bold'), relief='flat',
                          padx=14, pady=6, cursor='hand2')
            b.pack(side='right', padx=(12, 0))
            return b

        bar = row()
        label(bar, self.sensor, 20, TEAL, True).pack(side='left')
        label(bar, '  /  FOC v2     USB-C', 12, DIM).pack(side='left')
        self.record = button(bar, 'Ghi CSV', self.toggle_file)
        self.connect = button(bar, 'Ngắt', self.toggle_port)
        self.choice = ttk.Combobox(bar, state='readonly', width=18, values=['Tự động'])
        self.choice.current(0)
        self.choice.pack(side='right')
        self.choice.bind('<<ComboboxSelected>>', lambda _: self.disconnect())
        self.status = label(row(), 'Đang tìm thiết bị…', 11, GOLD)
        self.status.pack(side='left')

        bottom = tk.Frame(root, bg=BG)
        bottom.pack(side='bottom', fill='x', padx=24, pady=(0, 20))
        self.values = []
        for title in ('RAW 14 BIT', 'KHUNG SPI', 'SỐ MẪU', 'LỖI SPI', 'TỐC ĐỘ USB'):
            cell = tk.Frame(bottom, bg=BG)
            cell.pack(side='left', fill='x', expand=True)
            label(cell, title, 9, DIM, True).pack(anchor='w')
            val = label(cell, '—', 15, INK, True)
            val.pack(anchor='w')
            self.values.append(val)
        self.canvas = tk.Canvas(root, bg=PANEL, highlightthickness=0)
        self.canvas.pack(fill='both', expand=True, padx=24, pady=18)
        self.tick()

    def disconnect(self):
        if self.port:
            self.port.close()
        self.port = self.last = None
        self.history.clear()
        self.buffer = b''
        self.next_scan = 0

    def toggle_port(self):
        self.active = not self.active
        self.disconnect()
        self.connect.config(text='Ngắt' if self.active else 'Kết nối')
        self.status.config(text='Đã ngắt', fg=DIM)

    def scan(self):
        choices = self.devices()
        self.choice['values'] = ['Tự động'] + choices
        wanted = self.choice.get()
        if wanted == 'Tự động':
            if len(choices) != 1:
                msg = 'Chọn cổng '+self.sensor if choices else 'Chờ '+self.sensor+'  •  Cắm cáp dữ liệu vào J7 và cấp nguồn cho bo'
                self.status.config(text=msg, fg=GOLD)
                return
            wanted = choices[0]
        if wanted not in choices:
            self.status.config(text='Chờ kết nối lại ' + wanted, fg=GOLD)
            return
        self.port = serial.Serial(wanted, 115200, timeout=0, exclusive=True)
        self.status.config(text=wanted + '  •  Chờ dữ liệu…', fg=GOLD)

    def toggle_file(self):
        if self.file:
            file, self.file = self.file, None
            try:
                file.close()
            except OSError as exc:
                messagebox.showerror('CSV', str(exc))
            self.record.config(text='Ghi CSV', bg=TEAL)
            return
        path = filedialog.asksaveasfilename(defaultextension='.csv',
                                            initialfile=time.strftime(self.sensor+'_%Y%m%d_%H%M%S.csv'))
        if path:
            try:
                self.file = open(path, 'w', newline='', encoding='utf-8')
                self.writer = csv.writer(self.file)
                self.writer.writerow(['host_s', 'device_ms', 'frame', 'raw14', 'degrees', 'samples', 'spi_errors'])
                self.record.config(text='Dừng ghi', bg=GOLD)
            except OSError as exc:
                if self.file:
                    self.toggle_file()
                messagebox.showerror('CSV', str(exc))

    def ingest(self, data, now):
        lines = (self.buffer + data).split(b'\n')
        self.buffer = lines.pop()
        if len(self.buffer) > 64:
            self.buffer = b''
        for line in lines:
            item = parse(line)
            if item is None:
                continue
            ms, frame, count, errors = item
            if self.last and (ms < self.last[0] or now - self.last_time > 1):
                self.history.clear()
            self.last, self.last_time = item, now
            angle = frame * 360 / 65536
            self.history.append((ms, angle, count))
            while self.history[0][0] < ms - 10000:
                self.history.popleft()
            if self.file:
                try:
                    self.writer.writerow([f'{time.time():.3f}', ms, frame, frame >> 2,
                                          f'{angle:.5f}', count, errors])
                except OSError as exc:
                    self.toggle_file()
                    messagebox.showerror('CSV', str(exc))
        if self.file and lines:
            try:
                self.file.flush()
            except OSError as exc:
                self.toggle_file()
                messagebox.showerror('CSV', str(exc))

    def tick(self):
        now = time.monotonic()
        try:
            if self.active and now >= self.next_scan:
                self.next_scan = now + 1
                if not self.port:
                    self.scan()
                else:
                    self.choice['values'] = ['Tự động'] + self.devices()
            if self.port:
                data = self.read_serial()
                if data:
                    self.ingest(data, now)
        except (serial.SerialException, OSError) as exc:
            self.disconnect()
            self.next_scan = now + 1
            self.status.config(text=str(exc)[:90], fg=GOLD)
        if now >= self.next_draw:
            self.draw(now)
            self.next_draw = now + 0.05
        self.root.after(self.poll_ms, self.tick)

    def draw(self, now):
        c = self.canvas
        c.delete('all')
        w, h = c.winfo_width(), c.winfo_height()
        if w < 200:
            return
        angle = None
        values = ['—'] * 5
        if self.last and now - self.last_time < 1:
            ms, frame, count, errors = self.last
            span = ms - self.history[0][0]
            rate = (len(self.history) - 1) * 1000 / span if span else 0
            stalled = span >= 500 and self.history[0][2] == count
            if not stalled and count:
                angle = frame * 360 / 65536
            msg = 'Đang đọc' if angle is not None else 'Chưa có mẫu SPI mới'
            self.status.config(text=f'{self.port.port}   •   {msg}   •   {ms / 1000:.1f} s',
                               fg=TEAL if angle is not None else GOLD)
            values = [frame >> 2, f'0x{frame:04X}', count, errors, f'{rate:.0f} Hz']
        elif self.last:
            self.status.config(text='Mất luồng dữ liệu USB', fg=GOLD)
        for i, (label, value) in enumerate(zip(self.values, values)):
            label.config(text=value, fg=GOLD if i == 3 and value not in (0, '—') else INK)

        def text(x, y, s, size=10, color=DIM, anchor='center'):
            c.create_text(x, y, text=s, font=('DejaVu Sans', size), fill=color, anchor=anchor)

        cx, cy, r = w * .19, h / 2, min(w * .135, h * .34)
        c.create_oval(cx-r, cy-r, cx+r, cy+r, outline=GRID, width=7)
        for a in range(0, 360, 15):
            dx, dy = math.sin(math.radians(a)), -math.cos(math.radians(a))
            c.create_line(cx+dx*(r-10), cy+dy*(r-10), cx+dx*(r-5), cy+dy*(r-5), fill=DIM)
            if a % 90 == 0:
                text(cx+dx*(r+21), cy+dy*(r+21), f'{a}°')
        if angle is not None:
            c.create_arc(cx-r, cy-r, cx+r, cy+r, start=90, extent=-angle,
                         style='arc', outline=TEAL, width=7)
            x = cx + r * math.sin(math.radians(angle))
            y = cy - r * math.cos(math.radians(angle))
            c.create_oval(x-6, y-6, x+6, y+6, fill=TEAL, outline=PANEL)
        text(cx, cy-6, '—' if angle is None else f'{angle:.2f}°', 23, INK)
        text(cx, cy+25, 'GÓC CƠ', 9)
        left, right, top, base = int(w*.425), w-32, 52, h-42
        text(left, 23, 'Góc trong 10 giây gần nhất', 11, INK, 'w')
        for a in range(0, 361, 90):
            y = base - a / 360 * (base-top)
            c.create_line(left, y, right, y, fill=GRID)
            text(left-10, y, f'{a}°', anchor='e')
        for sec in range(-10, 1, 2):
            x = right + sec / 10 * (right-left)
            text(x, base+20, f'{sec} s')
        if angle is None:
            return
        points, prev = [], None
        for t, a, n in self.history:
            if prev and (abs(a-prev[1]) > 180 or t-prev[0] > 100 or n == prev[2]):
                if len(points) >= 4:
                    c.create_line(*points, fill=TEAL, width=2)
                points = []
            points.extend((right+(t-ms)/10000*(right-left), base-a/360*(base-top)))
            prev = t, a, n
        if len(points) >= 4:
            c.create_line(*points, fill=TEAL, width=2)

    def close(self):
        self.disconnect()
        if self.file:
            self.toggle_file()
        self.root.destroy()


if __name__ == '__main__':
    window = tk.Tk()
    Monitor(window)
    window.mainloop()
