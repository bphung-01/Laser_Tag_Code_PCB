// STM32L432KC_RCC.c
// Source code for RCC functions

#include "STM32L432KC_RCC.h"

static int msi_locked = 0;

//Trims the MSI to the crystal so both boards keep the same time
static void lockMsiToCrystal(void) {
    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN;
    PWR->CR1      |= PWR_CR1_DBP;

    if (!(RCC->BDCR & RCC_BDCR_LSERDY)) {
        RCC->BDCR |= RCC_BDCR_LSEON;
        for (uint32_t i = 0; i < 1000000u && !(RCC->BDCR & RCC_BDCR_LSERDY); i++) {}
    }

    if (RCC->BDCR & RCC_BDCR_LSERDY) {
        RCC->CR |= RCC_CR_MSIPLLEN;
        msi_locked = 1;
    }
}

int clockLockedToCrystal(void) {
    return msi_locked;
}

void configurePLL() {

   RCC->CR &= ~_FLD2VAL(RCC_CR_PLLON, RCC->CR); 
   while (_FLD2VAL(RCC_CR_PLLRDY, 1) != 0); 
   //Load configuration
   RCC->PLLCFGR |= _VAL2FLD(RCC_PLLCFGR_PLLSRC, RCC_PLLCFGR_PLLSRC_MSI);
   RCC->PLLCFGR |= _VAL2FLD(RCC_PLLCFGR_PLLM, 0b001);
   RCC->PLLCFGR |= _VAL2FLD(RCC_PLLCFGR_PLLN, 80);    
   RCC->PLLCFGR |= _VAL2FLD(RCC_PLLCFGR_PLLR, 0b00);  
   RCC->PLLCFGR |= RCC_PLLCFGR_PLLREN;                

   //Enable PLL and wait until it's locked
   RCC->CR |= RCC_CR_PLLON;
   while(_FLD2VAL(RCC_CR_PLLRDY, RCC->CR) == 0);
}

void configureClock(){
  lockMsiToCrystal();

  // Configure and turn on PLL
  configurePLL();

  //Select PLL as clock source
  RCC->CFGR = RCC_CFGR_SW_PLL | (RCC->CFGR & ~RCC_CFGR_SW);
  while((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);

  SystemCoreClockUpdate();
}
