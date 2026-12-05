// encoding UTF-8
// pwm.c —— 帧 → 时隙端口字节表的展开，以及逐时隙输出

#include "pwm.h"

// 每个时隙要写出去的 4 个端口字节：slot_map[slot][0..3] = P0/P1/P2/P3
// PWM_STEPS × 4 字节 xdata（当前 100 级 = 400 字节；实测 xdata 总占用 474/1792 字节）。
static u8 xdata slot_map[PWM_STEPS][PWM_PORT_NUM];

// 每路通道对应的端口下标与位掩码：从 io_map 的表里展开一份到 RAM，热路径少一次 code 查表
static u8 data ch_port[PWM_CH_NUM];
static u8 data ch_mask[PWM_CH_NUM];

// 上一次的 14 路占空比：增量更新时隙表要用（只翻变的那几个时隙的位）
static u8 xdata cur_duty[PWM_CH_NUM]; // 放 xdata：data 区只有 128 字节，14 字节数组必须挪走

/**
 * @brief 复制通道表到 RAM，并把所有灯熄灭
 * @note  必须在 io_map_init() 之后调用，否则端口模式还没配好。
 */
void pwm_init(void)
{
    u8 channel;
    u8 slot;
    u8 port;

    for (channel = 0; channel < PWM_CH_NUM; channel++) {
        ch_port[channel] = io_channel_map[channel].port;
        ch_mask[channel] = io_channel_map[channel].mask;
        cur_duty[channel] = 0;
    }
    for (slot = 0; slot < PWM_STEPS; slot++) {
        for (port = 0; port < PWM_PORT_NUM; port++) {
            slot_map[slot][port] = 0; // 上电全灭
        }
    }
}

/**
 * @brief 把一帧 14 路占空比更新进"逐时隙端口字节表"
 * @param duty 一帧的 14 路占空比（data 区）；传 0 表示全灭
 * @note  **增量更新**：只改这一帧里占空比变了的那几个时隙的位，不再整表重算。
 *        为什么一定要增量：整表重建要 5.6ms，正好落在每次换帧上，那 5.6ms 里 PWM 停住
 *        （2026-12-05 示波器实测 5.4~5.8ms 卡顿/每帧）。增量后换帧只翻几十个时隙。
 *        内层用 **指针步进**（`p += PWM_PORT_NUM`）而不是 `slot_map[slot][port]`：
 *        后者每轮要算一次"slot×4+port"（汇编里是 MOV B,#4 / MUL AB），慢一倍多。
 */
void pwm_set_frame(const u8 data *duty)
{
    u8 channel;
    u8 slot;
    u8 port;
    u8 mask;
    u8 duty_new;
    u8 duty_old;

    // 全灭走整表填充：比逐通道翻 1400 个位快得多（切模式/进停顿会走这条路）
    if (duty == (const u8 data *)0) {
        u8 xdata *fill = &slot_map[0][0];
        u16 count = (u16)PWM_STEPS * PWM_PORT_NUM;

        while (count--) {
            *fill++ = 0;
        }
        for (channel = 0; channel < PWM_CH_NUM; channel++) {
            cur_duty[channel] = 0;
        }
        return;
    }

    for (channel = 0; channel < PWM_CH_NUM; channel++) {
        duty_new = duty[channel];
        if (duty_new > PWM_STEPS) {
            duty_new = PWM_STEPS; // 钳位：越界会写到 cur_duty 上（表尾紧邻），必须挡
        }
        duty_old = cur_duty[channel];
        if (duty_new == duty_old) {
            continue;
        }

        port = ch_port[channel];
        mask = ch_mask[channel];
        if (duty_new > duty_old) { // 变亮：把中间那些时隙的位补上
            u8 xdata *p = &slot_map[duty_old][port];

            for (slot = duty_old; slot < duty_new; slot++) {
                *p |= mask;
                p += PWM_PORT_NUM;
            }
        } else { // 变暗：把中间那些时隙的位清掉
            u8 xdata *p = &slot_map[duty_new][port];

            for (slot = duty_new; slot < duty_old; slot++) {
                *p &= (u8)~mask;
                p += PWM_PORT_NUM;
            }
        }
        cur_duty[channel] = duty_new;
    }
}

/**
 * @brief 逐个时隙把端口字节写出去，一个调用 = 一个 PWM 周期
 * @note  这里不再做比较/分支，保证时隙长度稳定；一个周期的耗时 = PWM_STEPS ×
 *        每时隙耗时，实际频率由示波器实测后微调，期间只被 433 的 TMR2 中断打断。
 */
void pwm_output_frame(void)
{
    u8 slot;
    const u8 xdata *slot_ptr = &slot_map[0][0];

    for (slot = 0; slot < PWM_STEPS; slot++) {
        IO_WRITE_PORTS(slot_ptr[0], slot_ptr[1], slot_ptr[2], slot_ptr[3]); // 宏：不产生函数调用
        slot_ptr += PWM_PORT_NUM;
    }
}
