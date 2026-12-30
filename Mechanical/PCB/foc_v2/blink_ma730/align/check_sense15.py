"""Inspect the six static vectors of sense15. Use the matching RAM dumps."""
import csv
import sys
from pathlib import Path
from struct import unpack_from
from statistics import mean
from phase_angles import decode

def check(name):
    root=Path(__file__).resolve().parent
    data=(root.parent/'build'/(name+'.bin')).read_bytes()
    report=unpack_from('<27I',data,len(data)-108 if name.startswith("center") else 0xc8ac)
    print('state, fault, bus mV:',report[:3], 'peak mA, cycles, max CCR:',report[8:11])
    decode(name)
    with (root/(name+'.csv')).open() as f:
        rows=list(csv.DictReader(f))
    if rows:
        print('worst 1ms sum mA',max((int(r['sum_ma']) for r in rows),key=abs))
    period={9600:80,15600:130,36000:300}.get(report[9],300 if name.startswith("center") else 80)
    ok=report[:2]==(4,0) and report[9]==period*120 and report[8]<350 and report[10]<=378
    for i,label in enumerate(('A+','A-','B+','B-','C+','C-')):
        end=(i+1)*period-30
        window=rows[end-25:end]
        if len(window)!=25:
            print(label,'incomplete')
            ok=False
            continue
        vals=[mean(int(r[k]) for r in window) for k in ('ia_ma','ib_ma','ic_ma','sum_ma')]
        sign=1 if i%2==0 else -1
        polarity=all(x*sign*(1 if j==i//2 else -1)>0 for j,x in enumerate(vals[:3]))
        print(label,*(round(x,2) for x in vals),'sign',polarity)
        ok &= polarity and abs(vals[3])<=40
    return ok

if __name__=='__main__':
    sys.exit(0 if check(sys.argv[1]) else 1)
