#include <HAL.h>
#include <fault.h>
#include "mcu_define.h"

extern uint32_t __RamEnd[];
#define RAM_START          0x1FFF8000UL
#define EXCEPTION_FRAME    (8U * sizeof(uint32_t))
#define SLOW_RESET_SECONDS 10U /* 连续故障时复位前的停留时间；须明显小于外部看门狗 TPL5010 的约 60 s */

/* 只在故障现场已保存后调用。停留期间不依赖中断和外设，GPIO 保持原状（主板不断电）。 */
static void __attribute__((noreturn))
reset_after_fault(uint32_t consecutive_resets) {
    __DSB();
    if ((CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk) != 0UL) {
        __BKPT(0);
    }
    if (consecutive_resets > FAULT_FAST_RESETS) {
        /* 用周期计数器计时：空转循环的速度随编译选项和 Flash 等待变化。故障可能早于 dwt_init，这里自行开启。 */
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
        for (uint32_t second = 0; second < SLOW_RESET_SECONDS; ++second) {
            const uint32_t start = DWT->CYCCNT;
            while (DWT->CYCCNT - start < SystemCoreClock) {}
        }
    }
    NVIC_SystemReset();
    while (1) {}
}

void
fault_reset(fault_reason_t reason, const void* where) {
    __disable_irq();
    const fault_context_t context = {.pc = (uint32_t)where, .sp = __get_MSP()};
    reset_after_fault(fault_record_store(reason, &context, HAL_GetTick()));
}

static void __attribute__((used, noinline, noreturn))
fault_handler(const uint32_t* frame, uint32_t exc_return) {
    fault_context_t context = {.sp = (uint32_t)frame,
                               .exc_return = exc_return,
                               .cfsr = SCB->CFSR,
                               .hfsr = SCB->HFSR,
                               .mmfar = SCB->MMFAR,
                               .bfar = SCB->BFAR};
    /* 栈溢出时 SP 可能已越界，此时读取栈帧会引发二次异常并锁死。 */
    if (context.sp >= RAM_START && context.sp <= (uint32_t)__RamEnd - EXCEPTION_FRAME && (context.sp & 3U) == 0U) {
        context.r0 = frame[0];
        context.r1 = frame[1];
        context.r2 = frame[2];
        context.r3 = frame[3];
        context.r12 = frame[4];
        context.lr = frame[5];
        context.pc = frame[6];
        context.xpsr = frame[7];
    }
    const uint32_t nmi_exception = 2U;
    const fault_reason_t reason = __get_IPSR() == nmi_exception ? FAULT_NMI : FAULT_CPU;
    const uint32_t consecutive = fault_record_store(reason, &context, HAL_GetTick());
    /* 先保存再打印：日志输出本身可能再次出错。 */
    CORE_DEBUG_PRINTF("*** Fault %u *** PC=0x%08lx LR=0x%08lx SP=0x%08lx CFSR=0x%08lx HFSR=0x%08lx BFAR=0x%08lx",
                      (unsigned)reason, (unsigned long)context.pc, (unsigned long)context.lr, (unsigned long)context.sp,
                      (unsigned long)context.cfsr, (unsigned long)context.hfsr, (unsigned long)context.bfar);
    reset_after_fault(consecutive);
}

/******************************************************************************/
/*           Cortex-M4 Processor Interruption and Exception Handlers          */
/******************************************************************************/
#define FAULT_ENTRY(name)                                                                                              \
    __attribute__((naked)) void name(void) {                                                                           \
        __asm volatile("tst lr, #4            \n"                                                                      \
                       "ite eq                \n"                                                                      \
                       "mrseq r0, msp         \n"                                                                      \
                       "mrsne r0, psp         \n"                                                                      \
                       "mov r1, lr            \n"                                                                      \
                       "b fault_handler       \n");                                                                    \
    }

FAULT_ENTRY(HardFault_Handler)
FAULT_ENTRY(MemManage_Handler)
FAULT_ENTRY(BusFault_Handler)
FAULT_ENTRY(UsageFault_Handler)
FAULT_ENTRY(NMI_Handler)

/**
 * @brief This function handles System service call via SWI instruction.
 */
void
SVC_Handler(void) {
    /* USER CODE BEGIN SVCall_IRQn 0 */

    /* USER CODE END SVCall_IRQn 0 */
    /* USER CODE BEGIN SVCall_IRQn 1 */

    /* USER CODE END SVCall_IRQn 1 */
}

/**
 * @brief This function handles Debug monitor.
 */
void
DebugMon_Handler(void) {
    /* USER CODE BEGIN DebugMonitor_IRQn 0 */

    /* USER CODE END DebugMonitor_IRQn 0 */
    /* USER CODE BEGIN DebugMonitor_IRQn 1 */

    /* USER CODE END DebugMonitor_IRQn 1 */
}

/**
 * @brief This function handles Pendable request for system service.
 */
void
PendSV_Handler(void) {
    /* USER CODE BEGIN PendSV_IRQn 0 */

    /* USER CODE END PendSV_IRQn 0 */
    /* USER CODE BEGIN PendSV_IRQn 1 */

    /* USER CODE END PendSV_IRQn 1 */
}

void
SysTick_Handler() {
    HAL_IncTick();
}
