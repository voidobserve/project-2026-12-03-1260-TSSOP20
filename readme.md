# PIO_METEOR_14 —— 纯 IO 流星灯（14 路，软件 PWM）

## 这是什么

PIO_METEOR_14 光纤流星灯控制板：TX8C1260（TSSOP20），14 路白光流星灯由 14 个
SOT23 N-MOS 低边驱动，1 路 433 接收模块输入。**不使用片上 PWM / LEDC / SPI**，
亮度全部靠 GPIO 软件 PWM 输出。

## 目录

```
code/project-2026-12-03-1260-TSSOP20/
├─ .agents/            项目约束与说明（先读 说明文件.md）
├─ Libraries/          原厂 SDK（Include / Source / Startup），勿改
├─ Project/Keil/       Keil C51 工程（Project.uvproj）
├─ User/               业务代码
│   ├─ user_config.h   可调参数（PWM 频率、级数、动画节拍）
│   ├─ io_map.c/.h     引脚映射（14 路 + 433）
│   ├─ pwm.c/.h        14 路软件 PWM（查表法）
│   ├─ anim.c/.h       参数化流星动画（14 帧扫描 + 7 档拖尾淡出表）
│   ├─ rf433.c/.h      433 解码（已从北陀 BT-81 移植、裁剪：只解键值）
│   ├─ key_driver.c/.h 按键驱动（只产生"按下"事件，10ms 扫描）
│   ├─ mode.c/.h       7 个模式表 + 速度档 + 请求分发
│   ├─ param.c/.h      NVR 参数存取（模式/速度拍数/拖尾/亮度）
│   ├─ debug_log.c/.h  调试串口日志（P14，量产关闭）
│   └─ main.c          主循环
├─ 脚位和功能.md       引脚/驱动链（依据 PCB 网表）
└─ readme.md           本文件
```

## 关键参数

| 项 | 值 | 说明 |
| --- | --- | --- |
| 系统时钟 | 48MHz | SDK `system.c` 设 `FLASH_TIMEREG1=0x58`，FLASH 访问 = 系统/3（取指 16MHz） |
| PWM 载波 | 名义 4400Hz（实际由每时隙耗时决定，约 1~4kHz） | `PWM_FREQ_HZ` 只是名义值；上板实测后回填 |
| 亮度级数 | **100 级（1%）** | `PWM_STEPS`；时隙表 100×4=400B xdata |
| 动画帧 | 14 帧扫描 + 2~14 帧淡出 | 帧周期按 10kHz 拍计（15 档 103~2294 拍 = 10.25~229.36ms） |
| 433 解码 | 24 位帧 / TMR2 10kHz 采样 | 数据脚 P27；17 键动作表已填（0x01~0x15） |
| 按键扫描 | 10ms（`KEY_SCAN_CIRCLE_MS`） | 遥控器帧间隔约 52ms，解码自带 156ms 保持窗口（52ms×3） |
| Flash / RAM | 16KB / 2KB | 动画表是主要占用，格式见 anim.h |

## 怎么改

- **亮度级数**：改 `user_config.h` 的 `PWM_STEPS`；时隙表大小 = `PWM_STEPS × 4` 字节（xdata）。
  注意：动画计时已经和 PWM 载波解耦（用 10kHz 拍），改 `PWM_STEPS` **不会**影响动画快慢。
- **PWM 频率**：`PWM_FREQ_HZ` 只是名义值；实际上板用示波器测 P30，把实测值回填注释。
- **动画**：`anim.c` 里改灯头扫描帧数/淡出表/速度表；拖尾档位 `anim_tail_ladder[]`。

## 状态

- 功能已全部实现：14 路软件 PWM（100 级）、参数化流星动画（7 档拖尾）、7 个模式、15 档速度、
  10 档亮度、433 遥控 17 键、NVR 参数存盘、demo 关灯（只有 R1C1 能点亮）。
- 三轮审核 + 宿主机行为仿真 70 条用例已完成，问题已修。
- **待上板复测**：载波/占空比、换帧卡顿、动画速度、拖尾亮度、参数断电恢复、433 抗干扰。

