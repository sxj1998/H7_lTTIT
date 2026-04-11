#include "main.h"
#include "comm.h"
#include "fs_port.h"
#include "gpio.h"
#include "lttit_demo.h"
#include "shell.h"
#include "spi.h"
#include "tim.h"
#include "vfs_port.h"

#include "lcd.h"
#include <stdio.h>

static const uint32_t kUartBaudrate = 115200U;

static void MPU_Config(void);
static void CPU_CACHE_Enable(void);
static void USART1_Init(void);
static void USART1_WriteChar(uint8_t ch);
static void LED_Task(void);

void SystemClock_Config(void);

int fputc(int ch, FILE *f)
{
  (void)f;

  if (ch == '\n')
  {
    USART1_WriteChar('\r');
  }
  USART1_WriteChar((uint8_t)ch);
  return ch;
}

int main(void)
{
  LTTIT_DemoResult demo_result = {0};
  struct superblock fs_sb = {0};

  MPU_Config();
  CPU_CACHE_Enable();

  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_SPI4_Init();
  MX_TIM1_Init();
  USART1_Init();
  comm_init_uart(NULL);
  shell_init();
  LTTIT_Demo_Run(&demo_result);
  fs_port_init();
  fs_port_mount(&fs_sb);
  vfs_port_init();

  LCD_InitDisplay();
  ST7735_LCD_Driver.FillRect(&st7735_pObj, 0, 0, ST7735Ctx.Width, ST7735Ctx.Height, BLACK);
  LCD_ShowString(8, 16, ST7735Ctx.Width, 16, 16, (uint8_t *)"Hello World");
  LCD_ShowString(8, 40, ST7735Ctx.Width, 16, 16, (uint8_t *)"MY_LTTIT");
  if (demo_result.passed != 0U)
  {
    LCD_ShowString(8, 64, ST7735Ctx.Width, 16, 16, (uint8_t *)"LTTIT DEMO PASS");
  }
  else
  {
    LCD_ShowString(8, 64, ST7735Ctx.Width, 16, 16, (uint8_t *)"LTTIT DEMO FAIL");
  }

  printf("Hello World\r\n");
  printf("LTTIT demo: queue=%s stack=%s hashmap=%s prefix=%s rbtree=%s radix=%s pttree=%s mg=%s fs=%s vfs=%s result=%s\r\n",
         (demo_result.queue_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.stack_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.hashmap_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.prefix_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.rbtree_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.radix_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.pttree_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.mg_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.fs_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.vfs_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.passed != 0U) ? "PASS" : "FAIL");
  printf("LTTIT values: queue_sum=%lu stack_sum=%lu prefix_hits=%lu rbtree_sum=%lu radix=%lu pttree=%lu\r\n",
         demo_result.queue_sum,
         demo_result.stack_sum,
         demo_result.prefix_hits,
         demo_result.rbtree_sum,
         demo_result.radix_value,
         demo_result.pttree_value);
  printf("LTTIT mg: membit=%s mempool=%s memalloc=%s pool_region=%s bump_region=%s heap_before=%lu heap_after=%lu\r\n",
         (demo_result.membit_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.mempool_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.memalloc_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.mg_pool_passed != 0U) ? "PASS" : "FAIL",
         (demo_result.mg_bump_passed != 0U) ? "PASS" : "FAIL",
         demo_result.mg_heap_before,
         demo_result.mg_heap_after);
  printf("LTTIT fs: fs_passed=%s entries=%lu\r\n",
         (demo_result.fs_passed != 0U) ? "PASS" : "FAIL",
         demo_result.fs_entries);
  printf("LTTIT vfs: vfs_passed=%s entries=%lu\r\n",
         (demo_result.vfs_passed != 0U) ? "PASS" : "FAIL",
         demo_result.vfs_entries);
  printf("Shell ready: help | mem | demo | ls | cat | touch | mkdir | cd | vfs\r\n");

  while (1)
  {
    shell_poll();
    LED_Task();
  }
}

void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  __HAL_RCC_SYSCFG_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
  while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 5;
  RCC_OscInitStruct.PLL.PLLN = 96;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 |
                                RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV1;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK)
  {
    Error_Handler();
  }
}

void Error_Handler(void)
{
  while (1)
  {
    LED_GPIO_Port->BSRR = (uint32_t)LED_Pin;
    HAL_Delay(100);
    LED_GPIO_Port->BSRR = (uint32_t)LED_Pin << 16U;
    HAL_Delay(100);
  }
}

static void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  HAL_MPU_Disable();

  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = QSPI_BASE;
  MPU_InitStruct.Size = MPU_REGION_SIZE_256MB;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL1;
  MPU_InitStruct.SubRegionDisable = 0x00;
  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  MPU_InitStruct.Number = MPU_REGION_NUMBER1;
  MPU_InitStruct.BaseAddress = D1_AXISRAM_BASE;
  MPU_InitStruct.Size = MPU_REGION_SIZE_512KB;
  MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_BUFFERABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_CACHEABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_ENABLE;
  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

static void CPU_CACHE_Enable(void)
{
  SCB_EnableICache();
  SCB_EnableDCache();
}

static void USART1_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_USART1_CLK_ENABLE();
  __HAL_RCC_USART16_CONFIG(RCC_USART16CLKSOURCE_D2PCLK2);

  GPIO_InitStruct.Pin = GPIO_PIN_9 | GPIO_PIN_10;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  USART1->CR1 = 0;
  USART1->CR2 = 0;
  USART1->CR3 = 0;
  USART1->PRESC = 0;
  USART1->BRR = HAL_RCC_GetPCLK2Freq() / kUartBaudrate;
  USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE_RXFNEIE | USART_CR1_UE;
  HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(USART1_IRQn);
}

static void USART1_WriteChar(uint8_t ch)
{
  while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0U)
  {
  }
  USART1->TDR = ch;
}

static void LED_Task(void)
{
  static uint32_t last_tick = 0U;
  static uint8_t led_on = 0U;
  uint32_t now;
  uint32_t interval;

  now = HAL_GetTick();
  interval = (led_on != 0U) ? 20U : 980U;
  if ((now - last_tick) < interval)
  {
    return;
  }

  last_tick = now;
  led_on ^= 1U;
  HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, (led_on != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
