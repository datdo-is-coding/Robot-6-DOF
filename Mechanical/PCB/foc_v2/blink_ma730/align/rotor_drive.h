#include "rotor.h"
#ifdef CURRENT_DQ
#include "current_feedback.h"
#ifdef SERVO24
#include "servo.h"
volatile struct bench_request bench_input;
volatile unsigned goal_word,goal_ack;
static struct bench_request bench;
#endif
#ifdef TWO_SHUNT_AB
// Rolling history in spare image SRAM. Index by completed millisecond.
struct phase_record {
    uint16_t theta;
    int16_t ma[3];
    uint16_t pwm[3];
    int16_t sum;
};
_Static_assert(sizeof(struct phase_record)==16,"trace layout");
volatile struct phase_record phase_log[2048] __attribute__((section(".trace")));
#endif
volatile struct {
    struct check_axis axis[2];
    unsigned active_ms;
    int ref,vd,vq,feedback_sum,worst_sum;
} dq_diag;
#endif
volatile struct {
    unsigned count,first,zero,elapsed,bad_sum,stage;
    int travel,speed10,shift;
    struct {
        uint16_t angle,mv,amplitude,peak;
        int16_t speed10,id,iq,sum;
#ifdef SERVO24
        int16_t ref10,iq_ref;
        int32_t position;
        int16_t trajectory,goal;
    } log[SERVO_ROWS];
#elif defined(HOLD_24)
    } log[2012]; // Same SWD layout as center500.
#else
    } log[(TOTAL_MS+LOG_MS-1)/LOG_MS];
#endif
} rotor;

static unsigned rotor_drive(unsigned start)
{
    extern void sample_angle(void);
    unsigned beat=heartbeat,seen=ms,prev=report.before,ccr[3]={0},theta=0;
    int total=0,history[40]={0},window=0,speed=0;
    int id=0,iq=0,amp=0;
#ifndef SENSE_ONLY
    int align_sum=0,first=0;
#ifndef SERVO24
    int stale=0;
#endif
#ifdef SWEEP_500
    int correction_zero=0;
#ifdef HOLD_24
    int pos100[10]={0};
    _Static_assert(TOTAL_MS<=2012*LOG_MS,"SWD log capacity");
#endif
#endif
#endif
#ifdef CURRENT_DQ
    int rest_total[3]={0}, rest_origin=0;
    struct kcl_guard kcl={0};
    struct phase_filter filter={0};
    struct current_pi pi={0};
#else
    struct regulator pi={0};
#endif
    if(!beat)return LINK_LOST;
#ifdef SENSE_ONLY
    // Six stationary vectors in opposite pairs. No speed or torque loop.
#ifdef PI_CENTER
    enum { vector_ms=300 };
#else
    enum { vector_ms=80 };
#endif
    _Static_assert(6*vector_ms<=EXCITE_MS,"sense only");
    const unsigned duration=6*vector_ms;
#else
#ifdef SERVO24
    struct servo_state servo={0};
    int align_kick=0;
    pi.signed_q=bench.mode!=LOAD_SPEED;
    const unsigned duration=SESSION_MS;
    if(!request_ok(bench))return STOP;
#else
    const unsigned duration=TOTAL_MS;
#endif
#endif
    // Prepare GPIO masks with the preload write, before the valley.
    unsigned mask=0,max=0;
    for(unsigned k=0;k<duration*20u;k++){
        unsigned begin=DWT->CYCCNT,high=0;
#ifdef PI_CENTER
        // New high pulse from zero starts after DTG=100 at the valley.
        // Sample immediately. Defer all mask arithmetic until after the read.
        if(max>=378){
            unsigned timer;
            do {
                if(DWT->CYCCNT-begin>8400)return DEADLINE;
                timer=TIM1->CNT;
            }while(timer<107);
            unsigned a=GPIOA->IDR,b=GPIOB->IDR,end=TIM1->CNT;
            if(end>=max/2 || end<timer){report.held=end;return PWM_WINDOW;}
            if(!(b&NF))return DRIVER;
            for(unsigned j=0;j<3;j++)if(ccr[j]==max){
                if(!(a&(1u<<(8+j))) || (b&(1u<<(13+j))))return PWM_LEVEL;
                high|=1u<<j;
            }
        }
#endif
#ifdef SERVO_USB
        // Service the USB FIFO only after reading gate levels and before ADC.
        control_tick(k);
        if(TIM1->CNT>=SAMPLE_TICK || (TIM1->CR1&TIM_CR1_DIR))return DEADLINE;
#endif
        while(TIM1->CNT<SAMPLE_TICK){
#ifdef PI_CENTER
            if(!(GPIOB->IDR&NF))return DRIVER;
            if(((GPIOA->IDR>>8)&7)&~mask)return PWM_LEVEL;
#else
            unsigned t0=TIM1->CNT,a=(GPIOA->IDR>>8)&7,b=GPIOB->IDR,t1=TIM1->CNT;
            if(!(b&NF))return DRIVER;
            if(a&~mask)return PWM_LEVEL;
            if(max>=378 && t0>max*4/10 && t1<max*7/10 && t1>=t0){
                for(unsigned j=0;j<3;j++)if(ccr[j]==max){
                    if(!(a&(1u<<j)) || (b&(1u<<(13+j))))return PWM_LEVEL;
                    high|=1u<<j;
                }
            }
#endif
            if(DWT->CYCCNT-begin>8400)return DEADLINE;
        }
        if(abort_test)return STOP;
        if(max>=378 && !high)return PWM_WINDOW;
        if(ms-start>duration+100 || TIM1->CNT>4200)return DEADLINE;
        if(!(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=0xe000)return DRIVER;
        if(!read_pair())return ADC_TIMEOUT;
        int ma[3];
        for(unsigned i=0;i<3;i++){
            // Monotone conversion: check the largest absolute excursion
            // across every raw sample before any averaging or gain correction.
            {
                unsigned v=raw_peak_ma(pair_raw[i],PHASE_SAMPLES,pair_base[i]);
                if(v>report.peak_ma)report.peak_ma=v;
#ifndef SERVO24
                if(v>=350)return CURRENT;
#endif
#ifdef CURRENT_DQ
                unsigned corrected=scale_phase(i,v);
                if(corrected>report.peak_ma)report.peak_ma=corrected;
#ifndef SERVO24
                if(corrected>=350)return CURRENT;
#endif
#endif
            }
            ma[i]=pair_ma(pair_raw[i][0]+pair_raw[i][1],pair_base[i]);
#ifdef SYNC_FOUR
            ma[i]=rounded_mean(ma[i]+pair_ma(pair_raw[i][2]+pair_raw[i][3],pair_base[i]),2);
#endif
#ifdef CURRENT_DQ
            ma[i]=scale_phase(i,ma[i]);
#endif
            last_current.ma[i]=ma[i];
        }
        last_current.cycle=k; last_current.ccr=max;
        last_current.sum_ma=ma[0]+ma[1]+ma[2];
#ifdef CURRENT_DQ
        // Recheck each channel with zero line voltage at rest. Never
        // estimate an offset from the loaded current sum.
        if(k==REST_BEGIN)rest_origin=total;
        if(k>=REST_BEGIN && k<REST_BEGIN+REST_PAIRS){
            if(magnitude(total-rest_origin)>64)return TRAVEL;
#ifdef TWO_SHUNT_AB
            if(ccr[0]!=MAX_CCR || ccr[1]!=MAX_CCR || ccr[2]!=MAX_CCR)return STOP;
#else
            if(max || (GPIOA->IDR&0x700))return STOP;
#endif
            for(int j=0;j<3;j++)for(int z=0;z<PHASE_SAMPLES;z++)rest_total[j]+=pair_raw[j][z];
        }
        if(k+1==REST_BEGIN+REST_PAIRS){
            const int div=REST_PAIRS*PHASE_SAMPLES/128;
            for(int j=0;j<3;j++){
                int ref=(rest_total[j]+div/2)/div;
                if(magnitude(ref-pair_base[j])>3*128)return OFFSET;
                pair_base[j]=ref;
            }
        }
#ifdef SENSE_ONLY
        if(!push_sum(&kcl,last_current.sum_ma)){
#elif defined(SERVO24)
        (void)push_sum(&kcl,last_current.sum_ma);
        if(magnitude(kcl.sum)>64*250 && k>=ALIGN_MS*20){
#else
        if(!push_sum(&kcl,last_current.sum_ma) && k>=ALIGN_MS*20){
#endif
            dq_diag.feedback_sum=rounded_mean(kcl.sum,64);
            return SUM_ERROR;
        }
        if(push_phases(&filter,ma)){
#if defined(PI_CENTER) && !defined(SENSE_ONLY)
            unsigned feedback_angle=k/20>=ALIGN_MS?predict_angle(theta,speed,PARK_US):theta;
#else
            unsigned feedback_angle=theta;
#endif
#ifdef TWO_SHUNT_AB
            volatile struct phase_record *row=&phase_log[(k/20)%2048];
            row->theta=feedback_angle;
            for(int j=0;j<3;j++){
                row->ma[j]=filter.mean[j];
                row->pwm[j]=ccr[j];
            }
            row->sum=filter.sum;
#ifdef PI_CENTER
            int estimated=park_best_pair(feedback_angle,ccr,filter.mean,&id,&iq);
#else
            int estimated=park_ab(theta,filter.mean[0],filter.mean[1],&id,&iq);
#endif
#ifndef SERVO24
            if(magnitude(estimated)>=350)return CURRENT;
#else
            (void)estimated;
#endif
#else
            park_ma(feedback_angle,filter.mean,&id,&iq);
#endif
            dq_diag.feedback_sum=rounded_mean(kcl.sum,64);
            if(magnitude(filter.sum)>magnitude(dq_diag.worst_sum))dq_diag.worst_sum=filter.sum;
            unsigned t=k/20;
            if(t<800 && t%400>=250 && t%400<350){
                volatile struct check_axis *x=&dq_diag.axis[t/400];
                x->d+=id; x->q+=iq; x->sum+=filter.sum; x->n++;
            }
        }
#endif
        window+=last_current.sum_ma;
        if((k&63)==63){if(magnitude(window)>40*64)rotor.bad_sum++;window=0;}
        // Stagger the 1 kHz tasks across PWM periods, preserving ADC guards.
        if(k%20==10){
#ifdef SYNC_R002
            report.mv=bus_mv(scan_stats.vbus);
            if(!bus_ok(report.mv))return BUS;
#else
            unsigned rc=bus_check();
            if(rc)return rc;
#endif
        }
        if(k%20==0){
            sample_angle();
            if(spi_errors)return SENSOR;
            unsigned a=ma730_frame,t=k/20,b=heartbeat;
            int step=angle_delta(prev,a);
            if(magnitude(step)>546)return TRAVEL;
            total+=step;prev=a;
            report.angle=a;rotor.travel=total;rotor.elapsed=ms-start;
            if(b!=beat){seen=ms;beat=b;}
            if(ms-seen>=LINK_TIMEOUT_MS)return LINK_LOST;
            int diff=total-history[t%40];
            history[t%40]=total;
            speed=diff*15000/65536; // 0.1 RPM over 40 ms
            rotor.speed10=speed;
            #ifdef SERVO24
            if(magnitude(speed)>3200)return TRAVEL;
#else
            if(magnitude(speed)>SPEED_TRIP10)return TRAVEL;
#endif
#ifdef SENSE_ONLY
            static const unsigned axes[6]={0,32768,21845,54613,43691,10923};
            if(magnitude(total)>4096)return TRAVEL;
            rotor.stage=t/vector_ms;
            theta=axes[t/vector_ms];
            unsigned u=t%vector_ms;
            if(u<10)amp=u*MAX_CCR/10;
            else if(u<vector_ms-30)amp=MAX_CCR;
            else if(u<vector_ms-20)amp=(vector_ms-21-u)*MAX_CCR/10;
            else amp=0;
#else
            if(t>=EXCITE_MS && t<ALIGN_MS){
                amp=0;
                if(magnitude(total)>4096)return TRAVEL;
            }else if(t<EXCITE_MS){
                rotor.stage=t/400;
                if(magnitude(total)>4096)return TRAVEL;
                unsigned local=t%400;
                if(local==300){align_sum=0;first=total;}
                if(local>=300 && local<350){
                    if(magnitude(total-first)>128)return TRAVEL;
                    align_sum+=total;
                }
                if(local==349){
                    unsigned ref=(report.before-align_sum/50)&65535;
                    if(t<400)rotor.first=ref;
                    else {
                        rotor.zero=ref;
#ifdef SWEEP_500
                        correction_zero=rotor_correction(ref);
#endif
                        rotor.shift=angle_delta(rotor.first,ref);
                        if(!direction_ok(rotor.shift))return TRAVEL;
                    }
                }
                // CA (-60 degrees), then A. Reduce amplitude before torque mode.
                amp=local<50?(int)local*378/50:378;
                if(local>=350)amp=(399-(int)local)*378/50;
#ifdef CURRENT_DQ
                if(t>=750)amp=t>=770?0:(769-(int)t)*378/20;
#endif
                theta=t<400?54613u:0u;
#ifdef SERVO24
                // Break the 180 deg electrical unstable saddle on CA using
                // sign-adaptive 90 deg kick while preserving EXCITE_MS=800.
                if(t==60 && magnitude(total)<500)align_kick=total>=0?-1:1;
                if(align_kick && t>=60 && t<120)
                    theta=align_kick<0?38229u:5461u;
#endif
#ifdef SYNC_R002
                // Keep the field energized across CA -> A. Avoid releasing
                // the rotor to cogging between the two reference positions.
                if(t>=350 && t<450){
                    amp=378;
                    theta=54613u+(t-350)*10923u/100u;
                }
#endif
#ifndef CURRENT_DQ
                modulate(theta,amp,0,ccr);
#endif
            }else{
#ifdef CURRENT_DQ
                if(t==ALIGN_MS && (!valid_axis(&dq_diag.axis[0]) ||
                   !valid_axis(&dq_diag.axis[1])))return SUM_ERROR;
#endif
#ifdef SERVO24
                rotor.stage=servo.hold_at?3:2;
#else
                rotor.stage=2;
                unsigned run=t-ALIGN_MS;
#endif
                theta=electrical(rotor.zero,a);
#ifdef SWEEP_500
                theta=(theta+rotor_correction(a)-correction_zero)&65535u;
#endif
#ifndef SERVO24
                int ref=rpm10_ref(run);
                if(speed < -80 || speed>ref+200)return TRAVEL;
                if(run%10==0){
#ifdef CURRENT_DQ
#ifdef SWEEP_500
                    pi.ramp10=ref;
                    // A shorter window cuts positive torque earlier on a rise.
                    // Keep all trip checks on the original 40 ms estimator.
                    int recent=(total-history[(t+25)%40])*40000/65536;
                    int lead=ref>=2000 && recent>ref ? clamp_i(recent-speed,0,100):0;
#ifdef HOLD_24
                    // At 300 RPM a 100 ms window spans one 2/rev cycle.
                    // Keep 40 ms feedback for damping and all trip checks.
                    int *old=&pos100[(run/10)%10];
                    int avg=(total-*old)*6000/65536;
                    *old=total;
                    int blend=clamp_i(ref-2200,0,600);
                    int feedback=speed+(avg-speed)*blend/1200;
                    velocity_step(&pi,ref-feedback-lead,ref-speed+(speed-avg)*blend/600);
#else
                    speed_to_current(&pi,ref-speed-lead);
#endif
#else
                    speed_to_current(&pi,ref-speed);
#endif
#else
                    int cap=(int)ramp_ccr(run*20);
                    amp=voltage_pi(&pi,ref-speed,cap);
#endif
                    if(run>300 && (speed<20 || ref-speed>200))stale++;
                    else stale=0;
                    if(stale>=15)return TRAVEL;
                }
#ifndef CURRENT_DQ
                modulate(theta,0,amp,ccr);
#endif
#endif
            }
#endif
#ifdef CURRENT_DQ
        }
        // Leave one full PWM cycle between angle acquisition and PI math.
        if(k%20==1){
            if(k/20<ALIGN_MS){
                modulate(theta,amp,0,ccr);
#ifdef TWO_SHUNT_AB
                // Equal PWM gives zero line voltage while reproducing switching
                // at standstill. End before PI with time to flush the guard.
                if(k/20>=EXCITE_MS && k<REST_BEGIN+REST_PAIRS)
                    ccr[0]=ccr[1]=ccr[2]=MAX_CCR;
#endif
            }
            else{
                unsigned run=k/20-ALIGN_MS;
#ifdef TWO_SHUNT_AB
                int cap=ab_limit(run);
#ifdef SERVO24
                // Ramp Mode 1/2 voltage ceiling smoothly from 4.5% to full 80% ADC window (~0.5 s).
                if(bench.mode!=LOAD_SPEED)cap=clamp_i(378+(int)run*12,378,(int)RAMP_CAP);
#endif
#else
                int cap=(int)ramp_ccr(run*20);
#endif
                if(!current_step(&pi,id,iq,dq_diag.feedback_sum,cap))return SUM_ERROR;
                dq_diag.active_ms++; dq_diag.ref=pi.ref_q;
                dq_diag.vd=pi.vd;dq_diag.vq=pi.vq;
#if defined(PI_CENTER) && !defined(SENSE_ONLY)
                modulate(predict_angle(theta,speed,DRIVE_US),pi.vd,pi.vq,ccr);
#else
                modulate(theta,pi.vd,pi.vq,ccr);
#endif
                amp=max3(ccr[0],ccr[1],ccr[2]);
            }
#endif
            mask=max=0;
            for(unsigned i=0;i<3;i++){
                if(ccr[i])mask|=1u<<i;
                if(ccr[i]>max)max=ccr[i];
                if(ccr[i]>RAMP_CAP)return STOP;
                if(ccr[i]>report.duty_max)report.duty_max=ccr[i];
            }
#ifdef PI_CENTER
            TIM1->CCR1=ccr[0]/2;TIM1->CCR2=ccr[1]/2;TIM1->CCR3=ccr[2]/2;
#else
            TIM1->CCR1=ccr[0];TIM1->CCR2=ccr[1];TIM1->CCR3=ccr[2];
#endif
        }
#ifdef SERVO24
        _Static_assert(ALIGN_MS%SERVO_LOG_MS==0,"100 Hz servo slot alignment");
        // Run position loop at 1 kHz (k%20==2) and speed loop at 100 Hz (k%200==2),
        // strictly separate from SPI angle reads (k%20==0) and 1 kHz current PI (k%20==1).
        if(k>=ALIGN_MS*20 && (bench.mode!=LOAD_SPEED ? k%20==2 : k%200==2)){
            unsigned run=k/20-ALIGN_MS;
            unsigned word=goal_word;
            if(word!=goal_ack){
                if((word>>24)!=0x5a || !retarget(&servo,&bench,(int16_t)word,run))return STOP;
                goal_ack=word;
            }
            if(bench.mode!=LOAD_SPEED){
                if(!servo_pos_step(&servo,&pi,bench,run,total,speed))return TRAVEL;
            }else{
                if(!servo_step(&servo,&pi,bench,run,total,speed))return TRAVEL;
                if(servo.speed10==bench.goal*10 && !servo.decel && run>=500){
                    if(!servo.hold_at)servo.hold_at=run;
                    if(run>=servo.hold_at+1000u*bench.seconds)return OK;
                }
            }
            rotor.stage=servo.hold_at?3:2;
        }
        // Check settling separately from SPI and PI, before publishing this sample.
        if(k>=ALIGN_MS*20 && k%200==3 && bench.mode!=LOAD_SPEED){
            unsigned run=k/20-ALIGN_MS;
            int result=hold_state(&servo,bench,run,total,speed);
            if(result<0)return TRAVEL;
            if(result>0)return OK;
            rotor.stage=servo.hold_at?3:2;
        }
#endif
        if(k%20==5){
            unsigned t=k/20,a=report.angle;
#ifndef CURRENT_DQ
            park_ma(theta,ma,&id,&iq);
#endif
#ifdef SERVO24
            if(t%SERVO_LOG_MS==0){
                unsigned n=(t/SERVO_LOG_MS)%SERVO_ROWS;
                rotor.log[n].trajectory=servo.target;
                rotor.log[n].goal=bench.goal;
                rotor.log[n].ref10=servo.speed10;
                rotor.log[n].iq_ref=pi.ref_q;
                rotor.log[n].position=total;
#else
            if(t%LOG_MS==0){
                unsigned n=t/LOG_MS;
#endif
                rotor.log[n].angle=a;rotor.log[n].mv=report.mv;
                rotor.log[n].amplitude=amp;rotor.log[n].peak=report.peak_ma;
                rotor.log[n].speed10=speed;rotor.log[n].id=id;
                rotor.log[n].iq=iq;
#ifdef CURRENT_DQ
                rotor.log[n].sum=dq_diag.feedback_sum;
#else
                rotor.log[n].sum=last_current.sum_ma;
#endif
#ifdef SERVO24
                rotor.count=t/SERVO_LOG_MS+1;
#else
                rotor.count=n+1;
#endif
            }
        }
        report.cycles=k+1;
        IWDG->KR=0xaaaa;
#ifdef PI_CENTER
        if(!(TIM1->CR1&TIM_CR1_DIR) || TIM1->CNT<=400 || DWT->CYCCNT-begin>=PWM_PERIOD){
#else
        if(TIM1->CNT>=PWM_PERIOD-400 || DWT->CYCCNT-begin>=PWM_PERIOD){
#endif
            report.held=TIM1->CNT;
            return DEADLINE;
        }
        TIM1->SR=0;
        while(!(TIM1->SR&TIM_SR_UIF)){
            if(!(GPIOB->IDR&NF))return DRIVER;
            if(DWT->CYCCNT-begin>2*PWM_PERIOD)return DEADLINE;
        }
    }
#ifdef SERVO24
    return STOP; // End the bounded session even if commands keep arriving.
#endif
    return OK;
}
