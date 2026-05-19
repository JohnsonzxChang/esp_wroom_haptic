/*
 * haptic.c — DRV8833 + TacHammer Drake TH-D-952395-HF 触觉反馈驱动
 *
 * TacHammer HF 型: LMR 音圈执行器, F0=160Hz, 8Ω, 0.5-7 Vp-p
 *
 * 驱动原理 — 纯硬件 LEDC, 零 CPU 开销:
 *   LEDC 定时器 @ 160 Hz (匹配 TacHammer HF 谐振频率)
 *   IN1 和 IN2 使用同一个定时器, 通过 hpoint 相移 180°:
 *     IN1: duty=D, hpoint=0        → 周期前半段输出高
 *     IN2: duty=D, hpoint=半周期   → 周期后半段输出高
 *   → DRV8833 H桥输出: 前半周期 +V, 后半周期 -V → 160 Hz AC 方波
 *
 *   振幅控制: 调整 duty (0 ~ 50%):
 *     duty=50% → 满幅 ±V 方波
 *     duty=25% → 半幅 (±V 25%, coast 25% 间隔)
 *     duty=0   → 停止 (coast)
 */

#include "haptic.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "haptic";

/* ================================================================
 *  GPIO 引脚配置
 * ================================================================ */
static const int MOTOR_PINS[HAPTIC_NUM_MOTORS][HAPTIC_PINS_PER_MOTOR] = {
    {25, 26},   /* Motor 1: IN1=GPIO25, IN2=GPIO26 */
    {14, 27},   /* Motor 0: IN1=GPIO14, IN2=GPIO27 */
    
    {5,  17},   /* Motor 2: IN1=GPIO5,  IN2=GPIO17 */
    {4,  16},   /* Motor 3: IN1=GPIO4,  IN2=GPIO16 */
};

/* ================================================================
 *  LEDC 配置
 *  160 Hz, 10-bit (1024 counts per period)
 *  半周期 = 512 counts
 *  IN1: hpoint=0,   duty=0~512
 *  IN2: hpoint=512, duty=0~512  (相移 180°)
 * ================================================================ */
#define LEDC_SPEED      LEDC_HIGH_SPEED_MODE
#define LEDC_DUTY_BITS  LEDC_TIMER_10_BIT   /* 1024 counts @ 160Hz */
#define LEDC_FULL_SCALE 1024
#define LEDC_HALF       512                  /* 50% = 半周期 = 180° */

static const ledc_channel_t MOTOR_LEDC_CH[HAPTIC_NUM_MOTORS][HAPTIC_PINS_PER_MOTOR] = {
    {LEDC_CHANNEL_0, LEDC_CHANNEL_1},   /* Motor 0 */
    {LEDC_CHANNEL_2, LEDC_CHANNEL_3},   /* Motor 1 */
    {LEDC_CHANNEL_4, LEDC_CHANNEL_5},   /* Motor 2 */
    {LEDC_CHANNEL_6, LEDC_CHANNEL_7},   /* Motor 3 */
};

#define LEDC_TIMER_IDX  LEDC_TIMER_0

/* ================================================================
 *  运行时状态
 * ================================================================ */
static volatile uint8_t motor_amplitude[HAPTIC_NUM_MOTORS];  /* 0-100 */

typedef struct {
    const haptic_step_t *steps;
    int                  step_idx;
    int                  elapsed;
    bool                 active;
    uint8_t              amp_scale;  /* 主振幅缩放 0-100, 默认100 */
} pattern_state_t;

static pattern_state_t pattern_state[HAPTIC_NUM_MOTORS];
static TaskHandle_t pattern_task_handle;

/* ================================================================
 *  将振幅应用到 LEDC 硬件
 * ================================================================ */
static void motor_apply(int m)
{
    uint8_t amp = motor_amplitude[m];
    /* duty = amp% of 半周期 (512). amp=100 → duty=512 (50% of full period) */
    uint32_t duty = (uint32_t)amp * LEDC_HALF / 100;

    /* IN1: hpoint=0 (相位 0°) */
    ledc_set_duty_with_hpoint(LEDC_SPEED, MOTOR_LEDC_CH[m][0], duty, 0);
    ledc_update_duty(LEDC_SPEED, MOTOR_LEDC_CH[m][0]);

    /* IN2: hpoint=512 (相位 180°, 互补) */
    ledc_set_duty_with_hpoint(LEDC_SPEED, MOTOR_LEDC_CH[m][1], duty, LEDC_HALF);
    ledc_update_duty(LEDC_SPEED, MOTOR_LEDC_CH[m][1]);
}

/* ================================================================
 *  LEDC 初始化
 * ================================================================ */
static void ledc_setup(void)
{
    /* 定时器 @ 160 Hz */
    ledc_timer_config_t timer_conf = {
        .speed_mode      = LEDC_SPEED,
        .duty_resolution = LEDC_DUTY_BITS,
        .timer_num       = LEDC_TIMER_IDX,
        .freq_hz         = HAPTIC_FLIP_FREQ_HZ,   /* 160 Hz */
        .clk_cfg         = LEDC_AUTO_CLK
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer_conf));

    /* 配置各通道 */
    for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
        /* IN1: hpoint=0 */
        ledc_channel_config_t ch0 = {
            .speed_mode = LEDC_SPEED,
            .channel    = MOTOR_LEDC_CH[m][0],
            .timer_sel  = LEDC_TIMER_IDX,
            .intr_type  = LEDC_INTR_DISABLE,
            .gpio_num   = MOTOR_PINS[m][0],
            .duty       = 0,
            .hpoint     = 0
        };
        ESP_ERROR_CHECK(ledc_channel_config(&ch0));

        /* IN2: hpoint=512 (180° 相移) */
        ledc_channel_config_t ch1 = {
            .speed_mode = LEDC_SPEED,
            .channel    = MOTOR_LEDC_CH[m][1],
            .timer_sel  = LEDC_TIMER_IDX,
            .intr_type  = LEDC_INTR_DISABLE,
            .gpio_num   = MOTOR_PINS[m][1],
            .duty       = 0,
            .hpoint     = LEDC_HALF
        };
        ESP_ERROR_CHECK(ledc_channel_config(&ch1));
    }

    ESP_LOGI(TAG, "LEDC: %d motors @ %d Hz, %d-bit, hpoint phase shift",
             HAPTIC_NUM_MOTORS, HAPTIC_FLIP_FREQ_HZ, LEDC_DUTY_BITS);
}

/* ================================================================
 *  模式播放任务
 * ================================================================ */
#define PATTERN_TICK_MS  10

static void pattern_task(void *arg)
{
    (void)arg;
    while (1) {
        for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
            pattern_state_t *ps = &pattern_state[m];
            if (!ps->active || ps->steps == NULL) continue;

            const haptic_step_t *step = &ps->steps[ps->step_idx];

            if (step->duration_ms == 0) {
                ps->active = false;
                ps->steps  = NULL;
                motor_amplitude[m] = 0;
                motor_apply(m);
                continue;
            }

            /* f(amp, mode): 步骤振幅 × 主缩放系数 */
            motor_amplitude[m] = (uint8_t)((uint16_t)step->amplitude * ps->amp_scale / 100);
            motor_apply(m);

            ps->elapsed += PATTERN_TICK_MS;
            if (ps->elapsed >= step->duration_ms) {
                ps->step_idx++;
                ps->elapsed = 0;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(PATTERN_TICK_MS));
    }
}

/* ================================================================
 *  公共 API
 * ================================================================ */

void haptic_init(void)
{
    memset((void *)motor_amplitude, 0, sizeof(motor_amplitude));
    memset(pattern_state, 0, sizeof(pattern_state));

    /* 1. LEDC @ 160Hz with hpoint phase shift */
    ledc_setup();

    /* 2. 模式播放任务 */
    xTaskCreatePinnedToCore(pattern_task, "haptic_pat", 2048,
                            NULL, 5, &pattern_task_handle, 1);

    /* 3. ★ 开机自测: 所有电机 100% 振幅 ★ */
    for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
        motor_amplitude[m] = 40;
        motor_apply(m);
    }

    ESP_LOGW(TAG, ">>> BOOT: All %d motors = 100%% @ %d Hz <<<",
             HAPTIC_NUM_MOTORS, HAPTIC_FLIP_FREQ_HZ);
    for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
        ESP_LOGI(TAG, "  Motor%d: IN1=GPIO%d, IN2=GPIO%d",
                 m, MOTOR_PINS[m][0], MOTOR_PINS[m][1]);
    }
}

void haptic_set_amplitude(int motor_id, uint8_t amplitude_pct)
{
    if (motor_id < 0 || motor_id >= HAPTIC_NUM_MOTORS) return;
    if (amplitude_pct > 100) amplitude_pct = 100;

    pattern_state[motor_id].active = false;
    motor_amplitude[motor_id] = amplitude_pct;
    motor_apply(motor_id);
    ESP_LOGI(TAG, "Motor %d amplitude: %d%%", motor_id, amplitude_pct);
}

void haptic_stop(int motor_id)
{
    if (motor_id < 0 || motor_id >= HAPTIC_NUM_MOTORS) return;
    pattern_state[motor_id].active = false;
    motor_amplitude[motor_id] = 0;
    motor_apply(motor_id);
}

void haptic_stop_all(void)
{
    for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
        pattern_state[m].active = false;
        motor_amplitude[m] = 0;
        motor_apply(m);
    }
}

void haptic_play_pattern(int motor_id, haptic_pattern_id_t pattern_id)
{
    haptic_play_scaled(motor_id, pattern_id, 100);
}

void haptic_play_scaled(int motor_id, haptic_pattern_id_t pattern_id,
                        uint8_t amp_pct)
{
    if (motor_id < 0 || motor_id >= HAPTIC_NUM_MOTORS) return;
    if (pattern_id >= PATTERN_MAX) return;
    if (amp_pct > 100) amp_pct = 100;

    pattern_state_t *ps = &pattern_state[motor_id];
    ps->active    = false;
    ps->steps     = PATTERN_TABLE[pattern_id];
    ps->step_idx  = 0;
    ps->elapsed   = 0;
    ps->amp_scale = amp_pct;
    ps->active    = true;

    ESP_LOGI(TAG, "Motor %d playing: %s @ %d%%", motor_id,
             PATTERN_NAMES[pattern_id], amp_pct);
}

uint8_t haptic_get_amplitude(int motor_id)
{
    if (motor_id < 0 || motor_id >= HAPTIC_NUM_MOTORS) return 0;
    return motor_amplitude[motor_id];
}

void haptic_set_freq(uint32_t freq_hz)
{
    if (freq_hz < 10 || freq_hz > 1000) {
        ESP_LOGW(TAG, "Freq %lu out of range (10-1000 Hz)", (unsigned long)freq_hz);
        return;
    }

    /* 重新配置 LEDC 定时器频率 */
    ledc_timer_config_t timer_conf = {
        .speed_mode      = LEDC_SPEED,
        .duty_resolution = LEDC_DUTY_BITS,
        .timer_num       = LEDC_TIMER_IDX,
        .freq_hz         = freq_hz,
        .clk_cfg         = LEDC_AUTO_CLK
    };
    esp_err_t err = ledc_timer_config(&timer_conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ledc_timer_config failed: %s", esp_err_to_name(err));
        return;
    }

    /* 重新应用所有电机的占空比 (频率变化后需要刷新) */
    for (int m = 0; m < HAPTIC_NUM_MOTORS; m++) {
        motor_apply(m);
    }

    ESP_LOGI(TAG, "Drive freq changed to %lu Hz", (unsigned long)freq_hz);
}
