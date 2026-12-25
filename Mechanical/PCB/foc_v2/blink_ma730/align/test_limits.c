#include "limits.h"
#include <assert.h>
int main(void) {
    assert(!bus_ok(bus_mv(2792))); // 36 V
    assert(!bus_ok(bus_mv(0)) && !bus_ok(bus_mv(4095)));
    assert(bus_ok(bus_mv(931))); // 12 V
    assert(current_ma(75)>=750 && current_ma(-75)<=-750);
    assert(setpoint(0)==0 && setpoint(2000)==350 && setpoint(8000)==0);
    assert(current_ma(2047)>20000 && current_ma(-2048)<-20000);
    assert(phase_fault(120,0,-70)==0 && phase_fault(110,-10,40)==0);
    assert(phase_fault(350,-175,-175)==0);
    assert(phase_fault(-110,55,55)==1);
    assert(phase_fault(0,110,-110)==2);
    assert(phase_fault(0,-110,110)==4);
    assert(phase_fault(201,0,0)==8);
    unsigned d=0;
    for(unsigned i=0;i<STEPS;i++){
        d=regulate(d,0,setpoint(i));
        assert(d<=MAX_CCR);
        if (i==3000) assert(d==MAX_CCR);
    }
    assert(regulate(0,500,350)==0 && regulate(100,500,350)<100);
}
