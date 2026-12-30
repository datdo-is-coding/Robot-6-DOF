#include <assert.h>
#include <stdio.h>
#include "current_feedback.h"
#include "paired.h"
int main(void)
{
    assert(ab_limit(0)==0 && ab_limit(500)==378);
#ifdef PI_SLOW
#ifdef SWEEP_500
    assert(scheduled_ki(1000,KI_D,55)==22 && scheduled_ki(1400,KI_D,55)==38);
    assert(scheduled_ki(1800,KI_D,55)==55 && scheduled_ki(5000,KI_Q,25)==25);
    struct current_pi fast={.ramp10=2400,.ref_q=80};
    assert(current_step(&fast,-40,0,0,6720));
    struct current_pi reduced={.ramp10=2500,.ref_q=25};
    speed_to_current(&reduced,100);
    assert(reduced.ref_q==25);
#ifdef SERVO24
    assert(fast.d_i==2200 && fast.q_i==3600);
#else
    assert(fast.d_i==2200 && fast.q_i==2000);
#endif
#ifdef HOLD_24
    assert(TOTAL_MS==69560 && PLATEAU_MS==10000 && LOG_MS==50);
    assert(rpm10_ref(58499)==2999 && rpm10_ref(58500)==3000 && rpm10_ref(68499)==3000);
    assert(SPEED_TRIP10==3200);
    reduced.speed_i=1000;
    velocity_step(&reduced,-50,0);
    assert(reduced.speed_i==1000);
#else
    assert(RUN_MS==99500 && TOTAL_MS==100560 && LOG_MS==50);
    assert(rpm10_ref(98499)==4999 && rpm10_ref(98500)==5000);
    assert(rpm10_ref(RUN_MS-1)==5000 && SPEED_TRIP10==5000);
#endif
#else
    assert(RUN_MS==39500);
#endif
#ifdef PI_CENTER
#ifndef SENSE_ONLY
    for(int rpm=-SPEED_TRIP10;rpm<=SPEED_TRIP10;rpm++){
        for(int dt=PARK_US;dt<=DRIVE_US;dt+=100){
            long long a=65536LL*POLE_PAIRS*rpm*dt;
            int exact=(a+(a<0?-300000000:300000000))/600000000;
            assert(magnitude(angle_delta(predict_angle(65400,rpm,dt),65400)-exact)<=1);
        }
    }
    struct current_pi response={.ref_q=80};
    assert(current_step(&response,-40,0,0,378));
#ifdef SERVO24
    assert(response.vd==60 && response.vq==244);
    assert(response.d_i==880 && response.q_i==2400);
    struct current_pi bi={.ref_q=-80,.signed_q=1};
    assert(current_step(&bi,0,0,0,6720));
    assert(bi.vq==-364 && bi.q_i==-3600);
#else
    assert(response.vd==60 && response.vq==100);
    assert(response.d_i==880 && response.q_i==960);
#endif
#endif
    assert(ab_limit(501)==6720 && q_room(6720,0)==6720);
    for(int j=0;j<3;j++){
        int m[3]={100,-60,-40},id,iq,d,q;
        unsigned pwm[3]={0};
        pwm[j]=6720;
        park_ma(513,m,&d,&q);
        int expected=m[j];m[j]+=80;
        assert(park_best_pair(513,pwm,m,&id,&iq)==expected && id==d && iq==q);
    }
#elif defined(PI_ADC_WINDOW)
    assert(ab_limit(501)>1680 && ab_limit(501)==ab_limit(RUN_MS-1));
    assert(ab_limit(501)+PI_SETTLE_TICKS==PI_TRIGGER_TICKS);
    struct current_pi wide={.ref_q=100,.q_i=230000};
    assert(current_step(&wide,0,0,0,ab_limit(501)) && wide.vq==2400);
    assert(!current_step(&wide,0,350,0,ab_limit(501)));
#else
    assert(ab_limit(4500)==504);
#endif
    assert(rpm10_ref(500)==100 && rpm10_ref(1500)==150);
    assert(rpm10_ref(38499)==1999 && rpm10_ref(38500)==2000);
#else
    assert(ab_limit(1553)==504);
#endif
    for(unsigned t=1;t<RUN_MS;t++)
        assert(ab_limit(t)>=ab_limit(t-1) && ab_limit(t)<=RAMP_CAP);
    assert(ab_limit(RUN_MS)==0);
#ifdef SHUNT_R015
    assert(pair_ma(8190,0)==5500 && pair_ma(0,4095*128)==-5500);
    assert(pair_ma(2*2074,2000*128)==99);
    assert(pair_ma(2*2260,2000*128)==349);
    assert(pair_ma(2*2261,2000*128)==351);
    for(unsigned i=0;i<3;i++)assert(scale_phase(i,-150)==-150);
#else
    assert(pair_ma(8190,0)==41250 && pair_ma(0,4095*128)==-41250);
    assert(scale_phase(0,1000)==858 && scale_phase(1,1000)==1169 && scale_phase(2,-1000)==-973);
    assert(scale_phase(1,300)>=350);
#endif
    for(int bias=1900*128;bias<=2200*128;bias+=121){
        for(int raw=0;raw<=4095;raw++){
            int samples[]={bias/128,bias/128,raw,bias/128};
            int two=raw_peak_ma(samples,2,bias);
            int four=raw_peak_ma(samples,4,bias);
            int original=magnitude(pair_ma(2*raw,bias));
            assert(four==(original>two?original:two));
        }
    }
    assert(raw_peak_ma((int[]){2000,2000,2000,1739},4,2000*128)>=350);
    // A/B feedback must agree with balanced ABC at every electrical angle.
    for(unsigned angle=0;angle<65536;angle++){
        int d,q,da,qa;
        park_ma(angle,(int[]){-123,50,73},&d,&q);
        assert(park_ab(angle,-123,50,&da,&qa)==73 && da==d && qa==q);
    }
    struct phase_filter ab={0};
    for(int i=0;i<20;i++)push_phases(&ab,(int[]){100,-30,-20});
    int ad,aq;
    assert(park_ab(0,ab.mean[0],ab.mean[1],&ad,&aq)==-70);
    assert(ab.mean[2]==-20 && ab.sum==50);
    assert(park_ab(0,200,150,&ad,&aq)==-350);
    struct kcl_guard g={0};
    for(int i=0;i<128;i++)assert(push_sum(&g,40));
    assert(!push_sum(&g,41));
    for(int i=0;i<64;i++)assert(push_sum(&g,-40));
    assert(!push_sum(&g,-41));
    struct phase_filter filter={0};
    for(int i=0;i<20;i++)
        assert(push_phases(&filter,(int[]){100+i%2,-30,-70})==(i==19));
    assert(filter.mean[0]==101 && filter.mean[1]==-30 && filter.mean[2]==-70 && filter.sum==1);
    for(int i=0;i<20;i++)push_phases(&filter,(int[]){-123,50,32});
    assert(filter.sum==-41);
    assert(valid_axis(&(struct check_axis){11000,500,-1000,100}));
    assert(!valid_axis(&(struct check_axis){-11000,0,0,100}));
    assert(!valid_axis(&(struct check_axis){11000,0,4001,100}));
    for(int cap=1;cap<=RAMP_CAP;cap++)for(int d=-cap;d<=cap;d++){
        int q=q_room(cap,d);
        assert(d*d+q*q<=cap*cap && d*d+(q+1)*(q+1)>cap*cap);
    }
    for(unsigned t=0;t<65536;t++){
        int d=(int)(t%253)-126;
        unsigned c[3];
        modulate(t,d,q_room(RAMP_CAP,d),c);
        assert(c[0]<=RAMP_CAP && c[1]<=RAMP_CAP && c[2]<=RAMP_CAP);
    }
    struct current_pi p={0};
    for(int k=0;k<3000;k++){
        if(k%10==0)speed_to_current(&p,300);
        assert(current_step(&p,-40,0,0,378));
        assert(p.vd*p.vd+p.vq*p.vq<=378*378 && p.vq>=0);
#ifndef SHUNT_R015
        assert(p.ref_q<=100);
#endif
    }
#ifdef SWEEP_500
    assert(p.vd==378 && p.vq==0 && p.saturated);
    for(int sign=-1;sign<=1;sign+=2){
        struct current_pi full={.d_i=sign*300000,.q_i=672000};
        assert(current_step(&full,0,0,0,6720));
        assert(full.vd==sign*3000 && full.vq==q_room(6720,3000));
        full.d_i=sign*672000;
        assert(current_step(&full,-sign*100,0,0,6720));
        assert(full.vd==sign*6720 && full.vq==0 && full.d_i==sign*672000);
        assert(current_step(&full,sign*100,0,0,6720));
        assert(magnitude(full.d_i)<672000 && full.vq>0);
    }
#else
    assert(p.vd>0 && p.vq>0);
#endif
#ifdef SHUNT_R015
    assert(p.ref_q>100);
    struct current_pi speed={0};
    for(int k=0;k<150;k++){
        int prev=speed.ref_q;
        speed_to_current(&speed,100);
        assert(speed.ref_q>=prev && speed.ref_q<=prev+5);
    }
    assert(speed.speed_i>10000 && speed.ref_q>100);
    int held=speed.speed_i;
    speed.saturated=1;
    speed_to_current(&speed,100);
    assert(speed.speed_i==held);
    for(int k=0;k<100;k++){
        int prev=speed.ref_q;
        speed_to_current(&speed,-300);
        assert(speed.ref_q>=0 && speed.ref_q>=prev-10);
    }
    assert(!speed.ref_q && !speed.speed_i);
#ifdef SERVO24
    assert(current_step(&speed,0,-350,0,378));
    assert(!current_step(&speed,0,0,251,378));
#else
    assert(!current_step(&speed,0,-350,0,378));
#endif
    speed_to_current(&speed,300);
    assert(!speed.ref_q && !speed.speed_i);
#else
    assert(p.ref_q==100);
#endif
#ifdef SERVO24
    assert(!current_step(&p,0,0,251,378) && !p.vd && !p.vq);
    assert(!current_step(&p,0,0,0,378));
    p=(struct current_pi){0};
    assert(current_step(&p,0,500,0,378));
#else
    assert(!current_step(&p,0,0,41,378) && !p.vd && !p.vq);
    assert(!current_step(&p,0,0,0,378));
    p=(struct current_pi){0};
    assert(!current_step(&p,0,350,0,378));
#endif
    p=(struct current_pi){0};
    assert(!current_step(&p,0,0,0,RAMP_CAP+1));
    p=(struct current_pi){.ref_q=80};
    // Toy sign and convergence test, not a model of PM6010.
    int id=20,iq=0;
    for(int i=0;i<1500;i++){
        assert(current_step(&p,id,iq,0,378));
        id=(3*id+p.vd/2)/4;
        iq=(3*iq+p.vq/2)/4;
    }
    assert(magnitude(id)<=2 && magnitude(iq-80)<=3);
#ifndef SERVO24
    // Replay only the sensor validity gate. CSV rows are 4 ms apart.
    FILE *f=fopen("align/rotor2.csv","r");
    assert(f);
    char row[256];
    assert(fgets(row,sizeof row,f));
    int t,sum,violations=0,rows=0,first=-1;
    p=(struct current_pi){0};
    while(fgets(row,sizeof row,f)){
        if(sscanf(row,"%d",&t)==1 && t<800)continue;
        assert(sscanf(row,"%d,%*f,%*f,%*f,%*u,%*u,%*u,%*u,%*f,%d,%d,%d",&t,&id,&iq,&sum)==4);
        rows++;
        if(magnitude(sum)>40){violations++;if(first<0)first=t;}
        int ok=current_step(&p,id,iq,sum,378);
        assert(ok==(first<0));
    }
    fclose(f);
    assert(rows>0 && p.invalid);
    printf("Post-align samples outside 40 mA: %d/%d, first at %d ms\n",violations,rows,first);
#endif
}
