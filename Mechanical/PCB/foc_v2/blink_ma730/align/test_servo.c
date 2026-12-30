#include <assert.h>
#include <stdio.h>
#include "servo.h"
int main(void)
{
    assert(!request_ok((struct bench_request){MOVE_AXIS,91,3,0,30}));
    assert(!request_ok((struct bench_request){LOAD_SPEED,301,3,0,30}));
    assert(!request_ok((struct bench_request){PIN_AXIS,0,0,0,30}));
    assert(!request_ok((struct bench_request){PIN_AXIS,0,5,SERVO_IQ_MAX+1,30}));
    assert(request_ok((struct bench_request){MOVE_AXIS,45,5,0,30}));
    assert(!request_ok((struct bench_request){4,0,5,100,30}));
    for(int dir=-1;dir<=1;dir++){
        struct bench_request r={dir?MOVE_AXIS:PIN_AXIS,dir*45,5,0,30};
        assert(request_ok(r));
        struct current_pi p={.signed_q=1};
        struct servo_state s={0};
        // Smooth start from post-alignment offset at run==0, then moves toward target.
        assert(servo_pos_step(&s,&p,r,0,dir?0:400,0));
        assert(servo_pos_step(&s,&p,r,10,dir?0:400,0));
        assert(dir || p.ref_q<0);
        assert(servo_pos_step(&s,&p,r,100,0,0));
        if(dir)assert(p.ref_q*dir>0);
        assert(current_step(&p,0,0,0,378));
        if(dir)assert(p.vq*dir>0);
        assert(!servo_pos_step(&s,&p,r,100,25000,0));
        assert(!servo_pos_step(&s,&p,r,0,39000,0));
        assert(!servo_pos_step(&s,&p,r,0,0,-2501));
        assert(target_counts(r,approach_ms(r))==dir*8192);
        // 1 kHz closed-loop test with 500 mA hand-push disturbance + release!
        double pos=dir?0:400,vel=0;
        s=(struct servo_state){0};p=(struct current_pi){.signed_q=1};
        for(int t=0;t<5000;t++){
            int rpm10=(int)(vel*600.0/6.2831853);
            assert(servo_pos_step(&s,&p,r,t,(int)pos,rpm10));
            assert(magnitude(p.ref_q)<=SERVO_IQ_MAX);
            double ext=(t>=2500 && t<3300)?500.0:0.0;
            vel+=1.2*(p.ref_q+ext-30.0-1.5*vel)*0.001;
            pos+=vel*0.001*65536.0/6.2831853;
        }
        assert(magnitude((int)pos-dir*8192)<182);
    }
    struct bench_request move={MOVE_AXIS,-90,10,100,20};
    assert(ALIGN_MS+approach_ms(move)+10000+10<SESSION_MS);
    assert(target_counts(move,1000)==-3640 && target_counts(move,4500)==-16384);
    struct servo_state lock={0};
    for(int t=0;t<=4600;t+=10)assert(hold_state(&lock,move,t,-16384,0)==0);
    assert(lock.hold_at==4600);
    // Hand push during hold must NOT abort with TRAVEL.
    for(int t=0;t<100;t++)assert(hold_state(&lock,move,5000+t*10,-14000,0)==0);
    assert(hold_state(&lock,move,14590,-16384,0)==0);
    assert(hold_state(&lock,move,14600,-16384,0)==1);
    lock=(struct servo_state){0};
    assert(hold_state(&lock,move,9600,-15000,0)==-1);
    struct bench_request load={LOAD_SPEED,300,10,150,30};
    assert(approach_ms(load)==12100);
    assert(ALIGN_MS+approach_ms(load)+10000<=SESSION_MS);
    struct current_pi p={0};struct servo_state s={0};
    for(int i=0;i<149;i++)assert(servo_step(&s,&p,load,700+i*10,0,0));
    assert(!servo_step(&s,&p,load,2190,0,0));
    s=(struct servo_state){0};
    p=(struct current_pi){0};
    for(unsigned ms=0;ms<=12100;ms+=10){
        assert(servo_step(&s,&p,load,ms,0,s.speed10));
        if(ms==1500)assert(s.speed10==350);
        assert(p.ref_q>=0 && p.ref_q<=load.iq_cap);
    }
    assert(s.speed10==3000);
    assert(retarget(&s,&load,150,12100));
    assert(s.decel && s.coast==3000);
    assert(servo_step(&s,&p,load,12120,0,3000) && s.speed10==2995);
    assert(!retarget(&s,&load,301,12120));
    // Slow passive coast-down (10 RPM/s < 25 RPM/s ramp) must not trip TRAVEL,
    // must drop ref_q to 0, and must clear decel once caught up.
    struct current_pi pc={.ref_q=30,.speed_i=3000};
    struct servo_state sc={.speed10=3000};
    struct bench_request coast_req={LOAD_SPEED,300,10,150,30};
    int vel10=3000;
    double cpos=0;
    for(int i=0;i<10;i++){sc.history[i]=(int)cpos;cpos+=vel10*65536.0/60000.0;}
    assert(retarget(&sc,&coast_req,150,12100) && sc.decel && sc.coast==3000);
    for(unsigned t=12110;t<=27500;t+=10){
        if(vel10>1500)vel10-=1; // 10 RPM/s coast-down
        cpos+=vel10*65536.0/60000.0;
        assert(servo_step(&sc,&pc,coast_req,t,(int)cpos,vel10));
        if(t>=12600 && vel10>1600)assert(pc.ref_q==0);
    }
    assert(!sc.decel && sc.speed10==1500);
    // Runaway during coast-down must still trip TRAVEL (> coast + 30 RPM).
    assert(retarget(&sc,&coast_req,50,27600) && sc.decel);
    cpos+=1400*65536.0/60000.0;
    assert(servo_step(&sc,&pc,coast_req,28500,(int)cpos,1400) && sc.speed10==1275 && sc.coast==1400);
    assert(!servo_step(&sc,&pc,coast_req,28510,(int)cpos,1701));
    // Mid-coast retarget upwards must not falsely trip TRAVEL while ramp catches up.
    s=(struct servo_state){.speed10=3000};
    p=(struct current_pi){0};
    load=(struct bench_request){LOAD_SPEED,300,10,150,30};
    assert(retarget(&s,&load,50,10000));
    assert(servo_step(&s,&p,load,14000,0,2400) && s.speed10==2000 && s.coast==2400 && s.decel);
    assert(retarget(&s,&load,280,14000) && s.decel && s.coast==2400);
    assert(servo_step(&s,&p,load,14010,0,2400));
    // Retarget at run==0 must use initial_speed and clear off_target/stalled.
    s=(struct servo_state){.speed10=100,.stalled=14,.off_target=29};
    load=(struct bench_request){LOAD_SPEED,100,5,60,30};
    assert(retarget(&s,&load,200,0) && s.retargeted && !s.stalled && !s.off_target);
    assert(servo_step(&s,&p,load,100,0,120) && s.speed10==125);
    s=(struct servo_state){.target=-16384,.hold_at=100,.off_target=28};
    assert(retarget(&s,&move,90,5000) && !s.hold_at && !s.off_target);
    assert(trajectory(&s,move,5000)==-16384 && trajectory(&s,move,14000)==16384);
    // Position loop generates strong unthrottled holding torque on 10 deg deflection.
    struct bench_request hold_req={MOVE_AXIS,10,5,0,30};
    s=(struct servo_state){0};
    p=(struct current_pi){.signed_q=1};
    assert(servo_pos_step(&s,&p,hold_req,0,1820,0));
    // Push 10 deg off target (pos=3640): expect strong ~900 mA restoring torque!
    for(int t=1;t<=30;t++)assert(servo_pos_step(&s,&p,hold_req,t,3640,0));
    assert(p.ref_q<-800);
    puts("Servo checks passed");
}
