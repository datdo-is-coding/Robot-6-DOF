#include <assert.h>
#include "ramp200.h"
int main(void)
{
    assert(ramp_ccr(0)==0 && ramp_ccr(80)==378 && ramp_ccr(CAPTURE)==378);
#ifdef SLOW_RPM
    assert(speed_mrpm(CAPTURE+20000)==15000 && ramp_ccr(CAPTURE+60000)==504);
#else
    assert(speed_mrpm(CAPTURE+100000)==105000 && ramp_ccr(CAPTURE+21053)==462);
#endif
#ifdef OPEN_CAP20
    assert(ramp_ccr(CAPTURE+80000)==584 && ramp_ccr(CAPTURE+400000)==1680);
#endif
    assert(ramp_ccr(CAPTURE+ACCEL)==RAMP_CAP && ramp_ccr(END_RAMP)==0);
    struct schedule s={0};
    unsigned last=0,prev=0,hold_steps=0;
    for(unsigned k=0;k<END_RAMP;k++){
        unsigned rpm=speed_mrpm(k);
        assert(rpm>=prev && rpm<=200000 && rpm>=10000);
        assert(ramp_ccr(k)<=RAMP_CAP && (!k || ramp_ccr(k)>=ramp_ccr(k-1)));
        if(k>=80)assert(ramp_ccr(k)>=378 && ramp_ccr(k)-ramp_ccr(k-1)<=5);
        prev=rpm;
        unsigned before=s.steps;
        advance_step(&s,k);
        assert(s.phase<PHASE_UNIT);
        if(before!=s.steps){
            assert(__builtin_popcount(vectors[before%6]^vectors[s.steps%6])==1);
            if(k>CAPTURE+ACCEL+80) assert(k-last==71 || k-last==72);
            last=k;
            if(k>=CAPTURE+ACCEL)hold_steps++;
        }
        if(k+1==CAPTURE)assert(s.steps==7 && !s.phase);
    }
#ifdef SLOW_RPM
    assert(hold_steps==280 && s.steps==5872);
#else
    assert(hold_steps==280 && s.steps==1756);
#endif
    assert(angle_delta(10,65530)==16 && angle_delta(65530,10)==-16);
    assert(tracking_ok(4681,0,12) && !tracking_ok(0,0,12));
    assert(!tracking_ok(9362,0,12) && !tracking_ok(-4681,0,12));
}
