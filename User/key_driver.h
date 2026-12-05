// encoding UTF-8
// key_driver.h —— 按键驱动：只产生"按下"事件（10ms 扫描 433 键值，抓到按下沿报一次）
// @depend rf433.h（rf433_get_key / rf433_tick_get）、user_config.h

#ifndef __APP_KEY_DRIVER_H__
#define __APP_KEY_DRIVER_H__

#include "user_config.h"

/* ==========================================================================
   为什么不做消抖/长按/连击：
     - 433 解码本身已校验 24 位帧（宽度不合理直接丢帧），不会像机械按键那样抖；
     - rf433_get_key() 自带156ms 保持窗口（52ms×3），遥控器帧与帧之间（64ms）不会被当成抬起；
     - 本板动作都是"一按一次"，长按连发由用户连按实现。
   ========================================================================== */

void key_driver_init(void);

// 主循环里频繁调用（自己按 10ms 节拍限速，不阻塞）；返回 1 = 刚按下，*key_val 有效
u8 key_driver_poll(u8 *key_val);

#endif // __APP_KEY_DRIVER_H__
