// encoding UTF-8
// debug_log.c —— 调试日志实现：字符串 / 十六进制打印（关闭时整个模块不产生代码）
// @depend debug_log.h、include.h（debug_putchar）

#include "debug_log.h"

#if USER_DEBUG_LOG_ENABLE

/**
 * @brief 往调试串口发一个字符串
 * @param text 以 '\0' 结尾的字符串（可以是字符串常量）
 * @note  阻塞发送；115200 下每字符约 87us，故只在主循环、低频事件里调用。
 */
void debug_log_str(char *text)
{
    while ('\0' != *text) {
        debug_putchar((u8)(*text));
        text++;
    }
}

/**
 * @brief 打印一个十六进制数（不带 0x 前缀，省串口时间）
 * @param value 要打印的数
 * @param digits 打印几位（1~8），不足补 0
 * @note  用查表法取字符，避免多一层分支。
 */
void debug_log_hex(u32 value, u8 digits)
{
    static const u8 code hex_char[16] = {'0', '1', '2', '3', '4', '5', '6', '7',
                                         '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
    u8 i;
    u8 nibble;

    if (digits > 8) {
        digits = 8;
    }
    for (i = digits; i > 0; i--) {
        nibble = (u8)((value >> ((u8)(i - 1) * 4)) & 0x0FU);
        debug_putchar(hex_char[nibble]);
    }
}

#if USER_DEBUG_LOG_USE_PRINTF
/**
 * @brief printf 的输出重定向（Keil C51 标准库会调用 putchar）
 * @param c 要输出的字符
 * @return 原样返回，符合库约定
 * @note  只有 USE_PRINTF 模式才需要；放在这里就不必改原厂 debug.c（它由 DBG_PRINTF_EN 控制）。
 */
char putchar(char c)
{
    debug_putchar((u8)c);
    return c;
}
#endif

#endif // USER_DEBUG_LOG_ENABLE
