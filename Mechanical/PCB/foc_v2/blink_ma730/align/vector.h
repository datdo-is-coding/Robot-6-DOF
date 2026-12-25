#pragma once
#include "limits.h"
// Active vectors in electrical order. Each bit selects PWM instead of low.
#ifdef C_10K
enum { SECTOR_TICKS=200, RISE=40, HOLD_END=168, WINDOW=64, VECTOR_TICKS=6*SECTOR_TICKS };
#elif defined(C_RESPONSE)
// Reach 9% within 4 ms so that the first window captures the electrical
// response before significant rotor motion. Two complete windows per step.
enum { SECTOR_TICKS=300, RISE=80, HOLD_END=208, WINDOW=64, VECTOR_TICKS=6*SECTOR_TICKS };
#else
enum { SECTOR_TICKS=1200, RISE=480, HOLD_END=864, WINDOW=64, VECTOR_TICKS=6*SECTOR_TICKS };
#endif
_Static_assert(RISE%8==0 && (HOLD_END-RISE)%WINDOW==0 && SECTOR_TICKS%20==0,
               "Complete current windows and angle samples");
#ifdef C_LEAD
static const unsigned char vectors[6]={4,5,1,3,2,6};
#elif defined(PAIRED)
static const unsigned char vectors[6]={2,6,4,5,1,3};
#else
static const unsigned char vectors[6]={1,3,2,6,4,5};
#endif
#ifdef TWO_LEGS
static const unsigned char bridge[6][2]={{1,0},{1,2},{0,2},{0,1},{2,1},{2,0}};
static inline unsigned legs(unsigned k)
{
    return (1u<<bridge[k][0]) | (1u<<bridge[k][1]);
}
#endif
static inline unsigned vector_duty(unsigned k)
{
    if (k>=VECTOR_TICKS) return 0;
    unsigned n=k%SECTOR_TICKS;
    if (n<RISE) return n*MAX_CCR/RISE;
    if (n<HOLD_END) return MAX_CCR;
    return (SECTOR_TICKS-1-n)*MAX_CCR/(SECTOR_TICKS-HOLD_END);
}
static inline unsigned vector_fault(unsigned mask,const int *ma)
{
    unsigned result=magnitude(ma[0]+ma[1]+ma[2])>200 ? 8u:0u;
    for (unsigned i=0;i<3;i++)
        if ((mask&(1u<<i)) ? ma[i]<-100 : ma[i]>100) result|=1u<<i;
    return result;
}
static inline int balanced(unsigned mask,const int *sum)
{
    int src=0,sink=0;
    for (unsigned i=0;i<3;i++) {
        if (mask&(1u<<i)) src+=sum[i]; else sink+=sum[i];
    }
    return src>=60*WINDOW && sink<=-60*WINDOW && magnitude(src+sink)<=40*WINDOW;
}
