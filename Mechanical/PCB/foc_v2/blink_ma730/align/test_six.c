#include <assert.h>
#include "six_step.h"
int main(void) {
    unsigned seen=0;
    for(unsigned i=0;i<SECTORS;i++){
        unsigned s=pair[i][0], r=pair[i][1], j=(i+1)%SECTORS;
        assert(s<3 && r<3 && s!=r);
        assert((s==pair[j][0]) != (r==pair[j][1]));
        unsigned mask=1u<<(3*s+r);
        assert(!(seen&mask));
        seen|=mask;
    }
    assert(resolved(90,-100,10));
    assert(!resolved(10,-10,0) && !resolved(-80,-80,0));
    assert(!resolved(100,-60,60) && !resolved(150,-80,0));
    assert(!resolved(-80,80,0));
    assert(bus_ok(12520) && !bus_ok(36000));
}
