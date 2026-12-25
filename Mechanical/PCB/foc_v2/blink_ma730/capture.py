"""Binary CDC blocks from the timer-triggered SPI3 reader."""
import struct
import time
import serial
from serial.tools import list_ports
import numpy as np

HEADER = struct.Struct('<4sIIH4BH')
SIZE = 1020
BLOCK = 500
PRODUCT = 'FOC v2 MA732 Fast'


def ports():
    return sorted(p.device for p in list_ports.comports()
                  if (p.vid, p.pid, p.product) == (0x0483, 0x5740, PRODUCT))


class Decoder:
    def __init__(self):
        self.buffer = b''
        self.expected = None
        self.gaps = self.bad = 0

    def feed(self, data):
        buf = self.buffer + data
        pos = 0
        while len(buf)-pos >= SIZE:
            start = buf.find(b'M732', pos)
            if start < 0:
                pos = len(buf)-3
                break
            pos = start
            if len(buf)-pos < SIZE:
                break
            _, seq, lost, ticks, fw, field, mismatch, errors, check = HEADER.unpack_from(buf, pos)
            if check not in (0xa55a, 0xa55b) or not 112 <= ticks <= 8400:
                self.bad += 1
                pos += 1
                continue
            if self.expected is not None:
                self.gaps += (seq-self.expected) & 0xffffffff
            if check == 0xa55b:
                raw = np.empty(999, dtype=np.uint16)
                raw[0] = struct.unpack_from('<H', buf, pos+20)[0]
                raw[1:] = np.frombuffer(buf, 'i1', 998, pos+22)
                np.cumsum(raw, dtype=np.uint16, out=raw)
            else:
                raw = np.frombuffer(buf, '<u2', BLOCK, pos+HEADER.size)
            self.expected = (seq+len(raw)) & 0xffffffff
            yield seq, lost, ticks, fw, field, mismatch, errors, raw
            pos += SIZE
        self.buffer = buf[pos:]


def benchmark(seconds):
    device, = ports()
    decoder = Decoder()
    with serial.Serial(device, 115200, timeout=.05, exclusive=True) as port:
        start = time.monotonic()
        n = 0
        initial = 0
        frames = []
        while time.monotonic()-start < seconds:
            data = port.read(16320)
            if not n:
                initial = len(data)//SIZE
            for seq, lost, ticks, fw, field, mismatch, errors, raw in decoder.feed(data):
                if not n:
                    first = lost
                    t0 = time.monotonic()
                n += 1
                frames.append(raw)
        if not n:
            raise RuntimeError('No data')
        duration = time.monotonic()-t0
        total = sum(map(len,frames))
        rate = (total - sum(map(len,frames[:initial])))/duration
        values = np.concatenate(frames).astype(float)*360/65536
        delta = (np.diff(values)+180)%360-180
        print(f'{device} target={84e6/ticks:.1f} received={rate:.1f} samples={values.size} gaps={decoder.gaps} dropped={lost-first} bad={decoder.bad} FW={fw} field={field:#x} mismatch={mismatch} spi={errors} mean={values.mean():.5f} std={values.std():.5f} peak_step={abs(delta).max():.5f}',flush=True)


if __name__ == '__main__':
    import sys
    benchmark(float(sys.argv[1]) if len(sys.argv)>1 else 5)
