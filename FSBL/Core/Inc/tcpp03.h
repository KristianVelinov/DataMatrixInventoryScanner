#ifndef TCPP03_H
#define TCPP03_H

#include "stm32n6xx_hal.h"

/* TCPP03-M20 USB-C protection chip on CN8 (I2C2, enabled by PA7) */
HAL_StatusTypeDef TCPP03_Probe(I2C_HandleTypeDef *hi2c, uint8_t *ack, uint8_t *flags);

#endif