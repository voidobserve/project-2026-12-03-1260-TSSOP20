// encoding UTF-8
// io_map.h —— 引脚映射：逻辑通道 0~13 → 物理引脚 → 端口位；整字节写端口
// @depend user_config.h

#ifndef __APP_IO_MAP_H__
#define __APP_IO_MAP_H__

#include "user_config.h"

/* ==========================================================================
   通道 → 引脚（依据 PCB 网表 2026-11-27 版逐脚反推，来源见 .agents/说明文件.md）

     LED1  P16(10脚)   Q8      LED8   P13(12脚)  Q1
     LED2  P21(6脚)    Q9      LED9   P06(13脚)  Q2
     LED3  P22(5脚)    Q10     LED10  P05(14脚)  Q3
     LED4  P23(4脚)    Q11     LED11  P00(15脚)  Q4
     LED5  P24(3脚)    Q14     LED12  P01(16脚)  Q5
     LED6  P25(2脚)    Q12     LED13  P02(17脚)  Q6
     LED7  P26(1脚)    Q13     LED14  P30(19脚)  Q7
     433   P27(20脚) ← U4.5（接收模块数据脚，内部上拉打开）

   端口分布（决定软件 PWM 每时隙要写几个端口）：
     P0：5 路（P00/P01/P02/P05/P06）  P1：2 路（P13/P16）
     P2：6 路（P21~P26）             P3：1 路（P30）
   ========================================================================== */

#define LED_CH_NUM (14)

// 通道号：按 LED 序号 0 基排列，与动画数据表的下标一一对应
#define CH_LED1  (0)
#define CH_LED2  (1)
#define CH_LED3  (2)
#define CH_LED4  (3)
#define CH_LED5  (4)
#define CH_LED6  (5)
#define CH_LED7  (6)
#define CH_LED8  (7)
#define CH_LED9  (8)
#define CH_LED10 (9)
#define CH_LED11 (10)
#define CH_LED12 (11)
#define CH_LED13 (12)
#define CH_LED14 (13)

// 端口整字节的位分布：Px 的第 n 位就是 Pxn（P16 → 端口 1、bit6 = 0x40；P00 → 端口 0、bit0 = 0x01）
#define IO_P27_BIT        (7)                     // P27 在 P2 里的位号
#define IO_P27_LATCH_MASK ((u8)(1 << IO_P27_BIT)) // P27 锁存位：写 P2 时必须保持 1

// 每个通道所在的端口（0=P0 1=P1 2=P2 3=P3）与位掩码
typedef struct {
    u8 port;
    u8 mask;
} io_pin_t;

// 通道表：顺序必须和上面的 CH_LEDx 一致
extern const io_pin_t code io_channel_map[LED_CH_NUM];


/* ==========================================================================
   动画通道顺序（逻辑动画通道 → 物理 LED 序号）

   依据 PCB 摆件（外部源件 .asc 里 PADS 的坐标）：
     下排 y=52.2mm：LED1 ~ LED7    x = 9 / 26.55 / 44.1 / 61.05 / 78.75 / 96 / 114 mm
     上排 y=7.5mm ：LED8 ~ LED14    x 与下排一一对齐
   也就是说 14 颗灯是"7 列 × 2 行"，同一列上下两颗灯在同一个 x 位置上。
   样机的流星是"沿 14 路顺序扫一遍"，必须按灯的实际排列摆对顺序，否则会看到
   "下面一排一颗流星、上面一排另一颗流星"（2026-12-05 上板实测到的现象）。

   三种顺序可切换（改 IO_ANIM_ORDER_MODE 后重编即可，不用改别的代码）：
     0 = 直排：LED1,LED2,…,LED14（先下排左→右，再上排左→右）→ 现象就是"两排各一颗流星"
     1 = 交错：LED1,LED8,LED2,LED9,…（一列上下两颗一起亮，流星按列走）
     2 = 之字：LED1..LED7,LED14..LED8（下排左→右，再上排右→左）← 用户指定
   ========================================================================== */
#define IO_ANIM_ORDER_MODE (2) // 2 = 之字形：LED1~7 → LED14~8（用户 2026-12-05 指定）

// 动画第 n 路 → 物理 LED 序号（0 = LED1 … 13 = LED14）
u8 io_anim_to_led(u8 anim_channel);

// 把 14 路引脚配成推挽输出、433 数据脚配成输入（打开内部上拉）
void io_map_init(void);

// 一次性写 4 个端口的整字节（软件 PWM 的时隙输出用）
void io_write_ports(u8 port0_bits, u8 port1_bits, u8 port2_bits, u8 port3_bits);

/* 时隙输出专用：用宏而不是函数调用。
   原因（2026-12-05 示波器实测）：每时隙 9.1µs、载波只有 2.2kHz，其中一次函数调用
   就吃掉 1~2µs。宏展开后每时隙只剩 4 条写端口指令，载波能明显提上去。
   注意：P27（433 输入）的锁存位必须保持 1，宏里已经统一 OR 上。 */
#define IO_WRITE_PORTS(bits_p0, bits_p1, bits_p2, bits_p3)                                                             \
    do {                                                                                                               \
        P0 = (bits_p0);                                                                                                \
        P1 = (bits_p1);                                                                                                \
        P2 = (u8)((bits_p2) | IO_P27_LATCH_MASK);                                                                      \
        P3 = (bits_p3);                                                                                                \
    } while (0)

#endif // __APP_IO_MAP_H__
