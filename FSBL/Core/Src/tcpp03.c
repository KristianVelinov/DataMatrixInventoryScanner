#include "tcpp03.h"
#include "main.h"

#define TCPP03_ADDR        0x68U   /* 8-bit HAL address, I2C_ADD pin low */
#define TCPP03_REG_CTRL    0x00U
#define TCPP03_REG_ACK     0x01U
#define TCPP03_REG_FLAGS   0x02U
#define TCPP03_TIMEOUT_MS  50U

#define TCPP03_CTRL_SINK_OPEN  0x08U  /* bit 3: 1 = sink path open */
#define TCPP03_CTRL_LOW_POWER  0x20U  /* bits 5:4 = 10 */
                                      /* bit 2 stays 0: 5V source off */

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

HAL_StatusTypeDef TCPP03_PrepareSource(I2C_HandleTypeDef *hi2c, uint8_t *ack)
{
  uint8_t ctrl = TCPP03_CTRL_LOW_POWER | TCPP03_CTRL_SINK_OPEN;
  HAL_StatusTypeDef status;

  status = HAL_I2C_Mem_Write(hi2c, TCPP03_ADDR, TCPP03_REG_CTRL, I2C_MEMADD_SIZE_8BIT,
                             &ctrl, 1U, TCPP03_TIMEOUT_MS);
  if (status != HAL_OK) return status;

  HAL_Delay(5);
  status = ReadReg(hi2c, TCPP03_REG_ACK, ack);
  if (status == HAL_OK && *ack != ctrl) status = HAL_ERROR;  /* chip did not apply it */
  return status;
}

HAL_StatusTypeDef TCPP03_SetSource(I2C_HandleTypeDef *hi2c, TCPP03_SourceState state)
{
  /* bit 6 discharge, bits 5:4 power mode, bit 3 sink open, bit 2 source closed */
  static const uint8_t ctrl[] = { 0x28U, 0x18U, 0x1CU, 0x58U };
  uint8_t value = ctrl[state];

  return HAL_I2C_Mem_Write(hi2c, TCPP03_ADDR, TCPP03_REG_CTRL, I2C_MEMADD_SIZE_8BIT,
                           &value, 1U, TCPP03_TIMEOUT_MS);
}

HAL_StatusTypeDef TCPP03_ReadFlags(I2C_HandleTypeDef *hi2c, uint8_t *flags)
{
  return ReadReg(hi2c, TCPP03_REG_FLAGS, flags);
}