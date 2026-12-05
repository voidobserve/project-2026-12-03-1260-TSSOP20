// encoding UTF-8
// anim.c —— 参数化流星动画：14 帧灯头扫描 + N 帧淡出（拖尾 7 档可调）
// @depend anim.h（PWM_CH_NUM / PWM_STEPS）

#include "anim.h"

/* ==========================================================================
   动画模型（样机实测，见 样机功能测试\解析结果\01-报告\模式参数总表.md
   §18/§19/§21 的拖尾阶梯、§5 的逐帧淡出表）

     灯头在第 h 路，身后按淡出表衰减：
         h    = 帧号（可以 > 13：扫完最后一颗灯后灯头"走出阵列"，
                     身后那串灯继续逐帧淡掉 —— 这才是流星划过、尾巴熄灭的样子）
         亮度(c) = 满亮                (c == h，且 h 还在阵列内)
                 = 淡出表[N][h-c-1]   (0 < h-c <= N)
                 = 0                  (其它)

     总帧数 = 14 + N；N 就是"拖尾长度"，按 mode+/mode− 走 7 档 {2,4,6,8,10,12,14}。
     淡出表数值：按样机实测百分比生成（表 A 尾 6 帧、表 B 尾 13 帧为实测点，
     其它档在这两条曲线之间插值），刻度是 0~PWM_STEPS（PWM_STEPS=100 时 1% = 1 级）。
     2026-12-05 修：原来表值按 0~50 刻度写死，PWM_STEPS 改成 100 后拖尾只有实测的一半亮度。
   ========================================================================== */

#define ANIM_SWEEP_FRAMES (14) // 灯头扫描帧数：CH0 → CH13
#define ANIM_TAIL_MAX     (14) // 最长拖尾帧数
#define ANIM_TAIL_MIN     (2)  // 最短拖尾帧数
#define ANIM_TAIL_LEVELS  (7)  // mode+/mode− 的档数

// 淡出表：[尾长-1][距离-1]，值 = 亮度级（0~PWM_STEPS）
static const u8 code anim_fade_lut[ANIM_TAIL_MAX][ANIM_TAIL_MAX] = {
    { 83,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  1 帧（总 15）
    { 83,   8,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  2 帧（总 16）
    { 83,  42,   8,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  3 帧（总 17）
    { 83,  55,  30,   8,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  4 帧（总 18）
    { 83,  62,  42,  24,   8,   0,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  5 帧（总 19）
    { 83,  66,  50,  35,  21,   8,   0,   0,   0,   0,   0,   0,   0,   0}, // 尾  6 帧（总 20）
    { 84,  69,  54,  41,  29,  18,   7,   0,   0,   0,   0,   0,   0,   0}, // 尾  7 帧（总 21）
    { 84,  71,  57,  45,  34,  24,  15,   7,   0,   0,   0,   0,   0,   0}, // 尾  8 帧（总 22）
    { 85,  72,  60,  49,  38,  29,  20,  13,   6,   0,   0,   0,   0,   0}, // 尾  9 帧（总 23）
    { 86,  74,  62,  51,  41,  32,  24,  17,  11,   5,   0,   0,   0,   0}, // 尾 10 帧（总 24）
    { 87,  75,  64,  53,  44,  35,  27,  21,  15,   9,   4,   0,   0,   0}, // 尾 11 帧（总 25）
    { 87,  76,  66,  55,  46,  38,  30,  23,  18,  12,   7,   4,   0,   0}, // 尾 12 帧（总 26）
    { 88,  77,  67,  57,  48,  40,  32,  25,  20,  15,  10,   6,   3,   0}, // 尾 13 帧（总 27）
    { 88,  78,  69,  59,  51,  43,  36,  29,  23,  18,  14,   9,   6,   3}, // 尾 14 帧（总 28）
};

/* ==========================================================================
   15 档速度：每档 = 一个动画帧占几个计时拍（1 拍 = 100µs，即 10kHz 节拍）
     换算：档位帧周期(ms) × 10，四舍五入
   ========================================================================== */
const u16 code anim_speed_ticks[ANIM_SPEED_LEVELS] = {
    103, 115, 141, 179, 269, 359, 564, 718,
    936, 1218, 1435, 1653, 1871, 2076, 2294,
};

// mode+/mode− 的 7 档尾长（样机实测 2 帧步进、两端钳位）
static const u8 code anim_tail_ladder[ANIM_TAIL_LEVELS] = {2, 4, 6, 8, 10, 12, 14};

static u8 data anim_frame_index; // 当前帧号
static u8 data tail_frames_now;  // 当前拖尾帧数（2~14）
static u8 data tail_level_now;   // 当前档位（0~6）
static u8 data anim_reverse;     // 1 = 反向

/**
 * @brief 绑定方向并回到第 0 帧
 * @param reverse 1 = 反向（CH13→CH0），0 = 正向
 */
void anim_bind(u8 reverse)
{
    anim_reverse = reverse;
    anim_frame_index = 0;
}

/**
 * @brief 回到第 0 帧（不动方向/拖尾）
 * @note  按键"重播/从头播"要真正从第 0 帧开始；原来 play_start() 只是重发当前帧，
 *        按住 R1C1 会从当前帧续播，和样机"每次按都从头播"不符。
 */
void anim_restart(void)
{
    anim_frame_index = 0;
}

/**
 * @brief 设置拖尾帧数（2~14），并回到第 0 帧
 * @param frames 拖尾帧数，越界自动钳位
 * @note  切模式用（表 A = 6 帧、表 B = 13 帧），mode+/− 也走这里。
 */
void anim_tail_set(u8 frames)
{
    u8 level;

    if (frames < ANIM_TAIL_MIN) {
        frames = ANIM_TAIL_MIN;
    }
    if (frames > ANIM_TAIL_MAX) {
        frames = ANIM_TAIL_MAX;
    }
    tail_frames_now = frames;

    // 同步档位：取最接近的阶梯值，供 mode+/− 继续加减
    level = 0;
    while ((level < (ANIM_TAIL_LEVELS - 1)) && (anim_tail_ladder[level] < frames)) {
        level++;
    }
    tail_level_now = level;
    anim_frame_index = 0;
}

/**
 * @brief 当前拖尾帧数
 */
u8 anim_tail_frames(void)
{
    return tail_frames_now;
}

/**
 * @brief 当前拖尾档位（0~6）
 */
u8 anim_tail_level(void)
{
    return tail_level_now;
}

/**
 * @brief mode+：拖尾加长一档（已到最长则不变）
 */
void anim_tail_longer(void)
{
    u8 i;

    // 按"当前帧数"找阶梯里下一个更大的值：
    // 表 B 预设是 13 帧（不在 2/4/…/14 阶梯上），按档位 +1 会判成"已到顶"，
    // 导致表 B 模式按 mode+ 没反应（2026-12-05 审核发现）。
    for (i = 0; i < ANIM_TAIL_LEVELS; i++) {
        if (anim_tail_ladder[i] > tail_frames_now) {
            anim_tail_set(anim_tail_ladder[i]);
            return;
        }
    }
}

/**
 * @brief mode−：拖尾变短一档（已到最短则不变）
 */
void anim_tail_shorter(void)
{
    u8 i;

    // 同理：按当前帧数找阶梯里下一个更小的值（13 → 12）
    for (i = ANIM_TAIL_LEVELS; i > 0; i--) {
        if (anim_tail_ladder[i - 1] < tail_frames_now) {
            anim_tail_set(anim_tail_ladder[i - 1]);
            return;
        }
    }
}

/**
 * @brief 当前帧某一路的亮度
 * @param channel 0~13（LED1~LED14）
 * @return 亮度 0~PWM_STEPS
 * @note  反向模式在这里镜像通道号，表只有一份。
 */
u8 anim_level(u8 channel)
{
    u8 head;
    u8 dist;

    if (0 == tail_frames_now) {
        return 0; // 兜底：还没 anim_tail_set() 过，别拿 0-1 去索引淡出表
    }

    if (anim_reverse) {
        channel = (u8)(PWM_CH_NUM - 1 - channel);
    }

    /* 灯头位置可以"走出阵列"（> 13）：扫完最后一颗灯后，灯头继续往后走，
       身后那串灯就按淡出表逐个衰减——这才是"流星划过去、尾巴慢慢淡掉"。
       2026-12-05 修：原来把 head 钳在 13，扫完后 tail 帧画面完全不变，
       上板看到的就是"走到最后一颗灯就卡住不动，然后熄灭"。 */
    head = anim_frame_index;
    if (channel > head) {
        return 0; // 灯头还没走到这一路
    }

    dist = (u8)(head - channel);
    if (dist == 0) {
        return PWM_STEPS; // 只有灯头本身在阵列内时才满亮
    }
    if (dist > tail_frames_now) {
        return 0;
    }

    return anim_fade_lut[tail_frames_now - 1][dist - 1];
}

/**
 * @brief 推进一帧，返回 1 表示这一轮播完
 */
u8 anim_step(void)
{
    anim_frame_index++;
    if (anim_frame_index < anim_count()) {
        return 0;
    }

    anim_frame_index = 0;
    return 1;
}

/**
 * @brief 当前帧号
 */
u8 anim_index(void)
{
    return anim_frame_index;
}

/**
 * @brief 这一轮总帧数（= 扫描帧数 + 拖尾帧数）
 */
u8 anim_count(void)
{
    return (u8)(ANIM_SWEEP_FRAMES + tail_frames_now);
}
