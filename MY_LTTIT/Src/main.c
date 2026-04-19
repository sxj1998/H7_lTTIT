#include "main.h"
#include "comm.h"
#include "fs_port.h"
#include "gpio.h"
#include "ccbpf.h"
#include "lttit_demo.h"
#include "rtos_stress.h"
#include "schedule.h"
#include "shell.h"
#include "spi.h"
#include "tcpip_demo.h"
#include "tim.h"
#include "vfs_port.h"

#include "lcd.h"
#include <stdio.h>

static const uint32_t kUartBaudrate = 115200U;
static LTTIT_DemoResult g_demo_result;
static struct superblock g_fs_sb;
static uint32_t g_screen_tick;
static uint32_t g_last_screen_page = 0xFFFFFFFFU;
volatile uint32_t g_screen_tick_debug;
volatile uint32_t g_screen_page_debug;

struct screen_hook_frame {
  uint32_t tick;
  uint32_t page;
};

static const char *kScreenLines[] = {
  "HELLO WORLD",
  "TEST",
};

static void MPU_Config(void);
static void CPU_CACHE_Enable(void);
static void USART1_Init(void);
static void USART1_WriteChar(uint8_t ch);
static void ShellTask(void *arg);
static void ScreenTask(void *arg);
static void MonitorTask(void *arg);
static void LCD_DrawStatusLine(uint16_t y, const char *text);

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
  TaskHandle_t shell_task = NULL;
  TaskHandle_t screen_task = NULL;
  int stress_init_status;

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
  LTTIT_Demo_Run(&g_demo_result);
  fs_port_init();
  fs_port_mount(&g_fs_sb);
  vfs_port_init();

  LCD_InitDisplay();
  ST7735_LCD_Driver.FillRect(&st7735_pObj, 0, 0, ST7735Ctx.Width, ST7735Ctx.Height, BLACK);
  LCD_ShowString(8, 16, ST7735Ctx.Width, 16, 16, (uint8_t *)"Hello World");
  LCD_ShowString(8, 40, ST7735Ctx.Width, 16, 16, (uint8_t *)"MY_LTTIT");
  if (g_demo_result.passed != 0U)
  {
    LCD_ShowString(8, 64, ST7735Ctx.Width, 16, 16, (uint8_t *)"LTTIT DEMO PASS");
  }
  else
  {
    LCD_ShowString(8, 64, ST7735Ctx.Width, 16, 16, (uint8_t *)"LTTIT DEMO FAIL");
  }

  printf("Hello World\r\n");
  printf("LTTIT demo: queue=%s stack=%s hashmap=%s prefix=%s rbtree=%s radix=%s pttree=%s mg=%s fs=%s vfs=%s result=%s\r\n",
         (g_demo_result.queue_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.stack_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.hashmap_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.prefix_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.rbtree_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.radix_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.pttree_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.mg_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.fs_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.vfs_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.passed != 0U) ? "PASS" : "FAIL");
  printf("LTTIT values: queue_sum=%lu stack_sum=%lu prefix_hits=%lu rbtree_sum=%lu radix=%lu pttree=%lu\r\n",
         g_demo_result.queue_sum,
         g_demo_result.stack_sum,
         g_demo_result.prefix_hits,
         g_demo_result.rbtree_sum,
         g_demo_result.radix_value,
         g_demo_result.pttree_value);
  printf("LTTIT mg: membit=%s mempool=%s memalloc=%s pool_region=%s bump_region=%s heap_before=%lu heap_after=%lu\r\n",
         (g_demo_result.membit_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.mempool_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.memalloc_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.mg_pool_passed != 0U) ? "PASS" : "FAIL",
         (g_demo_result.mg_bump_passed != 0U) ? "PASS" : "FAIL",
         g_demo_result.mg_heap_before,
         g_demo_result.mg_heap_after);
  printf("LTTIT fs: fs_passed=%s entries=%lu\r\n",
         (g_demo_result.fs_passed != 0U) ? "PASS" : "FAIL",
         g_demo_result.fs_entries);
  printf("LTTIT vfs: vfs_passed=%s entries=%lu\r\n",
         (g_demo_result.vfs_passed != 0U) ? "PASS" : "FAIL",
         g_demo_result.vfs_entries);
  printf("Shell ready: help | mem | demo | ls | cat | touch | mkdir | cd | vfs | vim | stress | tcpip | csc | ccbpf | screen | bpf_hook | bpf_unhook | bpf_put\r\n");

  scheduler_init();
  stress_init_status = rtos_stress_init();
  task_create(ShellTask, 4096, NULL, 1, 12, 0, &shell_task);
  task_create(ScreenTask, 1024, NULL, 50, 20, 0, &screen_task);
  LCD_DrawStatusLine(88, "HOOK:");
  LCD_DrawStatusLine(112, "HELLO WORLD");
  printf("RTOS init complete: shell=%s screen=%s monitor=%s stress=%s\r\n",
         (shell_task != NULL) ? "OK" : "FAIL",
         (screen_task != NULL) ? "OK" : "FAIL",
         "SKIP",
         (stress_init_status == 0) ? "OK" : "FAIL");
  scheduler_start();

  while (1) {}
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

static void ShellTask(void *arg)
{
  (void)arg;

  printf("RTOS shell task started\r\n");
  for (;;)
  {
    shell_main();
  }
}

static void LCD_DrawStatusLine(uint16_t y, const char *text)
{
  ST7735_LCD_Driver.FillRect(&st7735_pObj, 0, y, ST7735Ctx.Width, 16U, BLACK);
  LCD_ShowString(8, y, ST7735Ctx.Width, 16, 16, (uint8_t *)text);
}

static void ScreenTask(void *arg)
{
  struct screen_hook_frame frame;
  uint32_t hook_ret;
  char line[64];
  uint32_t page;

  (void)arg;
  for (;;)
  {
    frame.tick = g_screen_tick++;
    frame.page = 0U;
    hook_ret = hook_run("hook_sched", (uint8_t *)&frame, sizeof(frame));
    page = hook_ret & 1U;
    g_screen_tick_debug = frame.tick;
    g_screen_page_debug = page;
    if (page != g_last_screen_page)
    {
      g_last_screen_page = page;
      snprintf(line, sizeof(line), "%s", kScreenLines[page]);
      LCD_DrawStatusLine(112, line);
    }
    task_delay(1000U);
  }
}

static void MonitorTask(void *arg)
{
  (void)arg;

  printf("RTOS monitor task started\r\n");
  for (;;)
  {
    printf("[rtos] tick=%lu pendsv=%u\r\n",
           (unsigned long)rtos_now_time(),
           (unsigned)schedule_PendSV);
    task_delay(2000U);
  }
}
