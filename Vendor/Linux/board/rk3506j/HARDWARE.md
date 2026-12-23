# RK3506 屏幕硬件记录

现用两种硬件：**打样板**（X1_RK3506_FROUND_V1.0，屏经 FPC 直连，软件板型 `sample`，默认）和**正点原子评估板**（飞线，板型 `atk`）。屏为 294×126 的 RM690A0 AMOLED，没有背光引脚；供电由配套的 SGM3849 电路提供（用户确认，未实测）。评估板早期接线与设备树核查见 [P1 记录](../../../../docs/history/rk3506/P1_HARDWARE.md)。

## 0. 当前接线（2026-12-17 RST/DC 改接）

用户按新原理图（OLED Driver 区块）把 RST/DC 从 GPIO1 改到 GPIO0；SPI0 三线不变，使用 `/dev/spidev0.0`、硬件 CS0、mode 3。

| 屏标签 | 实际用途 | RK 引脚 | 原理图网络 / 球位 | GPIO bank 内 offset | 配置归属 |
| --- | --- | --- | --- | --- | --- |
| SCL | SPI SCLK | GPIO0_C0（RM_IO16） | WRX_SCL / M2 | 16 | SPI0 pinctrl，复用功能 2 |
| SDA | SPI MOSI / DIN | GPIO0_C1（RM_IO17） | SDI / M3 | 17 | SPI0 pinctrl，复用功能 2 |
| CS | SPI CS0，低选中 | GPIO0_C3（RM_IO19） | CSX / L2 | 19 | SPI0 硬件 CS0 |
| RST | 屏复位，低有效 | GPIO0_C4（RM_IO20） | RESX / K2 | 20 | GPIO 输出，由显示应用持有 |
| DC | 低为命令，高为数据 | GPIO0_C5（RM_IO21） | DCX / K3 | 21 | GPIO 输出，由显示应用持有 |

上表是主板原理图的网络定义，对应软件板型 `--board atk`；打样板见 0.1 节。MISO（GPIO0_C2）不接；GPIO0_B7 在主板上接屏的 SWIRE（见 0.1 节），不是 SPI CS1。应用分别申请 DC、RESET 两条 GPIO line，引脚、速率和按键设备由板型预设给出（`Apps/Display/Runtime/Options.cpp`）；`--dc`/`--rst` 等选项可逐项覆盖（格式 `GPIO0_C5`、`/dev/gpiochip0:21` 或 `0:21`）。打样板 GPIO0 为 `/dev/gpiochip0`。

### 0.1 打样板实测（2026-12-21，X1_RK3506_FROUND_V1.0 前板）

**DC/RESX 在前板接反。** 前板屏 FPC 座子 U6 的符号引脚名与实际脚序相反：按 15−n 反序对照，14 个脚中 12 个与所接网络一致，只有第 7 脚（应为 DCX，实接 RESX）和第 10 脚（应为 RESX，实接 DCX）的网络互换。因此打样板实际是 GPIO0_C4→屏 DCX、GPIO0_C5→屏 RESX。按上表运行一直黑屏，对调后正常显示。软件默认板型 `sample` 已按对调后的接线设置，直接运行 `display_app` 即可。已告知硬件在下一版前板 U6 互换第 7/10 脚网络；改版后需要相应修改或新增板型预设。

**SWIRE 由屏驱动，主机不控制。** GPIO0_B7 保持输入：屏初始化前读到 0，初始化约 1 s 后变为 1；主机驱动高或保持输入，显示均正常。设备树须保持该脚为未占用的 GPIO 输入，不得复用为 SPI CS1 或 PWM。

**设备树核实结果**（同事更新后的 DTB，经 pinctrl debugfs 核对）：GPIO0_B7、GPIO0_C5 未被占用；两路 PWM 已禁用；SPI0 C0/C1/C3 仍为 spi0 复用。遗留问题：

- `vdd-arm` 仍为 `pwm-regulator`，PWM 关闭后报 `Failed to get PWM` 并延迟探测，cpufreq 不可用、CPU 停在 1.2 GHz。需改为 `regulator-fixed`，电压填实际 DCDC 输出，且不低于 OPP 表最低 0.90 V。
- 多余的 `spidev@1` 节点仍在，可删除。
- 板上无 `/dev/input` 输入设备；按键改为由应用直接读 GPIO，见下。

**按键接线**（主板与前板原理图；有效电平由用户用程序读取确认）：

| 网络 | RK 引脚 / 球位 | gpiochip1 offset | 按下时 | 应用按键 |
| --- | --- | --- | --- | --- |
| PB_PWR_IN | GPIO1_C6 / E3 | 22 | 高 | Power |
| PB_FN_IN | GPIO1_C7 / E2 | 23 | 高 | Function |

两脚在主板各有 10K 上拉到 1.8 V。前板上按键按下接地，到 RK3506 为高，据此推断主板中间有反相电路，未见该部分原理图。2026-12-23 在打样板上申请两脚成功，松开时均为低、10 s 内无误触发，用户确认按键操作正常。

**显示验收**（`/dev/spidev0.0`，mode 3，DC=GPIO0_C4，RST=GPIO0_C5，目视确认）：

| SCK/MOSI 驱动等级 | 500 kHz | 8 MHz | 16 MHz | 32 MHz |
| --- | --- | --- | --- | --- |
| 0（临时写 IOC `0xff950120`） | 正常 | 正常 | 正常 | 正常 |
| 3（默认） | 正常 | 正常 | 正常 | 正常 |

`display_app` 在 32 MHz、默认驱动等级下运行 40 s，Startup 页面正常显示。打样板无需降低 SPI0 驱动强度；此前飞线测试板需降到驱动等级 0 才能显示（且 16 MHz 起仍黑屏），属于该台架飞线问题。物理波形未测量。

### 0.2 SPI 速率与 LVGL 参数（2026-12-22，打样板经 FPC 直连）

SPI0 父时钟 187.5 MHz，控制器只支持偶数分频，因此 32～46 MHz 请求实际都是 31.25 MHz；47 MHz 及以上请求实际为 46.9 MHz，这是 4 分频上限，也是预设 47 MHz 的原因。SCLK 数值由分频与传输耗时得出，未用示波器测量。

| 项目 | 31.25 MHz | 46.9 MHz |
| --- | --- | --- |
| 整屏推送（74,088 字节） | 19.8 ms | 13.4 ms |

46.9 MHz 下寄存器回读 100/100、初始化 5/5，驱动等级最弱、次级、最强各 50/50，约 4,900 帧无传输错误，用户目视确认画面正常且静止。评估板飞线在该速率下黑屏，`atk` 预设用 32 MHz；这一速率来自 RST/DC 改接 GPIO0 之前的验收，而 0.1 节记录改接后的飞线台架从 16 MHz 起黑屏。使用评估板时若黑屏，先用 `--speed 8000000`。

SPI 是瓶颈，整屏渲染只需约 1.25 ms。据此确定：

- **绘制缓冲为整屏**（`RK3506_PANEL_DRAW_DIVISOR=1`）：相比四分之一屏，benchmark 最大帧耗时 23.3 → 16.5 ms，进程 CPU 13.2% → 9.7%。推送是同步的，第二个绘制缓冲没有收益，不再分配。
- **主循环按 LVGL 下一个定时器到期时间等待**，最长 5 ms：动画页面帧率提高 6%～10%。
- 刷新周期保持 16 ms，分段保持 4096 字节。`spidev.bufsiz` 从 4096 提到 65535 约有 3% 收益，不值得改内核启动参数。
- NEON 旋转、独立推送线程的收益不足以抵消复杂度，不采用。

**调试接入：** 板上 `/etc/init.d/S95wifi-ap` 开机后台运行 `/home/root/wifi.sh` 启动热点（SSID `RK3506`，5 GHz 36 信道，wlan0 `192.168.10.12`，日志 `/var/log/wifi-ap.log`），可 `ssh root@192.168.10.12`。该脚本只存在于板端 rootfs，重刷 rootfs 后需重建或加入 SDK overlay。
