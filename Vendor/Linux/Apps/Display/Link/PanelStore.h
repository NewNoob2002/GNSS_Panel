#pragma once
#include "panel_link.h"

/** panel_info_t 的唯一存储，加锁；供面板线程使用的一侧。业务侧见 panel_link.h。 */
namespace panel::store {

/** 每次写入加 1；未变化时不必取快照。 */
uint32_t version();

/** 整块拷贝，各域之间一致；返回快照对应的版本。 */
uint32_t snapshot(panel_info_t& out);

/** 写入请求内容并使对应 seq 加 1（跳过 0）。 */
void request_work(const panel_work_cfg_t& value);
void request_record(const panel_record_cfg_t& value);
void request_wifi(bool on);
void request_power(panel_power_action_t action);

} // namespace panel::store
