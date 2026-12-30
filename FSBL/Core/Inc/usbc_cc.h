#ifndef USBC_CC_H
#define USBC_CC_H

#include "stm32n6xx_hal.h"

/* What the STM32 (as power source) sees on one CC line */
typedef enum
{
  CC_RA = 0,   /* about 1 kOhm to GND: powered cable or accessory */
  CC_RD,       /* 5.1 kOhm to GND: a device is attached          */
  CC_OPEN,     /* nothing connected                              */
  CC_INVALID
} CC_State;

HAL_StatusTypeDef USBC_CC_Init(void);
void USBC_CC_Read(CC_State *cc1, CC_State *cc2);
const char *USBC_CC_Name(CC_State state);

#endif