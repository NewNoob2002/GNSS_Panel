/**
 * 业务程序接入 libpanel_link.a 的桥接模板（纯 C17）。
 *
 * 使用说明：
 * 1. 下方包含的业务头文件名称请按实际工程调整。
 * 2. 所有标注“待业务确认”的 ID、字段含义、单位或枚举均来自旧二进制分析，
 *    未经业务源码确认，接入时请逐项核对；不确定取值时默认上报 valid=false。
 * 3. 本模板不在面板回调或持锁期间做耗时操作；SetMonitorOperate 前采用非阻塞
 *    检查（OP_EXE 时留待下一轮主循环再试），严禁死循环等待。
 */

#include "panel_bridge.h"

#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <string.h>

#include "panel_link.h"

/* 请替换为业务工程实际头文件；本仓库仅用 stub/survey_bridge_stub.h 做编译检查（不随包交付） */
#ifdef PANEL_BRIDGE_USE_REPO_STUB
#include "survey_bridge_stub.h"
#else
#include "sharememory.h"
/* 全局电源芯片信息（旧 ELF：mp2762.c 定义，batt_voltage 单位 mV）；待业务确认头文件声明 */
extern MP2762Para MP2762Info;
#endif

/* ---- 共享内存参数 ID（由旧 ELF 推断，全部需与业务源码核对） ---- */

/* GetMonitorParaFromShareMemory ID（依据 d_GetMonitorParaFromShareMemory 跳转表与偏移） */
#define SM_MON_TEMPERATURE   1  /* signed char, 偏移 1, 单位 °C；待业务确认有效范围 */
#define SM_MON_BATTERY_EQ    30 /* unsigned char, 偏移 2, 电量百分比；待业务确认是否 0..100 */
#define SM_MON_POWER_SUPPLY  31 /* unsigned char, 偏移 0；待业务确认取值含义（外接电源/电池） */
#define SM_MON_POWER_OFF     34 /* unsigned char, 偏移 34425；待业务确认与 SetMonitorPara(32) 差异 */
#define SM_MON_CHARGE_STATE  36 /* unsigned char, 偏移 34464；待业务确认与 panel_battery_t.charge 对应关系 */
#define SM_MON_DSPARA_UPDATE 19 /* unsigned char, 偏移 13337；待业务确认旧代码录制后置 1 是否必需 */

/* GetGNSSInfoFromShareMemory ID（依据 d_GetGNSSInfoFromShareMemory 跳转表与偏移） */
#define SM_GNSS_GGA 5 /* GGAInfo, 偏移 8888, 72 字节 */
#define SM_GNSS_ZDA 6 /* ZDAInfo, 偏移 8960, 12 字节 */

/* GetReceiverConfigParaFromShareMemory / SetReceiverConfigParaToShareMemory ID */
#define SM_CFG_HW_VERSION   1  /* HWVersion[8], 偏移 16 */
#define SM_CFG_SW_VERSION   2  /* SWVersion[16], 偏移 24 */
#define SM_CFG_SW_DATE      8  /* SWDate[11], 偏移 120 */
#define SM_CFG_WORK_MODE    23 /* WorkMode, 偏移 327；已确认 ID */
#define SM_CFG_DATACALL     36 /* DataCallConfig, 偏移 348, 101 字节；已确认 ID */
#define SM_CFG_REC_CONF0    40 /* RecFileConfig RecConf[0], 偏移 608, 624 字节；待业务确认是否固定用 0 号槽 */
#define SM_CFG_NTRIP_CLIENT 48 /* NtripClientConfig, 偏移 13192, 156 字节；已确认 ID */
#define SM_CFG_NTRIP_SERVER 50 /* NtripServerConfig, 偏移 13348, 1264 字节（含 ServerDSPara）；id 49 仅含前 156 字节 CtrlPara */
#define SM_CFG_WLAN         56 /* WlanConfig, 偏移 16348, 152 字节；待业务确认 */
#define SM_CFG_RADIO        57 /* RadioConfig, 偏移 16500, 1148 字节；已确认 ID */

/* 录制操作号：旧面板反汇编 1ada8 明确调用 ENTRY_REC1_OP (27) */
#ifndef PANEL_BRIDGE_REC_OP
#define PANEL_BRIDGE_REC_OP ENTRY_REC1_OP
#endif

static uint32_t s_handled_seq[PANEL_REQ_COUNT];
static bool s_shutting_down;

static void copy_cstr(char *dst, size_t dst_size, const void *src, size_t src_size) {
    if (dst_size == 0) {
        return;
    }
    const size_t n = strnlen((const char *)src, src_size);
    const size_t copy_len = n < dst_size - 1 ? n : dst_size - 1;
    memcpy(dst, src, copy_len);
    dst[copy_len] = '\0';
}

static void ip_u32_to_u8(uint8_t dst[4], const unsigned int src[4]) {
    for (int i = 0; i < 4; ++i) {
        dst[i] = (uint8_t)(src[i] & 0xffU);
    }
}

/* Domain 来自共享内存，不保证以 NUL 结尾：按字段长度读取，解析失败时保持原值。 */
static void parse_ipv4_domain(uint8_t dst[4], const unsigned char *domain, size_t size) {
    char text[INET_ADDRSTRLEN];
    const size_t length = strnlen((const char *)domain, size);
    if (length < sizeof(text)) {
        memcpy(text, domain, length);
        text[length] = '\0';
        (void)inet_pton(AF_INET, text, dst);
    }
}

/* RecInterval(float) <-> 面板间隔编码；依据旧面板反汇编 0.15/1/2/4/24 */
static uint8_t rec_interval_to_code(float interval) {
    const float eps = 1e-3f;
    if (interval > 0.15f - eps && interval < 0.15f + eps) return 0x00; /* 15min */
    if (interval > 1.0f - eps && interval < 1.0f + eps) return 0x01;   /* 1h */
    if (interval > 2.0f - eps && interval < 2.0f + eps) return 0x02;   /* 2h */
    if (interval > 4.0f - eps && interval < 4.0f + eps) return 0x04;   /* 4h */
    if (interval > 24.0f - eps && interval < 24.0f + eps) return 0x18; /* 24h */
    return 0xff; /* 待业务确认：其他值或 0 是否代表不限 */
}

static bool rec_code_to_interval(uint8_t code, float *out) {
    switch (code) {
        case 0x00: *out = 0.15f; return true;
        case 0x01: *out = 1.0f; return true;
        case 0x02: *out = 2.0f; return true;
        case 0x04: *out = 4.0f; return true;
        case 0x18: *out = 24.0f; return true;
        case 0xff:
            /* 待业务确认：“不限”在 RecFileConfig.RecInterval 中应写 0.0f 还是保持原值 */
            return false;
        default:
            return false;
    }
}

/* ---- 状态上报 ---- */

static void report_battery(void) {
    panel_battery_t bat = {0};
    unsigned char eq = 0;
    signed char temp = 0;

    /* 待业务确认：业务主循环约 60 轮后才首次读电量，共享内存初值 0 表示未读到，
     * 读到非 0 之前按无效处理，避免误触发低电量提示；若需支持真实 0% 请由业务提供有效标志。 */
    if (GetMonitorParaFromShareMemory(SM_MON_BATTERY_EQ, &eq) == 0 && eq > 0U && eq <= 100U) {
        bat.valid = true;
        bat.percent = eq;
    }

    if (GetMonitorParaFromShareMemory(SM_MON_TEMPERATURE, &temp) == 0 && temp >= -40 && temp <= 125) {
        bat.temperature_valid = true;
        bat.temperature = (float)temp;
    }

    /* 待业务确认：SM_MON_POWER_SUPPLY (id 31) 与 SM_MON_CHARGE_STATE (id 36) 枚举未确认，暂不猜测 */
    bat.external_power = false;
    bat.charge = 0;

    /* 旧 ELF 中 MP2762Info.batt_voltage 单位为 mV（日志格式 "Battery voltage: %fmV"）；充放电电流方向未确认，保持无效 */
    if (isfinite(MP2762Info.batt_voltage) && MP2762Info.batt_voltage > 0.0f) {
        bat.voltage = MP2762Info.batt_voltage / 1000.0f;
    } else {
        bat.voltage = 0.0f;
    }
    bat.current_valid = false;
    bat.current_ma = 0;

    panel_set_battery(&bat);
}

static void report_gnss(void) {
    panel_gnss_t gnss = {0};
    GGAInfo gga;
    memset(&gga, 0, sizeof(gga));

    if (GetGNSSInfoFromShareMemory(SM_GNSS_GGA, &gga) == 0 && gga.available != 0) {
        gnss.valid = true;
        /* 待业务确认：gga.fix_status 与 panel_gnss_t.fix (0/1/4/5) 是否完全一致，DGPS(2) 如何映射 */
        gnss.fix = gga.fix_status;
        gnss.satellites_used = gga.fix_satellite > 255U ? 255U : (uint8_t)gga.fix_satellite;
        /* 待业务确认：未见已解析的跟踪星数与各星座卫星数字段，暂保持 0 / false */
        gnss.satellites_tracked = 0;
        gnss.constellations_valid = false;
        /* 待业务确认：gga.latitude/longitude 是否已是带符号十进制度（旧面板直接按 double 转发） */
        gnss.latitude = gga.latdir == 'S' ? -gga.latitude : gga.latitude;
        gnss.longitude = gga.londir == 'W' ? -gga.longitude : gga.longitude;
        /* 待业务确认：屏上显示海拔 (altitude) 还是椭球高 (altitude + undulation)；旧面板使用后者 */
        gnss.altitude = gga.altitude;
    }

    panel_set_gnss(&gnss);
}

static void report_work_and_ntrip(void) {
    panel_work_t work = {0};
    panel_ntrip_t ntrip = {0};
    unsigned char work_mode = 0;
    RadioConfig radio;
    NtripClientConfig client;
    NtripServerConfig server;
    memset(&radio, 0, sizeof(radio));
    memset(&client, 0, sizeof(client));
    memset(&server, 0, sizeof(server));

    const bool mode_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_WORK_MODE, &work_mode) == 0;
    const bool radio_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_RADIO, &radio) == 0;
    const bool client_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_NTRIP_CLIENT, &client) == 0;
    const bool server_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_NTRIP_SERVER, &server) == 0;

    if (mode_ok && radio_ok) {
        work.valid = true;
        /* 待业务确认：WorkMode 是否为 0 移动站 / 1 基站 */
        work.cfg.base = work_mode != 0U ? 1U : 0U;
        work.cfg.radio_on = radio.sw != 0U ? 1U : 0U;
        /* 旧代码 1affc/1b000 写入 sw(偏移 8) 与 mode(偏移 10)，未写入 protocol(偏移 11)；
         * 待业务确认：RadioConfig.mode 编码是否与 HC32 协议编码 1/2/4/5/9/10/13/16 一致。 */
        work.cfg.radio_protocol = radio.mode;
        /* 旧代码读取侧(1b75c)读取 channel(偏移 9)，写入侧未改写 channel；待业务确认是否保留上报 */
        work.cfg.radio_channel = radio.channel;
        /* 旧代码 1af64 写入偏移 156（ServerDSPara.Switch.Enable），不可改写 CtrlPara.Version（偏移 0） */
        work.cfg.ntrip_server = server_ok && server.ServerDSPara.Switch.Enable != 0U ? 1U : 0U;
    }

    if (server_ok) {
        if (server.CtrlPara.CasterIP[0] != 0U) {
            ip_u32_to_u8(ntrip.server_ip, server.CtrlPara.CasterIP);
        } else {
            parse_ipv4_domain(ntrip.server_ip, server.CtrlPara.Domain, sizeof(server.CtrlPara.Domain));
        }
        copy_cstr(ntrip.server_mountpoint, sizeof(ntrip.server_mountpoint),
                  server.CtrlPara.MountPoint, sizeof(server.CtrlPara.MountPoint));
    }

    if (client_ok) {
        ntrip.client_on = client.ClientEnable != 0U;
        if (client.ServerIP[0] != 0U) {
            ip_u32_to_u8(ntrip.client_ip, client.ServerIP);
        } else {
            parse_ipv4_domain(ntrip.client_ip, client.Domain, sizeof(client.Domain));
        }
        copy_cstr(ntrip.client_mountpoint, sizeof(ntrip.client_mountpoint),
                  client.MountPoint, sizeof(client.MountPoint));
    }

    panel_set_work(&work);
    panel_set_ntrip(&ntrip);
}

static void report_record(void) {
    panel_record_t rec = {0};
    RecFileConfig cfg;
    memset(&cfg, 0, sizeof(cfg));

    if (GetReceiverConfigParaFromShareMemory(SM_CFG_REC_CONF0, &cfg) == 0) {
        rec.valid = true;
        rec.cfg.on = GetReceiverRecUsrState(1) != 0U ? 1U : 0U;
        /* 待业务确认：FileType 取值是否与 1 XYZ / 2 RINEX 一致 */
        rec.cfg.type = cfg.FileType;
        rec.cfg.interval = rec_interval_to_code(cfg.RecInterval);
        /* 待业务确认：RecFreeSpace 单位是否为 MB（还是 GB / KB） */
        rec.space_mb = cfg.RecFreeSpace;
        copy_cstr(rec.name, sizeof(rec.name), cfg.RecFolderName, sizeof(cfg.RecFolderName));
    }

    panel_set_record(&rec);
}

static void report_wifi(void) {
    panel_wifi_t wifi = {0};
    WlanConfig wlan;
    memset(&wlan, 0, sizeof(wlan));

    if (GetReceiverConfigParaFromShareMemory(SM_CFG_WLAN, &wlan) == 0) {
        wifi.valid = true;
        /* 待业务确认：是否允许屏上开关 Wi-Fi */
        wifi.switchable = true;
        wifi.on = wlan.sw != 0U;
        /* 待业务确认：WlanConfig.mode 极性（0 AP / 1 STA 还是相反），暂按非 0 为 STA */
        wifi.station = wlan.mode != 0U;
        ip_u32_to_u8(wifi.ip, wlan.ip);
        const unsigned char *ssid = wifi.station ? wlan.sta_ssid : wlan.ap_ssid;
        const size_t ssid_size = wifi.station ? sizeof(wlan.sta_ssid) : sizeof(wlan.ap_ssid);
        copy_cstr(wifi.ssid, sizeof(wifi.ssid), ssid, ssid_size);
    }

    panel_set_wifi(&wifi);
}

static void report_clock(void) {
    /* 待业务确认：时钟来源（GNSS GGA/ZDA UTC 或系统本地时间）与时区换算规则未确认，先上报无效 */
    const panel_clock_t clock = {.valid = false, .hour = 0, .minute = 0, .second = 0};
    panel_set_clock(&clock);
}

static void report_device(void) {
    panel_device_t dev = {0};
    unsigned char hw[8] = {0};
    unsigned char sw[16] = {0};
    unsigned char date[11] = {0};

    const bool hw_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_HW_VERSION, hw) == 0;
    const bool sw_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_SW_VERSION, sw) == 0;
    const bool date_ok = GetReceiverConfigParaFromShareMemory(SM_CFG_SW_DATE, date) == 0;

    if (hw_ok || sw_ok || date_ok) {
        dev.valid = true;
        if (sw_ok) copy_cstr(dev.firmware, sizeof(dev.firmware), sw, sizeof(sw));
        if (hw_ok) copy_cstr(dev.hardware, sizeof(dev.hardware), hw, sizeof(hw));
        if (date_ok) copy_cstr(dev.build, sizeof(dev.build), date, sizeof(date));
    }

    panel_set_device(&dev);
}

static void report_all(void) {
    report_battery();
    report_gnss();
    report_work_and_ntrip();
    report_record();
    report_wifi();
    report_clock();
    report_device();
}

/* ---- 请求处理（非阻塞：OP_EXE 时留待下一轮再试） ---- */

static bool operate_busy(void) {
    return GetMonitorOperateState() == OP_EXE;
}

static int apply_work_request(const panel_work_cfg_t *cfg) {
    unsigned char work_mode = cfg->base ? 1U : 0U; /* 待业务确认：WorkMode 编码 */
    RadioConfig radio;
    NtripServerConfig server;
    memset(&radio, 0, sizeof(radio));
    memset(&server, 0, sizeof(server));

    if (GetReceiverConfigParaFromShareMemory(SM_CFG_RADIO, &radio) != 0 ||
        GetReceiverConfigParaFromShareMemory(SM_CFG_NTRIP_SERVER, &server) != 0) {
        return -1;
    }
    /* 旧代码未写 channel（偏移 9），写入方式待业务确认：请求信道与现值不同则整体拒绝，
     * 不做部分应用，也不把未生效的值回复为成功。 */
    if (cfg->radio_channel != radio.channel) {
        return -EOPNOTSUPP;
    }

    radio.sw = cfg->radio_on ? 1U : 0U;
    if (cfg->radio_on) {
        /* 旧代码 1b000 写 RadioConfig.mode（偏移 10），不写 protocol（偏移 11）；编码待业务确认。 */
        radio.mode = cfg->radio_protocol;
    }
    /* 旧代码 1af64 写 NtripServerConfig 偏移 156，即 ServerDSPara.Switch.Enable；严禁改动 CtrlPara.Version（偏移 0） */
    server.ServerDSPara.Switch.Enable = cfg->ntrip_server ? 1U : 0U;

    if (SetReceiverConfigParaToShareMemory(SM_CFG_WORK_MODE, &work_mode) != 0 ||
        SetReceiverConfigParaToShareMemory(SM_CFG_RADIO, &radio) != 0 ||
        SetReceiverConfigParaToShareMemory(SM_CFG_NTRIP_SERVER, &server) != 0) {
        return -1;
    }

    /* 待业务确认：旧面板切换工作模式后调用 ENTRY_X1PRO_MODE_OP (80)，但在当前反汇编中
     * 该条目落入 default 分支，请业务确认实际应调用 ENTRY_WMODE_OP(12) 还是 80。 */
    if (SetMonitorOperate(ENTRY_X1PRO_MODE_OP) != 0) {
        return -1;
    }
    return 0;
}

static int apply_record_request(const panel_record_cfg_t *cfg) {
    RecFileConfig rec;
    memset(&rec, 0, sizeof(rec));
    if (GetReceiverConfigParaFromShareMemory(SM_CFG_REC_CONF0, &rec) != 0) {
        return -1;
    }

    if (cfg->on) {
        float interval = 0.0f;
        if (rec_code_to_interval(cfg->interval, &interval)) {
            rec.RecInterval = interval;
        } else if (cfg->interval != 0xff || rec_interval_to_code(rec.RecInterval) != 0xff) {
            return -EOPNOTSUPP; /* 待业务确认“不限”的写入值；已有不限时可保留。 */
        }
        rec.FileType = cfg->type; /* 待业务确认：FileType 取值 */
        if (SetReceiverConfigParaToShareMemory(SM_CFG_REC_CONF0, &rec) != 0) {
            return -1;
        }
    }

    /* 按旧代码 1ada8..1adcc 顺序执行：SetMonitorOperate(27) -> SetReceiverRecUsrState -> SetMonitorPara(19) */
    if (SetMonitorOperate(PANEL_BRIDGE_REC_OP) != 0) {
        return -1;
    }
    SetReceiverRecUsrState(1, cfg->on ? 1U : 0U);
    unsigned char updated = 1U;
    (void)SetMonitorParaToShareMemory(SM_MON_DSPARA_UPDATE, &updated);
    return 0;
}

static int apply_wifi_request(uint8_t on) {
    WlanConfig wlan;
    memset(&wlan, 0, sizeof(wlan));
    if (GetReceiverConfigParaFromShareMemory(SM_CFG_WLAN, &wlan) != 0) {
        return -1;
    }
    wlan.sw = on ? 1U : 0U;
    if (SetReceiverConfigParaToShareMemory(SM_CFG_WLAN, &wlan) != 0) {
        return -1;
    }
    if (SetMonitorOperate(ENTRY_WLAN_OP) != 0) {
        return -1;
    }
    return 0;
}

static void handle_requests(void) {
    panel_request_t req;
    panel_get_request(&req);

    if (req.seq[PANEL_REQ_POWER] != s_handled_seq[PANEL_REQ_POWER]) {
        const uint32_t seq = req.seq[PANEL_REQ_POWER];
        if (req.power == PANEL_ACTION_ON) {
            /* 待业务确认：若业务启动后直接上报 PANEL_POWER_ON，此处仅作待机唤醒兜底 */
            s_shutting_down = false;
            const panel_power_t power = {PANEL_POWER_ON, PANEL_CAUSE_USER};
            panel_set_power(&power);
            s_handled_seq[PANEL_REQ_POWER] = seq;
            panel_ack(PANEL_REQ_POWER, seq, 0);
            return;
        }
        if (operate_busy()) {
            return; /* 忙则下轮重试，不阻塞主循环 */
        }
        if (req.power == PANEL_ACTION_OFF) {
            s_shutting_down = true;
            const panel_power_t power = {PANEL_POWER_SHUTTING, PANEL_CAUSE_USER};
            panel_set_power(&power);
            const int rc = SetMonitorOperate(ENTRY_SHUTDOWN_OP);
            if (rc != 0) {
                /* 受理失败时恢复为运行态，避免屏幕永久停在 SHUTTING */
                s_shutting_down = false;
                const panel_power_t on = {PANEL_POWER_ON, PANEL_CAUSE_USER};
                panel_set_power(&on);
            }
            s_handled_seq[PANEL_REQ_POWER] = seq;
            panel_ack(PANEL_REQ_POWER, seq, rc);
            return;
        }
        if (req.power == PANEL_ACTION_REBOOT) {
            /* 待业务确认：d_oper 中 ENTRY_RESTART_OP (40) 会同时调用 GNSS_OEMFreset，确认是否预期 */
            const int rc = SetMonitorOperate(ENTRY_RESTART_OP);
            s_handled_seq[PANEL_REQ_POWER] = seq;
            panel_ack(PANEL_REQ_POWER, seq, rc);
            return;
        }
        s_handled_seq[PANEL_REQ_POWER] = seq;
        panel_ack(PANEL_REQ_POWER, seq, -1);
        return;
    }

    if (req.seq[PANEL_REQ_WORK] != s_handled_seq[PANEL_REQ_WORK] && !operate_busy()) {
        const uint32_t seq = req.seq[PANEL_REQ_WORK];
        const int rc = apply_work_request(&req.work);
        if (rc == 0) {
            report_work_and_ntrip(); /* 先上报从业务读取的值，再 ack */
        }
        s_handled_seq[PANEL_REQ_WORK] = seq;
        panel_ack(PANEL_REQ_WORK, seq, rc);
    }

    if (req.seq[PANEL_REQ_RECORD] != s_handled_seq[PANEL_REQ_RECORD] && !operate_busy()) {
        const uint32_t seq = req.seq[PANEL_REQ_RECORD];
        const int rc = apply_record_request(&req.record);
        if (rc == 0) {
            report_record();
        }
        s_handled_seq[PANEL_REQ_RECORD] = seq;
        panel_ack(PANEL_REQ_RECORD, seq, rc);
    }

    if (req.seq[PANEL_REQ_WIFI] != s_handled_seq[PANEL_REQ_WIFI] && !operate_busy()) {
        const uint32_t seq = req.seq[PANEL_REQ_WIFI];
        const int rc = apply_wifi_request(req.wifi_on);
        if (rc == 0) {
            report_wifi();
        }
        s_handled_seq[PANEL_REQ_WIFI] = seq;
        panel_ack(PANEL_REQ_WIFI, seq, rc);
    }
}

/* ---- 对外入口 ---- */

int panel_bridge_start(void) {
    /* 以当前 PanelStore 中的请求序号为基线，避免 panel_stop() 后重启时重放旧请求 */
    panel_request_t current;
    panel_get_request(&current);
    memcpy(s_handled_seq, current.seq, sizeof(s_handled_seq));
    s_shutting_down = false;

    /* 启动面板线程之前先上报电源与各域状态，避免首屏闪现无数据 */
    const panel_power_t power = {PANEL_POWER_ON, PANEL_CAUSE_USER};
    panel_set_power(&power);
    report_all();

    const panel_config_t cfg = {
        .board = NULL,
        .input = PANEL_BRIDGE_INPUT,
        .log = NULL,
    };

    /* 须在业务完成 GPIO 初始化（sysfs 导出 GPIO54）之后调用 */
    return panel_start(&cfg);
}

void panel_bridge_poll(void) {
    if (!panel_running()) {
        return;
    }
    if (!s_shutting_down) {
        unsigned char power_off = 0;
        if (GetMonitorParaFromShareMemory(SM_MON_POWER_OFF, &power_off) == 0 && power_off != 0U) {
            s_shutting_down = true;
            const panel_power_t power = {PANEL_POWER_SHUTTING, PANEL_CAUSE_HOST};
            panel_set_power(&power);
        }
    }
    handle_requests();
    report_all();
}

bool panel_bridge_running(void) {
    return panel_running();
}

int panel_bridge_stop(void) {
    return panel_stop();
}
