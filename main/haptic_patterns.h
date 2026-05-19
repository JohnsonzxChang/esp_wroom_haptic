/*
 * haptic_patterns.h — 触觉反馈预设波形定义
 *
 * 每个模式由 haptic_step_t 数组描述:
 *   { duration_ms, amplitude_pct }
 * amplitude_pct: 0-100, 0 表示静止
 * 数组以 {0, 0} 结尾 (哨兵)
 */
#pragma once

#include <stdint.h>

/* ---- 波形步骤 ---- */
typedef struct {
    uint16_t duration_ms;   /* 持续时间 (ms), 0=结束标记 */
    uint8_t  amplitude;     /* 振幅 0-100% */
} haptic_step_t;

/* ---- 预设模式 ID ---- */
typedef enum {
    PATTERN_CLICK = 0,      /* 0: 短促单击 30ms */
    PATTERN_DOUBLE_CLICK,   /* 1: 双击 */
    PATTERN_BUZZ,           /* 2: 持续振动 500ms */
    PATTERN_RAMP_UP,        /* 3: 渐强 */
    PATTERN_RAMP_DOWN,      /* 4: 渐弱 */
    PATTERN_HEARTBEAT,      /* 5: 心跳 */
    PATTERN_SOS,            /* 6: SOS 莫尔斯 */
    PATTERN_SINE_WAVE,      /* 7: 正弦调幅 */
    PATTERN_TICK,           /* 8: 极短滴答 10ms */
    PATTERN_ALERT,          /* 9: 紧急报警 — 4连击 */
    PATTERN_CONFIRM,        /* 10: 操作确认 — 渐强+渐弱 */
    PATTERN_LONG_BUZZ,      /* 11: 长振动 1s */
    PATTERN_MAX
} haptic_pattern_id_t;

/* ---- 预设波形数据 ---- */

/* 0: 短促单击 30ms */
static const haptic_step_t PATTERN_DATA_CLICK[] = {
    {30, 100},
    {0,  0}
};

/* 1: 双击 30ms-停50ms-30ms */
static const haptic_step_t PATTERN_DATA_DOUBLE_CLICK[] = {
    {30,  100},
    {50,  0},
    {30,  100},
    {0,   0}
};

/* 2: 持续振动 500ms */
static const haptic_step_t PATTERN_DATA_BUZZ[] = {
    {500, 80},
    {0,   0}
};

/* 3: 渐强 300ms (6步, 每步50ms) */
static const haptic_step_t PATTERN_DATA_RAMP_UP[] = {
    {50,  17},
    {50,  34},
    {50,  50},
    {50,  67},
    {50,  84},
    {50,  100},
    {0,   0}
};

/* 4: 渐弱 300ms */
static const haptic_step_t PATTERN_DATA_RAMP_DOWN[] = {
    {50,  100},
    {50,  84},
    {50,  67},
    {50,  50},
    {50,  34},
    {50,  17},
    {0,   0}
};

/* 5: 心跳 — 强-弱-停-强-弱-停 */
static const haptic_step_t PATTERN_DATA_HEARTBEAT[] = {
    {60,  100},
    {60,  40},
    {200, 0},
    {60,  100},
    {60,  40},
    {400, 0},
    {0,   0}
};

/* 6: SOS — ···  −−−  ··· (莫尔斯) */
static const haptic_step_t PATTERN_DATA_SOS[] = {
    /* S: ··· */
    {60,  80}, {60, 0},
    {60,  80}, {60, 0},
    {60,  80}, {180, 0},
    /* O: −−− */
    {180, 80}, {60, 0},
    {180, 80}, {60, 0},
    {180, 80}, {180, 0},
    /* S: ··· */
    {60,  80}, {60, 0},
    {60,  80}, {60, 0},
    {60,  80},
    {0,   0}
};

/* 7: 正弦振幅调制 — 1s周期, 20步 (每步50ms) */
static const haptic_step_t PATTERN_DATA_SINE_WAVE[] = {
    {50,  50}, {50,  65}, {50,  79}, {50,  90}, {50,  98},
    {50, 100}, {50,  98}, {50,  90}, {50,  79}, {50,  65},
    {50,  50}, {50,  35}, {50,  21}, {50,  10}, {50,   2},
    {50,   0}, {50,   2}, {50,  10}, {50,  21}, {50,  35},
    {0,    0}
};

/* 8: 极短滴答 — 10ms 清脆触感 */
static const haptic_step_t PATTERN_DATA_TICK[] = {
    {10, 100},
    {0,  0}
};

/* 9: 紧急报警 — 4连击, 间隔60ms */
static const haptic_step_t PATTERN_DATA_ALERT[] = {
    {40, 100}, {60, 0},
    {40, 100}, {60, 0},
    {40, 100}, {60, 0},
    {40, 100},
    {0,  0}
};

/* 10: 操作确认 — 渐强200ms + 渐弱200ms, 连贯圆润 */
static const haptic_step_t PATTERN_DATA_CONFIRM[] = {
    {40, 25}, {40, 50}, {40, 75}, {40, 100},
    {40, 75}, {40, 50}, {40, 25}, {40,   0},
    {0,  0}
};

/* 11: 长振动 — 持续 1s 满幅 */
static const haptic_step_t PATTERN_DATA_LONG_BUZZ[] = {
    {1000, 100},
    {0,    0}
};

/* ---- 模式索引表 ---- */
static const haptic_step_t *const PATTERN_TABLE[PATTERN_MAX] = {
    [PATTERN_CLICK]        = PATTERN_DATA_CLICK,
    [PATTERN_DOUBLE_CLICK] = PATTERN_DATA_DOUBLE_CLICK,
    [PATTERN_BUZZ]         = PATTERN_DATA_BUZZ,
    [PATTERN_RAMP_UP]      = PATTERN_DATA_RAMP_UP,
    [PATTERN_RAMP_DOWN]    = PATTERN_DATA_RAMP_DOWN,
    [PATTERN_HEARTBEAT]    = PATTERN_DATA_HEARTBEAT,
    [PATTERN_SOS]          = PATTERN_DATA_SOS,
    [PATTERN_SINE_WAVE]    = PATTERN_DATA_SINE_WAVE,
    [PATTERN_TICK]         = PATTERN_DATA_TICK,
    [PATTERN_ALERT]        = PATTERN_DATA_ALERT,
    [PATTERN_CONFIRM]      = PATTERN_DATA_CONFIRM,
    [PATTERN_LONG_BUZZ]    = PATTERN_DATA_LONG_BUZZ,
};

/* ---- 模式名称 (用于日志/调试) ---- */
static const char *const PATTERN_NAMES[PATTERN_MAX] = {
    "CLICK", "DOUBLE_CLICK", "BUZZ", "RAMP_UP",
    "RAMP_DOWN", "HEARTBEAT", "SOS", "SINE_WAVE",
    "TICK", "ALERT", "CONFIRM", "LONG_BUZZ"
};
