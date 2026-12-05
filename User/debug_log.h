// encoding UTF-8
// debug_log.h —— 调试日志：一个开关管住 UART 初始化与打印语句
// @depend user_config.h（USER_DEBUG_LOG_ENABLE / USER_DEBUG_LOG_USE_PRINTF）

#ifndef __APP_DEBUG_LOG_H__
#define __APP_DEBUG_LOG_H__

#include "user_config.h"

/* ==========================================================================
   为什么用宏而不是函数：

     1) 关闭时宏直接变成 do { } while (0)，**整条语句消失**：
        - 不占时间片（一个机器周期都不花）；
        - 参数不求值（不会为了打印去算表达式）；
        - 字符串常量不进 Flash（不像"保留调用再靠 if(0) 跳过"那样白占空间）。
     2) 打开时是一句真实调用，调试完把开关置 0 即可，调用处代码不用动。
     3) 不用 printf 做默认实现：C51 的 printf 会多占约 1.5~2KB Flash 和十几字节栈，
        而我们只需要打印十六进制，用两个小函数就够（不到 50 字节）。
        真需要 printf 的格式能力时，把 USER_DEBUG_LOG_USE_PRINTF 置 1。
   ========================================================================== */

#if USER_DEBUG_LOG_ENABLE

#if USER_DEBUG_LOG_USE_PRINTF
#include <stdio.h>
#define DEBUG_LOG(...) printf(__VA_ARGS__) // 用 C51 标准 printf（需 putchar 重定向，本模块已提供）
#else
#define DEBUG_LOG(text) debug_log_str(text) // 只打纯字符串（省 Flash）
#endif

#define DEBUG_LOG_HEX(value, digits) debug_log_hex((u32)(value), (u8)(digits)) // 打十六进制

void debug_log_str(char *text);             // 打字符串（内部逐个字符发 UART）
void debug_log_hex(u32 value, u8 digits);   // 打十六进制（不带 0x，digits 位）

#if USER_DEBUG_LOG_USE_PRINTF
char putchar(char c); // printf 输出重定向到调试串口
#endif

#endif // USER_DEBUG_LOG_ENABLE

#endif // __APP_DEBUG_LOG_H__
