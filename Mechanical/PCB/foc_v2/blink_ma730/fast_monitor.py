#!/usr/bin/env python3
"""High-speed USB monitor. Display decimation never feeds back into acquisition."""
import time
import tkinter as tk
from collections import deque
from tkinter import filedialog, messagebox

import numpy as np

import capture
from monitor import Monitor, GOLD, TEAL, DIM, BG


class FastMonitor(Monitor):
    sensor = 'MA732'
    poll_ms = 2

    def __init__(self, root):
        self.raw_file = None
        self.reset_stream()
        super().__init__(root)
        self.record.config(text='CSV 100 Hz')
        self.raw_button = tk.Button(self.record.master, text='Ghi RAW', command=self.toggle_raw,
                                    font=('DejaVu Sans', 10, 'bold'), bg=TEAL, fg=BG,
                                    relief='flat', padx=14, pady=6, cursor='hand2')
        self.raw_button.pack(side='right', padx=(12, 0))
        self.rate_label = self.values[-1]
        self.rate_label.master.winfo_children()[0].config(text='USB · kS/s')

    def reset_stream(self):
        self.decoder = capture.Decoder()
        self.total = self.elapsed = self.next_point = 0
        self.rate_log = deque()
        self.rate = self.noise = 0
        self.last_stats = 0

    def disconnect(self):
        super().disconnect()
        self.reset_stream()
        if self.raw_file:
            self.toggle_raw()

    def devices(self):
        return capture.ports()

    def read_serial(self):
        data = bytearray()
        for _ in range(32):
            b = self.port.read(65536)
            if not b:
                break
            data.extend(b)
        return bytes(data)

    def toggle_file(self):
        super().toggle_file()
        if not self.file:
            self.record.config(text='CSV 100 Hz')

    def toggle_raw(self):
        if self.raw_file:
            handle, self.raw_file = self.raw_file, None
            self.raw_button.config(text='Ghi RAW', bg=TEAL)
            try:
                handle.close()
            except OSError as exc:
                messagebox.showerror('RAW', str(exc))
            return
        path = filedialog.asksaveasfilename(defaultextension='.m732',
                                            initialfile=time.strftime('MA732_%Y%m%d_%H%M%S.m732'))
        if path:
            try:
                self.raw_file = open(path, 'wb')
                self.raw_button.config(text='Dừng RAW', bg=GOLD)
            except OSError as exc:
                messagebox.showerror('RAW', str(exc))

    def ingest(self, data, now):
        if self.raw_file:
            try:
                self.raw_file.write(data)
            except OSError as exc:
                self.toggle_raw()
                messagebox.showerror('RAW', str(exc))
        output = bytearray()
        prev_gaps = self.decoder.gaps
        for seq, lost, ticks, fw, field, mismatch, errors, raw in self.decoder.feed(data):
            self.fw, self.mismatch = fw, mismatch
            self.total += len(raw)
            gap = self.decoder.gaps - prev_gaps
            prev_gaps = self.decoder.gaps
            self.elapsed += gap*ticks
            if gap:
                self.next_point = max(self.next_point, self.elapsed)
                self.history.clear()
            # Sample a single point every 10 ms for CSV and the 10 s plot.
            end = self.elapsed + ticks*len(raw)
            while self.next_point < end:
                i = (self.next_point - self.elapsed)//ticks
                output.extend(f'MA730,{self.next_point//84000},{raw[i]},{(seq+i+1)&0xffffffff},{errors}\n'.encode())
                self.next_point += 840000
            self.elapsed = end
            if now - self.last_stats > .2:
                self.last_stats = now
                # Modular difference about first sample avoids a false jump at 360 degrees.
                self.noise = (raw - raw[0]).view(np.int16).std()*360/65536
        if output:
            super().ingest(bytes(output), now)
        self.rate_log.append((now, self.total))
        while len(self.rate_log) > 2 and self.rate_log[1][0] < now-2:
            self.rate_log.popleft()
        t, n = self.rate_log[0]
        if now-t > .5:
            self.rate = (self.total-n)/(now-t)/1000

    def draw(self, now):
        super().draw(now)
        if self.last and now - self.last_time < 1:
            gaps = self.decoder.gaps
            warning = self.mismatch or gaps or self.decoder.bad or self.last[-1]
            self.rate_label.config(text=f'{self.rate:.1f}' if self.rate else '…')
            self.status.config(text=f'{self.port.port}   •   SPI 21 MHz   •   FW {self.fw}   •   '
                               f'Mất {gaps:,} mẫu   •   σ khối {self.noise:.3f}°'
                               + (f'   •   SPI {self.last[-1]} / cấu hình {self.mismatch} / gói {self.decoder.bad}' if warning else ''),
                               fg=GOLD if warning else TEAL)

    def close(self):
        if self.raw_file:
            self.toggle_raw()
        super().close()


if __name__ == '__main__':
    window = tk.Tk()
    FastMonitor(window)
    window.mainloop()
