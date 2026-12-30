#ifndef USB_HOST_H
#define USB_HOST_H

#include "stm32n6xx_hal.h"

typedef enum
{
  USB_HOST_EVENT_NONE,
  USB_HOST_EVENT_CONNECTED,     /* device present, port reset done, speed known */
  USB_HOST_EVENT_DISCONNECTED,
  USB_HOST_EVENT_RESET_FAILED   /* device seen, but the port never enabled      */
} USB_HostEvent;

/* Call often from the main loop. */
USB_HostEvent USB_Host_Task(HCD_HandleTypeDef *hhcd);
const char *USB_Host_SpeedName(HCD_HandleTypeDef *hhcd);

#endif