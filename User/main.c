// encoding UTF-8
// main.c —— 初始化 + 主循环：喂狗 → 输出 PWM → 推进动画 → 收 433 按键
// @depend io_map / pwm / anim / mode / rf433 / key_driver

#include "include.h"
#include "user_config.h"
#include "io_map.h"
#include "pwm.h"
#include "anim.h"
#include "mode.h"
#include "rf433.h"
#include "key_driver.h"
#include "param.h"
#include "debug_log.h"

/* ==========================================================================
   主循环时序（2026-12-05 改成与载波解耦）

   计时源 = 433 采样中断的 10kHz 自由计数（rf433_tick_get()，1 拍 = 100µs）：
     动画帧周期 = speed_ticks() 拍
     动画一轮   = 帧数 × 帧周期
     自动周期 T = 一轮 + 停顿（自由运行，按键不重置；撞车跳过该拍）
   为什么不再用 PWM 周期计时：PWM_STEPS / 载波一变，动画快慢就跟着变；
   用 10kHz 拍计时后，改亮度级数（甚至换载波）都不影响动画速度，而且分辨率 0.1ms 更细。
   ========================================================================== */

// 调试便利：>0 时每隔 N 秒自动切一个模式，便于不上遥控器就把三个模式看一遍（0 = 关）
#define MODE_AUTO_DEMO_SWITCH_SEC (0)

// 参数存盘：最后一次改动后等这么久（PWM 周期数，1.5s）再写 NVR，避免连按磨损 Flash
#define PARAM_SAVE_DELAY_TICKS ((1500UL * ANIM_TIME_TICK_HZ) / 1000UL)

// 亮度档系数（%，样机实测 10 档；见 模式参数总表.md §13）
static const u8 code bright_duty_pct[BRIGHT_LEVEL_COUNT] = {
    26, 29, 31, 34, 39, 47, 57, 66, 79, 98,
};

static u8 data frame_duty[PWM_CH_NUM]; // 当前动画帧的 14 路亮度（给 pwm_set_frame 用）
static u16 data frame_ticks_left;      // 当前帧还剩几个计时拍
static u32 data tick_count;            // 上电以来的计时拍数（u32 自然回绕，比较用差值）
static u16 xdata last_hw_tick;         // 上次读到的 10kHz 硬件计数（算增量用，放 xdata 省 data）
static u32 data next_auto_tick;        // 下一次"自动"动画应该在哪个 tick 开始
static u8 data playing;                // 1 = 正在播动画；0 = 停顿/等待
static u8 data lights_off;             // 1 = demo 关灯状态（所有灯灭，等按键唤醒）
static u8 data bright_index;           // 亮度档（0~9）
static u8 data param_dirty;            // 1 = 参数改了、还没存盘
static u8 data param_save_fail;        // 连续存盘失败次数（最多重试 3 次）
static u32 xdata param_dirty_tick;     // 最后一次改参数的时刻（放 xdata：data 只有 128 字节）
#if MODE_AUTO_DEMO_SWITCH_SEC > 0
static u32 data demo_tick_mark; // 调试自动切模式的时刻标记
#endif

/**
 * @brief 把当前动画帧的亮度搬进 pwm 的帧缓冲
 */
static void play_build_frame(void)
{
    u8 channel;

    u8 pct = bright_duty_pct[bright_index];

    // 动画第 n 路 → 物理 LED 序号：PCB 是 7 列 × 2 行，顺序不对会看成"两排各一颗流星"
    for (channel = 0; channel < PWM_CH_NUM; channel++) {
        // 四舍五入而不是截断：低亮度档（26%）才不至于把几级淡出并成同一级
        frame_duty[io_anim_to_led(channel)] = (u8)(((u16)anim_level(channel) * (u16)pct + 50U) / 100U);
    }
    pwm_set_frame(frame_duty);
}

/**
 * @brief 动画一轮 + 停顿 = 一个自动周期的拍数
 * @note  停顿是时间基准，用 mode 表里的 pause_ms 换算；帧拍数会随速度档变化。
 */
static u32 auto_period_ticks(void)
{
    u32 round_ticks = (u32)speed_ticks() * (u32)anim_count();
    u32 pause_ticks = (u32)mode_info()->pause_ms * (u32)ANIM_TICKS_PER_MS;

    // 样机实测：动画播完还会空一个帧时隙才进停顿（循环 = (帧数+1) x 帧周期 + 停顿），
    // 五个采集都符合这个模型，误差 <7ms
    return round_ticks + (u32)speed_ticks() + pause_ticks;
}

/**
 * @brief 把"下一次自动"推到未来（跳过已经错过的周期网格）
 * @note  按键插播会让本轮结束时刻偏离网格：这里一次性跳过所有已过期的网格点，
 *        周期 T 本身不变——就是实测的"撞车跳过这一次"。
 */
static void auto_grid_resync(void)
{
    u32 period = auto_period_ticks();
    u32 diff;

    // 关灯放很久再唤醒：tick_count 已经跑远，一次到位对齐，避免 while 空转上千次把 PWM 卡住
    diff = (u32)(tick_count - next_auto_tick);
    if (diff >= period) {
        next_auto_tick += (diff / period) * period;
    }
    while ((long)(next_auto_tick - tick_count) <= 0) {
        next_auto_tick += period;
    }
}

/**
 * @brief 从现在开始播一轮动画（帧 0 立即上屏）
 */
static void play_start(void)
{
    anim_restart(); // 从头播（样机每一次按键都是从头播，不是从当前帧续播）
    playing = 1;
    play_build_frame();
    frame_ticks_left = speed_ticks();
}

/**
 * @brief 标脏：参数改了，等主循环挑停顿期存 NVR
 */
static void param_mark_dirty(void)
{
    param_dirty = 1;
    param_dirty_tick = tick_count;
}

/**
 * @brief 亮度加一档（两端钳位），立刻重播
 */
static void bright_up(void)
{
    if (bright_index < (BRIGHT_LEVEL_COUNT - 1)) {
        bright_index++;
        param_mark_dirty();
    }
    play_start();
}

/**
 * @brief 亮度减一档（两端钳位），立刻重播
 */
static void bright_down(void)
{
    if (bright_index > 0) {
        bright_index--;
        param_mark_dirty();
    }
    play_start();
}

/**
 * @brief 上电恢复保存的参数
 * @note  顺序：先切模式（会复位速度/拖尾），再覆盖速度、拖尾、亮度。
 *        校验不过就全用出厂默认，不影响开机。
 */
static void param_apply(void)
{
    param_t p;

    if (!param_load(&p)) {
        bright_index = BRIGHT_INDEX_DEFAULT;
        return;
    }
    if (p.mode_id >= MODE_NUM) {
        p.mode_id = MODE_POWER_ON_ID;
    }
    mode_enter(p.mode_id);
    speed_ticks_apply(p.speed_ticks);
    anim_tail_set(p.tail_frames);
    bright_index = (p.bright_index < BRIGHT_LEVEL_COUNT) ? p.bright_index : BRIGHT_INDEX_DEFAULT;
}

/**
 * @brief 该存盘就存盘（停顿期 + 1.5s 合并）
 * @note  擦写要关中断几毫秒，正在播动画时存会看到闪一下，所以只挑停顿期。
 */
static void param_try_save(void)
{
    param_t p;

    // 关灯状态下也允许存：那时全灭，擦写 100ms 看不见，不存反而会丢用户改动
    if (!param_dirty || playing) {
        return;
    }
    if ((u32)(tick_count - param_dirty_tick) < PARAM_SAVE_DELAY_TICKS) {
        return;
    }

    p.magic = PARAM_MAGIC;
    p.mode_id = mode_current();
    p.speed_ticks = speed_ticks_get();
    p.tail_frames = anim_tail_frames();
    p.bright_index = bright_index;
    p.crc = 0; // param_save 里会补

    if (param_save(&p)) { // 写后校验通过才算存成功
        param_dirty = 0;
        param_save_fail = 0;
    } else {
        param_dirty_tick = tick_count; // 失败后重新等 1.5s 再试，避免同一停顿里连擦 4 次
        if (param_save_fail < 3) {
            param_save_fail++;   // 最多重试 3 次
        } else {
            param_dirty = 0;     // 放弃：别一直擦写 NVR
            param_save_fail = 0; // 计数复位，之后单次瞬时失败还能再试
        }
    }
}

/**
 * @brief 切模式并立刻重播（遥控按到模式键时调用）
 * @param mode_id 模式 ID
 * @note  切模式只改动画/速度，不动自动周期网格：下一次自动仍按原网格到来。
 */
static void app_switch_mode(u8 mode_id)
{
    mode_enter(mode_id);
    param_mark_dirty();
    play_start();
}

/**
 * @brief 一圈主循环之后的动画推进：播放 → 换帧 → 一轮播完进停顿 → 到点自动重播
 * @param elapsed_ticks 这一圈耗掉的 10kHz 拍数（主循环里按硬件计数差值算出来）
 * @note  **必须按"实际过了几拍"扣时间**，不能每圈固定减 1：
 *        一圈是一个 PWM 周期（现在约 900µs ≈ 9 拍），固定减 1 会把动画拖慢 9 倍
 *        （2026-12-05 上板现象：流星走到一半像卡住不动，然后熄灭——就是被拖慢了）。
 */
static void app_anim_tick(u16 elapsed_ticks)
{

    if (lights_off) {
        return; // demo 关灯：不播动画、不自动重播
    }

    if (playing) {
        if (frame_ticks_left > elapsed_ticks) {
            frame_ticks_left = (u16)(frame_ticks_left - elapsed_ticks);
            return; // 本帧还没播够拍数
        }
        // 本帧结束：把"多出来的时间"记到下一帧，别丢掉（否则最快档会系统性偏慢）
        elapsed_ticks = (u16)(elapsed_ticks - frame_ticks_left);
        frame_ticks_left = 0;

        if (anim_step()) { // 一轮播完 → 进停顿
            playing = 0;
            speed_round_done();           // R7C3：每轮 +10.25ms
            pwm_set_frame((const u8 data *)0); // 停顿期间全灭
            auto_grid_resync();           // 网格不变，错过就跳
            return;
        }
        play_build_frame(); // 换下一帧
        if (elapsed_ticks >= speed_ticks()) {
            frame_ticks_left = 0; // 兜底：一圈就超过一整帧，不欠账
        } else {
            frame_ticks_left = (u16)(speed_ticks() - elapsed_ticks);
        }
        return;
    }

    if ((long)(tick_count - next_auto_tick) >= 0) {
        play_start(); // 到点：自动播下一轮
    }
}

/**
 * @brief 执行一个按键请求（切模式 / 调拖尾 / demo 关灯）
 * @param req 请求码（MODE_REQ_xxx）
 * @note  demo 关灯后，**只有 R1C1（开）能点亮**；其余键（含 color±、mode±、speed±、bright±、模式键）
 *        在关灯状态一律忽略（2026-12-05 用户明确要求）。
 */
/**
 * @brief 处理"调参数"类请求（speed± / bright± / mode±）
 * @param req 请求码
 * @return 1 = 已处理；0 = 不是调参数请求
 */
static u8 app_handle_adjust_request(u8 req)
{
    if (MODE_REQ_SPEED_FASTER == req) { // speed+：变快一档 + 立即重播
        u16 ticks_before = speed_ticks_get();

        speed_faster();
        if (speed_ticks_get() != ticks_before) {
            param_mark_dirty(); // 到顶没变就不标脏，省一次 NVR 擦写
        }
        play_start();
    } else if (MODE_REQ_SPEED_SLOWER == req) { // speed−：变慢一档 + 立即重播
        u16 ticks_before = speed_ticks_get();

        speed_slower();
        if (speed_ticks_get() != ticks_before) {
            param_mark_dirty();
        }
        play_start();
    } else if (MODE_REQ_BRIGHT_UP == req) { // bright+：亮度加一档 + 立即重播
        bright_up();
    } else if (MODE_REQ_BRIGHT_DN == req) { // bright−：亮度减一档 + 立即重播
        bright_down();
    } else if (MODE_REQ_TAIL_UP == req) { // mode+：拖尾加长一档 + 立即重播
        u8 tail_before = anim_tail_frames();

        anim_tail_longer();
        if (anim_tail_frames() != tail_before) {
            param_mark_dirty();
        }
        play_start();
    } else if (MODE_REQ_TAIL_DN == req) { // mode−：拖尾变短一档 + 立即重播
        u8 tail_before = anim_tail_frames();

        anim_tail_shorter();
        if (anim_tail_frames() != tail_before) {
            param_mark_dirty();
        }
        play_start();
    } else {
        return 0;
    }

    return 1;
}

/**
 * @brief 执行一个按键请求（切模式 / 调参数 / demo 关灯 / 重播）
 * @param req 请求码（MODE_REQ_xxx 或模式 ID）
 * @note  demo 关灯后：R1C1 及其它功能键能唤醒，**color± 不能唤醒**（样机实测要求）。
 */
static void app_handle_request(u8 req)
{
    if (MODE_REQ_LIGHT_OFF == req) { // demo：立即全灭
        lights_off = 1;
        playing = 0;
        pwm_set_frame((const u8 data *)0);
        return;
    }

    if (lights_off) { // demo 关灯状态：**只允许 R1C1（开）点亮**，其它键一律忽略
        if (MODE_REQ_WAKE_REPLAY == req) {
            lights_off = 0;
            play_start();
        }
        return;
    }

    if (MODE_REQ_WAKE_REPLAY == req) { // R1C1（开）：点亮 + 从头重播
        play_start();
        return;
    }

    if (MODE_REQ_REPLAY == req) { // color±：只重播（关灯状态已在上面被拦掉）
        play_start();
        return;
    }

    if (app_handle_adjust_request(req)) {
        return;
    }

    if (req < MODE_NUM) { // 合法模式 ID 才切模式，未知请求码直接忽略
        app_switch_mode(req);
    }
}

#if USER_DEBUG_LOG_ENABLE
/**
 * @brief 收到新的 433 帧就打印"原始帧 + 键值"
 * @note  只在主循环里调用（中断里不打印）；相同帧不重复打印，避免遥控器连发刷屏。
 *        输出格式：433 F=1A2B3C K=05
 *        关闭 USER_DEBUG_LOG_ENABLE 后整个函数和打印语句都不产生代码。
 */
static void app_debug_433(void)
{
    static u32 xdata last_seq = 0;
    static u32 xdata last_frame = 0;
    static u16 xdata last_tick = 0;
    u32 seq = rf433_frame_seq_get();
    u32 raw;
    u16 tick_now;

    if (seq == last_seq) {
        return; // 没有新帧
    }
    last_seq = seq;

    raw = rf433_last_frame_get();
    if (0 == raw) {
        return;
    }

    tick_now = rf433_tick_get();
    // 同一帧连发（按住不放）：不刷屏，只把时刻往前推；
    // 但隔了超过按键超时再出现同一帧 = 松开后又按了同一个键 → 要重新打印。
    if ((raw == last_frame) && ((u16)(tick_now - last_tick) < RF433_KEY_TIMEOUT_TICKS)) {
        last_tick = tick_now;
        return;
    }
    last_frame = raw;
    last_tick = tick_now;

    DEBUG_LOG("433 F=");
    DEBUG_LOG_HEX(raw, 6);
    DEBUG_LOG(" K=");
    DEBUG_LOG_HEX(raw & RF433_KEY_MASK, 2);
    DEBUG_LOG("\r\n");
}
#endif // USER_DEBUG_LOG_ENABLE

/**
 * @brief 收按键：产生按下事件交给动作层，并执行"切模式请求"
 * @note  按键动作只登记请求（mode_request），真正的显示切换在这里做，避免在
 *        扫描路径里改动画状态。
 */
static void app_handle_keys(void)
{
    u8 key_val;
    u8 req;

    if (key_driver_poll(&key_val)) {
        rf433_key_action(key_val);
    }
    req = mode_take_request();
    if (MODE_REQ_NONE != req) {
        app_handle_request(req);
    }
}

/**
 * @brief 上电初始化 + 主循环
 * @note  顺序不能乱：io_map_init() 不先做，PWM 输出和 433 输入都没有正确的引脚模式。
 *        主循环是一圈软件 PWM 时隙循环，任何阻塞调用都会把载波拉垮
 *        （433 解码已在 TMR2 中断里，不占主循环）。
 */
void main(void)
{
    system_init();

#if USER_DEBUG_ENABLE
    debug_init();
    DEBUG_LOG("PIO_METEOR_14 start\r\n");
#endif

    io_map_init();     // 14 路推挽输出 + P27 输入上拉
    pwm_init();        // 软件 PWM 表清零（全灭）
    rf433_init();      // 433 解码：TMR2 10kHz 采样 + 24 位帧解码
    key_driver_init(); // 按键扫描节拍起点
    mode_init();       // 进入出厂默认模式（R6C1），绑定动画表
    param_apply();     // 有存过的参数就覆盖（模式/速度/拖尾/亮度）

    tick_count = 0;
    last_hw_tick = rf433_tick_get();
    next_auto_tick = 0; // 上电立即播第一轮
    playing = 0;
    lights_off = 0;
    param_dirty = 0;      // 亮度已在 param_apply() 里恢复（没存过才用默认），这里不能再赋值覆盖
    param_dirty_tick = 0;
#if MODE_AUTO_DEMO_SWITCH_SEC > 0
    demo_tick_mark = 0;
#endif

    while (1) {
        u16 hw_tick;      // 本圈读完的 10kHz 硬件计数
        u16 elapsed_ticks; // 本圈耗掉的拍数

        WDT_KEY = WDT_KEY_VAL(0xAA); // SDK 喂狗惯例：写 0xAA 并清 wdt_pending

        pwm_output_frame(); // 输出一整周期（载波由 PWM_STEPS 决定），期间只被 TMR2 中断打断

        hw_tick = rf433_tick_get();                  // 10kHz 硬件计数（u16 自然回绕）
        elapsed_ticks = (u16)(hw_tick - last_hw_tick); // 差值 = 本圈真实耗时（拍）
        last_hw_tick = hw_tick;
        tick_count += elapsed_ticks;

        app_anim_tick(elapsed_ticks);
        app_handle_keys();
        param_try_save();
#if USER_DEBUG_LOG_ENABLE
        app_debug_433(); // 串口打印 433 原始帧 + 键值（P14）
#endif

#if MODE_AUTO_DEMO_SWITCH_SEC > 0
        if ((tick_count - demo_tick_mark) >= (MODE_AUTO_DEMO_SWITCH_SEC * ANIM_TIME_TICK_HZ)) {
            demo_tick_mark = tick_count;
            app_switch_mode((u8)((mode_current() + 1) % MODE_NUM));
        }
#endif
    }
}
