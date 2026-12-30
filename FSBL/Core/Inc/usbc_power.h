#ifndef USBC_POWER_H
#define USBC_POWER_H

#include "stm32n6xx_hal.h"
#include "usbc_cc.h"

typedef enum
{
  USBC_EVENT_NONE,
  USBC_EVENT_VBUS_ON,   /* device detected, 5V confirmed on the port   */
  USBC_EVENT_VBUS_OFF,  /* device removed, 5V switched off             */
  USBC_EVENT_FAULT      /* 5V switched off (over-current is retried)   */
} USBC_Event;

typedef struct
{
  CC_State cc1, cc2;
  uint8_t flags;             /* last TCPP03 flag register value */
  HAL_StatusTypeDef i2c;     /* last I2C result                 */
  uint32_t retries;          /* automatic retries used so far   */
} USBC_Status;

/* Call every 100 ms, after TCPP03_PrepareSource() and USBC_CC_Init(). */
USBC_Event USBC_Power_Task(I2C_HandleTypeDef *hi2c, USBC_Status *status);

#endif