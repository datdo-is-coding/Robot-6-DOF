#include <assert.h>
#include "vector.h"
#include "paired.h"
#ifdef LOAD_CHECK
#include "load_check.h"
#endif
int main(void){
#ifdef RUN24
    assert(travel_ok(16486,13811) && travel_ok(1100,62000));
    assert(!travel_ok(500,500) && !travel_ok(60000,64000) && !travel_ok(21000,9000));
    assert(RUN_BLOCKS*VECTOR_TICKS==518400);
#endif
    for(unsigned k=0;k<VECTOR_TICKS;k++){
        unsigned s=k/SECTOR_TICKS, m=vectors[s],d=vector_duty(k);
        assert(m>0 && m<7 && d<=MAX_CCR);
        unsigned change=m^vectors[(s+1)%SECTORS];
        assert(change && !(change&(change-1)));
        if(k%SECTOR_TICKS==0) assert(!d && (!k||!vector_duty(k-1)));
        int a[3],sum[3], count=__builtin_popcount(m);
        for(unsigned i=0;i<3;i++){
            a[i]=(m&(1u<<i)) ? 120/count : -120/(3-count);
            sum[i]=WINDOW*a[i];
        }
        assert(!vector_fault(m,a) && balanced(m,sum));
        assert(vector_fault(m^7,a) && !balanced(m^7,sum));
    }
#ifdef TWO_LEGS
    unsigned seen=0;
    for(unsigned i=0;i<6;i++){
        unsigned a=bridge[i][0],b=bridge[i][1],j=(i+1)%6;
        assert(a<3 && b<3 && a!=b && __builtin_popcount(legs(i))==2);
        assert((a==bridge[j][0])!=(b==bridge[j][1]));
        assert(!(seen&(1u<<(a*3+b))));
        seen|=1u<<(a*3+b);
    }
#endif
#ifdef C_RESPONSE
    assert(vectors[0]==4);
#ifdef BENCH24_45
    assert(MAX_CCR*1000==45*8400);
#ifdef OPEN24
    assert(VECTOR_TICKS==21600 && SECTORS==18 && HOLD_END-RISE==1024);
    for(unsigned s=0;s<SECTORS;s++) assert(vectors[s]==vectors[s%6]);
#elif defined(BENCH24_REPEAT)
    assert(VECTOR_TICKS==5400 && SECTORS==18);
#elif defined(BENCH24_SLOW)
    assert(VECTOR_TICKS==7200);
#else
    assert(VECTOR_TICKS==1800);
#endif
    assert(!bus_ok(22999) && bus_ok(23000) && bus_ok(25000) && !bus_ok(25001));
    assert(load_floor(24408,12)==36 && load_floor(24408,45)==55);
#elif defined(C_10K)
    assert(MAX_CCR*100==9*16800);
#else
    assert(MAX_CCR==756);
#endif
    for(unsigned s=0;s<SECTORS;s++){
        unsigned full=0;
        for(unsigned j=0;j<SECTOR_TICKS;j++)
            full+=vector_duty(s*SECTOR_TICKS+j)==MAX_CCR;
        assert(full==HOLD_END-RISE);
    }
#endif
#ifdef LOAD_CHECK
#ifndef BENCH24_45
    assert(load_floor(12520,12)==36);
    assert(load_floor(12520,45)==55);
#endif
    assert(!load_proven(0,-60*64,36));
    assert(!load_proven(60*64,0,36));
    assert(!load_proven(60*64,-35*64,36));
    assert(!load_proven(110*64,-69*64,36));
    assert(!load_proven(53*64,-42*64,55));
    assert(load_proven(53*64,-42*64,36));
#endif
    assert(pair_ma(3980,3980*64)==0);
#ifdef SHUNT_R015
    assert(pair_ma(3980,3980*64+32)==0);
    for(int sign=-1;sign<=1;sign+=2){
        assert(pair_ma(3980+sign*20,3980*64)==sign*13);
        assert(pair_ma(3980+sign*520,3980*64)==sign*349);
        assert(pair_ma(3980+sign*522,3980*64)==sign*351);
    }
#else
    assert(pair_ma(3980,3980*64+32)==-3);
    assert(pair_ma(3980+20,3980*64)==101);
    assert(pair_ma(3980-20,3980*64)==-101);
#endif
    assert(balanced(2,(int[]){-70*WINDOW,100*WINDOW,-70*WINDOW}));
    assert(!balanced(2,(int[]){-70*WINDOW-1,100*WINDOW,-70*WINDOW}));
    assert(!balanced(2,(int[]){-92*WINDOW,104*WINDOW,-84*WINDOW}));
    assert(!vector_duty(VECTOR_TICKS));
    assert(!balanced(1,(int[]){0,-480,0}));
    assert(!balanced(1,(int[]){100*WINDOW,-175*WINDOW,0}));
}
