#ifndef USB_VIDEO_H
#define USB_VIDEO_H

#include "usb_enum.h"

/* Capture one 320x240 frame, keep its brightness bytes and send them over the UART.
   Call after a successful USB_Enumerate(). Blocks for a few seconds.              */
HAL_StatusTypeDef USB_Video_Snapshot(HCD_HandleTypeDef *hhcd, UART_HandleTypeDef *uart, USB_LogFn log);

#endif