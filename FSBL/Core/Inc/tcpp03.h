#ifndef TCPP03_H
#define TCPP03_H

#include "stm32n6xx_hal.h"

/* TCPP03-M20 USB-C protection chip on CN8 (I2C2, enabled by PA7) */
HAL_StatusTypeDef TCPP03_Probe(I2C_HandleTypeDef *hi2c, uint8_t *ack, uint8_t *flags);

/* Leave hibernate (removes the chip's own CC pull-downs) with both power paths open. */
HAL_StatusTypeDef TCPP03_PrepareSource(I2C_HandleTypeDef *hi2c, uint8_t *ack);

typedef enum
{
  TCPP03_SOURCE_IDLE,       /* low power, both paths open          */
  TCPP03_SOURCE_READY,      /* normal mode, both paths open        */
  TCPP03_SOURCE_ON,         /* normal mode, 5V source path closed  */
  TCPP03_SOURCE_DISCHARGE   /* normal mode, path open, VBUS bleeds */
} TCPP03_SourceState;

/* Flag register bits */
#define TCPP03_FLAG_FAULTS   0x1FU  /* any over-current, over-voltage or over-temperature */
#define TCPP03_FLAG_VBUS_OK  0x20U

HAL_StatusTypeDef TCPP03_SetSource(I2C_HandleTypeDef *hi2c, TCPP03_SourceState state);
HAL_StatusTypeDef TCPP03_ReadFlags(I2C_HandleTypeDef *hi2c, uint8_t *flags);

#endif