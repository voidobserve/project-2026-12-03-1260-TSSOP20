// encoding UTF-8
// rf433.h —— 433 接收解码：TMR2 10kHz 采样 P27，解 24 位帧出键值（含156ms 保持窗口（52ms×3））
// @depend user_config.h（临界区宏 / MS_PER_SECOND）

#ifndef __APP_RF433_H__
#define __APP_RF433_H__

#include "user_config.h"

/* ==========================================================================
   433 接收（模块 U4 数据脚 → P27，芯片第 20 脚）

   保留：TMR2 10kHz 采样中断、24 位帧解码（比例判据，抗 RC 温漂/遥控器频偏）、
         按键保持窗口（遥控器帧间隔约 52ms，避免帧与帧之间被当成抬起）；
   去掉：对码学习、Flash 存地址、PWM 占空比调节、多遥控器映射表、长按类事件。

   与 key_driver 的分工：本模块只回答"现在还按着哪个键"，key_driver 负责扫描节拍
   和"没按 → 按下"的边沿判定。
   ========================================================================== */

#define RF433_KEY_NONE    (0xFF)           // 没有任何键按着
#define RF433_SAMPLE_HZ   (ANIM_TIME_TICK_HZ) // TMR2 采样率 = 动画计时拍（单一来源，1 拍 = 100µs）
#define RF433_PIN_MASK_P2 (0x80)           // P27 在 P2 里的位（bit7）
#define RF433_KEY_MASK    ((u32)0xFF)      // 取低 8 位当键值
#define RF433_FRAME_LSB   ((u32)0x00000001) // 一帧 24 位，拼帧时从最低位往里放

/* ==========================================================================
   按键超时（帧间保持窗口）

   遥控器实测：一帧数据约 39ms，加上帧间隔一帧约 52ms（按住不放时就是这样连发）。
   判据：收到有效帧就把"最后有效时刻"刷新；之后超过超时窗口没再收到才判抬起。
   窗口取 3 帧 = 156ms：
     - 帧间隔 52ms 内不会误判松手；
     - 万一漏收 1~2 帧也不会误判松手；
     - 松手后最多 156ms 就报抬起，重按能被识别成新的一次按下。
   ========================================================================== */
#define RF433_FRAME_PERIOD_MS   (52)                                   // 一帧 + 帧间隔
#define RF433_KEY_TIMEOUT_MS    (RF433_FRAME_PERIOD_MS * 3)            // 保持窗口 156ms
#define RF433_KEY_TIMEOUT_TICKS ((u16)((RF433_SAMPLE_HZ / MS_PER_SECOND) * RF433_KEY_TIMEOUT_MS))

// 配好 TMR2 10kHz 采样中断（P27 的输入+上拉在 io_map_init() 里已配好）
void rf433_init(void);

// 10kHz 计数，u16 自然回绕；调用方按差值算节拍（key_driver 用）
u16 rf433_tick_get(void);

// 当前按键键值；RF433_KEY_NONE = 没按（内部有156ms 保持窗口（52ms×3））
u8 rf433_get_key(void);

#if USER_DEBUG_LOG_ENABLE
// 调试用：最近一帧原始数据（24 位）与"收到帧"的序号；只读快照，不清任何标志
u32 rf433_last_frame_get(void);
u32 rf433_frame_seq_get(void);
#endif

// 键值 → 动作（17 个键值 0x01~0x15 已填；未定义键值静默忽略）
void rf433_key_action(u8 key_val);

#endif // __APP_RF433_H__
