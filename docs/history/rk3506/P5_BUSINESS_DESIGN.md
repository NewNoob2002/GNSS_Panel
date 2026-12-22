# P5 业务层设计：复刻 Surveyor 并迁移到 RK3506

> 历史记录，不再更新。**本方案已作废**：RK3506 的业务由其他程序实现，见[决策 7](../../decisions.md#7-rk3506-上本项目只负责显示和按键2026-12-22)。旧系统的逆向结果仍可参考。

状态：设计草案（2026-10-28）。本文的旧系统事实来自对在用 X1 设备（EG25-G，`root@192.168.10.12`）的只读检查和升级包 `20260616-master-X1Pro-V15.zip` 的静态分析；标注“推测”的内容尚未核实。

## 1. 目标与约束

- 新产品由 RK3506 同时取代 EG25-G（业务应用 Surveyor）和 HC32F460（面板、电源、按键）。屏幕和 LVGL 应用已在 P3/P4 完成。
- Surveyor 没有源码，只能根据外部行为和二进制复刻。
- **必须兼容现有手机 App**（蓝牙 SPP 上的 NM 协议）。网页前端最好不改，固件仍通过网页上传升级。
- 开发板目前没有 GNSS 板卡、电台和 SIM 卡；EC20 已接入但未插卡；按键沿用当前 LVGL 的两键。

## 2. 旧系统逆向结果

### 2.1 平台

| 项 | 实测 |
| --- | --- |
| 模组/系统 | Quectel EG25-G，MDM9607 OpenLinux，内核 3.18.44，单核 ARMv7 |
| 资源 | 内存 155 MB（运行时空闲约 2 MB）；rootfs ubifs 56 MB 已用 94%，`/usrdata` 剩 20 MB |
| ABI | softfp（无 `Tag_ABI_VFP_args`），glibc 2.22，GCC 4.9.3（Quectel ql-ol-sdk） |
| 启动 | `/etc/init.d/start_mcm_ril_srv_le` 中 `cd /home/root/usrapp/apprun/apps; ./Surveyor -d 7 &` |
| 服务 | lighttpd:80（mod_cgi）、vsftpd:21、sshd:22、hostapd/QCMAP、dnsmasq、avahi（`X1.local`） |

### 2.2 Surveyor 结构

单进程 16 线程，1.1 MB，未 strip（约 990 个函数符号），符号表保留了源文件名：

```text
接收机   gnss.c decode.c parsing.c Ephemeris.c Epoch.c Orbit.c ObsFile.c Renix.c
         um98x_upgrade.c serial_upgrade_um98x.c imu.c imu614_update.c
数据通路 data_trans.c serial.c uart.c tcp_client.c tcp_server.c tcp_trans.c udp_trans.c socket.c
NTRIP    ntrip.c ntripclient.c ntripserver.c ntripcaster.c
记录     record.c storage.c sample.c
蓝牙     bluetooth.c bluetooth_server.c spp.c nm_protocol.c（另有 a2dp/hfp/gatt/phonebook，来自 Quectel 示例）
网络     network.c data_call.c wlan.c ddns.c natapp.c ngrok.c uploadSDK.c（阿里云 IoT）
外设     display_panel.c i2c.c eeprom.c gpio_control.c gpioSysfs.c led.c power.c radio.c
系统     main.c init.c config.c sharememory.c semaphore.c update.c restore.c xmodem.c device.c
```

运行时打开的设备：`/dev/i2c-2`（HC32 面板，以及 EEPROM `2-0050`）、`/dev/ttyHSL1`、`/dev/ttyHSL2`（收字节数最多，推测为 GNSS 板卡两路串口）、`/dev/ttyHS0`、`/dev/ttyHSL0`（推测为蓝牙和电台，未核实）。支持的板卡型号字符串：Unicore UM98X（`#BESTPOSA`、Unicore 星历/观测解码）、K803/K803D（含 INS）、K823。

### 2.3 手机 App 协议（NM）

- 传输：蓝牙经典 SPP。旧设备通过 Quectel blueware 协议栈（`/dev/bw_spp`、`AT+BTSPP*`）实现；同一通道也接收 RTCM 差分数据。
- 帧：`AA 44 18` 同步头 + 20 字节头（`headerLength`、`messageId` 16 位小端、`messageLength`、`sender`（0 App / 1 设备 / 2 面板）、`messageType`（0 查询 / 1 查询应答 / 2 设置 / 3 设置应答 / 5 错误）、`Protocol`、`MsgInterval`）+ 载荷 + CRC32（小端）。头定义见参考实现的 `SEMP_CUSTOM_HEADER`。
- 参考实现：[NEMA2000_ESP `HAL_Bluetooth.cpp`](https://github.com/NewNoob2002/NEMA2000_ESP/blob/main/main/HAL/HAL_Bluetooth.cpp)，覆盖 0x01–0x07、0x0D、0x14、0x15、0x21–0x29、0x30–0x36 等 ID，是 Surveyor 协议的子集。本仓库 `Vendor/HC32/Libraries/Parser` 也带有同一个 SparkFun 解析器。
- Surveyor 中的完整处理函数（`NM_Protocol_*`）：WorkMode、COMConf/COMSwitch、TCPConf、NtripClientConf/SourceTable、NtripServerConf、NtripCaster、RadioConfig、EXTRadioConf、RecordConfig/RecTimer、RecAnt/ANTH、WIFIConf、MobileConf、ETHConf、HNET、RegConf、IMUConfig/IMUMAC、PPPCtrl、PPK、SATCtrl/SATVis、POSSta、DEVVer/DEVFun/DEVControl、Power、POWMem、BASEINFOA、RTKDATAA、RMC/GSA/GST/FMI/Heading、ERR_Report。消息 ID 与载荷布局需要从这些函数的反汇编中确认。

### 2.4 网页

- 前端：Vue 打包的单页应用（`Web.zip`，约 180 个文件，`/WEBSERVER/www`），通过约 37 个 CGI 访问后端：`status`、`workmode`、`wifi`、`lte`、`port`、`get/set_data_trans`、`record`、`get_record`、`get/download/delete_file`、`source_list`、`position`、`satellite_track`、`set/get_antenna`、`ddns`、`natapp`、`ngrok`、`remote`、`login`、`password`、`restart`、`restore`、`update`、`gnss_upgrade`、`imu_upgrade`、`mcu_upgrade`、`radio_upgrade` 等。
- CGI 是 ARM ELF 程序，使用 json-c 收发 JSON，**带 DWARF 调试信息且未 strip**：结构体（`MsgCfgPara`、`DiffDSPara`、`NtripClientConfig`、`NtripServerConfig`、`RadioConfig`……）的字段和偏移可以直接导出。
- CGI 与 Surveyor 的通信：`libsv100.so`（System V 共享内存 + 信号量：`CreatConfigShareMemory`、`Get/SetReceiverConfigParaToShareMemory`、`semaphore_p/v`）。持久化文件为 `ConfigFile.txt`（约 400 个 `键:值`）、`BackupConfigFile.txt`、`AutoBase.txt`。

### 2.5 升级

- 网页上传的 zip 包含 `Surveyor`、`Web.zip`、`libsv100.so`，由 `update.cgi` 处理；板卡、IMU、MCU、电台各有独立的升级 CGI。
- MCU（HC32）升级经 I²C 进行：`DisplayPanel_Boot_Handshake/EraseFlash/WriteFlash/JumpToAPP`。面板运行协议的从机一侧就是本仓库的 `Vendor/HC32/Comm` 和 `display_protocol`，规格是已知的。

### 2.6 需要改正的旧做法

- `Product.txt` 明文保存阿里云 IoT 设备凭证；应用目录、配置文件、网页目录普遍为 777 权限，且由 FTP 账号 `ftpsingu` 拥有（这也导致 sshd 的 StrictModes 拒绝 `/home/root` 下的公钥）。
- 共享内存 + 信号量：进程崩溃后锁会残留，也无法校验版本。

## 3. 兼容边界

| 对象 | 要求 | 说明 |
| --- | --- | --- |
| NM 协议（SPP） | 字节级兼容 | 现有手机 App 不改 |
| 网页 | 兼容 CGI 的 URL 和 JSON | 前端原样复用；后端可以重写 |
| 升级包 | 网页上传流程不变 | 新产品的包内容和校验可以重新定义（加签名） |
| 板卡命令 | 行为一致 | UM98X/K8xx 初始化、输出配置、基站设置 |
| 数据输出 | 格式一致 | NMEA、RTCM 2.3/3.x、CMR、BINEX、RINEX 记录 |
| ConfigFile.txt | 只读导入 | 用于旧机迁移；新产品使用自己的配置格式 |
| HC32 面板协议 | 仅旧机过渡 | 新产品由 RK3506 自己驱动屏幕 |

## 4. 目标架构

```text
                   系统服务（直接使用，不自己实现）
                   ConnMan（Wi-Fi STA/AP） BlueZ（RFCOMM/SPP） EC20 拨号（quectel-CM 或 ModemManager）
                                   ▲  D-Bus / 命令
┌────────────┐ Unix socket ┌───────┴────────────────────────────┐ UART  ┌──────────┐
│ display_app │◄───────────►│ surveyord（核心守护进程，C++17）    │◄─────►│ GNSS 板卡 │
└────────────┘ 状态/命令    │  receiver  板卡驱动 UM98X / K8xx   │       └──────────┘
┌────────────┐ HTTP/JSON   │  router    数据源 → 数据汇路由      │◄─────► 电台
│ 网页前端    │◄───────────►│  ntrip     客户端/服务端/caster    │
└────────────┘ (CGI 兼容)   │  record    原始数据/RINEX 记录      │
┌────────────┐ RFCOMM fd   │  nm        手机 App 协议            │
│ 手机 App    │◄───────────►│  config    配置存储与校验           │
└────────────┘             │  platform  平台适配接口             │
                           └────────────────────────────────────┘
┌──────────────────────────────────────────────────┐
│ powerd：电量计/充电/按键/电源保持/看门狗         │ 复用 hc32::power_policy
└──────────────────────────────────────────────────┘
```

1. **高速数据流不出进程。** 板卡输出和差分数据在 surveyord 内部由 epoll 事件循环加路由表转发（数据源：板卡 COM1/COM2、NTRIP 客户端、电台、SPP；数据汇：串口、TCP、UDP、NTRIP 服务端、SPP、电台、记录），每个数据汇按配置选择消息类型和间隔，与 `*-DS-*` 配置项一一对应。
2. **控制面走 Unix socket。** 长度前缀 + JSON，支持请求/应答和状态订阅（1–5 Hz）。领域类型复用 `App/Service/HAL/Def/`；LVGL 应用新增 `Backends/Ipc` 取代 `Backends/Demo`，页面不改。
3. **NM 协议是一个前端适配器。** 它把帧解码成与网页、UI 相同的内部命令，不直接操作硬件。SPP 连接由 BlueZ 的 Profile1 接口交给 surveyord 一个 fd。
4. **网页兼容层。** 第一阶段保留旧 CGI，由 surveyord 按 DWARF 导出的布局填写共享内存（见第 5 节）；之后改为 surveyord 内嵌 HTTP 服务，按原 URL 和 JSON 字段直接响应，并去掉共享内存。
5. **配置**：一个带 schema 版本号的 JSON 文件，写入时先写临时文件、fsync、再 rename；提供 `ConfigFile.txt` 导入；凭证文件权限 0600。
6. **平台适配接口**（只有这一层随平台变化）：

| 接口 | EG25-G（旧机过渡） | RK3506（新产品） |
| --- | --- | --- |
| 串口 | `/dev/ttyHSL1/2` 等 | Linux UART |
| SPP | blueware `/dev/bw_spp` + AT | BlueZ RFCOMM |
| Wi-Fi | QCMAP/hostapd | ConnMan |
| 4G | QMI 数据拨号（`dsi_netctrl`） | EC20 + quectel-CM/ModemManager |
| 屏幕/电源/按键 | I²C 写 HC32 面板 | 本地 LVGL、powerd |
| 存储 | `/usrdata`、SD 卡 | eMMC、SD 卡 |

## 5. 先在旧产品上复刻（建议采用）

可行，而且建议这样做：旧设备的硬件齐全（板卡、电台、蓝牙、4G、面板），可以拿原版 Surveyor 在同一台设备上做对照测试；而 RK3506 开发板目前缺少板卡和电台。约束是平台适配层在 EG25-G 上的实现最终会被丢弃，所以要尽量薄。

做法：

1. **工具链（不依赖 Quectel SDK）。** 核心代码用现有 `arm-none-linux-gnueabihf` 静态链接，部署到 `/usrdata`。静态程序自带 C 库，不受旧系统 softfp/glibc 2.22 的限制；2026-10-28 已在旧机实测：C++17、线程、epoll 的静态程序在内核 3.18.44 上正常运行，strip 后约 1.2 MB。旧机的 scp 需加 `-O`（设备没有 SFTP）。
   - 不需要 SDK：板卡、数据路由、NTRIP、记录、配置、NM 编解码、`/dev/i2c-2` 面板、System V 共享内存（兼容旧 CGI）。
   - 用现有设施绕开 SDK：4G 用 `QCMAP_CLI`/`QCMAP_ConnectionManager`（`/data/mobileap_cfg.xml`）或经 `/dev/smd8` 发 AT；Wi-Fi 改 hostapd/QCMAP 配置；蓝牙 SPP 由 Surveyor 启动 blueware（`/usrdata/blueware /etc/bluetooth/blueware.properties`），经 `/dev/bw_spp` 收发数据、用文本命令控制（`command_spp*`），命令格式靠采集确认。
   - 只有直接链接 Quectel `.so`（`dsi_netctrl`、`libmcm` 等）才需要 ql-ol-sdk 或匹配的 softfp 工具链；仅在上述方法都不可行时考虑。这些平台适配迁移到 RK3506 后都会被替换，不值得为此等待 SDK。
2. **流量采集。** 用静态编译的 `strace` 附加到原 Surveyor（`-f -y -x -tt -e trace=read,write,ioctl`），记录它在串口、I²C、SPP 上的收发；输出经 ssh 直接传回主机，不占用设备存储。ptrace 是独立进程，不受 ABI 限制。需要逐字节时序时再用逻辑分析仪抓串口或 I²C。采集到的语料作为协议解码器的回归测试。
3. **静态分析。** 用 Ghidra 分析 `NM_Protocol_*`、`DisplayPanel_*`、板卡初始化和 `Bluetooth_*` 函数，确定消息 ID 和载荷布局；用 CGI 的 DWARF 导出共享内存结构和 JSON 字段。
4. **切换方式。** 原版 Surveyor 保留不动，在启动脚本中通过一个开关文件选择运行原版还是新版，出问题可以立即退回。只在测试机上替换。
5. **资源。** 运行时空闲内存只有约 2 MB，新进程的常驻内存应不高于原版；日志写入 tmpfs 并限制大小。

## 6. 阶段计划

| 阶段 | 内容 | 平台 | 验收 |
| --- | --- | --- | --- |
| R0 | 逆向资料：NM 消息表、CGI JSON 字段、共享内存结构、板卡命令序列；采集工具 | EG25-G | 文档和语料入库 |
| R1 | surveyord 骨架：配置、事件循环、路由、IPC；板卡驱动（UM98X 优先） | 主机 + EG25-G | 定位和卫星数据与原版一致 |
| R2 | NM 协议 + SPP | EG25-G | 现有手机 App 完成连接、查询、设置流程 |
| R3 | 网页兼容（先复用旧 CGI），网页升级 | EG25-G | 前端全部页面可用，可以上传升级 |
| R4 | NTRIP 客户端/服务端、TCP/UDP、电台、记录 | EG25-G | 与原版对照测试一致 |
| M1 | 平台适配层移植到 RK3506：BlueZ、ConnMan、EC20；UI 改用 `Backends/Ipc` | RK3506 | 开发板上 App 和网页可用 |
| M2 | 板卡、电台、电源（powerd）接入量产 PCB | RK3506 量产板 | 整机验收 |

R1–R4 中与平台无关的代码同时在主机上测试，并持续在 RK3506 开发板上编译，避免锁定旧平台。

## 7. 待确认事项和风险

- ql-ol-sdk：官方只经 Quectel 销售/FAE 提供，不公开下载；当前方案不依赖它，可向内部同事询问作为备用。
- 手机 App 的完整功能清单和测试账号；NM 中是否有加密或注册校验（`RegConf`、`des.c` 表明存在 DES 相关逻辑）。
- K8xx 板卡是否仍需支持；INS（IMU614）、PPK、阿里云 IoT、DDNS/NATAPP/NGROK 是否保留。
- 网页登录和密码的存储方式；升级包是否加签名。
- `ttyHS0`/`ttyHSL0` 的实际用途。
- 只在测试机上替换 Surveyor；EG25-G 内存和 rootfs 空间都很紧张。
