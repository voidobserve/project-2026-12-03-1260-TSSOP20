// encoding UTF-8
// anim.h —— 参数化流星动画：14 帧灯头扫描 + N 帧指数淡出，拖尾长度 7 档可调
// @depend pwm.h（PWM_CH_NUM / PWM_STEPS）

#ifndef __APP_ANIM_H__
#define __APP_ANIM_H__

#include "user_config.h"
#include "pwm.h"

/* ==========================================================================
   动画模型（样机实测，见 样机功能测试\解析结果\01-报告\模式参数总表.md §16）

   - 一帧 = 灯头在某一通道满亮，身后若干路按指数淡出；
   - 前 14 帧灯头从 CH0 走到 CH13；之后灯头可以"走出阵列"，身后那串灯按淡出表逐帧熄灭；
   - 总帧数 = 14 + 拖尾帧数；拖尾 7 档：2/4/6/8/10/12/14 帧（总 16~28 帧）；
   - 样机的表 A（20 帧）= 拖尾 6 帧、表 B（27 帧）= 拖尾 13 帧，是同一套模型的两个档；灯头扫完最后一颗后可以"走出阵列"，身后按淡出表逐帧熄灭。
   ========================================================================== */

// 15 档速度：每档 = 一个动画帧占几个计时拍（1 拍 = 100µs）
#define ANIM_SPEED_LEVELS (15)
extern const u16 code anim_speed_ticks[ANIM_SPEED_LEVELS];
void anim_bind(u8 reverse);      // 绑定方向（1 = 反向 CH13→CH0）并回第 0 帧
void anim_restart(void);         // 回到第 0 帧（按键"从头重播"用）
void anim_tail_set(u8 frames);   // 设拖尾帧数（2~14），并回第 0 帧
u8 anim_tail_frames(void);       // 当前拖尾帧数
u8 anim_tail_level(void);        // 当前档位（0~6）
void anim_tail_longer(void);     // mode+：拖尾加长一档（到顶不变）
void anim_tail_shorter(void);    // mode−：拖尾变短一档（到底不变）

u8 anim_level(u8 channel);       // 当前帧某通道亮度（0~PWM_STEPS）
u8 anim_step(void);              // 推进一帧；返回 1 = 这一轮播完
u8 anim_index(void);             // 当前帧号
u8 anim_count(void);             // 这一轮总帧数（14 + 拖尾）

#endif // __APP_ANIM_H__
