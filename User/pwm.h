// encoding UTF-8
// pwm.h —— 14 路软件 PWM：帧 → 逐时隙端口表 → 逐时隙输出
// @depend io_map.h（通道表 / 端口写）、user_config.h（PWM_STEPS）

#ifndef __APP_PWM_H__
#define __APP_PWM_H__

#include "user_config.h"
#include "io_map.h"

/* ==========================================================================
   纯 GPIO 软件 PWM（不用片上 PWM 外设）

   原理（查表法，避免每个时隙做 14 次比较）：
     1) pwm_set_frame() 把"14 路占空比"展开成"每个时隙 4 个端口的整字节"，
        存进 RAM 表 slot_map[PWM_STEPS][PWM_PORT_NUM]；
     2) pwm_output_frame() 按时隙顺序把 4 个端口写出去，一次调用 = 一个 PWM 周期；
     3) 动画帧率靠"每 N 个 PWM 周期换一帧"实现，不另占定时器。
   ========================================================================== */

#define PWM_CH_NUM   LED_CH_NUM // 通道数跟 LED 路数一致
#define PWM_PORT_NUM (4)        // 每个时隙要写 P0/P1/P2/P3 四个端口

// 占空比 0~PWM_STEPS，0=全灭，PWM_STEPS=常亮
void pwm_init(void);
void pwm_set_frame(const u8 data *duty); // 传 0 = 全灭；参数限定 data 空间，热路径不调库函数

// 输出一个完整 PWM 周期（阻塞约一个 PWM 周期（当前约 900µs）），内部只做 4 次端口写
void pwm_output_frame(void);

#endif // __APP_PWM_H__
