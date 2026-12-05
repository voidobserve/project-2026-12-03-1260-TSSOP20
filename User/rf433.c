// encoding UTF-8
// rf433.c —— 433 接收解码：TMR2 10kHz 采样 P27，判位拼帧，出键值（带保持窗口）
// @depend rf433.h、mode.h（键码表 → 模式请求码）、user_config.h（临界区）

#include "rf433.h"
#include "mode.h" // 键码表要用 MODE_REQ_xxx / MODE_xxx（表打开后才有引用）

/* ==========================================================================
   按键动作表（2026-12-05 实测）

   遥控器地址 = 0xFFFF（16 位地址段全 1，同一只遥控器的每一帧都一样），
   所以程序**不判地址**，只取帧的低 8 位当键值（RF433_KEY_MASK）。
   17 个键的键值来自串口实测（见 样机功能测试\01-样机遥控器信息.md 的"按键键值"表）。
   ========================================================================== */
#define RF433_KEY_MAP_READY (1) // 1 = 键码表已填真值，允许按键动作

#define KEY_CODE_R1C1 (0x01) // 开
#define KEY_CODE_R2C2 (0x05) // mode+
#define KEY_CODE_R3C1 (0x07) // speed−
#define KEY_CODE_R3C2 (0x08) // demo（关灯）
#define KEY_CODE_R3C3 (0x09) // speed+
#define KEY_CODE_R4C1 (0x0A) // color+
#define KEY_CODE_R4C2 (0x0B) // mode−
#define KEY_CODE_R4C3 (0x0C) // bright+
#define KEY_CODE_R5C1 (0x0D) // color−
#define KEY_CODE_R5C2 (0x0E) // 反向模式
#define KEY_CODE_R5C3 (0x0F) // bright−
#define KEY_CODE_R6C1 (0x10)
#define KEY_CODE_R6C2 (0x11)
#define KEY_CODE_R6C3 (0x12)
#define KEY_CODE_R7C1 (0x13)
#define KEY_CODE_R7C2 (0x14)
#define KEY_CODE_R7C3 (0x15)

// 键码 → 请求码 的对照项
typedef struct {
    u8 key_code; // 433 解码得到的键值
    u8 req;      // 交给主循环的请求码（MODE_REQ_xxx 或模式 ID）
} key_map_t;



/* ==========================================================================
   一位的编码（100us 采样计数）：位 0 = 低电平宽/高电平窄；位 1 = 低窄/高宽。
   判位用"低+高"总宽归一化（比例判据），抵消 HIRC 温漂与遥控器频偏。
   一帧 = >5ms 低电平同步头 + 24 位数据。
   ========================================================================== */

// 解码参数（1 个计数 = 100us）
#define RF433_BIT_NUM        (24)   // 一帧 24 位数据
#define RF433_SYNC_LOW_CNT   (50)   // 低 >=50 拍（>=5.0ms）：同步头，重开一帧
#define RF433_TAIL_LOW_CNT   (30)   // 低 >3ms 且已收 23 位：给"末位不拉高"的遥控器补帧
#define RF433_BIT_MIN_CNT    (8)    // 一位"低+高"总宽下限 800us
#define RF433_BIT_MAX_CNT    (26)   // 上限 2.6ms，更宽基本是噪声
#define RF433_ONE_MIN_CNT    (6)    // 补末位时：高 600us~2ms 视为位 1
#define RF433_ONE_MAX_CNT    (20)
#define RF433_COUNT_MAX      (0xFF) // u8 计数饱和值：超长电平别让计数器回绕
#define RF433_BIT_HALF_WIDTH (2U)   // 判位：低电平 × 2 与总宽比较，大于一半是位 0
/* TMR2 时基：**整 10000Hz（1 拍 = 100.0µs）**。
   48MHz / 8 = 6MHz 计数时钟，周期取 600 个计数 → 48MHz/8/600 = 10000Hz 整。
   不要再改回 /128：那样只能取 37 计数 = 10135Hz，全部动画/超时/采样会整体偏快 1.35%。 */
#define RF433_TMR2_DIV       (8UL)   // TMR2 预分频：48MHz / 8 = 6MHz 计数时钟

// TMR2 周期值：48MHz / 128 / 10kHz - 1 = 36.5 → 取 36，实际采样率 ≈ 10.1kHz
#define RF433_TMR2_PERIOD ((u16)(SYSCLK / RF433_TMR2_DIV / RF433_SAMPLE_HZ - 1U))

bit sys_ea_bak; // 临界区用的总中断备份（user_config.h 的宏用它）

static volatile u16 data rf433_tick_count; // 10kHz 计数（放 data：ISR 每 100µs 读一次）
static volatile u32 xdata rf433_frame_raw;   // 最近一帧 24 位数据（放 xdata：data 只有 128 字节）
static volatile bit rf433_frame_ready; // 1 = 中断刚收到一帧新数据
#if USER_DEBUG_LOG_ENABLE
static volatile u32 xdata rf433_last_frame;  // 最近一帧原始数据（只给调试打印用）
#endif
#if USER_DEBUG_LOG_ENABLE
static volatile u32 xdata rf433_frame_seq;   // 收到帧的序号（每收满一帧 +1）
#endif

// 解码状态：只在 TMR2 中断里读写
static volatile u8 data bit_count;   // 本帧已收几位（ISR 热点，必须放 data）
static volatile u32 data frame_acc;  // 正在拼的帧（放 data）
static volatile u8 data recv_enable; // 1 = 已过同步头，开始收位
static volatile u8 data low_count;   // 当前低电平持续了几个采样
static volatile u8 data high_count;  // 上一段高电平持续了几个采样
static volatile u8 data frame_done;  // 1 = 本帧已收满

/**
 * @brief 把收到的一位放进帧缓冲：先进最低位，再整体左移（最后一位不再移）
 */
static void rf_bit_push(u8 is_one)
{
    if (is_one) {
        frame_acc |= RF433_FRAME_LSB;
    } else {
        frame_acc &= (u32)~RF433_FRAME_LSB;
    }
    bit_count++;
    if (bit_count != RF433_BIT_NUM) {
        frame_acc <<= 1;
    }
}

/**
 * @brief 末位补齐 + 置"收帧完成"
 * @note  有些遥控器末位不拉高，靠这条兜住；从 ISR 里拆出来降低嵌套层数。
 */
static void rf_tail_finish(void)
{
    if ((high_count >= RF433_ONE_MIN_CNT) && (high_count < RF433_ONE_MAX_CNT)) {
        frame_acc |= RF433_FRAME_LSB;
    }
    recv_enable = 0;
    frame_done = 1;
}
/**
 * @brief 低电平结束（转高）时判这一位是 0 还是 1
 * @note  宽度不合理（<800us 或 >2.6ms）整帧丢掉等下一个同步头：宁可漏一次按键，
 *        也不要执行错动作。
 */
static void rf_edge_to_high(void)
{
    u16 bit_total;

    if (low_count >= RF433_SYNC_LOW_CNT) { // 长低电平 >=5.0ms = 同步头（用 >= 才不漏 5.0ms 的遥控器）
        frame_acc = 0;
        bit_count = 0;
        recv_enable = 1;
        return;
    }
    if ((0 == recv_enable) || (low_count < 1) || (high_count < 1)) {
        frame_acc = 0;
        bit_count = 0;
        recv_enable = 0;
        return;
    }

    bit_total = (u16)low_count + (u16)high_count;
    if ((bit_total < RF433_BIT_MIN_CNT) || (bit_total > RF433_BIT_MAX_CNT)) {
        frame_acc = 0;
        bit_count = 0;
        recv_enable = 0;
        return;
    }

    // 低电平占得多 → 位 0；高电平占得多 → 位 1
    rf_bit_push(((u16)low_count * RF433_BIT_HALF_WIDTH > bit_total) ? 0 : 1);
}

/* ==========================================================================
   采样动作做成宏：ISR 每 100µs 走一次，函数调用要吃掉 1~2µs（示波器上就是占空比抖动），
   展开成宏以后中断里没有额外调用；同时宏体在文件作用域，不会撑大 ISR 的嵌套层数。
   ========================================================================== */
#define RF433_SAMPLE_LOW()                                                                                             \
    do {                                                                                                               \
        if (low_count < RF433_COUNT_MAX) {                                                                             \
            low_count++;                                                                                               \
        }                                                                                                              \
        if ((low_count >= RF433_TAIL_LOW_CNT) && (bit_count == (RF433_BIT_NUM - 1))) {                                 \
            rf_tail_finish(); /* 一帧只走一次，调用开销可忽略 */                                                        \
        }                                                                                                              \
    } while (0)

#define RF433_SAMPLE_HIGH()                                                                                            \
    do {                                                                                                               \
        if (low_count != 0) { /* 低→高：一位结束 */                                                                    \
            rf_edge_to_high();                                                                                         \
            low_count = 0;                                                                                             \
            high_count = 0;                                                                                            \
            if (RF433_BIT_NUM == bit_count) {                                                                          \
                recv_enable = 0;                                                                                       \
                frame_done = 1;                                                                                        \
            }                                                                                                          \
        } else if (0 == recv_enable) { /* 不在收帧状态：清干净 */                                                       \
            frame_acc = 0;                                                                                             \
            bit_count = 0;                                                                                             \
        }                                                                                                              \
        high_count++;                                                                                                  \
    } while (0)

/**
 * @brief TMR2 10kHz 中断：自增节拍计数、采样 P27、把收满的帧交给主循环
 * @note  中断里只做采样和拼帧；主循环读帧用临界区，避免 u32 撕裂。
 */
void rf433_isr(void) interrupt TMR2_IRQn
{
    __IRQnIPnPush(TMR2_IRQn);

    if (TMR2_CONH & TMR_PRD_PND(0x1)) {
        TMR2_CONH |= TMR_PRD_PND(0x1); // 清 pending

        rf433_tick_count++;

        if (0 == (u8)(P2 & RF433_PIN_MASK_P2)) {
            RF433_SAMPLE_LOW(); // 宏：中断里不做函数调用
        } else {
            RF433_SAMPLE_HIGH();
        }

        if (frame_done) { // 一帧收满：交给主循环
            frame_done = 0;
            bit_count = 0;
            // 注意：这里**不能清 low_count**。补位收帧时低电平已经数到 3ms 以上，
            // 清掉就得再等一段 >5.1ms 的低才能重同步（可能隔帧丢）；保留它，
            // 同一段帧间低电平累加到 5ms 就能直接重同步。
            high_count = 0;
            rf433_frame_raw = frame_acc;
            rf433_frame_ready = 1;
#if USER_DEBUG_LOG_ENABLE
            rf433_last_frame = frame_acc; // 调试快照：不受 get_key 清零影响
            rf433_frame_seq++;
#endif
        }
    }

    __IRQnIPnPop(TMR2_IRQn);
}

/**
 * @brief 清解码状态并启动 TMR2 10kHz 采样中断
 * @note  必须在 io_map_init() 之后调用；P27 的输入+上拉已由 io_map_init() 配好。
 */
void rf433_init(void)
{
    rf433_tick_count = 0;
    rf433_frame_raw = 0;
    rf433_frame_ready = 0;
#if USER_DEBUG_LOG_ENABLE
    rf433_last_frame = 0;
    rf433_frame_seq = 0;
#endif
    bit_count = 0;
    frame_acc = 0;
    recv_enable = 0;
    low_count = 0;
    high_count = 0;
    frame_done = 0;

    TMR_ALLCON = TMR2_CNT_CLR(0x1); // 清计数值
    TMR2_PRH = TMR_PERIOD_VAL_H((RF433_TMR2_PERIOD >> 8) & 0xFF);
    TMR2_PRL = TMR_PERIOD_VAL_L(RF433_TMR2_PERIOD & 0xFF);
    TMR2_CONH = TMR_PRD_PND(0x1) | TMR_PRD_IRQ_EN(0x1);
    TMR2_CONL = TMR_SOURCE_SEL(0x7) | TMR_PRESCALE_SEL(0x3) | TMR_MODE_SEL(0x1); // 预分频 /8（见上面 RF433_TMR2_DIV 说明）

    __EnableIRQ(TMR2_IRQn);
    IE_EA = 1;
}

/**
 * @brief 读当前 10kHz 计数（u16 自然回绕）
 * @note  u16 要整块读，所以包临界区。
 */
u16 rf433_tick_get(void)
{
    u16 tick_now;

    SYS_ENTER_CRITICAL();
    tick_now = rf433_tick_count;
    SYS_EXIT_CRITICAL();

    return tick_now;
}

#if USER_DEBUG_LOG_ENABLE
/**
 * @brief 取最近一帧原始数据（调试打印用）
 * @return 24 位原始帧；0 = 还没收到过
 * @note  快照不清 rf433_frame_ready，不影响正常取键值。
 */
u32 rf433_last_frame_get(void)
{
    u32 raw;

    SYS_ENTER_CRITICAL();
    raw = rf433_last_frame;
    SYS_EXIT_CRITICAL();

    return raw;
}

/**
 * @brief 取"收到帧"的序号（调试打印用），每收满一帧 +1
 */
u32 rf433_frame_seq_get(void)
{
    u32 seq;

    SYS_ENTER_CRITICAL();
    seq = rf433_frame_seq;
    SYS_EXIT_CRITICAL();

    return seq;
}
#endif // USER_DEBUG_LOG_ENABLE

/**
 * @brief 取当前按键键值（带 156ms 保持窗口 = 52ms×3）
 * @return 键值；RF433_KEY_NONE = 没按
 * @note  取帧和清标志必须在一个临界区里做，否则会把刚收到的新帧清掉；
 *        遥控器按住时帧与帧之间（52ms）不会被判成松手。
 */
u8 rf433_get_key(void)
{
    static u8 last_key = RF433_KEY_NONE;   // 上一次有效的键值
    static u16 last_valid_tick = 0;        // 最后一次收到有效帧的 10kHz 计数
    u32 frame_data = 0;
    u8 key_value = RF433_KEY_NONE;
    u16 tick_now;

    if (rf433_frame_ready) {
        SYS_ENTER_CRITICAL();
        frame_data = rf433_frame_raw;
        rf433_frame_raw = 0;
        rf433_frame_ready = 0;
        SYS_EXIT_CRITICAL();
    }

    if (frame_data) {
        // 低 8 位当键值（实测确定：遥控器地址 0xFFFF 在高 16 位，键值在低 8 位 0x01~0x15）
        key_value = (u8)(frame_data & RF433_KEY_MASK);
        if (0 == key_value) { // 全 0 帧当噪声
            key_value = RF433_KEY_NONE;
        }
    }

    tick_now = rf433_tick_get();

    if (RF433_KEY_NONE != key_value) { // 收到有效帧：刷新"最后有效时刻"
        last_key = key_value;
        last_valid_tick = tick_now;
        return key_value;
    }

    // 超时窗口内：按住时遥控器 52ms 才来一帧，帧与帧之间仍认为按着（漏 1~2 帧也不误判松手）
    if ((u16)(tick_now - last_valid_tick) < RF433_KEY_TIMEOUT_TICKS) {
        return last_key;
    }

    last_key = RF433_KEY_NONE; // 超时：判抬起
    return RF433_KEY_NONE;
}

#if RF433_KEY_MAP_READY
// 键码 → 请求码 对照表（17 个键值已实测，见 样机功能测试\01-样机遥控器信息.md 第 8 节）
static const key_map_t code key_req_map[] = {
    {KEY_CODE_R1C1, MODE_REQ_WAKE_REPLAY},  // 开：点亮 + 重播
    {KEY_CODE_R2C2, MODE_REQ_TAIL_UP},      // mode+：拖尾加长
    {KEY_CODE_R4C2, MODE_REQ_TAIL_DN},      // mode−：拖尾变短
    {KEY_CODE_R3C1, MODE_REQ_SPEED_SLOWER}, // speed−：变慢
    {KEY_CODE_R3C3, MODE_REQ_SPEED_FASTER}, // speed+：变快
    {KEY_CODE_R4C3, MODE_REQ_BRIGHT_UP},    // bright+：亮一档
    {KEY_CODE_R5C3, MODE_REQ_BRIGHT_DN},    // bright−：暗一档
    {KEY_CODE_R3C2, MODE_REQ_LIGHT_OFF},    // demo：关灯（关灯后只有 R1C1 能点亮）
    {KEY_CODE_R4C1, MODE_REQ_REPLAY},       // color+：只重播（白光板无颜色）
    {KEY_CODE_R5C1, MODE_REQ_REPLAY},       // color−：只重播
    {KEY_CODE_R5C2, MODE_R5C2},             // 反向模式
    {KEY_CODE_R6C1, MODE_R6C1},
    {KEY_CODE_R6C2, MODE_R6C2},
    {KEY_CODE_R6C3, MODE_R6C3},
    {KEY_CODE_R7C1, MODE_R7C1},
    {KEY_CODE_R7C2, MODE_R7C2},
    {KEY_CODE_R7C3, MODE_R7C3},
};
#endif // RF433_KEY_MAP_READY

/**
 * @brief 键值 → 动作（查表，不在中断里做动作）
 * @param key_val 解码出来的键值
 * @note  键值是串口实测的（遥控器地址 0xFFFF，不判地址、只判低 8 位键值）；
 *        只登记请求（mode_request），真正的显示切换在主循环里做。
 */
void rf433_key_action(u8 key_val)
{
#if RF433_KEY_MAP_READY
    u8 i;

    for (i = 0; i < (u8)(sizeof(key_req_map) / sizeof(key_req_map[0])); i++) {
        if (key_req_map[i].key_code == key_val) {
            mode_request(key_req_map[i].req);
            return;
        }
    }
#else
    (void)key_val; // 动作表未就绪：不产生任何动作
#endif
}
