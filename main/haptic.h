/*
 * haptic.h — DRV8833 + TH-D-952395-HF 触觉反馈驱动 API
 *
 * 纯硬件 LEDC, 零 CPU 开销:
 *   LEDC 定时器 @ 驱动频率, IN1/IN2 通过 hpoint 相移 180°
 *   振幅通过 duty 控制 (0~50% of full period)
 */
#pragma once

#include <stdint.h>
#include "haptic_patterns.h"

/* ---- 电机数量 ---- */
#define HAPTIC_NUM_MOTORS   4

/* ---- 每个电机2个引脚 ---- */
#define HAPTIC_PINS_PER_MOTOR  2

/* ---- 驱动频率 (AC 方波频率, 需匹配电机谐振 F0) ---- */
#define HAPTIC_FLIP_FREQ_HZ 50

/* ---- 初始化触觉驱动 (LEDC hpoint 相移方案) ---- */
void haptic_init(void);

/* ---- 动态设置驱动频率 (Hz), 用于扫频找谐振点 ---- */
void haptic_set_freq(uint32_t freq_hz);

/* ---- 设置电机振幅 (取消当前模式播放) ---- */
void haptic_set_amplitude(int motor_id, uint8_t amplitude_pct);

/* ---- 停止指定电机 ---- */
void haptic_stop(int motor_id);

/* ---- 停止所有电机 ---- */
void haptic_stop_all(void);

/* ---- 播放预设模式 (原始振幅, 非阻塞) ---- */
void haptic_play_pattern(int motor_id, haptic_pattern_id_t pattern_id);

/* ---- f(amp, mode): 播放预设模式, 振幅按 amp_pct 缩放 ---- */
/* pattern 中每步的 amplitude 乘以 amp_pct/100
 * 例: amp_pct=50, pattern步骤amplitude=80 → 实际输出 40% */
void haptic_play_scaled(int motor_id, haptic_pattern_id_t pattern_id,
                        uint8_t amp_pct);

/* ---- 获取电机当前振幅 ---- */
uint8_t haptic_get_amplitude(int motor_id);
