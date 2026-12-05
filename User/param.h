// encoding UTF-8
// param.h —— 参数掉电保存（NVR 扇区）接口：模式 / 速度档 / 拖尾 / 亮度
// @depend user_config.h

#ifndef __APP_PARAM_H__
#define __APP_PARAM_H__

#include "user_config.h"

/* ==========================================================================
   为什么要存：
     样机实测（模式参数总表.md §17、§19、§21）：遥控改的模式/拖尾/亮度都写在 NVM 里，
     断电重启后保留。这里同样做一份，重启后按保存值继续。
   存什么：
     模式 ID、速度档索引、拖尾帧数、亮度档索引；另加 magic + CRC8 校验，
     校验不过就当没存过（用出厂默认），避免 NVR 被写坏后跑飞。
   ========================================================================== */

#define PARAM_MAGIC (0x5B) // 有效标志。2026-12-05 换值：param_t 由 6 字节改为 7 字节，
                           // 旧格式的 NVR 必须判无效，不能靠 CRC 碰巧通过

typedef struct {
    u8 magic;        // PARAM_MAGIC
    u8 mode_id;      // 模式 ID（0~MODE_NUM-1）
    u16 speed_ticks; // 每帧计时拍数（存拍数而不是档位：R7C3 的 422 拍不是整档值）
    u8 tail_frames;  // 拖尾帧数（2~14）
    u8 bright_index; // 亮度档索引（0~BRIGHT_LEVEL_COUNT-1）
    u8 crc;          // 前面 5 个字节的 CRC8
} param_t;

u8 param_load(param_t *out);        // 读参数：1 = 有效（magic + CRC 都对）
u8 param_save(const param_t *in);   // 擦除 + 写入 + 读回校验：1 = 成功；阻塞约 100ms，只在停顿期调用

#endif // __APP_PARAM_H__
