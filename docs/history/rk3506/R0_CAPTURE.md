# R0 采集记录：旧 X1（EG25-G）Surveyor 的外部接口

> 历史记录，不再更新。现状见[文档索引](../../README.md)。

本文记录 [P5 业务层设计](P5_BUSINESS_DESIGN.md) R0 阶段对原版 Surveyor 的实测采集结果。原始日志可能包含 NTRIP/Wi-Fi 明文凭证，存放在 `out/r0-capture/`（已 gitignore），整理脱敏后的样本才入库。标“推测”的结论尚未核实。

## 采集方法

- 工具：strace 6.17，用 `arm-none-linux-gnueabihf` 静态编译，源码与产物在 `Vendor/Linux/tools/third_party/`（不入库），用 `Vendor/Linux/tools/r0/build_strace.sh` 按固定版本和 SHA256 重建（已验证重建产物与采集所用二进制逐字节一致）。旧机 scp 需加 `-O`，BusyBox `timeout` 用 `-t` 指定秒数。
- 命令（附加后到时自动以 SIGINT 解除跟踪，输出经 ssh 直接传回主机）：

  ```sh
  scp -O Vendor/Linux/tools/third_party/strace-arm root@192.168.10.12:/tmp/strace
  ssh root@192.168.10.12 'timeout -t 180 -s INT /tmp/strace -f -p $(pidof Surveyor) -tt -y -x -s 4096 \
      -e trace=read,write,ioctl,open,openat,close,readv,writev,send,recv,sendto,recvfrom 2>&1' > out/r0-capture/LOG.txt
  ```

- 帧提取：`Vendor/Linux/tools/r0/nm_extract.py LOG --path ttyHS0 --path i2c-2 --summary [--jsonl OUT]`。`strace -f` 会把多线程中阻塞的调用拆成 `<unfinished ...>` 和 `<... read resumed>` 两行，脚本按线程配对后再取数据（早期版本漏掉了 resumed 行，第一份日志从 531 帧更正为 666 帧）。
- 每次采集后确认 Surveyor `State: S`、`TracerPid: 0`；ptrace 会拉长系统调用耗时，采集期间的时序不代表正常运行。

| 日志 | 时间 | 场景 |
| --- | --- | --- |
| `baseline-10s.txt` | 10 s | 无手机连接 |
| `app-session-180s.txt` | 180 s | 测试 App 经蓝牙连接，查询并修改工作模式、电台、记录等配置，最后断开 |
| `bt-connect-cycle-240s.txt` | 240 s | 从未连接开始，App 连接、查询、断开，重复两次 |
| `startup-90s.txt` | 90 s | 停止原 Surveyor，从 exec 起跟踪重新启动的进程（见“启动流程”） |

## 端口对应关系

fd 号随启动顺序变化，下表为原进程（PID 1363）的值。

| 设备 | 原 fd | 波特率 | 实测用途 |
| --- | --- | --- | --- |
| `/dev/ttyHS0` | 7 | 921600 | **蓝牙模块**，ESP-AT 风格命令（推测为运行 AT 固件的 ESP32）+ SPP 透传，手机 NM 协议走这里 |
| `/dev/ttyHSL0` | 33 | 115200 | **电台模块** Harxon HX-DU1022D-NB400（AT 命令配置） |
| `/dev/ttyHSL1` | 9 | 115200 | **惯导/倾斜补偿模块 IM19**（固件 `IM19_H2_B2.2_A6.1`），AT 命令配置，输出 `$GPFMI` |
| `/dev/ttyHSL2` | 6 | 先 115200，后 921600 | **GNSS 板卡 UM980**（固件 `R4.10Build11492`）COM2：Unicore `#BESTPOSA`、`#TIMEA` 与 NMEA |
| `/dev/i2c-2` | 5 | — | **HC32 面板**，同样使用 NM 帧，约 1.7 次/秒轮询；EEPROM 在 `2-0050` |
| `/dev/tty0` | 1、2 | — | `-d 7` 调试日志，打印命令名与十六进制帧，可作为逆向对照 |
| `ConfigFile.txt`、`AutoBase.txt` | 34 | — | 配置修改后整文件重写（逐行 write） |

UM980 的 COM3 以 5 Hz 向 IM19 提供 `bestposb`、`psrvelb`、`gpgga`（IM19 的 `Gnss Port: Physical Uart2`），两侧 PPS 均为下降沿。主线程约每秒 35 次读取 `qpnp-vadc-8/vbat_sns` 并写 GPIO22；启动时 Surveyor 先执行 `killall feed_watchdog`，推测 GPIO22 是硬件看门狗喂狗，由 Surveyor 接管。

## NM 帧格式（已用两份日志共 1442 帧验证）

```text
AA 44 18 | 14 | id u16 LE | RES1 u16 | time u32 | len u16 LE | RES2 u16 | sender | type | protocol | interval | payload[len] | CRC32 u32 LE
```

- CRC32 为标准反射 CRC（与 `zlib.crc32` 一致），覆盖帧头与载荷；全部帧校验通过。
- `type`：0 查询、1 查询应答、2 设置、3 设置应答（5 错误见参考实现，本次未出现）。
- `sender` 实测值：手机 App → 设备为 **2**；设备 → App 为 1；Surveyor → HC32 为 0（查询）或 1（设置）；HC32 → Surveyor 为 3。与参考实现注释（0 App、1 设备、2 面板）不一致，以实测为准。
- 查询请求的载荷为 2 字节，取值 `00 00` 或 `01 00`（含义待确认）；本次所有设置应答的载荷均为 `01 00`（推测为成功）。

## 手机 App（蓝牙 SPP）

- 模块控制（AT 命令，两份日志各次连接一致）：

  ```text
  模块 → +BTSPPCONN:0,"<手机 MAC>"       App 连接
  主机 → AT+BTSPPSEND                     约 3 ms 内发出
  模块 → AT+BTSPPSEND / OK / >            进入透传，此后双向为原始字节
  模块 → +BTSPPDISCONN:0,"<手机 MAC>"    App 断开，模块退出透传
  ```

  断开后 Surveyor 写 GPIO23 为 0（推测为蓝牙指示灯）。未连接时 Surveyor 仍把 NMEA/Unicore 数据写进模块，模块按 AT 命令解析并回 `ERROR`；这是原版的多余行为，复刻时不必保留。
- 透传期间，Surveyor 在 NM 应答之间持续发送 NMEA、`$GPFMI`、`#SATSINFOA`（约 5 s 一次）、`#BASEINFOA`。
- App 完成初始查询后，持续把 **RTCM3 差分数据**（`D3 00` 开头的帧，约每秒一批）经 SPP 发给设备，即手机端 NTRIP 的差分经蓝牙转发；Surveyor 随后向 GNSS 板卡串口（ttyHSL2）写入 RTCM。因此 SPP 接收端必须同时解析 NM 帧和 RTCM3 帧（与参考实现的 `BluetoothAPP`/`BluetoothRTCM` 两个解析器一致）。

本次出现的消息 ID（App → 设备的请求，名称参照 NEMA2000_ESP 参考实现；参考实现中没有的标“未知”）：

| ID | 查询 | 设置 | 应答长度 | 推测含义 |
| --- | --- | --- | --- | --- |
| 0x01 | ✓ | | 136 | 型号/设备信息 |
| 0x02 | ✓ | | 41 | 设备状态 |
| 0x03 | ✓ | | 16 | 电池/存储 |
| 0x04、0x05 | ✓ | | 2（设置应答） | GNSS 消息开关（参考实现） |
| 0x06 | ✓ | | 12 | 卫星跟踪 |
| 0x07 | ✓ | ✓（48） | 48 | 工作模式 |
| 0x09 | ✓ | ✓（94） | 96 | 未知 |
| 0x12 | ✓ | ✓（128） | 128 | 未知（长度推测为 NTRIP 类配置） |
| 0x13 | ✓ | | 132 | 未知 |
| 0x14 | ✓ | ✓（28） | 28 | 电台配置；设置后 Surveyor 对 ttyHSL0 下发 AT 序列 |
| 0x15 | ✓ | ✓（50） | 50 | 记录配置 |
| 0x21–0x23、0x25、0x29、0x36 | ✓ | | 2（设置应答） | 查询后以设置应答回复；参考实现中多为设置/ACK 类 |
| 0x24 | | ✓（16） | 2 | IMU 天线高 |
| 0x27 | | ✓（4） | 2 | 手机网络配置 |
| 0x28 | ✓ | | 8 | Wi-Fi 控制 |
| 0x30 | ✓ | | 82 | 注册信息 |
| 0x32 | ✓ | ✓（12） | 16 | 记录天线高 |
| 0x33 | ✓ | ✓（4） | 4 | 未知 |
| 0x34 | ✓ | ✓（8） | 8 | 未知（参考实现中直接 ACK） |

逐帧载荷在 `out/r0-capture/app-session-frames.jsonl`。字段布局需结合 Surveyor `NM_Protocol_*` 的反汇编逐个确认。

## 启动流程（`startup-90s.txt`）

2026-10-28 经用户同意，停止原 Surveyor（SIGTERM 即退出），用 `setsid sh -c 'echo $$ > /tmp/sv.pid; sleep 2; cd …/apps && exec ./Surveyor -d 7'`（stdin `/dev/null`、输出 `/dev/tty0`，与启动脚本一致）重新启动，并在 exec 前用 `strace -p` 附加。90 s 后自动解除跟踪；新进程（PID 5690）父进程为 init，打开的设备与原进程相同，三个共享内存段重新附加（nattch 1），线程数 15（原进程 16，差异原因未查）。

按时间顺序：

1. **IPC**：`semget`/`shmget` 三组固定 key（`0xbb8`/`0xd80` 16608 B、`0xfa0`/`0x11d7` 34464 B、`0x7d0`/`0x929` 49592 B），`IPC_CREAT|0666`，已存在时直接复用。
2. **面板（I²C）**：依次设置 0x03、查询 0x01、0x02，设置 0x06，查询 0x07，设置 0x08、0x09，查询 0x0A，设置 0x0D、0x0C，查询 0x0B，之后进入 0x02/0x03 轮询。
3. **蓝牙模块**：`+++`（退出透传）→ `AT+BTINIT=1` → `AT+CWMODE=0`（关闭模块 Wi-Fi）→ `AT+BTSPPINIT=2` → `AT+BTNAME="<设备名>"` → `AT+BTSCANMODE=2` → `AT+BTSECPARAM=3,1,"<固定 PIN>"` → `AT+BTSPPSTART`，每条约间隔 0.5 s。PIN 为固件内置的固定值（见原始日志），兼容现有 App 时需沿用。
4. **IM19**：`AT+VERSION`、`AT+NAVI_OUTPUT=UART1,OFF`、`AT+LEVER_ARM=x,y,z`、`AT+CLUB_VECTOR=0,0,0.0682`、`AT+GNSS_CARD=UNICORE`、`AT+INSTALL_ANGLE=0,0,0`、`AT+WORK_MODE=152`、`AT+READ_PARA=SYSTEM`、`AT+NASC_OUTPUT=UART1,ON`。回读的杆臂值与本次写入值不同（写 0.021707/0.019022，读 0.01592/0.02069），原因待查。
5. **UM980**：`mode com2 compass compass on`（本板卡不支持）→ `unlogall` → `versiona` → 常规输出组 → `config com1 115200` 与 `unlog com1 …` → `config com3 115200` 与 `unlog com3 …` → `config event disable`、`mask 5`、`config smooth disable`（板卡回 MISSING FIELD）、`mask qzss`、`CONFIG SBAS DISABLE` → `fix none`、`mode rover`、`CONFIG RTK TIMEOUT 30` → `CONFIG PPS ENABLE GPS NEGATIVE 500000 1000 0 0` → `log com3 bestposb/psrvelb ontime 0.20`、`gpgga com3 0.20`。
6. **电台**：`AT&V` 回读后写 `ATS102=1`、`AT&W`。
7. **外部命令**（`sh -c`）：`killall feed_watchdog`；在 SD 卡查找 `Surveyor-*V15.zip`（SD 卡升级）；`ifconfig wlan0 192.168.10.12`、`brctl delif bridge0 wlan0`，用 `sed -i` 改写 `/etc/udhcpd.conf` 的地址池与网关后重启 `udhcpd`（Wi-Fi AP 网段）；`mount /dev/mmcblk0 /mnt/mmc/mmcblk0`；`pgrep natapp/ngrok` 检查内网穿透进程。
8. **其他**：从 EEPROM 读出 `DeviceModule:X1Pro` 与产品编号，随后日志打印 `after decrypt`，即注册码经 DES 解密（对应 `RegConf`、`des.c`），算法与密钥需在 R1 静态分析中确认。`socket(AF_IB, …)` 在这个 3.18 MSM 内核上实为 MSM IPC Router（QMI），strace 按新内核的协议族编号显示。

## 数据转发（原版行为）

Surveyor 把从蓝牙模块（ttyHS0）和电台模块（ttyHSL0）**读到的全部数据原样写给 GNSS 板卡（ttyHSL2）**，包括 AT 事件、NM 帧、NMEA 回显和电台的 `AT&V` 输出。目的显然是把手机或电台收到的 RTCM 差分交给板卡，但没有过滤：板卡对其余内容回 `PARSING FAILD NO MATCHING FUNC` 或 `GRAMMAR ERROR` 后丢弃。复刻时只转发解析出的完整 RTCM3 帧。

## GNSS 板卡命令（Unicore UM98X）

板卡对每条命令回显 `$command,<命令>,response: OK*xx`，用 `Vendor/Linux/tools/r0/board_commands.py LOG` 可以列出被识别的命令。本次在 App 修改设置时出现：

| 场景 | 命令序列 |
| --- | --- |
| 切换为移动站 | `fix none`、`mode rover`、`CONFIG RTK TIMEOUT 30`，随后 `unlog com2 rtcm1005/1033/1074/1084/1094/1124` |
| 切换为基站（自启动） | `fix none`、`config undulation 0.0`、`mode base time 10`，随后 `rtcm1005 com2 10`、`rtcm1033 com2 10`、`rtcm1074/1084 com2 2`、`rtcm1094/1124 com2 2 1` |
| 基站电台/串口输出 | `config com1 115200`、`unlog com1`、`unlog com1 rtcm…` |
| 常规输出（每次设置后整组重发） | `gpgga com2 1.00`、`gpzda com2 1.00`、`gpgst com2 1.00`、`gprmc com2 1.00`、`gpgsa com2 3.00`、`log com2 timea ontime 1.00`、`log com2 bestposa ontime 1.00`、`satsinfoa com2 5`、`BASEINFOA COM2 5.0` |
| 开启原始数据记录 | `obsvmb com2 1.000000`、`gpsephb/bdsephb/gloephb/galephb com2 60`、`log com2 qzssrawephema ontime 1`；关闭时逐条 `unlog` |
| PPP | `CONFIG PPP Disable` |
| App 连接后 | `gpgga com2 1.00`、`BASEINFOA COM2 5.0` |

该板卡不认识 `log com2 headinga`（无定向功能）、`qzssrawephema` 和误转发的 `MODE RXONLY`，原版仍每次发送；复刻时应按板卡型号和能力选择命令。

## HC32 面板（I²C）

Surveyor 是主机，HC32 回应（sender 3）。本次出现：查询 0x01（应答 36）、0x02（8，约 1.7 次/秒）、0x07（88）、0x0A（28）、0x0B（24）；设置 0x03（8，与 0x02 同频）、0x06（88）、0x08、0x09（28）、0x0C（24）、0x0D（8）。调试日志把 0x02 标为 `CTRL_CMD_TYPE`、0x0B 标为 `WLAN_Q_CMD`。面板一侧的实现就在本仓库 `Vendor/HC32/Comm` 和 `display_protocol`，可直接对照。

## 电台（AT 命令）

App 修改电台配置后，Surveyor 依次发送（每条间隔约 0.1–0.2 s）：

```text
ATP0=08 463.0500 463.0500   信道 8，收/发频率 MHz
ATS131=8  ATS132=8  ATS186=1  ATS103=2  ATS300=2  ATS108=H
AT&W                        保存
AT&V                        回读校验
```

第二次设置只有 `ATS300` 由 2 变为 1。模块上电或重启时输出 `into boot`、`CONNECT 115200`。`AT&V` 回读显示模块为 **Harxon HX-DU1022D-NB400**（固件 C035.02.02），并给出寄存器含义：S102 串口波特率、S103 空中速率、S108 输出功率、S127 调制方式、S131/S132 当前发/收频率、S186 协议、S226 兼容类型。

## 网页（`web-lighttpd-240s.txt`、`web-surveyor-240s.txt`）

同时跟踪 lighttpd（`-f` 跟随其派生的 CGI）与 Surveyor 240 s，期间用户浏览并修改网页设置。用 `Vendor/Linux/tools/r0/cgi_extract.py LOG --summary [--jsonl OUT]` 按进程提取每次 CGI 调用。

- **请求/应答**：浏览器 POST JSON 到 `/cgi-bin/<名>.cgi`，CGI 从标准输入读请求体、向标准输出写 `Content-type: application/text;charset=utf-8` 加 JSON。多数查询类 CGI 没有请求体；带请求体的用 `Key` 区分操作（`workmode.cgi`：1 查询、2 设置基站、3 停止基站；`record.cgi`：1、3）。
- **CGI 不读写配置文件**，只经三组共享内存加信号量与 Surveyor 交换数据；`get_file.cgi`、`download_file.cgi` 直接读 SD 卡上的记录文件（`/mnt/mmc/mmcblk0/<…>/<日期>/<文件>`）。
- **Surveyor 轮询共享内存**：240 s 内约 22.8 万次 `semop`（约 950 次/秒），在单核设备上开销明显；复刻时改为事件通知。
- **生效与持久化**：网页设置基站后，板卡立即收到 `mode base 0`、`config undulation 0.0`、`mode base 0 <纬度> <经度> <高程>`；停止后为 `fix none`、`mode rover`、`CONFIG RTK TIMEOUT 30`。设置电台数据链（`set_data_trans.cgi`）后整组重发常规输出与 RTCM 输出。`ConfigFile.txt` 和 `AutoBase.txt` 在设置约 6 s 后整文件重写。
- **安全问题**：`wifi.cgi`、`lte.cgi` 的应答以明文返回 Wi-Fi 和 APN 密码；本次采集中没有看到任何 CGI 校验登录状态。新实现应要求登录并不回传密码。

本次调用到的 CGI 及字段（只列字段名）：

| CGI | 请求字段 | 应答字段 |
| --- | --- | --- |
| `device.cgi` | — | Device、HWV、SWV、OEMV、RDV、WEBV、MAC、PSN |
| `status.cgi` | — | WorkMode、PowerStatus、battery、FSC、TSC |
| `position.cgi` | — | BESTPOSA、TIMEA、GPRMC、HEADING、SATINFO、AUXSATINFO |
| `satellite_track.cgi` | — | Track.{GPS,BDS,GLONASS,GALILEO,QZSS,SBAS}.State、Track.SBAS.Sys、Angle、Smooth、Res |
| `workmode.cgi` | Key、Mode、Station.{ID,StationState,Height,Coordinate.{Longitude,Latitude}.{DEG,MIN,SEC,HEM}} | Mode、Rover/SinglePoint.{PPS,EVENT,CLK}、Station.…（共 73 个字段） |
| `get_data_trans.cgi` | — | DataTrans[].{TransID,Port,BaudRate,Check,Startup,DataStreamType,Messages[][].{ID,Name,Interval}} |
| `set_data_trans.cgi` | DataTrans.{TransID,WorkMode,Model,Channel,RXFREQ,TXFREQ,Protocol,ABR,Power,FEC,Startup,DataStreamType,Messages[]} | Res |
| `record.cgi` | Key、Record.{ID,Name,Mode,State,Format,DataInterval,FileInterval,MarkerName,Recycling,Space} | Record[].（同左）、Res、error |
| `get_record.cgi` | — | Record[].{ID,Name} |
| `get_file.cgi` | GetFile.{Disk,Date,FileType} | File[].{Name,Size} |
| `download_file.cgi` | Download.{Disk,Date,FileType,Name,Size} | 文件内容 |
| `storage.cgi` | — | Storage.{FSC,TSC} |
| `lte.cgi` | APN、USR、PWD、AUTH、Start、Stop | IMEI、SIMID、SIMState、ISP、Signal、NetState、IP、AUTH、Config.{APN,USR,PWD}、Res |
| `wifi.cgi` | — | Mode、State、SSID、PWD、SECU、IP、Res |
| `set_antenna.cgi` | — | Type、Height、Measure |
| `headingoffset.cgi` | — | HeadingOffset |
| `natapp.cgi`、`ngrok.cgi` | — | State、DN、Authtoken、Res |
| `remote.cgi` | — | RCONNECT、RUPDATE、Res |
| `service_life.cgi` | — | Date |
| `mcu_status.cgi`、`imu_status.cgi`、`radio_status.cgi` | — | Device、HWV/MODEL、SWV |

### 登录、改密码、源列表、重启（`web2-lighttpd-300s.txt`、`web2-surveyor-300s.txt`）

第二次网页采集 300 s，用户依次登出登录、改密码再改回、获取 NTRIP 源列表、浏览其余页面，最后点击重启（设备随之重启，采集在重启前结束）。

| CGI | 请求字段 | 应答 |
| --- | --- | --- |
| `login.cgi` | NAME、PASSWORD | `{"Res":"Success"}`，没有 Set-Cookie 或会话令牌 |
| `password.cgi` | OPWD、NPWD、CPWD | Res |
| `source_list.cgi` | CasterAddress、CasterPort | SourceList[]、Res（设备未联网，本次为空列表） |
| `remote.cgi` | — | RUPDATE、RCONNECT、Res |
| `restart.cgi` | — | Res |

- **登录只在前端生效**：`login.cgi` 不下发任何会话凭据，其他 CGI 也不校验，知道 URL 即可直接调用（包括 `restart.cgi`、`password.cgi`）。新实现需要服务端会话。
- **改密码**：经共享内存交给 Surveyor，随后 Surveyor 执行两次 `sh -c sync`；密码写入 `ConfigFile.txt` 的 `USER`/`PASSWORD` 项（明文，推测）。
- **重启**：Surveyor 依次 `echo 79 > /sys/class/gpio/export`、设为输出、写 0，约 5 s 后执行 `reboot`。GPIO79 的作用（外设断电或通知 HC32）未确认。
- **配置文件**：`ConfigFile.txt` 与 `AutoBase.txt` 约每 30 s 无条件重写一次，以 `O_RDWR|O_CREAT` 原地覆盖，不经临时文件和 rename；写入中途掉电可能损坏配置。新实现只在变化时写，并采用临时文件 + fsync + rename。
- 本次 Surveyor 跟踪未包含 `connect`/`socket`，源列表由谁连接 Caster 尚未确认（设备也未联网）。

## 待采集

已完成：启动流程、网页（含登录、改密码、源列表、重启）。

1. App 的 NTRIP、Wi-Fi、注册等其余功能。
2. 设备联网后重采源列表，跟踪 `socket`/`connect`，确认连接 Caster 的进程与 NTRIP 请求格式。
3. 恢复出厂和各类升级：需要已知可用的升级包，单独安排。
4. 共享内存三个段的布局：从 CGI 的 DWARF 导出结构体，并在设置前后转储对比。
