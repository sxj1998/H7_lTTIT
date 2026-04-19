#include "port.h"
#include "config.h"

#include "stm32h7xx.h"
#include "stm32h7xx_hal.h"

/*
 * If the program runs here, there is a problem with the use of the RTOS,
 * such as the stack allocation space is too small, and the use of undefined operations.
 */
void ErrorHandle(void)
{
    while (1) {
    }
}

uint32_t *StackInit(uint32_t *pxTopOfStack,
                    TaskFunction_t pxCode,
                    void *pvParameters)
{
    pxTopOfStack -= 16;

    pxTopOfStack[15] = 0x01000000UL;
    pxTopOfStack[14] = ((uint32_t)pxCode) & 0xFFFFFFFEUL;
    pxTopOfStack[13] = (uint32_t)ErrorHandle;
    pxTopOfStack[12] = 0UL;
    pxTopOfStack[11] = 0UL;
    pxTopOfStack[10] = 0UL;
    pxTopOfStack[9] = 0UL;
    pxTopOfStack[8] = (uint32_t)pvParameters;
    pxTopOfStack[7] = 0UL;
    pxTopOfStack[6] = 0UL;
    pxTopOfStack[5] = 0UL;
    pxTopOfStack[4] = 0UL;
    pxTopOfStack[3] = 0UL;
    pxTopOfStack[2] = 0UL;
    pxTopOfStack[1] = 0UL;
    pxTopOfStack[0] = 0UL;

    return pxTopOfStack;
}

__asm void SVC_Handler(void)
{
    IMPORT schedule_currentTCB

    ldr r3, =schedule_currentTCB
    ldr r1, [r3]
    ldr r0, [r1]
    ldmia r0!, {r4-r11}
    msr psp, r0
    isb
    mov r0, #0
    msr basepri, r0
    orr lr, lr, #0x0D
    bx lr
}

__asm void PendSV_Handler(void)
{
    IMPORT schedule_currentTCB
    IMPORT task_switch_context

    mrs r0, psp
    isb

    ldr r3, =schedule_currentTCB
    ldr r2, [r3]

    stmdb r0!, {r4-r11}
    str r0, [r2]

    stmdb sp!, {r3, lr}
    mov r0, #191
    msr basepri, r0
    dsb
    isb
    bl task_switch_context
    mov r0, #0
    msr basepri, r0
    ldmia sp!, {r3, lr}

    ldr r1, [r3]
    ldr r0, [r1]
    ldmia r0!, {r4-r11}
    msr psp, r0
    isb
    bx lr
}

uint32_t EnterCritical(void)
{
    uint32_t xReturn;

    __disable_irq();
    xReturn = __get_BASEPRI();
    __set_BASEPRI(configShieldInterPriority);
    __DSB();
    __ISB();
    __enable_irq();

    return xReturn;
}

void ExitCritical(uint32_t xReturn)
{
    __disable_irq();
    __set_BASEPRI(xReturn);
    __DSB();
    __ISB();
    __enable_irq();
}

void StartFirstTask(void)
{
    uint32_t systick_hz;

    NVIC_SetPriority(SVCall_IRQn, 15U);
    NVIC_SetPriority(PendSV_IRQn, 15U);
    NVIC_SetPriority(SysTick_IRQn, 15U);

    systick_hz = HAL_RCC_GetHCLKFreq();
    if (systick_hz == 0U) {
        systick_hz = configSysTickClockHz;
    }

    SysTick->LOAD = (systick_hz / configTickRateHz) - 1UL;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk |
                    SysTick_CTRL_TICKINT_Msk |
                    SysTick_CTRL_ENABLE_Msk;

    __set_MSP(*((uint32_t *)SCB->VTOR));
    __enable_irq();
    __enable_fault_irq();
    __DSB();
    __ISB();
    __asm { svc 0 }
}

void SysTick_Handler(void)
{
    uint32_t xre = EnterCritical();

    HAL_IncTick();
    check_ticks();

    ExitCritical(xre);
}
