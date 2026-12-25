// Slow mode 1 reads with all bridge inputs held low.
volatile unsigned diag[16];
static void slow_check(void)
{
    SPI1->CR1 &= ~SPI_CR1_SPE;
    GPIOA->BSRR=1u<<21;
    GPIOB->BSRR=1u<<21;
    pin(GPIOA,5,1,0);
    pin(GPIOB,5,1,0);
    pin(GPIOB,4,0,0);
    diag[0]=GPIOC->IDR;
    diag[1]=GPIOB->IDR;
    diag[2]=GPIOA->IDR;
    for (unsigned i=0;i<7;i++) {
        unsigned data=0, word=0x8000|(i<<11);
        GPIOC->BSRR=NSS<<16;
        delay_us(2);
        for (unsigned bit=0;bit<16;bit++) {
            GPIOB->BSRR=(word&(0x8000u>>bit)) ? (1u<<5):(1u<<21);
            GPIOA->BSRR=1u<<5;
            delay_us(2);
            if (!bit) {
                diag[3]=GPIOC->IDR;
                diag[4]=GPIOB->IDR;
                diag[5]=GPIOA->IDR;
            }
            data=(data<<1)|((GPIOB->IDR>>4)&1u);
            GPIOA->BSRR=1u<<21;
            delay_us(2);
        }
        GPIOC->BSRR=NSS;
        delay_us(2);
        diag[6+i]=data;
    }
    diag[13]=adc(1);
    diag[14]=adc(3);
    diag[15]=adc(4);
    pin(GPIOA,5,2,5);
    pin(GPIOB,4,2,5);
    pin(GPIOB,5,2,5);
    SPI1->CR1 |= SPI_CR1_SPE;
}
