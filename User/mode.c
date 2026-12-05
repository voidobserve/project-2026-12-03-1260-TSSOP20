// encoding UTF-8
// mode.c —— 模式表 + 速度档管理（切模式复位默认档、speed± 调档、R7C3 逐轮变慢）
// @depend mode.h、anim.h（anim_speed_ticks / anim_bind）

#include "mode.h"

/* ==========================================================================
   模式参数（样机实测，见 样机功能测试\解析结果\01-报告\模式参数总表.md）

   帧拍数 default_ticks 由实测帧周期换算（1 拍 = 100us，即 ×10）：
     R6C1： 71.76ms ->  718 拍（第 7 档）      表 A / 20 帧 / 长暗场
     R6C2： 71.76ms ->  718 拍（第 7 档）      表 A / 20 帧 / 快循环
     R6C3： 10.25ms ->  103 拍（第 0 档最快）  表 B / 27 帧 / 长暗场
     R7C1：229.36ms -> 2294 拍（第 14 档最慢） 表 A / 20 帧 / 快循环
     R7C2： 56.39ms ->  564 拍（第 6 档）      表 B / 27 帧 / 快循环
     R7C3： 42.20ms ->  422 拍（自动变慢起点） 表 B / 27 帧 / 长暗场 + 逐轮变慢
     R5C2： 71.76ms ->  718 拍（第 7 档）      表 A 列镜像 / 20 帧 / 快循环（反向）
   停顿只有三种值：3.51s（快循环）、1.51s（R7C2）、30.55s（长暗场）；与帧周期无关。
   ========================================================================== */
/* 循环模型（五个采集全对上，误差 <7ms）：
     循环 = (帧数 + 1) 个帧时隙 + 恒定停顿
   即动画播完最后还要空一个帧时隙才进停顿（肉眼就是"黑一下"），所以：
     R7C1：21 x 229.36 + 3510 = 8327ms（实测 8315）
     R7C2：28 x  56.29 + 1510 = 3086ms（实测 3079）
     R7C3：28 x 229.30 + 30550 = 36970ms（实测 37000）
   那一个空时隙在 main.c 的 auto_period_ticks() 里补（+speed_ticks()），这里只放恒定停顿。 */
#define PAUSE_FAST_LOOP_MS (3510)  // 快循环停顿 3.51s（R7C1）
#define PAUSE_R7C2_MS      (1510)  // R7C2 快循环停顿 1.51s
#define PAUSE_LONG_DARK_MS (30550) // 长暗场停顿 ≈30.55s（R7C3）

// 各模式进入时的默认帧拍数（样机实测帧周期 ÷ 227us，四舍五入）
#define TICKS_R6C1_DEFAULT (718)  //  71.76ms（第 7 档）
#define TICKS_R6C2_DEFAULT (718)  //  71.76ms（第 7 档）
#define TICKS_R6C3_DEFAULT (103)  //  10.25ms（第 0 档，最快）
#define TICKS_R7C1_DEFAULT (2294) // 229.36ms（第 14 档，最慢）
#define TICKS_R7C2_DEFAULT (564)  //  56.39ms（第 6 档）
#define TICKS_R7C3_DEFAULT (422)  //  42.20ms（自动变慢起点，非整档）
#define TICKS_R5C2_DEFAULT (718)  //  71.76ms（第 7 档）

// 拖尾帧数：样机的"表 A" = 尾 6 帧（总 20 帧）、"表 B" = 尾 13 帧（总 27 帧）
#define TAIL_SHORT (6)
#define TAIL_LONG  (13)

static const mode_t code mode_table[MODE_NUM] = {
    // R6C1：短拖尾（表 A = 尾 6 帧）、正向、快循环 3.51s、默认第 7 档
    {0, TAIL_SHORT, PAUSE_FAST_LOOP_MS, TICKS_R6C1_DEFAULT, 0},
    // R6C2：短拖尾、正向、快循环 3.51s、默认第 7 档
    {0, TAIL_SHORT, PAUSE_FAST_LOOP_MS, TICKS_R6C2_DEFAULT, 0},
    // R6C3：长拖尾（表 B = 尾 13 帧）、正向、长暗场 30.55s、默认第 0 档
    {0, TAIL_LONG, PAUSE_LONG_DARK_MS, TICKS_R6C3_DEFAULT, 0},
    // R7C1：短拖尾、正向、快循环 3.51s、默认第 14 档（最慢）
    {0, TAIL_SHORT, PAUSE_FAST_LOOP_MS, TICKS_R7C1_DEFAULT, 0},
    // R7C2：长拖尾、正向、快循环 1.51s、默认第 6 档
    {0, TAIL_LONG, PAUSE_R7C2_MS, TICKS_R7C2_DEFAULT, 0},
    // R7C3：长拖尾、正向、长暗场 30.55s、默认从 186 拍起逐轮 +45 拍
    {0, TAIL_LONG, PAUSE_LONG_DARK_MS, TICKS_R7C3_DEFAULT, 1},
    // R5C2：短拖尾、反向（列镜像 CH13->CH0）、快循环 3.51s、默认第 7 档
    {1, TAIL_SHORT, PAUSE_FAST_LOOP_MS, TICKS_R5C2_DEFAULT, 0},
};

static u8 data mode_id;                  // 当前模式
static u16 data speed_ticks_cur;         // 当前每帧拍数
static u8 data speed_level_cur;          // 当前档位索引（0 最快 ~ 14 最慢）
static u8 data auto_slow_on;             // 1 = 本模式正处在"自动变慢"状态
static u8 data mode_req;                 // 待处理的切模式请求（MODE_REQ_NONE = 无）

/**
 * @brief 按拍数找最接近的档位索引
 * @param ticks 每帧 PWM 周期数
 * @return 0~ANIM_SPEED_LEVELS-1
 * @note  用户按 speed± 时用；自动变慢的中间值会就近落到相邻整档。
 */
static u8 ticks_to_level(u16 ticks)
{
    u8 idx;
    u8 best = 0;
    u16 best_diff = 0xFFFF;

    for (idx = 0; idx < ANIM_SPEED_LEVELS; idx++) {
        u16 cur = anim_speed_ticks[idx];
        u16 diff = (cur > ticks) ? (u16)(cur - ticks) : (u16)(ticks - cur);

        if (diff < best_diff) {
            best_diff = diff;
            best = idx;
        }
    }

    return best;
}

/**
 * @brief 上电进入默认模式
 * @note  现在 433 键码未采，先用 MODE_POWER_ON_ID 固定；键码到了由按键动作调用 mode_enter()。
 */
void mode_init(void)
{
    mode_enter(MODE_POWER_ON_ID);
}

/**
 * @brief 切模式：绑定动画表、速度复位到该模式默认档、从第 0 帧立即重播
 * @param mode_id 模式 ID（MODE_R7C1 等）
 * @note  样机实测：切模式后速度索引回到默认值，不继承上次调整。
 */
void mode_enter(u8 mode_id_in)
{
    const mode_t *info;

    if (mode_id_in >= MODE_NUM) {
        mode_id_in = MODE_POWER_ON_ID;
    }
    mode_id = mode_id_in;
    info = &mode_table[mode_id];

    anim_bind(info->reverse);
    anim_tail_set(info->default_tail);

    speed_ticks_cur = info->default_ticks;
    speed_level_cur = ticks_to_level(speed_ticks_cur);
    auto_slow_on = info->auto_slow;
    mode_req = MODE_REQ_NONE;
}

/**
 * @brief 请求切模式（按键动作里调用）
 * @note  只登记请求，真正的动画切换在主循环里做——中断/按键路径不能直接改显示状态。
 */
void mode_request(u8 mode_id)
{
    mode_req = mode_id;
}

/**
 * @brief 取走切模式请求
 * @return 模式 ID；MODE_REQ_NONE = 没有请求
 */
u8 mode_take_request(void)
{
    u8 req = mode_req;

    mode_req = MODE_REQ_NONE;
    return req;
}

/**
 * @brief 当前模式 ID
 */
u8 mode_current(void)
{
    return mode_id;
}

/**
 * @brief 当前模式参数
 */
const mode_t *mode_info(void)
{
    return &mode_table[mode_id];
}

/**
 * @brief 当前每帧 PWM 周期数
 */
u16 speed_ticks(void)
{
    return speed_ticks_cur;
}

/**
 * @brief speed+：变快一档（索引减小，两端钳位）
 * @note  手动调档后关掉自动变慢（样机也是这样：按了 speed± 就锁在整档上）。
 */
void speed_faster(void)
{
    u8 level;

    // 当前拍数若不等于整档值（例如 R7C3 的 422），先吸附到最近整档再走一档，
    // 否则 422 -> 269 会一下跳两档。
    speed_level_cur = ticks_to_level(speed_ticks_cur);
    level = speed_level_cur;
    if (level > 0) {
        level--;
    }
    speed_level_cur = level;
    speed_ticks_cur = anim_speed_ticks[level];
    auto_slow_on = 0;
}

/**
 * @brief speed-：变慢一档（索引增大，两端钳位）
 */
void speed_slower(void)
{
    u8 level;

    speed_level_cur = ticks_to_level(speed_ticks_cur);
    level = speed_level_cur;
    if (level < (ANIM_SPEED_LEVELS - 1)) {
        level++;
    }
    speed_level_cur = level;
    speed_ticks_cur = anim_speed_ticks[level];
    auto_slow_on = 0;
}

/**
 * @brief 一轮播完后的处理：自动变慢模式在这里 +103 拍（封顶 2294 拍）
 * @note  只改下一轮的拍数，不打断当前停顿；手动调过档就不再生效。
 */
void speed_round_done(void)
{
    if (!auto_slow_on) {
        return;
    }
    if (speed_ticks_cur >= MODE_AUTO_SLOW_MAX_TICKS) {
        speed_ticks_cur = MODE_AUTO_SLOW_MAX_TICKS; // 到最慢档封顶
        return;
    }

    speed_ticks_cur = (u16)(speed_ticks_cur + MODE_AUTO_SLOW_STEP_TICKS);
    if (speed_ticks_cur > MODE_AUTO_SLOW_MAX_TICKS) {
        speed_ticks_cur = MODE_AUTO_SLOW_MAX_TICKS;
    }
    speed_level_cur = ticks_to_level(speed_ticks_cur);
}

/**
 * @brief 当前速度档索引
 */
u8 speed_level_get(void)
{
    return speed_level_cur;
}

/**
 * @brief 直接应用某个速度档（上电从 NVM 恢复时用）
 * @param level 档位索引，越界钳位
 * @note  恢复后关掉自动变慢，避免一上电就又开始逐轮变慢。
 */
void speed_level_apply(u8 level)
{
    if (level >= ANIM_SPEED_LEVELS) {
        level = (u8)(ANIM_SPEED_LEVELS - 1);
    }
    speed_level_cur = level;
    speed_ticks_cur = anim_speed_ticks[level];
    auto_slow_on = 0;
}

/**
 * @brief 当前帧拍数（存盘用；R7C3 的 422 拍不是整档值，不能只存档位）
 */
u16 speed_ticks_get(void)
{
    return speed_ticks_cur;
}

/**
 * @brief 直接应用某帧拍数（上电从 NVM 恢复时用）
 * @param ticks 每帧计时拍数
 * @note  恢复后保留当前模式的"自动变慢"属性（R7C3 需要），但不继承中途的档位。
 */
void speed_ticks_apply(u16 ticks)
{
    if (ticks < 1) {
        ticks = 1;
    }
    speed_ticks_cur = ticks;
    speed_level_cur = ticks_to_level(ticks);
    auto_slow_on = mode_info()->auto_slow;
}
