# R0 采集记录：旧 X1（EG25-G）Surveyor 的外部接口

本文记录 [P5 业务层设计](P5_BUSINESS_DESIGN.md) R0 阶段对原版 Surveyor 的实测采集结果。原始日志可能包含 NTRIP/Wi-Fi 明文凭证，存放在 `out/r0-capture/`（已 gitignore），整理脱敏后的样本才入库。标“推测”的结论尚未核实。

## 采集方法

- 工具：strace 6.17，用 `arm-none-linux-gnueabihf` 静态编译，源码与产物在 `Vendor/Linux/tools/third_party/`（不入库）。旧机 scp 需加 `-O`，BusyBox `timeout` 用 `-t` 指定秒数。
- 命令（附加后到时自动以 SIGINT 解除跟踪，输出经 ssh 直接传回主机）：

  ```sh
  scp -O Vendor/Linux/tools/third_party/strace-arm root@192.168.10.12:/tmp/strace
  ssh root@192.168.10.12 'timeout -t 180 -s INT /tmp/strace -f -p $(pidof Surveyor) -tt -y -x -s 4096 \
      -e trace=read,write,ioctl,open,openat,close,readv,writev,send,recv,sendto,recvfrom 2>&1' > out/r0-capture/LOG.txt
  ```

- 帧提取：`Vendor/Linux/tools/r0/nm_extract.py LOG --path ttyHS0 --path i2c-2 --summary [--jsonl OUT]`。
- 每次采集后确认 Surveyor `State: S`、`TracerPid: 0`；ptrace 会拉长系统调用耗时，采集期间的时序不代表正常运行。

| 日志 | 时间 | 场景 |
| --- | --- | --- |
| `baseline-10s.txt` | 10 s | 无手机连接 |
| `app-session-180s.txt` | 180 s | 测试 App 经蓝牙连接，查询并修改工作模式、电台、记录等配置 |

## 端口对应关系

| 设备 | Surveyor fd | 实测用途 |
| --- | --- | --- |
| `/dev/ttyHS0` | 7 | **蓝牙模块**（AT 命令 + SPP 透传），手机 NM 协议走这里 |
| `/dev/ttyHSL0` | 33 | **电台模块**（AT 命令配置） |
| `/dev/ttyHSL1` | 9 | `$GPFMI` 语句（推测为倾斜补偿/IMU 输出） |
| `/dev/ttyHSL2` | 6 | **GNSS 板卡 COM2**：Unicore `#BESTPOSA`、`#TIMEA` 与 NMEA GGA/RMC/GSA/GST/ZDA |
| `/dev/i2c-2` | 5 | **HC32 面板**，同样使用 NM 帧，约 1.7 次/秒轮询 |
| `/dev/tty0` | 1、2 | `-d 7` 调试日志，打印命令名与十六进制帧，可作为逆向对照 |
| `ConfigFile.txt`、`AutoBase.txt` | 34 | 配置修改后整文件重写（逐行 write） |

主线程约每秒 35 次读取 `qpnp-vadc-8/vbat_sns` 并写 GPIO22（用途未确认）。

## NM 帧格式（已用 531 帧验证）

```text
AA 44 18 | 14 | id u16 LE | RES1 u16 | time u32 | len u16 LE | RES2 u16 | sender | type | protocol | interval | payload[len] | CRC32 u32 LE
```

- CRC32 为标准反射 CRC（与 `zlib.crc32` 一致），覆盖帧头与载荷；两次采集中全部帧校验通过。
- `type`：0 查询、1 查询应答、2 设置、3 设置应答（5 错误见参考实现，本次未出现）。
- `sender` 实测值：手机 App → 设备为 **2**；设备 → App 为 1；Surveyor → HC32 为 0（查询）或 1（设置）；HC32 → Surveyor 为 3。与参考实现注释（0 App、1 设备、2 面板）不一致，以实测为准。
- 查询请求的载荷为 2 字节，取值 `00 00` 或 `01 00`（含义待确认）；本次所有设置应答的载荷均为 `01 00`（推测为成功）。

## 手机 App（蓝牙 SPP）

- 模块控制：未连接时 Surveyor 仍把 NMEA/Unicore 数据写进模块，模块按 AT 命令解析并回 `ERROR`（原版行为，复刻时不必保留）；App 连接后 Surveyor 发 `AT+BTSPPSEND`，模块回 `OK` 和 `>` 进入透传，此后双向为原始字节。本次采集未看到连接/断开事件本身（App 在采集开始前已连接，且采集结束前未断开），连接检测方式待下一次采集确认。
- 透传期间，Surveyor 在 NM 应答之间持续发送 NMEA、`$GPFMI`、`#SATSINFOA`（约 5 s 一次）、`#BASEINFOA`。
- App 发送的数据中还有非 NM 的二进制段（推测为 RTCM 差分转发），需单独确认。

本次出现的消息 ID（App → 设备的请求，名称参照 NEMA2000_ESP 参考实现；参考实现中没有的标“未知”）：

| ID | 查询 | 设置 | 应答长度 | 推测含义 |
| --- | --- | --- | --- | --- |
| 0x01 | ✓ | | 136 | 型号/设备信息 |
| 0x02 | ✓ | | 41 | 设备状态 |
| 0x03 | ✓ | | 16 | 电池/存储 |
| 0x04、0x05 | ✓（0x04） | | 2 | GNSS 消息开关（参考实现） |
| 0x06 | ✓ | | 12 | 卫星跟踪 |
| 0x07 | ✓ | ✓（48） | 48 | 工作模式 |
| 0x09 | ✓ | ✓（94） | 96 | 未知 |
| 0x12 | ✓ | ✓（128） | 128 | 未知（长度推测为 NTRIP 类配置） |
| 0x13 | ✓ | | 132 | 未知 |
| 0x14 | ✓ | ✓（28） | 28 | 电台配置；设置后 Surveyor 对 ttyHSL0 下发 AT 序列 |
| 0x15 | ✓ | ✓（50） | 50 | 记录配置 |
| 0x21–0x23 | ✓ | | 2 | 参考实现中为设置类 |
| 0x24 | | ✓（16） | 2 | IMU 天线高 |
| 0x25 | | | 2 | 设备主动发出的设置应答 |
| 0x27 | | ✓（4） | 2 | 手机网络配置 |
| 0x28 | ✓ | | 8 | Wi-Fi 控制 |
| 0x29 | ✓ | | 2 | 参考实现中为设置类 |
| 0x30 | | | 82 | 注册信息（未见对应请求） |
| 0x32 | ✓ | | 16 | 记录天线高 |
| 0x33 | ✓ | ✓（4） | 4 | 未知 |
| 0x34 | ✓ | ✓（8） | 8 | 未知（参考实现中直接 ACK） |
| 0x36 | | | 2 | 未见对应请求 |

逐帧载荷在 `out/r0-capture/app-session-frames.jsonl`。字段布局需结合 Surveyor `NM_Protocol_*` 的反汇编逐个确认。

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

第二次设置只有 `ATS300` 由 2 变为 1。模块上电或重启时输出 `into boot`、`CONNECT 115200`。各 S 寄存器的含义需对照电台模块手册。

## 待采集

1. 从未连接开始，完整采集一次蓝牙连接和断开，确认连接检测方式（AT 事件、GPIO 还是轮询）。
2. 重启 Surveyor 并从启动开始跟踪，获取 GNSS 板卡、电台、蓝牙模块的初始化命令（会短暂中断设备，需事先确认）。
3. 网页操作对应的共享内存变化与 `ConfigFile.txt` 写入。
4. App 的 NTRIP、Wi-Fi、注册等其余功能。
