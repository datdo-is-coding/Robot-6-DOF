#pragma once
#include "servo_wire.h"
static volatile unsigned session_id,session_live,check_pending;
static volatile unsigned start_requested,ping,idle_pending;
void control_lost(void)
{
    if(session_live || start_requested)abort_test=1;
    session_id=0;
    session_live=0;
    start_requested=0;
    check_pending=0;
    idle_pending=0;
}
void control_receive(const struct control_frame *f)
{
    if(!frame_ok(f))return;
    if(f->op==CT_PING){
        ping=f->session;
        if(!session_live && !start_requested &&
           (report.state==DONE || report.state==FAULT))idle_pending=1;
        return;
    }
    if(f->op==CT_STOP){
        control_lost();
        return;
    }
    if(f->op==CT_CHECK && !session_live && !start_requested &&
       report.state!=DRIVING && report.state!=CHECKING){
        session_id=f->session;
        check_pending=1;
        return;
    }
    if(f->session!=session_id || check_pending)return;
    if(f->op==CT_START && report.state==CHECKED && !session_live && !abort_test){
        struct bench_request r={f->mode,f->goal,f->seconds,f->cap,f->dps};
        if(!request_ok(r))return;
        bench_input=r;
        heartbeat=1;
        session_live=1;
        start_requested=1;
    }else if(f->op==CT_BEAT && session_live){
        heartbeat++;
    }else if(f->op==CT_SET && session_live && report.state==DRIVING &&
             rotor.stage>=2 && f->mode==bench.mode && f->seq){
        struct bench_request r=bench;
        r.goal=f->goal;
        if(r.mode!=PIN_AXIS && request_ok(r))
            goal_word=0x5a000000u|((unsigned)f->seq<<16)|(uint16_t)f->goal;
    }
}
// Called only from idle loop. Never enter prepare() or drive() from IRQ.
static void dispatch_usb(void)
{
    NVIC_DisableIRQ(OTG_FS_IRQn);
    if(check_pending && !(TIM1->BDTR&TIM_BDTR_MOE) && !(GPIOC->ODR&ENABLE)){
        check_pending=0;
        idle_pending=0;
        abort_test=heartbeat=goal_word=goal_ack=0;
        rotor.count=rotor.stage=rotor.bad_sum=0;
        dq_diag=(__typeof__(dq_diag)){0};
        report=(__typeof__(report)){0};
        command=CMD_CHECK;
    }else if(idle_pending && !session_live && !start_requested &&
             !(TIM1->BDTR&TIM_BDTR_MOE) && !(GPIOC->ODR&ENABLE)){
        idle_pending=0;
        rotor.count=0;
        report.state=IDLE;
        report.error=OK;
        checked_at=ms-250u;
    }else if(start_requested){
        start_requested=0;
        if(session_live && !abort_test)command=0x53525631u;
    }
    NVIC_EnableIRQ(OTG_FS_IRQn);
}
void control_status(uint32_t w[15])
{
    unsigned n=rotor.count;
    w[0]=0x54343253; // S24T
    w[1]=report.state|(report.error<<8)|(rotor.stage<<16)|
         ((unsigned)!!(TIM1->BDTR&TIM_BDTR_MOE)<<24)|((unsigned)!!(GPIOC->ODR&ENABLE)<<25);
    w[2]=session_id|(ping<<16); w[3]=n; w[4]=report.peak_ma;
    w[5]=report.mv; w[6]=report.duty_max; w[7]=goal_ack;
    _Static_assert(sizeof rotor.log[0]==28,"USB log layout");
    if(n){
        const volatile uint8_t *src=(const volatile uint8_t *)&rotor.log[(n-1)%SERVO_ROWS];
        for(int i=0;i<28;i++)((uint8_t*)(w+8))[i]=src[i];
    }else{
        for(int i=8;i<15;i++)w[i]=0;
        w[8]=ma730_frame;
    }
}
