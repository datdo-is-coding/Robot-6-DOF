from pathlib import Path
import tempfile

import numpy as np

from capture import Decoder, HEADER
from export_raw import export


def packet(seq, tag):
    return HEADER.pack(b'M732', seq, 0, 112, 119, 67, 0, 0, tag)


def test_capture():
    d = Decoder()
    a = packet(0xfffffffe, 0xa55b) + b'\xff\xff' + bytes([1, 255, 128, 127]) + bytes(994)
    b = packet(997, 0xa55a) + np.arange(500, dtype='<u2').tobytes()
    assert not list(d.feed(b'junk'+a[:12]))
    frames = list(d.feed(a[12:]+b))
    assert d.gaps == 0 and len(frames) == 2
    assert frames[0][-1][:5].tolist() == [65535, 0, 65535, 65407, 65534]
    assert frames[1][-1].tolist() == list(range(500))
    list(d.feed(packet(1500, 0xa55a)+bytes(1000)))
    assert d.gaps == 3
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/'test.m732'
        path.write_bytes(b'partial'+a+b+b[:90])
        data = np.load(export(path))
        assert len(data) == 1499 and data['seq'][2] == 0 and data['frame'][-1] == 499


if __name__ == '__main__':
    test_capture()
