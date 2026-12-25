// Logic loopback at GPIO pads only. Never call prepare() or enable the DRV.
volatile struct {
    unsigned state, done, full[6], first[6], last[6], observed[6];
} logic6;
static unsigned check_pads(void)
{
    if ((GPIOC->IDR|GPIOC->ODR)&ENABLE) return STOP;
    pwm_init();
    for (unsigned k=0;k<VECTOR_TICKS;k++) {
        unsigned s=k/SECTOR_TICKS, mask=vectors[s], d=vector_duty(k);
        unsigned t=DWT->CYCCNT, first=0,last=0,seen=0;
        while (TIM1->CNT<1800) {
            unsigned n=TIM1->CNT;
            unsigned h=(GPIOA->IDR>>8)&7, l=(GPIOB->IDR>>13)&7;
            if (((GPIOC->IDR|GPIOC->ODR)&ENABLE) || abort_test) return STOP;
            if ((h&~mask) || (h&l)) return DRIVER;
            if (h==mask && l==(7u^mask)) {
                if(!first) first=n;
                last=n;
                seen|=h;
            }
            if (DWT->CYCCNT-t>8400) return DEADLINE;
        }
        if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=0xe000) return DRIVER;
        if (d==MAX_CCR) {
            if(seen!=mask || first>240 || last<600 || last>820) return DRIVER;
            logic6.full[s]++;
            logic6.first[s]+=first;
            logic6.last[s]+=last;
            logic6.observed[s]|=seen;
        }
        unsigned next=k+1<VECTOR_TICKS?vectors[(k+1)/SECTOR_TICKS]:0;
        d=vector_duty(k+1);
        TIM1->CCR1=(next&1)?d:0;
        TIM1->CCR2=(next&2)?d:0;
        TIM1->CCR3=(next&4)?d:0;
        logic6.done=k+1;
        IWDG->KR=0xaaaa;
        TIM1->SR=0;
        while (!(TIM1->SR&TIM_SR_UIF))
            if(DWT->CYCCNT-t>16800 || (GPIOC->IDR&ENABLE)) return DEADLINE;
    }
    return OK;
}
