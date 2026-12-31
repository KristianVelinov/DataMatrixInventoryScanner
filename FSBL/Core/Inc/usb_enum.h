#ifndef USB_ENUM_H
#define USB_ENUM_H

#include "stm32n6xx_hal.h"

#define USB_DEVICE_ADDRESS  1U
#define USB_MAX_MODES       24U
#define USB_MAX_ALTS        16U

/* same shape as Log() in main.c */
typedef void (*USB_LogFn)(const char *tag, const char *fmt, ...);

typedef struct { uint8_t format, frame; uint16_t width, height; } USB_Mode;   /* YUY2 only */
typedef struct { uint8_t alt, per_microframe; uint16_t size; } USB_Alt;

typedef struct
{
  uint8_t vs_interface;      /* video streaming interface      */
  uint8_t endpoint;          /* video IN endpoint              */
  uint16_t uvc_version;
  uint32_t mode_count, alt_count;
  USB_Mode modes[USB_MAX_MODES];
  USB_Alt alts[USB_MAX_ALTS];
} USB_Camera;

/* Call once after USB_HOST_EVENT_CONNECTED. Sets address and configuration
   and records what the camera offers.                                      */
HAL_StatusTypeDef USB_Enumerate(HCD_HandleTypeDef *hhcd, USB_LogFn log);
const USB_Camera *USB_GetCamera(void);

/* Control transfer on EP0; bit 7 of bmRequestType gives the data direction */
HAL_StatusTypeDef USB_Control(HCD_HandleTypeDef *hhcd, uint8_t bmRequestType, uint8_t bRequest,
                              uint16_t wValue, uint16_t wIndex, uint8_t *data, uint16_t wLength);

#endif