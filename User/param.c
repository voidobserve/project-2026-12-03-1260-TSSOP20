// encoding UTF-8
// param.c —— 参数掉电保存：用 NVR 扇区存 6 字节参数（magic + 4 个参数 + CRC8）
// @depend param.h、user_config.h（临界区宏）

#include "param.h"

/* ==========================================================================
   为什么用 NVR 而不是代码区：
     - TX8C1260 的 Flash 后面有一段 NVR/信息区，原厂 SDK 的 FLASH\FLASH 例程就是用它
       存数据：FLASH_ADDR 第一次写 0x3F 选中该区，再写扇区地址；读的时候按
       code 地址 0x3F00 + offset 直接读。
     - 代码区擦写会动到程序本身和代码 CRC，绝对不能碰。
   擦写序列完全照原厂 demo（不自己发明时序）：
     擦：FLASH_ADDR=0x3F → FLASH_ADDR=扇区地址 → 密码 0xB9 → FLASH_CON=FLASH_SER_TRG(1)
         → 等 FLASH_SER_FLG(1) 变 1
     写：同上选好地址 → 每字节：等 FLASH_PROG_FLG(1) → FLASH_DATA=字节 → 密码 0xB9
         → FLASH_CON=FLASH_PROG_TRG(1)
   注意：
     - 擦/写期间关总中断：一是时序要连续，二是 PWM 是主循环软件输出，会停几毫秒，
       所以调用方必须挑"停顿期"做（main.c 里已这么做）；
     - 只写 6 个字节，128 字节扇区里其余保持 0xFF，不影响以后扩容。
   ========================================================================== */

#define PARAM_NVR_AREA_SEL  (0x3F)   // FLASH_ADDR 第一次写入 = 选中 NVR/信息区
#define PARAM_NVR_SECTOR    (0x00)   // 扇区地址（128 字节对齐）
#define PARAM_NVR_READ_BASE (0x3F00) // NVR 区在 code 空间的读基址（原厂 demo 用法）
#define PARAM_NVR_PASSWORD  (0xB9)   // 硬件写保护密码（手册规定值）

/**
 * @brief CRC8（多项式 0x31，初值 0x00）
 * @param src 数据首地址
 * @param len 字节数
 * @return CRC 值
 * @note  只用来发现"没存过/存坏了"，不做纠错。
 */
static u8 param_crc8(const u8 *src, u8 len)
{
    u8 crc = 0x00;
    u8 i;
    u8 shift;

    for (i = 0; i < len; i++) {
        crc ^= src[i];
        for (shift = 0; shift < 8; shift++) {
            u8 overflow = (u8)(crc & 0x80U); // 记录移出的最高位

            crc = (u8)(crc << 1);
            if (overflow) {
                crc ^= 0x31;
            }
        }
    }

    return crc;
}

/**
 * @brief 从 NVR 区读一段数据
 * @param dst 目标缓冲（data 区）
 * @param len 字节数
 */
static void param_nvr_read(u8 *dst, u8 len)
{
    u8 code *src = (u8 code *)(PARAM_NVR_READ_BASE + PARAM_NVR_SECTOR);
    u8 i;

    for (i = 0; i < len; i++) {
        dst[i] = src[i];
    }
}

/**
 * @brief 等扇区擦除完成（带超时）
 * @return 1 = 已完成；0 = 超时
 * @note  实测擦除约 100ms；超时给到 4 轮 x 60000 次（约 400ms 以上），
 *        避免超时与擦除时间同量级。
 */
static u8 param_wait_sector_idle(void)
{
    u8 tries;
    u16 loop;

    for (tries = 0; tries < 4; tries++) {
        for (loop = 0; loop < 60000; loop++) {
            if (FLASH_STA & FLASH_SER_FLG(0x1)) {
                break;
            }
        }
        if (FLASH_STA & FLASH_SER_FLG(0x1)) {
            return 1;
        }
    }

    return 0;
}

/**
 * @brief 擦除一个 NVR 扇区（照原厂 demo 序列）
 */
static void param_nvr_erase(void)
{
    SYS_ENTER_CRITICAL();
    FLASH_ADDR = PARAM_NVR_AREA_SEL;
    FLASH_ADDR = PARAM_NVR_SECTOR;
    FLASH_PASSWORD = FLASH_PASSWORD(PARAM_NVR_PASSWORD);
    FLASH_CON = FLASH_SER_TRG(0x1);

    (void)param_wait_sector_idle();
    SYS_EXIT_CRITICAL();
}

/**
 * @brief 等上一字节烧录完成（带超时，防止 NVR 被锁时死等）
 * @return 1 = 空闲（可以写下一字节）；0 = 超时
 */
static u8 param_wait_prog_idle(void)
{
    u16 loop;

    // 单字节烧录时间远小于擦除，60000 次循环（约 100ms 量级）足够
    for (loop = 0; loop < 60000; loop++) {
        if (FLASH_STA & FLASH_PROG_FLG(0x1)) {
            return 1;
        }
    }

    return 0; // 超时：交给读回校验判失败
}

/**
 * @brief 往 NVR 写一段数据（调用前必须已擦除该扇区）
 * @param src 数据首地址
 * @param len 字节数
 */
static void param_nvr_program(const u8 *src, u8 len)
{
    u8 i;

    SYS_ENTER_CRITICAL();
    FLASH_ADDR = PARAM_NVR_AREA_SEL;
    FLASH_ADDR = PARAM_NVR_SECTOR;

    for (i = 0; i < len; i++) {
        if (!param_wait_prog_idle()) {
            break;
        }
        FLASH_DATA = src[i];
        FLASH_PASSWORD = FLASH_PASSWORD(PARAM_NVR_PASSWORD);
        FLASH_CON = FLASH_PROG_TRG(0x1);
    }
    (void)param_wait_prog_idle(); // 末字节也等它烧完
    SYS_EXIT_CRITICAL();
}

/**
 * @brief 读回保存的参数
 * @param out 读出的参数
 * @return 1 = magic 和 CRC 都对，可以放心用；0 = 没存过或存坏了
 * @note  上电调用一次即可，不阻塞（纯 code 读）。
 */
u8 param_load(param_t *out)
{
    u8 buf[sizeof(param_t)];
    u8 i;

    param_nvr_read(buf, (u8)sizeof(param_t));
    if (buf[0] != PARAM_MAGIC) {
        return 0;
    }
    if (param_crc8(buf, (u8)(sizeof(param_t) - 1)) != buf[sizeof(param_t) - 1]) {
        return 0;
    }

    // 逐字节搬过去：避免结构体对齐问题
    {
        u8 *dst = (u8 *)out;

        for (i = 0; i < (u8)sizeof(param_t); i++) {
            dst[i] = buf[i];
        }
    }

    return 1;
}

/**
 * @brief 保存参数（擦 + 写 + 读回校验）
 * @param in 参数
 * @return 1 = 写入并校验通过；0 = 失败（调用方保留 dirty 以便重试）
 * @note  擦除一个扇区约 **100ms**（FLASH_TIMEREG0=0x55 决定扇区擦除时序，不是几毫秒），
 *        期间关中断、433 采样与 PWM 都停；所以只在动画停顿期调用（main.c 已保证）。
 *        NVR 擦写有寿命，别每按一次键就存（main.c 里做了 1.5s 合并）。
 */
u8 param_save(const param_t *in)
{
    param_t tmp;

    // 先补 magic/CRC（调用方只填 4 个参数字节）
    {
        u8 *dst = (u8 *)&tmp;
        const u8 *src = (const u8 *)in;
        u8 i;

        for (i = 0; i < (u8)sizeof(param_t); i++) {
            dst[i] = src[i];
        }
    }
    tmp.magic = PARAM_MAGIC;
    tmp.crc = param_crc8((const u8 *)&tmp, (u8)(sizeof(param_t) - 1));

    param_nvr_erase();
    param_nvr_program((const u8 *)&tmp, (u8)sizeof(param_t));

    // 写后读回校验：NVR 被锁/写坏时要能发现，不能静默丢参数
    {
        u8 check[sizeof(param_t)];
        u8 i;
        u8 ok = 1;

        param_nvr_read(check, (u8)sizeof(param_t));
        for (i = 0; i < (u8)sizeof(param_t); i++) {
            if (check[i] != ((const u8 *)&tmp)[i]) {
                ok = 0;
                break;
            }
        }
        return ok;
    }
}
