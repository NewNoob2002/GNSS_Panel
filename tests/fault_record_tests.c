/* 故障记录：复位后保留、断电或损坏后清空、连续次数。 */
#include <assert.h>
#include <fault.h>
#include <string.h>

extern fault_record_t g_fault_record;

int
main(void) {
    /* 上电：RAM 内容不可信，即使恰好有旧记录也不采用。 */
    memset(&g_fault_record, 0xA5, sizeof(g_fault_record));
    fault_record_boot(false);
    assert(!fault_record_last());

    const fault_context_t context = {.pc = 0x08001234U, .lr = 0x08005678U, .cfsr = 0x8200U, .bfar = 0x40000001U};
    assert(fault_record_store(FAULT_CPU, &context, 1500U) == 1U);

    /* 复位后保留现场。 */
    fault_record_boot(true);
    const fault_record_t* last = fault_record_last();
    assert(last && last->reason == FAULT_CPU && last->uptime_ms == 1500U);
    assert(memcmp(&last->context, &context, sizeof(context)) == 0);

    /* 连续故障累加；稳定运行后只清次数，保留现场。 */
    for (uint32_t count = 2U; count <= FAULT_FAST_RESETS + 1U; ++count) {
        assert(fault_record_store(FAULT_APP, 0, 10U) == count);
        fault_record_boot(true);
    }
    fault_record_stable();
    fault_record_boot(true);
    last = fault_record_last();
    assert(last && last->reason == FAULT_APP && last->consecutive_resets == 0U && last->context.pc == 0U);
    assert(fault_record_store(FAULT_NMI, 0, 0U) == 1U);

    /* 任一字节被 Boot 或干扰改写：视为没有记录，且之后仍可正常保存。 */
    g_fault_record.context.pc ^= 1U;
    assert(!fault_record_last());
    fault_record_boot(true);
    assert(!fault_record_last());
    g_fault_record.checksum ^= 1U;
    assert(fault_record_store(FAULT_CLOCK, 0, 0U) == 1U);

    fault_record_boot(false);
    assert(!fault_record_last());
    return 0;
}
