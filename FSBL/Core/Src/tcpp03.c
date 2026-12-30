#include "tcpp03.h"
#include "main.h"

#define TCPP03_ADDR        0x68U   /* 8-bit HAL address, I2C_ADD pin low */
#define TCPP03_REG_ACK     0x01U
#define TCPP03_REG_FLAGS   0x02U
#define TCPP03_TIMEOUT_MS  50U

static HAL_StatusTypeDef ReadReg(I2C_HandleTypeDef *hi2c, uint8_t reg, uint8_t *value)
{
  return HAL_I2C_Mem_Read(hi2c, TCPP03_ADDR, reg, I2C_MEMADD_SIZE_8BIT,
                          value, 1U, TCPP03_TIMEOUT_MS);
}

HAL_StatusTypeDef TCPP03_Probe(I2C_HandleTypeDef *hi2c, uint8_t *ack, uint8_t *flags)
{
  HAL_StatusTypeDef status;

  HAL_GPIO_WritePin(UCPD_PWR_EN_GPIO_Port, UCPD_PWR_EN_Pin, GPIO_PIN_SET);
  HAL_Delay(5);  /* let the chip wake up */

  status = HAL_I2C_IsDeviceReady(hi2c, TCPP03_ADDR, 3U, TCPP03_TIMEOUT_MS);
  if (status == HAL_OK) status = ReadReg(hi2c, TCPP03_REG_ACK, ack);
  if (status == HAL_OK) status = ReadReg(hi2c, TCPP03_REG_FLAGS, flags);
  return status;
}