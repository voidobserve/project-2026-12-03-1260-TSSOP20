// encoding UTF-8
// mode.h —— 模式表：每个遥控模式 = 一张动画表 + 停顿 + 默认速度档 + 是否自动变慢
// @depend anim.h（动画表 / 速度节拍）

#ifndef __APP_MODE_H__
#define __APP_MODE_H__

#include "user_config.h"
#include "anim.h"

/* ==========================================================================
   已落地的 7 个模式（都经长采集验证）：6 个正向 + 1 个反向（R5C2，表 A 列镜像）。
   以后再加模式时，MODE_NUM 和 mode_table[] 要同步扩。
   ========================================================================== */
#define MODE_R6C1 (0) // 短拖尾·长暗场
#define MODE_R6C2 (1) // 短拖尾·快循环
#define MODE_R6C3 (2) // 长拖尾·长暗场
#define MODE_R7C1 (3) // 短拖尾·快循环（最慢档 229ms）
#define MODE_R7C2 (4) // 长拖尾·快循环
#define MODE_R7C3 (5) // 长拖尾·长暗场·逐轮变慢
#define MODE_R5C2 (6) // 反向（表 A 列镜像）·快循环
#define MODE_NUM  (7)

// 调试用：上电进哪个模式（433 键码还没采到，先固定一个便于示波器验证）
// 可选：MODE_R6C1 / MODE_R6C2 / MODE_R6C3 / MODE_R7C1 / MODE_R7C2 / MODE_R7C3 / MODE_R5C2
#define MODE_POWER_ON_ID (MODE_R6C1) // 样机实测上电默认 = 表 A 正向 / 尾 6 帧 / 71.76ms / 3.51s

// R7C3 自动变慢：每轮 +10.25ms = 103 拍（10kHz 计时）；封顶最慢档 229.36ms = 2294 拍
#define MODE_AUTO_SLOW_STEP_TICKS (103)
#define MODE_AUTO_SLOW_MAX_TICKS  (2294)

typedef struct {
    u8 reverse;             // 1 = 反向（列镜像）
    u8 default_tail;        // 进入该模式的拖尾帧数（样机表 A = 6、表 B = 13）
    u16 pause_ms;           // 一轮播完后的停顿
    u16 default_ticks;      // 进入该模式时的帧拍数（样机实测默认档）
    u8 auto_slow;           // 1 = 每轮自动变慢（R7C3）
} mode_t;

#define MODE_REQ_NONE    (0xFF) // 没有待处理的请求
#define MODE_REQ_TAIL_UP (0xFE) // mode+：拖尾加长一档
#define MODE_REQ_TAIL_DN (0xFD) // mode−：拖尾变短一档
#define MODE_REQ_LIGHT_OFF (0xFC) // demo：立即关灯（任意其它键唤醒）
#define MODE_REQ_BRIGHT_UP (0xFB) // bright+：亮度加一档
#define MODE_REQ_BRIGHT_DN (0xFA) // bright−：亮度减一档
#define MODE_REQ_REPLAY    (0xF9) // color±：只重播，不能把关灯状态点亮
#define MODE_REQ_WAKE_REPLAY (0xF6) // R1C1（开）：点亮 + 从头重播
#define MODE_REQ_SPEED_FASTER (0xF8) // speed+：变快一档
#define MODE_REQ_SPEED_SLOWER (0xF7) // speed−：变慢一档

void mode_init(void);          // 上电进 MODE_POWER_ON_ID
void mode_request(u8 mode_id); // 请求切模式（按键动作里调用，主循环执行）
u8 mode_take_request(void);    // 取走请求；MODE_REQ_NONE = 没有
void mode_enter(u8 mode_id);   // 切模式：复位速度、从第 0 帧立即重播
u8 mode_current(void);
const mode_t *mode_info(void); // 当前模式参数（帧数/停顿/变慢标志）

// 当前帧拍数（每帧占几个计时拍，1 拍 = 100µs）
u16 speed_ticks(void);
void speed_faster(void); // speed+：变快（档位索引减小）
void speed_slower(void); // speed-：变慢（档位索引增大）
void speed_round_done(void); // 一轮播完：R7C3 在这里逐轮 +10.25ms
u8 speed_level_get(void);      // 当前速度档索引（存盘用）
void speed_level_apply(u8 level);  // 直接应用某个速度档（上电恢复用）
void speed_ticks_apply(u16 ticks); // 直接应用某帧拍数（R7C3 这种非整档模式恢复用）
u16 speed_ticks_get(void);          // 当前帧拍数（存盘用）

#endif // __APP_MODE_H__
