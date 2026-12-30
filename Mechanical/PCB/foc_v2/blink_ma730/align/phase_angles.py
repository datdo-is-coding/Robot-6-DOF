"""Decode the dqab RAM trace and group measured channels by Park angle."""
from pathlib import Path
import struct,sys,csv
import numpy as np

def decode(name):
    base=Path(__file__).resolve().parent
    prefix=base.parent/'build'/name
    base_offset=prefix.with_suffix('.bin').stat().st_size-108 if name.startswith('center') else 0xc8ac
    cycles=struct.unpack_from('<I',prefix.with_suffix('.bin').read_bytes(),base_offset+9*4)[0]
    rows=list(struct.iter_unpack('<H3h3Hh',prefix.with_suffix('.raw').read_bytes()))
    end=cycles//20
    with (base/(name+'.csv')).open('w') as f:
        w=csv.writer(f,lineterminator='\n')
        w.writerow('ms theta_deg ia_ma ib_ma ic_ma ccr_a ccr_b ccr_c sum_ma'.split())
        for i in range(max(0,end-len(rows)),end):
            a,*values=rows[i%len(rows)]
            w.writerow([i,round(a*360/65536,3),*values])

def analyze(name):
    data=np.loadtxt(Path(__file__).with_name(name+'.csv'),delimiter=',',skiprows=1,ndmin=2)
    data=data[data[:,0]>=1061]

    sectors=[data[(data[:,1]>=i)&(data[:,1]<i+30)] for i in range(0,360,30)]
    for i,group in enumerate(sectors):
        if not len(group):
            continue
        opposite=sectors[(i+6)%12]
        # Even component is a diagnostic only. Speed and load may differ.
        even=['']*3
        if len(opposite):
            even=np.round((group[:,2:5].mean(0)+opposite[:,2:5].mean(0))/2,2)
        yield [name,i*30,len(group),*np.round(group[:,2:5].mean(0),2),
               round(group[:,-1].mean(),2),*even]

if __name__=='__main__':
    out=csv.writer(sys.stdout,lineterminator='\n')
    out.writerow('run sector_start_deg samples ia_ma ib_ma ic_ma sum_ma even_a_ma even_b_ma even_c_ma'.split())
    for name in sys.argv[1:]:
        if name.endswith('.raw'):
            name=Path(name).stem
            decode(name)
        out.writerows(analyze(name))
