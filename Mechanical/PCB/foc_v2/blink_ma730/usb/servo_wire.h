#pragma once
#include <stdint.h>
enum { CT_CHECK=1, CT_START, CT_BEAT, CT_SET, CT_STOP, CT_PING };
struct control_frame {
    uint32_t magic;
    uint8_t op,seq;
    uint16_t session;
    int16_t mode,goal,seconds,cap,dps;
    uint16_t sum;
};
_Static_assert(sizeof(struct control_frame)==20,"CDC control frame");
static inline int frame_ok(const struct control_frame *f)
{
    const uint8_t *bytes=(const uint8_t*)f;
    unsigned sum=0;
    for(int i=0;i<18;i++)sum+=bytes[i];
    return f->magic==0x43343253 && f->sum==sum && f->session;
}
#ifdef SERVO_USB
void control_receive(const struct control_frame *f);
void control_lost(void);
void control_status(uint32_t words[15]);
void control_service(void);
void control_tick(unsigned cycle);
#endif
