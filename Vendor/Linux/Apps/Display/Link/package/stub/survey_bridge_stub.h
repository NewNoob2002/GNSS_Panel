#pragma once

/**
 * 仅供本仓库对 panel_bridge.c 执行编译检查使用的最小桩头文件。
 * 本文件由旧 ELF 调试信息裁剪而来，不是官方业务头文件，**不随交付包分发给业务使用**。
 */

typedef struct tag_GGAInfo_s {
    float utc;
    double latitude;
    unsigned char latdir;
    double longitude;
    unsigned char londir;
    unsigned char fix_status;
    unsigned short fix_satellite;
    float hdop;
    double altitude;
    unsigned char alt_unit;
    float undulation;
    unsigned char und_unit;
    unsigned char age;
    unsigned int station_id;
    unsigned char checksum;
    unsigned char available;
} GGAInfo;

typedef struct tag_RecFileConfig {
    unsigned char RecFolderName[17];
    unsigned char MarkName[13];
    unsigned char FileType;
    unsigned char RecMode;
    float RecInterval;
    unsigned int RecMaxSpace;
    float RecFreeSpace;
    unsigned char RecCircular;
} RecFileConfig;

typedef struct tag_RadioConfig_s {
    float rx_freq;
    float tx_freq;
    unsigned char sw;
    unsigned char channel;
    unsigned char mode;
    unsigned char protocol;
    unsigned char power;
    unsigned char fec;
    unsigned char air_baudrate;
    unsigned char model[12];
    unsigned char sv[12];
} RadioConfig;

typedef struct tag_WlanConfig_s {
    unsigned char sw;
    unsigned char mode;
    unsigned char ap_ssid[33];
    unsigned char ap_pwd[33];
    unsigned char sta_ssid[33];
    unsigned char key_type;
    unsigned char sta_pwd[33];
    unsigned int ip[4];
} WlanConfig;

typedef struct tag_NtripClient {
    unsigned char ClientEnable;
    unsigned char Domain[65];
    unsigned int ServerIP[4];
    unsigned int ServerPort;
    unsigned char UserName[17];
    unsigned char UserPwd[17];
    unsigned char MountPoint[33];
} NtripClientConfig;

typedef struct tag_NtripServer_Ctrl {
    unsigned char Version;
    unsigned char Domain[65];
    unsigned int CasterIP[4];
    unsigned int CasterPort;
    unsigned char UserName[17];
    unsigned char UserPwd[17];
    unsigned char MountPoint[33];
} NtripServerCtrl;

typedef struct tag_MsgSwitchCtrl_s {
    unsigned char Enable;
    unsigned char Type;
} MsgSwitchPara;

typedef struct tag_DiffDataStreamPara_s {
    MsgSwitchPara Switch;
} DiffDSPara;

typedef struct tag_NtripServer {
    NtripServerCtrl CtrlPara;
    DiffDSPara ServerDSPara;
} NtripServerConfig;

typedef struct tag_MP2762Para_s {
    float batt_voltage;
} MP2762Para;

extern MP2762Para MP2762Info;

enum OPERATE_ENTRY {
    ENTRY_REC1_OP = 27,
    ENTRY_RESTART_OP = 40,
    ENTRY_SHUTDOWN_OP = 41,
    ENTRY_REC1_STATE_OP = 42,
    ENTRY_WLAN_OP = 54,
    ENTRY_X1PRO_MODE_OP = 80,
};

enum OPERATE_STATE {
    OP_FAILED = -1,
    OP_COMPLETE = 0,
    OP_ENABLE = 1,
    OP_EXE = 2,
    OP_SUCCESS = 3,
};

int GetGNSSInfoFromShareMemory(unsigned char id, void *out);
int GetMonitorParaFromShareMemory(unsigned char id, void *out);
int SetMonitorParaToShareMemory(unsigned char id, void *in);
int GetReceiverConfigParaFromShareMemory(unsigned char id, void *out);
int SetReceiverConfigParaToShareMemory(unsigned char id, void *in);
unsigned char GetReceiverRecUsrState(unsigned char index);
void SetReceiverRecUsrState(unsigned char index, unsigned char state);
enum OPERATE_STATE GetMonitorOperateState(void);
int SetMonitorOperate(enum OPERATE_ENTRY op);
