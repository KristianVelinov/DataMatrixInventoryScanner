/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "i2c.h"
#include "usart.h"
#include "usb_otg.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "tcpp03.h"
#include "usbc_cc.h"
#include "usbc_power.h"
#include "usb_host.h"
#include "usb_enum.h"
#include "usb_video.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void Log(const char *tag, const char *fmt, ...)
{
  char line[160];
  int n = snprintf(line, sizeof line, "[%8lu][%s] ", (unsigned long)HAL_GetTick(), tag);
  va_list args;
  va_start(args, fmt);
  vsnprintf(line + n, sizeof line - n - 2, fmt, args);
  va_end(args);
  strcat(line, "\r\n");
  HAL_UART_Transmit(&huart1, (uint8_t *)line, strlen(line), HAL_MAX_DELAY);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  SCB_EnableICache();
  SCB_EnableDCache();

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_I2C2_Init();
  MX_USB1_OTG_HS_HCD_Init();
  /* USER CODE BEGIN 2 */
  Log("BOOT", "Scanner firmware, step 1. Built %s %s", __DATE__, __TIME__);
  Log("CLK", "SYSCLK = %lu Hz", HAL_RCC_GetSysClockFreq());
  Log("UART", "USART1 OK, 115200 8N1");
  uint32_t beat = 0;

  uint8_t ack = 0, flags = 0;
  Log("TCPP", "Enabling chip (PA7), probing I2C2 at 0x68...");
  HAL_StatusTypeDef st = TCPP03_Probe(&hi2c2, &ack, &flags);
  if (st != HAL_OK)
  {
    Log("TCPP", "FAILED: status %d, I2C error 0x%08lX", (int)st, HAL_I2C_GetError(&hi2c2));
  }
  else
  {
    Log("TCPP", "ACK=0x%02X FLAGS=0x%02X", ack, flags);
    Log("TCPP", "Type: %s, 5V switch: %s",
        (flags & 0x80) ? "TCPP02 (unexpected)" : "TCPP03",
        (ack & 0x04) ? "CLOSED (unexpected)" : "open");
  }
  if (st != HAL_OK) Error_Handler();

  st = TCPP03_PrepareSource(&hi2c2, &ack);
  Log("TCPP", "Source prepare: status %d, ACK=0x%02X (want 0x28)", (int)st, ack);
  if (st != HAL_OK) Error_Handler();

  st = USBC_CC_Init();
  Log("CC", "UCPD1 init: status %d (0 = OK, 3 = VDD33USB timeout)", (int)st);
  if (st != HAL_OK) Error_Handler();

  uint32_t ticks = 0;
  USBC_Status usb = {0};
  CC_State shown1 = CC_INVALID, shown2 = CC_INVALID;

  st = HAL_HCD_Start(&hhcd_USB_OTG_HS1);
  Log("USB", "Host start: status %d", (int)st);
  if (st != HAL_OK) Error_Handler();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

    USBC_Event ev = USBC_Power_Task(&hi2c2, &usb);

    if (usb.cc1 != shown1 || usb.cc2 != shown2)
    {
      Log("CC", "CC1=%s CC2=%s", USBC_CC_Name(usb.cc1), USBC_CC_Name(usb.cc2));
      shown1 = usb.cc1;
      shown2 = usb.cc2;
    }

    if (ev == USBC_EVENT_VBUS_ON)
      Log("VBUS", "5V ON, flags=0x%02X, retries=%lu", usb.flags, usb.retries);
    if (ev == USBC_EVENT_FAULT)
      Log("VBUS", "FAULT, 5V off. i2c=%d flags=0x%02X, retries=%lu", (int)usb.i2c, usb.flags, usb.retries);
    if (ev == USBC_EVENT_VBUS_OFF) 
      Log("VBUS", "5V OFF (unplugged)");

    if (++ticks % 10 == 0) HAL_GPIO_TogglePin(GPIOG, GPIO_PIN_10);
    if (ticks % 50 == 0) Log("LOOP", "heartbeat %lu", beat++);

    USB_HostEvent uev = USB_Host_Task(&hhcd_USB_OTG_HS1);
    if (uev == USB_HOST_EVENT_CONNECTED)
    {
      Log("USB", "Device connected, speed: %s", USB_Host_SpeedName(&hhcd_USB_OTG_HS1));
      if (USB_Enumerate(&hhcd_USB_OTG_HS1, Log) == HAL_OK)
        (void)USB_Video_Snapshot(&hhcd_USB_OTG_HS1, &huart1, Log);
    }
    if (uev == USB_HOST_EVENT_DISCONNECTED) Log("USB", "Device disconnected");
    if (uev == USB_HOST_EVENT_RESET_FAILED) Log("USB", "Device seen, but port reset failed");

    HAL_Delay(100);
  }
  /* USER CODE END 3 */
}

/* USER CODE BEGIN CLK 1 */
/* USER CODE END CLK 1 */

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the System Power Supply
  */
  if (HAL_PWREx_ConfigSupply(PWR_EXTERNAL_SOURCE_SUPPLY) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure the main internal regulator output voltage
  */
  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK)
  {
    Error_Handler();
  }

  /* Enable HSI */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL1.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL2.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL3.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL4.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Get current CPU/System buses clocks configuration and if necessary switch
 to intermediate HSI clock to ensure target clock can be set
  */
  HAL_RCC_GetClockConfig(&RCC_ClkInitStruct);
  if ((RCC_ClkInitStruct.CPUCLKSource == RCC_CPUCLKSOURCE_IC1) ||
     (RCC_ClkInitStruct.SYSCLKSource == RCC_SYSCLKSOURCE_IC2_IC6_IC11))
  {
    RCC_ClkInitStruct.ClockType = (RCC_CLOCKTYPE_CPUCLK | RCC_CLOCKTYPE_SYSCLK);
    RCC_ClkInitStruct.CPUCLKSource = RCC_CPUCLKSOURCE_HSI;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct) != HAL_OK)
    {
      /* Initialization Error */
      Error_Handler();
    }
  }

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS_DIGITAL;
  RCC_OscInitStruct.PLL1.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL1.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL1.PLLM = 4;
  RCC_OscInitStruct.PLL1.PLLN = 75;
  RCC_OscInitStruct.PLL1.PLLFractional = 0;
  RCC_OscInitStruct.PLL1.PLLP1 = 1;
  RCC_OscInitStruct.PLL1.PLLP2 = 1;
  RCC_OscInitStruct.PLL2.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL3.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL4.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_CPUCLK|RCC_CLOCKTYPE_HCLK
                              |RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1
                              |RCC_CLOCKTYPE_PCLK2|RCC_CLOCKTYPE_PCLK5
                              |RCC_CLOCKTYPE_PCLK4;
  RCC_ClkInitStruct.CPUCLKSource = RCC_CPUCLKSOURCE_IC1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_IC2_IC6_IC11;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV1;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV1;
  RCC_ClkInitStruct.APB5CLKDivider = RCC_APB5_DIV1;
  RCC_ClkInitStruct.IC1Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
  RCC_ClkInitStruct.IC1Selection.ClockDivider = 2;
  RCC_ClkInitStruct.IC2Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
  RCC_ClkInitStruct.IC2Selection.ClockDivider = 3;
  RCC_ClkInitStruct.IC6Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
  RCC_ClkInitStruct.IC6Selection.ClockDivider = 4;
  RCC_ClkInitStruct.IC11Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
  RCC_ClkInitStruct.IC11Selection.ClockDivider = 3;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @param None
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
    HAL_GPIO_TogglePin(GPIOG, GPIO_PIN_10);
    for (volatile uint32_t i = 0; i < 2000000; i++) {}  /* fast blink = init error */
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
