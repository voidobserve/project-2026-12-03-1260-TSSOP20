// encoding UTF-8
// io_map.c —— 配引脚模式、保存通道→端口位表、整字节写端口
// @depend io_map.h（端口掩码 IO_P27_LATCH_MASK）

#include "io_map.h"

// 通道表：下标 = CH_LEDx（LED1~LED14），顺序必须与 LED 位号一致
// port: 0=P0 1=P1 2=P2 3=P3；mask: 该脚在端口里的位（Pxn → bit n）
const io_pin_t code io_channel_map[LED_CH_NUM] = {
    {1, 0x40}, // ch0  LED1  P16  → 端口1 bit6
    {2, 0x02}, // ch1  LED2  P21  → 端口2 bit1
    {2, 0x04}, // ch2  LED3  P22  → 端口2 bit2
    {2, 0x08}, // ch3  LED4  P23  → 端口2 bit3
    {2, 0x10}, // ch4  LED5  P24  → 端口2 bit4
    {2, 0x20}, // ch5  LED6  P25  → 端口2 bit5
    {2, 0x40}, // ch6  LED7  P26  → 端口2 bit6
    {1, 0x08}, // ch7  LED8  P13  → 端口1 bit3
    {0, 0x40}, // ch8  LED9  P06  → 端口0 bit6
    {0, 0x20}, // ch9  LED10 P05  → 端口0 bit5
    {0, 0x01}, // ch10 LED11 P00  → 端口0 bit0
    {0, 0x02}, // ch11 LED12 P01  → 端口0 bit1
    {0, 0x04}, // ch12 LED13 P02  → 端口0 bit2
    {3, 0x01}, // ch13 LED14 P30  → 端口3 bit0
};


/* ==========================================================================
   动画通道顺序表：下标 = 动画第 n 路，值 = 物理 LED 序号（0 = LED1）
   来由见 io_map.h 的说明（7 列 × 2 行的摆件）。
   ========================================================================== */
#if (IO_ANIM_ORDER_MODE == 1)
// 交错：一列上下两颗一起走（推荐）
static const u8 code io_anim_order[LED_CH_NUM] = {0, 7, 1, 8, 2, 9, 3, 10, 4, 11, 5, 12, 6, 13};
#elif (IO_ANIM_ORDER_MODE == 2)
// 之字：下排左→右，再上排右→左
static const u8 code io_anim_order[LED_CH_NUM] = {0, 1, 2, 3, 4, 5, 6, 13, 12, 11, 10, 9, 8, 7};
#else
// 直排：LED1 … LED14（原来的顺序）
static const u8 code io_anim_order[LED_CH_NUM] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
#endif

/**
 * @brief 动画第 n 路对应的物理 LED 序号
 * @param anim_channel 动画通道（0~13）
 * @return 物理 LED 序号（0 = LED1 … 13 = LED14）；越界按 0 处理
 */
u8 io_anim_to_led(u8 anim_channel)
{
    if (anim_channel >= LED_CH_NUM) {
        anim_channel = 0;
    }

    return io_anim_order[anim_channel];
}

/**
 * @brief 配好 14 路 LED 驱动脚（推挽输出）和 433 数据脚（输入 + 内部上拉）
 * @note  板上 433 数据脚没有外部上拉（网表核过），内部上拉不开会悬空乱码；
 *        末尾先把所有灯输出低，避免上电瞬间闪一下。
 */
void io_map_init(void)
{
    // 14 路 MOS 栅极：全部推挽输出，初始输出低（MOS 关，灯灭）
    // P0: P00/P01/P02 在 P0_MD0；P05/P06 在 P0_MD1
    P0_MD0 &= (u8)~(GPIO_P00_MODE_SEL(0x3) | GPIO_P01_MODE_SEL(0x3) | GPIO_P02_MODE_SEL(0x3));
    P0_MD0 |= (GPIO_P00_MODE_SEL(0x1) | GPIO_P01_MODE_SEL(0x1) | GPIO_P02_MODE_SEL(0x1));
    P0_MD1 &= (u8)~(GPIO_P05_MODE_SEL(0x3) | GPIO_P06_MODE_SEL(0x3));
    P0_MD1 |= (GPIO_P05_MODE_SEL(0x1) | GPIO_P06_MODE_SEL(0x1));

    // P1: P13 在 P1_MD0；P16 在 P1_MD1
    P1_MD0 &= (u8)~GPIO_P13_MODE_SEL(0x3);
    P1_MD0 |= GPIO_P13_MODE_SEL(0x1);
    P1_MD1 &= (u8)~GPIO_P16_MODE_SEL(0x3);
    P1_MD1 |= GPIO_P16_MODE_SEL(0x1);

    // P2: P21~P23 在 P2_MD0；P24~P26 在 P2_MD1；P27 保持输入
    P2_MD0 &= (u8)~(GPIO_P21_MODE_SEL(0x3) | GPIO_P22_MODE_SEL(0x3) | GPIO_P23_MODE_SEL(0x3));
    P2_MD0 |= (GPIO_P21_MODE_SEL(0x1) | GPIO_P22_MODE_SEL(0x1) | GPIO_P23_MODE_SEL(0x1));
    P2_MD1 &= (u8)~(GPIO_P24_MODE_SEL(0x3) | GPIO_P25_MODE_SEL(0x3) | GPIO_P26_MODE_SEL(0x3));
    P2_MD1 |= (GPIO_P24_MODE_SEL(0x1) | GPIO_P25_MODE_SEL(0x1) | GPIO_P26_MODE_SEL(0x1));

    // P3: P30 输出
    P3_MD0 &= (u8)~GPIO_P30_MODE_SEL(0x3);
    P3_MD0 |= GPIO_P30_MODE_SEL(0x1);

    // 433 数据脚 P27：输入 + 内部上拉（板上无外部上拉）
    P2_MD1 &= (u8)~GPIO_P27_MODE_SEL(0x3);
    P2_PU |= GPIO_P27_PULL_UP(1);

    // 上电先全灭，并保证 P27 的锁存位为 1（准双向口习惯）
    P0 = 0x00;
    P1 = 0x00;
    P2 = IO_P27_LATCH_MASK;
    P3 = 0x00;
}

/**
 * @brief 一次把 4 个端口的整字节写出去（软件 PWM 时隙循环调用）
 * @note  这里不做任何判断，保证每个时隙指令数相同；P2 写出前必须把 P27 补回 1。
 */
void io_write_ports(u8 port0_bits, u8 port1_bits, u8 port2_bits, u8 port3_bits)
{
    IO_WRITE_PORTS(port0_bits, port1_bits, port2_bits, port3_bits);
}
