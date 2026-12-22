#include <fault.h>
#include <string.h>

#define FAULT_MAGIC 0x46524331UL /* "FRC1"；结构改变时同步修改 */

/* 放在保持 RAM，启动代码不清零。Boot 是否使用这段内存未核实，因此读取前必须通过校验。 */
#if defined(__arm__)
__attribute__((section(".ret_ram_noinit")))
#endif
fault_record_t g_fault_record;

static uint32_t
checksum(const fault_record_t* record) {
    uint32_t words[sizeof(*record) / sizeof(uint32_t)];
    memcpy(words, record, sizeof(words));
    uint32_t sum = 0x811C9DC5UL; /* FNV-1a，按字运算 */
    for (uint32_t i = 0; i < sizeof(words) / sizeof(words[0]) - 1U; ++i) {
        sum = (sum ^ words[i]) * 16777619UL;
    }
    return sum;
}

static bool
valid(void) {
    return g_fault_record.magic == FAULT_MAGIC && g_fault_record.checksum == checksum(&g_fault_record);
}

static void
seal(void) {
    g_fault_record.magic = FAULT_MAGIC;
    g_fault_record.checksum = checksum(&g_fault_record);
}

void
fault_record_boot(bool ram_retained) {
    if (!ram_retained || !valid()) {
        memset(&g_fault_record, 0, sizeof(g_fault_record));
        seal();
    }
}

uint32_t
fault_record_store(fault_reason_t reason, const fault_context_t* context, uint32_t uptime_ms) {
    const uint32_t resets = valid() ? g_fault_record.consecutive_resets : 0U;
    memset(&g_fault_record, 0, sizeof(g_fault_record));
    g_fault_record.reason = (uint32_t)reason;
    g_fault_record.consecutive_resets = resets + 1U;
    g_fault_record.uptime_ms = uptime_ms;
    if (context) {
        g_fault_record.context = *context;
    }
    seal();
    return g_fault_record.consecutive_resets;
}

void
fault_record_stable(void) {
    if (g_fault_record.consecutive_resets != 0U) {
        g_fault_record.consecutive_resets = 0U;
        seal();
    }
}

const fault_record_t*
fault_record_last(void) {
    return valid() && g_fault_record.reason != FAULT_NONE ? &g_fault_record : 0;
}
