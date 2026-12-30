#include "usb_host.h"

#define CONNECT_DEBOUNCE_MS  100U
#define ENABLE_TIMEOUT_MS    1000U

/* set in the USB interrupt, consumed in the main loop */
static volatile uint8_t connect_seen, enable_seen, disconnect_seen;

void HAL_HCD_Connect_Callback(HCD_HandleTypeDef *hhcd)     { (void)hhcd; connect_seen = 1U; }
void HAL_HCD_PortEnabled_Callback(HCD_HandleTypeDef *hhcd) { (void)hhcd; enable_seen = 1U; }
void HAL_HCD_Disconnect_Callback(HCD_HandleTypeDef *hhcd)  { (void)hhcd; disconnect_seen = 1U; }

USB_HostEvent USB_Host_Task(HCD_HandleTypeDef *hhcd)
{
  static uint8_t waiting = 0U;
  static uint32_t reset_at = 0U;

  if (disconnect_seen)
  {
    disconnect_seen = 0U;
    waiting = 0U;
    enable_seen = 0U;
    return USB_HOST_EVENT_DISCONNECTED;
  }

  if (connect_seen)
  {
    connect_seen = 0U;
    enable_seen = 0U;
    HAL_Delay(CONNECT_DEBOUNCE_MS);
    (void)HAL_HCD_ResetPort(hhcd);
    waiting = 1U;
    reset_at = HAL_GetTick();
  }

  if (waiting && enable_seen)
  {
    waiting = 0U;
    enable_seen = 0U;
    return USB_HOST_EVENT_CONNECTED;
  }

  if (waiting && (HAL_GetTick() - reset_at > ENABLE_TIMEOUT_MS))
  {
    waiting = 0U;
    return USB_HOST_EVENT_RESET_FAILED;
  }

  return USB_HOST_EVENT_NONE;
}

const char *USB_Host_SpeedName(HCD_HandleTypeDef *hhcd)
{
  switch (HAL_HCD_GetCurrentSpeed(hhcd))
  {
    case HCD_DEVICE_SPEED_HIGH: return "High (480 Mbit/s)";
    case HCD_DEVICE_SPEED_FULL: return "Full (12 Mbit/s)";
    case HCD_DEVICE_SPEED_LOW:  return "Low (1.5 Mbit/s)";
    default:                    return "unknown";
  }
}