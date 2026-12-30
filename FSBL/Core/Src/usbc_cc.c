#include "usbc_cc.h"
#include "stm32n6xx_ll_ucpd.h"

#define VDDUSB_TIMEOUT_MS  100U

HAL_StatusTypeDef USBC_CC_Init(void)
{
  uint32_t start;

  /* The CC pins are powered by VDD33USB: monitor it, wait, then mark it valid */
  HAL_PWREx_EnableVddUSBVMEN();
  start = HAL_GetTick();
  while (__HAL_PWR_GET_FLAG(PWR_FLAG_USB33RDY) == 0U)
  {
    if (HAL_GetTick() - start > VDDUSB_TIMEOUT_MS) return HAL_TIMEOUT;
  }
  HAL_PWREx_EnableVddUSB();

  __HAL_RCC_UCPD1_CLK_ENABLE();
  LL_UCPD_Enable(UCPD1);                       /* must be enabled before writing CR */
  LL_UCPD_SetSRCRole(UCPD1);
  LL_UCPD_SetRpResistor(UCPD1, LL_UCPD_RESISTOR_DEFAULT);
  LL_UCPD_SetccEnable(UCPD1, LL_UCPD_CCENABLE_CC1CC2);
  HAL_Delay(2);
  return HAL_OK;
}

static CC_State Decode(uint32_t field)
{
  return (field <= (uint32_t)CC_OPEN) ? (CC_State)field : CC_INVALID;
}

void USBC_CC_Read(CC_State *cc1, CC_State *cc2)
{
  *cc1 = Decode(LL_UCPD_GetTypeCVstateCC1(UCPD1) >> UCPD_SR_TYPEC_VSTATE_CC1_Pos);
  *cc2 = Decode(LL_UCPD_GetTypeCVstateCC2(UCPD1) >> UCPD_SR_TYPEC_VSTATE_CC2_Pos);
}

const char *USBC_CC_Name(CC_State state)
{
  static const char *const names[] = { "Ra", "Rd", "open", "invalid" };
  return names[state];
}