// encoding UTF-8
// key_driver.c —— 10ms 扫一次 433 键值，"没按→按下"时报一次 PRESS
// @depend rf433.h（rf433_get_key / rf433_tick_get）

#include "key_driver.h"
#include "rf433.h"

// 扫描节拍换算成 10kHz 计数：10ms → 10 个计数/ms × 10ms = 100 个计数
#define KEY_SCAN_TICKS ((u16)((RF433_SAMPLE_HZ / MS_PER_SECOND) * KEY_SCAN_CIRCLE_MS))

static u16 data scan_tick; // 上次扫描时的 10kHz 计数（放 data）
static u8 data last_key;   // 上次扫描到的键值，用来抓"按下沿"

/**
 * @brief 记下扫描节拍起点并清"上次键值"
 * @note  必须在 rf433_init() 之后调用（要用它的 tick）；清键值避免上电首扫误报按下。
 */
void key_driver_init(void)
{
    scan_tick = rf433_tick_get();
    last_key = RF433_KEY_NONE;
}

/**
 * @brief 扫描一次按键，返回是否刚按下
 * @param key_val 出参：本次按下的键值
 * @return 1 = 刚按下；0 = 无事件
 * @note  用 u16 差值计节拍，计数器回绕安全；按住不放不会重复报；不要在中断里调用。
 */
u8 key_driver_poll(u8 *key_val)
{
    u16 tick_now;
    u8 current_key;

    tick_now = rf433_tick_get();
    if ((u16)(tick_now - scan_tick) < KEY_SCAN_TICKS) {
        return 0; // 10ms 节拍还没到
    }
    scan_tick = tick_now;

    current_key = rf433_get_key();

    if (current_key == last_key) {
        return 0; // 没变化：按住不放不会重复报
    }
    last_key = current_key;

    if (RF433_KEY_NONE == current_key) {
        return 0; // 抬起：本板不处理
    }

    *key_val = current_key;
    return 1; // 按下瞬间，动作不用等松手
}
