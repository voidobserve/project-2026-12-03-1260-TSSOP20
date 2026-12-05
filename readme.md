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
│   ├─ anim.c/.h       动画帧表（数据在 code 区）
│   ├─ rf433.c/.h      433 解码（已从北陀 BT-81 移植、裁剪：只解键值）
│   ├─ key_driver.c/.h 按键驱动（只产生"按下"事件，10ms 扫描）
│   └─ main.c          主循环
├─ 脚位和功能.md       引脚/驱动链（依据 PCB 网表）
└─ readme.md           本文件
```

## 关键参数

| 项 | 值 | 说明 |
| --- | --- | --- |
| 系统时钟 | 48MHz | SDK 强制 FLASH 访问 = 系统时钟/2，取指 24MHz |
| PWM 载波 | 4400Hz（可调 4.2k~4.6k） | 由 `PWM_FREQ_HZ` 名义值 + 时隙循环实际耗时决定 |
| 亮度级数 | 50 级（2%） | `PWM_STEPS`；改 100 即 1%（时隙 2.3us，需实测余量） |
| 动画帧 | 14 字节/帧 | 每帧停留 `ANIM_PWM_FRAMES_PER_STEP` 个 PWM 周期（默认 88 ≈ 20ms） |
| 433 解码 | 24 位帧 / TMR2 10kHz 采样 | 数据脚 P27；只处理"按下"事件，动作表待填 |
| 按键扫描 | 10ms（`KEY_SCAN_CIRCLE_MS`） | 遥控器帧间隔约 64ms，解码自带约 192ms 保持窗口 |
| Flash / RAM | 16KB / 2KB | 动画表是主要占用，格式见 anim.h |

## 怎么改

- **亮度级数**：改 `user_config.h` 的 `PWM_STEPS`（50 → 100）。RAM 表随之从 200B 涨到 400B。
- **PWM 频率**：`PWM_FREQ_HZ` 只用于计算动画节拍；实际载波由 `pwm_output_frame()` 的循环耗时决定，
  上板后用示波器测 P30（最快能测的通道），再回头调 `ANIM_PWM_FRAMES_PER_STEP` 让帧率对。
- **动画数据**：替换 `anim.c` 里的 `g_anim_demo`，格式：N 帧 × 14 字节，亮度 0~PWM_STEPS。

## 未完成（下一会话）

1. `rf433_key_action()`：433 键值 → 动作的映射表（17 个键的码值还没采，见 `样机功能测试\01-样机遥控器信息.md`）。
2. 7 个模式的两张动画表（表 A：20 帧 7 级拖尾；表 B：27 帧 14 阶长拖尾）+ 停顿/速度档，按 `样机功能测试\解析结果\01-报告\模式参数总表.md` 落表。
3. 上板实测：PWM 载波频率、14 路亮度线性度、433 接收是否受 PWM 干扰（TMR2 10kHz 中断会带来几 us 抖动）。

