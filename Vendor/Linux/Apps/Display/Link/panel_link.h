#pragma once

/**
 * Survey（业务，C）与前面板（显示、按键）在同一进程内的接口。业务代码只需要包含本文件。
 *
 * 全部状态保存在一个 panel_info_t 中，由面板内部加锁，按域读写：
 *
 *   业务 -> 面板  panel_set_*()        上报某一域的当前值，整域覆盖
 *   面板 -> 业务  panel_get_request()  取用户在屏上的操作，由 seq 判断是否有新请求
 *   业务 -> 面板  panel_ack()          处理完请求后回复结果
 *
 * 除 panel_start()/panel_stop() 外均可在任意线程调用，只做一次内存拷贝，不等待刷屏；不可在信号处理函数中调用。
 * 每个域固定由一个线程上报：两个线程写同一域时，后写的会整域覆盖先写的。
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 业务 -> 面板。全零表示“没有数据”，屏上显示 N/A；链路中断时应上报 valid=false ---- */

typedef enum {
    PANEL_POWER_OFF = 0,      /* 待机：显示开机页，等待用户长按开机 */
    PANEL_POWER_ON = 1,       /* 正常运行 */
    PANEL_POWER_SHUTTING = 2, /* 正在关机，之后须进入 PANEL_POWER_OFF 或断电，不能取消 */
} panel_power_phase_t;

typedef enum {
    PANEL_CAUSE_USER = 0,
    PANEL_CAUSE_HOST = 1, /* 业务自行决定关机，例如远程命令 */
    PANEL_CAUSE_LOW_BATTERY = 2,
    PANEL_CAUSE_FORCED = 3,
} panel_power_cause_t;

typedef struct {
    uint8_t phase; /* panel_power_phase_t */
    uint8_t cause; /* panel_power_cause_t，仅 PANEL_POWER_SHUTTING 时使用 */
} panel_power_t;

typedef struct {
    bool valid;
    bool external_power;
    uint8_t percent; /* 0..100 */
    uint8_t charge;  /* 0 未充电，1 普通充电，2 快充 */
    float voltage;   /* V */
    bool temperature_valid;
    float temperature; /* °C */
    bool current_valid;
    int16_t current_ma; /* 平均电流，充电为正 */
} panel_battery_t;

typedef struct {
    bool valid;  /* 接收机有数据；是否已定位看 fix */
    uint8_t fix; /* 0 未定位，1 单点，4 固定，5 浮点 */
    uint8_t satellites_used, satellites_tracked;
    bool constellations_valid; /* 以下各星座卫星数有效 */
    uint8_t gps, bds, glonass, galileo, sbas, qzss, irnss;
    double latitude, longitude; /* 度 */
    double altitude;            /* m */
} panel_gnss_t;

/* 工作配置：既是业务上报的当前值，也是用户请求的内容 */
typedef struct {
    uint8_t base;           /* 0 移动站，1 基站 */
    uint8_t radio_on;       /* 0/1 */
    uint8_t radio_protocol; /* 协议编码，与 HC32 面板协议相同：1 2 4 5 9 10 13 16 */
    uint8_t radio_channel;  /* 0 自定义，1..9 预设信道 */
    uint8_t ntrip_server;   /* 0/1，网络基站 */
} panel_work_cfg_t;

typedef struct {
    bool valid;
    panel_work_cfg_t cfg;
} panel_work_t;

/* 屏上按当前角色显示一组：开启 Server 时显示 server_*，否则 client_on 时显示 client_* */
typedef struct {
    bool client_on;
    uint8_t server_ip[4], client_ip[4];
    char server_mountpoint[33], client_mountpoint[33];
} panel_ntrip_t;

typedef struct {
    uint8_t on;       /* 0/1 */
    uint8_t type;     /* 1 XYZ，2 RINEX */
    uint8_t interval; /* 0xff 不限，0x00 15min，0x01 1h，0x02 2h，0x04 4h，0x18 24h */
} panel_record_cfg_t;

typedef struct {
    bool valid;
    panel_record_cfg_t cfg;
    float space_mb;
    char name[17]; /* 当前文件名 */
} panel_record_t;

typedef struct {
    bool valid;
    bool switchable; /* 允许在屏上开关 */
    bool on;
    bool station; /* true STA，false AP */
    uint8_t ip[4];
    char ssid[33]; /* 屏上最多显示前 16 字节 */
} panel_wifi_t;

typedef struct {
    bool valid; /* 时间已同步 */
    uint8_t hour, minute, second;
} panel_clock_t;

typedef struct {
    bool valid;
    char firmware[16], hardware[16], build[24];
} panel_device_t;

/* ---- 面板 -> 业务 ---- */

typedef enum {
    PANEL_REQ_WORK = 0,
    PANEL_REQ_RECORD = 1,
    PANEL_REQ_WIFI = 2,
    PANEL_REQ_POWER = 3,
    PANEL_REQ_COUNT = 4,
} panel_req_t;

typedef enum {
    PANEL_ACTION_OFF = 0,
    PANEL_ACTION_REBOOT = 1,
    PANEL_ACTION_ON = 2,
} panel_power_action_t;

typedef struct {
    uint32_t seq[PANEL_REQ_COUNT]; /* 每次操作加 1，0 表示从未请求；只与自己处理过的值比较是否相等 */
    panel_work_cfg_t work;
    panel_record_cfg_t record;
    uint8_t wifi_on; /* 0/1 */
    uint8_t power;   /* panel_power_action_t */
} panel_request_t;

typedef struct {
    uint32_t seq;   /* 已回复的请求序号 */
    int32_t result; /* 0 成功，其他值为失败 */
} panel_ack_t;

/* 面板与业务交换的全部数据 */
typedef struct {
    panel_power_t power;
    panel_battery_t battery;
    panel_gnss_t gnss;
    panel_work_t work;
    panel_ntrip_t ntrip;
    panel_record_t record;
    panel_wifi_t wifi;
    panel_clock_t clock;
    panel_device_t device;
    panel_request_t request;
    panel_ack_t ack[PANEL_REQ_COUNT];
} panel_info_t;

/* ---- 数据：任意线程 ---- */

void panel_set_power(const panel_power_t* value);
void panel_set_battery(const panel_battery_t* value);
void panel_set_gnss(const panel_gnss_t* value);
void panel_set_work(const panel_work_t* value);
void panel_set_ntrip(const panel_ntrip_t* value);
void panel_set_record(const panel_record_t* value);
void panel_set_wifi(const panel_wifi_t* value);
void panel_set_clock(const panel_clock_t* value);
void panel_set_device(const panel_device_t* value);

/** 取当前请求；seq[which] 与上次处理的不同即为新请求。 */
void panel_get_request(panel_request_t* out);

/**
 * 回复请求。成功时先用 panel_set_*() 上报新值再回复，屏上不会闪回旧值。
 * seq 填取到的 request.seq[which]；用户已发出更新的请求时，对旧请求的回复被忽略。
 * 约 16 s 未回复按失败处理，屏上恢复为业务上报的值。
 */
void panel_ack(panel_req_t which, uint32_t seq, int32_t result);

/* ---- 面板线程：由同一个线程启停 ---- */

/** 日志输出，在面板线程调用；level：0 调试，1 信息，2 警告，3 错误。回调中不可启停面板。 */
typedef void (*panel_log_t)(int level, const char* module, const char* message);

typedef struct {
    const char* board; /* 板型预设，NULL 为打样板 sample */
    /* 按键来源，写法同 display_app --input，NULL 用板型预设。
     * sysfs:54,GPIO1_C7 模式要求业务先导出电源键，再调用 panel_start。 */
    const char* input;
    panel_log_t log;   /* NULL 输出到 stderr */
} panel_config_t;

/**
 * 打开屏幕和按键并启动面板线程，应用初始化后返回；config 可为 NULL。
 * 返回 0 成功；-1 失败并设置 errno，此时业务可以不带面板继续运行。
 * 面板线程屏蔽全部信号，不影响业务的信号处理。
 */
int panel_start(const panel_config_t* config);

/** 面板线程是否在运行；设备读写出错或内部致命错误后变为 false，不影响业务。 */
bool panel_running(void);

/**
 * 通知面板退出并等待其释放设备，屏幕保留最后一帧。返回 0；线程停住或 3 s 内未退出时返回 -1（ETIMEDOUT）。
 * 超时后可再次尝试回收，回收成功前不能启动。致命错误停住的线程须重启进程才能恢复。
 */
int panel_stop(void);

#ifdef __cplusplus
}
#endif
