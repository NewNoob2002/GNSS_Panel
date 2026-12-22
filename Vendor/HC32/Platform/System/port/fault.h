#ifndef FAULT_H
#define FAULT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 致命故障的来源；数值会保存到保持 RAM，只能追加。 */
typedef enum {
    FAULT_NONE = 0,
    FAULT_CPU = 1,     /**< HardFault、MemManage、BusFault、UsageFault */
    FAULT_NMI = 2,     /**< 不可屏蔽中断 */
    FAULT_CLOCK = 3,   /**< 系统时钟未能稳定 */
    FAULT_DISPLAY = 4, /**< 屏幕总线或显示对象初始化失败 */
    FAULT_APP = 5,     /**< app_fatal */
} fault_reason_t;

/** CPU 现场；软件触发的故障只填 pc（触发位置），其余为 0。 */
typedef struct {
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;
    uint32_t sp, exc_return;
    uint32_t cfsr, hfsr, mmfar, bfar;
} fault_context_t;

/** 最近一次故障。断电前一直保留，Release 固件可用调试器读取 g_fault_record。 */
typedef struct {
    uint32_t magic;
    uint32_t reason;             /**< fault_reason_t */
    uint32_t consecutive_resets; /**< 连续故障复位次数，稳定运行后清零 */
    uint32_t uptime_ms;          /**< 故障时的运行时间 */
    fault_context_t context;
    uint32_t checksum;
} fault_record_t;

/** 连续故障复位超过此次数后，fault_reset 先停留约 10 s 再复位。 */
#define FAULT_FAST_RESETS 3U

/** 启动时最先调用一次。ram_retained 为 false（上电、掉电复位）时不读取旧内容，直接清空。 */
void fault_record_boot(bool ram_retained);
/** 保存故障并累加连续次数，返回累加后的次数。可在异常处理中调用。 */
uint32_t fault_record_store(fault_reason_t reason, const fault_context_t* context, uint32_t uptime_ms);
/** 已稳定运行：清零连续次数，保留故障现场。 */
void fault_record_stable(void);
/** 返回最近一次故障；没有时返回空指针。 */
const fault_record_t* fault_record_last(void);

/**
 * 记录故障并软件复位，不返回。复位后与 app_fatal 原行为一致：Boot 保留 SWRF，直接开机。
 * 连接调试器时先触发断点。where 为触发位置，通常传 __builtin_return_address(0)。
 */
void fault_reset(fault_reason_t reason, const void* where) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif

#endif
