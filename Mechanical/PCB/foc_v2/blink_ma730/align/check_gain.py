"""Estimate relative scales for the ADC1 paired scan, not absolute shunt gains."""
import csv
from pathlib import Path
import numpy as np

def groups(name):
    with Path(__file__).with_name(name+'.csv').open() as f:
        x=np.array([[float(r[k]) for k in ('ia_ma','ib_ma','ic_ma')] for r in csv.DictReader(f)])
    return x[:len(x)//20*20].reshape(-1,20,3).mean(1)

def fit(x):
    # Impose a mean scale of one. Fit nuisance offset per run, discard it.
    a,b,c=x.T
    u,v,_=np.linalg.lstsq(np.column_stack((a-c,b-c,np.ones(len(c)))),-3*c,rcond=None)[0]
    return np.array([u,v,3-u-v])

if __name__=='__main__':
    train=['mid24','slow24','repeat24']
    gains=np.mean([fit(groups(f)) for f in train],axis=0)
    print('Relative gains',gains)
    for f in train+['late24','bench24_472']:
        x=groups(f)
        rms=lambda y:np.sqrt(np.mean(y**2))
        print(f,'RMS sum mA',rms(x.sum(1)),rms(x@gains))
