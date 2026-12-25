"""Convert .m732 recordings to a structured NumPy array without decimation."""
import sys
from pathlib import Path

import numpy as np

from capture import Decoder


def export(source):
    decoder = Decoder()
    count = 0
    target = source.with_suffix('.npy')
    if target == source:
        raise ValueError('Expected .m732 input')
    # Two passes allow NumPy to allocate an output of the exact size.
    with source.open('rb') as stream:
        for buf in iter(lambda: stream.read(1024*1024), b''):
            for *_, raw in decoder.feed(buf):
                count += len(raw)
        if not count:
            raise ValueError('No complete MA732 packets')
        stream.seek(0)
        decoder = Decoder()
        with target.open('xb') as out:
            dtype = np.dtype([('seq','<u4'), ('frame','<u2')])
            np.lib.format.write_array_header_1_0(out, dict(descr=dtype.descr, fortran_order=False, shape=(count,)))
            batch = np.empty(999, dtype=dtype)
            index = np.arange(999, dtype=np.uint32)
            for buf in iter(lambda: stream.read(1024*1024), b''):
                for seq, lost, ticks, fw, field, mismatch, errors, raw in decoder.feed(buf):
                    n = len(raw)
                    batch['seq'][:n] = index[:n] + np.uint32(seq)
                    batch['frame'][:n] = raw
                    out.write(batch[:n].tobytes())
    print(f'{target} samples={count} gaps={decoder.gaps} bad={decoder.bad} rate={84000000/ticks:g}')
    return target


if __name__ == '__main__':
    export(Path(sys.argv[1]))
