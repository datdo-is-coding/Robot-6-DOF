#include "ramp200.h"
volatile struct {
    unsigned count,steps,elapsed,warning_sum,warning_sign;
    int travel,anchor;
    struct { uint16_t angle,mv,steps,peak,ccr; } log[END_RAMP/LOG_STRIDE];
} ramp;
static unsigned ramp_drive(unsigned start)
{
    extern void sample_angle(void);
    struct schedule sched={0};
    unsigned beat=heartbeat,seen=ms,prev=report.before,duty=0;
    int total=0, sum=0;
    if(!beat) return LINK_LOST;
    for(unsigned k=0;k<END_RAMP;k++) {
        unsigned mask=vectors[sched.steps%6],high=0,begin=DWT->CYCCNT;
        while(TIM1->CNT<SAMPLE_TICK) {
            unsigned t0=TIM1->CNT,a=(GPIOA->IDR>>8)&7,b=GPIOB->IDR,t1=TIM1->CNT;
            if(!(b&NF)) return DRIVER;
            if(a&~mask) return PWM_LEVEL;
            if(duty>=MAX_CCR && t0>duty*4/10 && t1<duty*7/10 && t1>=t0) {
                if(a!=mask || ((b>>13)&7)!=(7u^mask)) return PWM_LEVEL;
                high|=a;
            }
            if(DWT->CYCCNT-begin>8400) return DEADLINE;
        }
        if(abort_test) return STOP;
        if(duty>=MAX_CCR && high!=mask) return PWM_WINDOW;
        if(ms-start>END_RAMP/20+100 || TIM1->CNT>4200) return DEADLINE;
        if(!(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=0xe000) return DRIVER;
        if(!read_pair()) return ADC_TIMEOUT;
        int ma[3];
        for(unsigned i=0;i<3;i++) {
            for(unsigned j=0;j<2;j++){
                unsigned v=magnitude(pair_ma(2*pair_raw[i][j],pair_base[i]));
                if(v>report.peak_ma)report.peak_ma=v;
                if(v>=350) return CURRENT;
            }
            ma[i]=pair_ma(pair_raw[i][0]+pair_raw[i][1],pair_base[i]);
            last_current.ma[i]=ma[i];
        }
        last_current.cycle=k;
        last_current.ccr=duty;
        last_current.sum_ma=ma[0]+ma[1]+ma[2];
        if(vector_fault(mask,ma)) ramp.warning_sign++;
        sum+=last_current.sum_ma;
        if((k&63)==63){if(magnitude(sum)>40*64)ramp.warning_sum++; sum=0;}
        // Stagger Vbus and SPI work while retaining both checks at 1 kHz.
#ifdef OPEN_CAP20
        if(k%20==10){
            unsigned rc=bus_check();
            if(rc)return rc;
        }
#endif
        if(k%20==0) {
#ifndef OPEN_CAP20
            unsigned rc=bus_check();
            if(rc)return rc;
#endif
            sample_angle();
            if(spi_errors)return SENSOR;
            unsigned angle=ma730_frame;
            int d=angle_delta(prev,angle);
            if(magnitude(d)>546) return TRAVEL; // >3 mechanical degrees/ms
            total+=d; prev=angle;
            report.angle=angle;
            // Keep angle, bus and tracking checks at 1 kHz independent of log decimation.
            if(k%LOG_STRIDE==0) {
                unsigned n=k/LOG_STRIDE;
                ramp.log[n].angle=angle; ramp.log[n].mv=report.mv;
                ramp.log[n].steps=sched.steps; ramp.log[n].peak=report.peak_ma;
                ramp.log[n].ccr=duty;
                ramp.count=n+1;
            }
            ramp.steps=sched.steps; ramp.travel=total; ramp.elapsed=ms-start;
            unsigned b=heartbeat;
            if(b!=beat){seen=ms;beat=b;}
            if(ms-seen>=LINK_TIMEOUT_MS)return LINK_LOST;
            if(sched.steps<6) {
                if(total < -2731 || total>8192) return TRAVEL;
            } else {
                if(sched.steps==6 && !ramp.anchor){
                    if(!travel_ok(report.before,angle))return TRAVEL;
                    ramp.anchor=total;
                }
                if(!tracking_ok(total,ramp.anchor,sched.steps))return TRAVEL;
            }
        }
        advance_step(&sched,k);
        unsigned next=vectors[sched.steps%6];
        duty=ramp_ccr(k+1);
        if(duty>RAMP_CAP) return STOP;
        TIM1->CCR1=(next&1)?duty:0;
        TIM1->CCR2=(next&2)?duty:0;
        TIM1->CCR3=(next&4)?duty:0;
        if(duty>report.duty_max)report.duty_max=duty;
        report.cycles=k+1;
        IWDG->KR=0xaaaa;
        if(TIM1->CNT>=PWM_PERIOD-400 || DWT->CYCCNT-begin>=PWM_PERIOD) return DEADLINE;
        TIM1->SR=0;
        while(!(TIM1->SR&TIM_SR_UIF)) {
            if(!(GPIOB->IDR&NF))return DRIVER;
            if(DWT->CYCCNT-begin>2*PWM_PERIOD)return DEADLINE;
        }
    }
    return OK;
}
