/* 针对 panel_bridge.c 的轻量单元测试：使用假共享内存与假 panel_* 接口验证映射与状态机。 */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "panel_bridge.h"
#include "panel_link.h"
#include "survey_bridge_stub.h"

/* ---- 假业务状态 ---- */
MP2762Para MP2762Info;

static unsigned char g_battery_eq;
static signed char g_temperature;
static unsigned char g_power_off;
static unsigned char g_dspara_update;
static unsigned char g_work_mode;
static unsigned char g_rec_usr_state;
static RadioConfig g_radio;
static NtripServerConfig g_ntrip_server;
static NtripClientConfig g_ntrip_client;
static RecFileConfig g_rec_cfg;
static WlanConfig g_wlan;
static GGAInfo g_gga;

static enum OPERATE_STATE g_op_state;
static int g_set_op_ret;
static int g_id49_calls;
static int g_id50_calls;

enum {
    EV_NONE = 0,
    EV_SET_OP,
    EV_SET_REC_USR,
    EV_SET_MON_19,
    EV_PANEL_START,
    EV_PANEL_SET_POWER,
    EV_PANEL_SET_RECORD,
    EV_PANEL_SET_WORK,
    EV_PANEL_ACK,
};

typedef struct {
    int kind;
    int arg;
} event_t;

static event_t g_events[64];
static int g_event_count;

static void record_event(int kind, int arg) {
    assert(g_event_count < 64);
    g_events[g_event_count].kind = kind;
    g_events[g_event_count].arg = arg;
    g_event_count++;
}

static void reset_events(void) {
    g_event_count = 0;
    memset(g_events, 0, sizeof(g_events));
}

/* ---- 假共享内存函数 ---- */
int GetGNSSInfoFromShareMemory(unsigned char id, void *out) {
    if (id == 5) {
        memcpy(out, &g_gga, sizeof(g_gga));
        return 0;
    }
    return -1;
}

int GetMonitorParaFromShareMemory(unsigned char id, void *out) {
    switch (id) {
        case 1: *(signed char *)out = g_temperature; return 0;
        case 30: *(unsigned char *)out = g_battery_eq; return 0;
        case 34: *(unsigned char *)out = g_power_off; return 0;
        default: return -1;
    }
}

int SetMonitorParaToShareMemory(unsigned char id, void *in) {
    if (id == 19) {
        g_dspara_update = *(unsigned char *)in;
        record_event(EV_SET_MON_19, g_dspara_update);
        return 0;
    }
    return -1;
}

int GetReceiverConfigParaFromShareMemory(unsigned char id, void *out) {
    switch (id) {
        case 23: *(unsigned char *)out = g_work_mode; return 0;
        case 40: memcpy(out, &g_rec_cfg, sizeof(g_rec_cfg)); return 0;
        case 48: memcpy(out, &g_ntrip_client, sizeof(g_ntrip_client)); return 0;
        case 49: g_id49_calls++; memcpy(out, &g_ntrip_server.CtrlPara, sizeof(g_ntrip_server.CtrlPara)); return 0;
        case 50: g_id50_calls++; memcpy(out, &g_ntrip_server, sizeof(g_ntrip_server)); return 0;
        case 56: memcpy(out, &g_wlan, sizeof(g_wlan)); return 0;
        case 57: memcpy(out, &g_radio, sizeof(g_radio)); return 0;
        default: return -1;
    }
}

int SetReceiverConfigParaToShareMemory(unsigned char id, void *in) {
    switch (id) {
        case 23: g_work_mode = *(unsigned char *)in; return 0;
        case 40: memcpy(&g_rec_cfg, in, sizeof(g_rec_cfg)); return 0;
        case 50: memcpy(&g_ntrip_server, in, sizeof(g_ntrip_server)); return 0;
        case 56: memcpy(&g_wlan, in, sizeof(g_wlan)); return 0;
        case 57: memcpy(&g_radio, in, sizeof(g_radio)); return 0;
        default: return -1;
    }
}

unsigned char GetReceiverRecUsrState(unsigned char index) {
    (void)index;
    return g_rec_usr_state;
}

void SetReceiverRecUsrState(unsigned char index, unsigned char state) {
    (void)index;
    g_rec_usr_state = state;
    record_event(EV_SET_REC_USR, state);
}

enum OPERATE_STATE GetMonitorOperateState(void) {
    return g_op_state;
}

int SetMonitorOperate(enum OPERATE_ENTRY op) {
    record_event(EV_SET_OP, (int)op);
    return g_set_op_ret;
}

/* ---- 假 panel_* 接口 ---- */
static panel_request_t g_req;
static panel_power_t g_last_power;
static panel_battery_t g_last_battery;
static panel_work_t g_last_work;
static panel_work_t g_work_at_ack;
static uint32_t g_ack_seq[PANEL_REQ_COUNT];
static int32_t g_ack_res[PANEL_REQ_COUNT];
static int g_ack_count[PANEL_REQ_COUNT];
static bool g_running;
static panel_power_t g_power_history[16];
static int g_power_hist_count;

void panel_set_power(const panel_power_t *value) {
    g_last_power = *value;
    if (g_power_hist_count < 16) {
        g_power_history[g_power_hist_count++] = *value;
    }
    record_event(EV_PANEL_SET_POWER, value->phase);
}

void panel_set_battery(const panel_battery_t *value) { g_last_battery = *value; }
void panel_set_gnss(const panel_gnss_t *value) { (void)value; }
void panel_set_work(const panel_work_t *value) {
    g_last_work = *value;
    record_event(EV_PANEL_SET_WORK, 0);
}
void panel_set_ntrip(const panel_ntrip_t *value) { (void)value; }
void panel_set_record(const panel_record_t *value) {
    (void)value;
    record_event(EV_PANEL_SET_RECORD, 0);
}
void panel_set_wifi(const panel_wifi_t *value) { (void)value; }
void panel_set_clock(const panel_clock_t *value) { (void)value; }
void panel_set_device(const panel_device_t *value) { (void)value; }

void panel_get_request(panel_request_t *out) { *out = g_req; }

void panel_ack(panel_req_t which, uint32_t seq, int32_t result) {
    g_ack_seq[which] = seq;
    g_ack_res[which] = result;
    g_ack_count[which]++;
    if (which == PANEL_REQ_WORK) {
        g_work_at_ack = g_last_work;
    }
    record_event(EV_PANEL_ACK, (int)which);
}

int panel_start(const panel_config_t *config) {
    (void)config;
    record_event(EV_PANEL_START, 0);
    g_running = true;
    return 0;
}

bool panel_running(void) { return g_running; }

int panel_stop(void) {
    g_running = false;
    return 0;
}

static void reset_all(void) {
    memset(&MP2762Info, 0, sizeof(MP2762Info));
    g_battery_eq = 0;
    g_temperature = 25;
    g_power_off = 0;
    g_dspara_update = 0;
    g_work_mode = 0;
    g_rec_usr_state = 0;
    memset(&g_radio, 0, sizeof(g_radio));
    memset(&g_ntrip_server, 0, sizeof(g_ntrip_server));
    memset(&g_ntrip_client, 0, sizeof(g_ntrip_client));
    memset(&g_rec_cfg, 0, sizeof(g_rec_cfg));
    memset(&g_wlan, 0, sizeof(g_wlan));
    memset(&g_gga, 0, sizeof(g_gga));
    g_op_state = OP_COMPLETE;
    g_set_op_ret = 0;
    g_id49_calls = 0;
    g_id50_calls = 0;
    memset(&g_req, 0, sizeof(g_req));
    memset(&g_last_power, 0, sizeof(g_last_power));
    memset(&g_last_battery, 0, sizeof(g_last_battery));
    memset(&g_last_work, 0, sizeof(g_last_work));
    memset(&g_work_at_ack, 0, sizeof(g_work_at_ack));
    memset(g_ack_seq, 0, sizeof(g_ack_seq));
    memset(g_ack_res, 0, sizeof(g_ack_res));
    memset(g_ack_count, 0, sizeof(g_ack_count));
    memset(g_power_history, 0, sizeof(g_power_history));
    g_power_hist_count = 0;
    g_running = false;
    reset_events();
}

int main(void) {
    /* 1 & 4 & 5: 启动前先上报、重启不重放旧请求 */
    reset_all();
    g_req.seq[PANEL_REQ_POWER] = 7;
    g_req.power = PANEL_ACTION_OFF;
    assert(panel_bridge_start() == 0);
    int idx_power = -1, idx_record = -1, idx_start = -1;
    for (int i = 0; i < g_event_count; ++i) {
        if (g_events[i].kind == EV_PANEL_SET_POWER && idx_power < 0) idx_power = i;
        if (g_events[i].kind == EV_PANEL_SET_RECORD && idx_record < 0) idx_record = i;
        if (g_events[i].kind == EV_PANEL_START && idx_start < 0) idx_start = i;
    }
    assert(idx_power >= 0 && idx_record >= 0 && idx_start > idx_power && idx_start > idx_record);
    assert(g_last_power.phase == PANEL_POWER_ON);

    reset_events();
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_POWER] == 0);
    for (int i = 0; i < g_event_count; ++i) {
        assert(g_events[i].kind != EV_SET_OP);
    }

    /* 6: 电池初值 0 视为无效；非 0 电量 + MP2762Info 电压(mV -> V) */
    assert(!g_last_battery.valid);
    g_battery_eq = 65;
    MP2762Info.batt_voltage = 8125.0f;
    panel_bridge_poll();
    assert(g_last_battery.valid);
    assert(g_last_battery.percent == 65);
    assert(fabsf(g_last_battery.voltage - 8.125f) < 1e-4f);

    /* 1 & 2: NTRIP 服务写 ServerDSPara.Switch.Enable，不动 CtrlPara.Version；
     *        电台写 sw 和 mode，不动 protocol；读取用 id 50 不用 49。
     *        请求信道与现值不同（旧代码未写 channel，写入方式待业务确认）时整体拒绝，
     *        不写入任何配置、不执行操作，也不把未生效的值回复为成功。 */
    g_ntrip_server.CtrlPara.Version = 0x55;
    g_ntrip_server.ServerDSPara.Switch.Enable = 0;
    g_radio.protocol = 0x77;
    g_radio.mode = 0x02;
    g_radio.channel = 5;
    g_id49_calls = 0;
    g_id50_calls = 0;
    g_req.seq[PANEL_REQ_WORK] = 1;
    g_req.work.base = 1;
    g_req.work.radio_on = 1;
    g_req.work.radio_protocol = 0x09;
    g_req.work.radio_channel = 3;
    g_req.work.ntrip_server = 1;
    reset_events();
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_WORK] == 1 && g_ack_res[PANEL_REQ_WORK] == -EOPNOTSUPP);
    assert(g_ntrip_server.CtrlPara.Version == 0x55 && g_ntrip_server.ServerDSPara.Switch.Enable == 0);
    assert(g_radio.sw == 0 && g_radio.mode == 0x02 && g_radio.protocol == 0x77 && g_radio.channel == 5);
    assert(g_work_mode == 0);
    for (int i = 0; i < g_event_count; ++i) {
        assert(g_events[i].kind != EV_SET_OP);
    }

    /* 信道与现值相同时按旧代码应用其余字段；成功时先上报业务实际值，再 ack。 */
    g_req.seq[PANEL_REQ_WORK] = 2;
    g_req.work.radio_channel = 5;
    reset_events();
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_WORK] == 2 && g_ack_res[PANEL_REQ_WORK] == 0);
    assert(g_ntrip_server.CtrlPara.Version == 0x55);
    assert(g_ntrip_server.ServerDSPara.Switch.Enable == 1);
    assert(g_radio.sw == 1);
    assert(g_radio.mode == 0x09);
    assert(g_radio.protocol == 0x77);
    assert(g_radio.channel == 5);
    assert(g_work_mode == 1);
    assert(g_id49_calls == 0 && g_id50_calls > 0);
    assert(g_last_work.valid && g_last_work.cfg.ntrip_server == 1);
    int work_i = -1, ack_i = -1;
    for (int i = 0; i < g_event_count; ++i) {
        if (g_events[i].kind == EV_PANEL_SET_WORK && work_i < 0) work_i = i;
        if (g_events[i].kind == EV_PANEL_ACK && g_events[i].arg == PANEL_REQ_WORK && ack_i < 0) ack_i = i;
    }
    assert(work_i >= 0 && ack_i > work_i);
    assert(g_work_at_ack.valid && g_work_at_ack.cfg.base == 1 && g_work_at_ack.cfg.radio_on == 1);
    assert(g_work_at_ack.cfg.radio_protocol == 0x09 && g_work_at_ack.cfg.radio_channel == 5);
    assert(g_work_at_ack.cfg.ntrip_server == 1);

    /* 录制间隔：编码未知，或请求“不限”而现值不是“不限”（写入值待业务确认）时如实拒绝，
     * 不写入配置、不执行操作。 */
    g_rec_cfg.RecInterval = 1.0f;
    g_req.seq[PANEL_REQ_RECORD] = 1;
    g_req.record.on = 1;
    g_req.record.type = 1;
    g_req.record.interval = 0xff;
    reset_events();
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_RECORD] == 1 && g_ack_res[PANEL_REQ_RECORD] == -EOPNOTSUPP);
    assert(g_rec_cfg.RecInterval == 1.0f && g_rec_cfg.FileType == 0 && g_rec_usr_state == 0);
    for (int i = 0; i < g_event_count; ++i) {
        assert(g_events[i].kind != EV_SET_OP && g_events[i].kind != EV_SET_REC_USR);
    }

    /* 现值已是“不限”时保持原值并受理。 */
    g_rec_cfg.RecInterval = 0.0f;
    g_req.seq[PANEL_REQ_RECORD] = 2;
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_RECORD] == 2 && g_ack_res[PANEL_REQ_RECORD] == 0);
    assert(g_rec_cfg.RecInterval == 0.0f && g_rec_cfg.FileType == 1 && g_rec_usr_state == 1);

    /* 3: 录制操作号为 ENTRY_REC1_OP (27)，顺序：SetMonitorOperate -> SetReceiverRecUsrState -> SetMonitorPara(19) */
    reset_events();
    g_req.seq[PANEL_REQ_RECORD] = 3;
    g_req.record.on = 1;
    g_req.record.type = 1;
    g_req.record.interval = 0x01;
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_RECORD] == 3 && g_ack_res[PANEL_REQ_RECORD] == 0);
    int op_i = -1, usr_i = -1, mon_i = -1;
    for (int i = 0; i < g_event_count; ++i) {
        if (g_events[i].kind == EV_SET_OP) {
            op_i = i;
            assert(g_events[i].arg == ENTRY_REC1_OP);
        }
        if (g_events[i].kind == EV_SET_REC_USR) {
            usr_i = i;
            assert(g_events[i].arg == 1);
        }
        if (g_events[i].kind == EV_SET_MON_19) {
            mon_i = i;
            assert(g_events[i].arg == 1);
        }
    }
    assert(op_i >= 0 && usr_i > op_i && mon_i > usr_i);

    /* 7: 关机失败时恢复 PANEL_POWER_ON 并重置 s_shutting_down */
    g_power_hist_count = 0;
    g_set_op_ret = -1;
    g_req.seq[PANEL_REQ_POWER] = 8;
    g_req.power = PANEL_ACTION_OFF;
    panel_bridge_poll();
    assert(g_ack_count[PANEL_REQ_POWER] == 1 && g_ack_res[PANEL_REQ_POWER] == -1);
    assert(g_power_hist_count == 2);
    assert(g_power_history[0].phase == PANEL_POWER_SHUTTING);
    assert(g_power_history[1].phase == PANEL_POWER_ON);
    assert(g_last_power.phase == PANEL_POWER_ON);

    /* 确认 s_shutting_down 已清零：业务主动置 PowerOff 后仍可进入 SHUTTING */
    g_power_off = 1;
    panel_bridge_poll();
    assert(g_last_power.phase == PANEL_POWER_SHUTTING);

    assert(panel_bridge_stop() == 0);
    printf("panel_bridge_test: ALL PASSED\n");
    return 0;
}
