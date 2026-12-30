#include <assert.h>
#include "rotor.h"
int main(void)
{
    assert(electrical(1,65535)==28 && electrical(0,1)==65522);
    assert(direction_ok(780) && !direction_ok(-780) && !direction_ok(0));
    unsigned out[3];
    modulate(0,378,0,out);
    assert(out[0]>320 && !out[1] && !out[2]);
    modulate(0,0,504,out);
    assert(out[1]>=502 && out[2]==0 && out[0]>=250);
    for(unsigned a=0;a<65536;a++){
#ifdef SWEEP_500
        assert(rotor_correction(a)==rotor_correction(a+32768));
        assert(magnitude(rotor_correction(a))<=2054);
        assert(magnitude(rotor_correction(a)-rotor_correction(a+1))<=2);
        assert(rotor_correction(0)==1988 && rotor_correction(8192)==510);
#endif
        modulate(a,0,RAMP_CAP,out);
        for(unsigned i=0;i<3;i++) assert(out[i]<=RAMP_CAP);
        assert(!out[0] || !out[1] || !out[2]);
        int ma[3],id,iq;
        for(int i=0;i<3;i++)ma[i]=-sine_q14(a-i*21845u)*120/16384;
        park_ma(a,ma,&id,&iq);
        assert(magnitude(id)<=3 && magnitude(iq-120)<=3);
    }
    struct regulator p={0};
    for(int i=0;i<2000;i++)assert(voltage_pi(&p,500,504)<=504);
    assert(p.output==504);
    for(int i=0;i<20;i++)voltage_pi(&p,-500,504);
    assert(!p.output && !p.acc);
    assert(rpm10_ref(0)==100 && rpm10_ref(500+95000/ACCEL_RPM_S)==1050 && rpm10_ref(RUN_MS-1000)==TARGET_RPM*10);
}
