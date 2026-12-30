#ifndef USB_ENUM_H
#define USB_ENUM_H

#include "stm32n6xx_hal.h"

/* same shape as Log() in main.c */
typedef void (*USB_LogFn)(const char *tag, const char *fmt, ...);

/* Call once after USB_HOST_EVENT_CONNECTED. Gives the device address 1,
   reads its descriptors and prints the video formats it offers.          */
HAL_StatusTypeDef USB_Enumerate(HCD_HandleTypeDef *hhcd, USB_LogFn log);

#endif