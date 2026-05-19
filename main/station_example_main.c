/*
 * station_example_main.c — ESP32 触觉反馈控制器
 *
 * DRV8833PWPR + TH-D-952395-HF 振动器
 * WiFi STA (DHCP) + UDP 命令接收
 */

#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include <lwip/netdb.h>
#include "lwip/ip4_addr.h"

#include "haptic.h"

static const char *TAG = "haptic_ctrl";

/* ---- WiFi 配置 (硬编码) ---- */
#define WIFI_SSID           "eeg"
#define WIFI_PASS           "zhangxu123"
#define WIFI_MAX_RETRY      10

/* ---- WiFi 事件组 ---- */
#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1

/* ---- UDP 配置 ---- */
#define UDP_PORT            5005
#define UDP_BUF_SIZE        128
#define PC_IP               "255.255.255.255"   /* 广播 */
#define PC_PORT             5006

/* ---- 全局变量 ---- */
static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;

/* ================================================================
 *  向 PC 广播上线通知
 * ================================================================ */
static void send_announce(void)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return;

    int broadcast = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));

    esp_netif_ip_info_t ip_info;
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_get_ip_info(netif, &ip_info);

    char msg[64];
    int len = snprintf(msg, sizeof(msg),
        "HELLO,HAPTIC," IPSTR ",%d,%d",
        IP2STR(&ip_info.ip), UDP_PORT, HAPTIC_NUM_MOTORS);

    struct sockaddr_in dest = {
        .sin_family = AF_INET,
        .sin_port   = htons(PC_PORT),
    };
    inet_aton(PC_IP, &dest.sin_addr);
    sendto(sock, msg, len, 0, (struct sockaddr *)&dest, sizeof(dest));
    close(sock);

    ESP_LOGI(TAG, "Announce: %s", msg);
}

/* ================================================================
 *  WiFi 事件处理
 * ================================================================ */
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED) {
        ESP_LOGI(TAG, "WiFi L2 connected, waiting for DHCP...");
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < WIFI_MAX_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGW(TAG, "WiFi disconnected, retry %d/%d", s_retry_num, WIFI_MAX_RETRY);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
            ESP_LOGE(TAG, "WiFi failed after %d retries", WIFI_MAX_RETRY);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/* ================================================================
 *  WiFi STA 初始化 (DHCP, 与参考项目 tiny_8chn_EEG_EIT 一致)
 * ================================================================ */
static void wifi_init_sta(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();  /* DHCP 默认开启 */

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t h_any_id, h_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &h_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &h_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
            .sae_h2e_identifier = "",
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "WiFi STA: connecting to %s ...", WIFI_SSID);

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));

    if (bits & WIFI_CONNECTED_BIT) {
        esp_netif_ip_info_t ip;
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        esp_netif_get_ip_info(netif, &ip);
        ESP_LOGI(TAG, "Connected to %s, IP=" IPSTR, WIFI_SSID, IP2STR(&ip.ip));
        send_announce();
    } else if (bits & WIFI_FAIL_BIT) {
        ESP_LOGE(TAG, "Failed to connect to %s", WIFI_SSID);
    } else {
        ESP_LOGW(TAG, "WiFi timeout");
    }
}

/* ================================================================
 *  UDP 服务器任务 — 接收触觉控制命令
 *
 *  协议:
 *    AMP,<motor 1-4|ALL>,<duty 0-100>         设置振幅
 *    PATTERN,<motor 1-4|ALL>,<id 0-11>        播放预设模式 (原始振幅)
 *    HAPTIC,<motor 1-4|ALL>,<id 0-11>,<amp>   f(amp,mode) 缩放播放
 *    STOP,<motor 1-4>                          停止指定电机
 *    STOP,ALL                                  全部停止
 *    FREQ,<hz 10-1000>                         设置驱动频率
 *    PING                                      心跳
 * ================================================================ */
static void udp_server_task(void *pvParameters)
{
    (void)pvParameters;
    char rx_buf[UDP_BUF_SIZE];

    struct sockaddr_in server_addr = {
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_family      = AF_INET,
        .sin_port        = htons(UDP_PORT),
    };

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "UDP socket failed: errno %d", errno);
        vTaskDelete(NULL);
        return;
    }

    if (bind(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        ESP_LOGE(TAG, "UDP bind failed: errno %d", errno);
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "UDP server listening on port %d", UDP_PORT);

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        int len = recvfrom(sock, rx_buf, UDP_BUF_SIZE - 1, 0,
                           (struct sockaddr *)&client_addr, &addr_len);
        if (len < 0) {
            ESP_LOGE(TAG, "recvfrom failed: errno %d", errno);
            continue;
        }
        rx_buf[len] = '\0';
        ESP_LOGI(TAG, "UDP recv: \"%s\"", rx_buf);

        char resp[64] = "ERR,PARSE";
        int motor = 0, val = 0;
        char all_str[8] = {0};

        /* ---- AMP,ALL,<duty> ---- */
        if (sscanf(rx_buf, "AMP,%7[^,],%d", all_str, &val) == 2
            && strcmp(all_str, "ALL") == 0) {
            if (val < 0 || val > 100) {
                snprintf(resp, sizeof(resp), "ERR,RANGE");
            } else {
                for (int m = 0; m < HAPTIC_NUM_MOTORS; m++)
                    haptic_set_amplitude(m, (uint8_t)val);
                snprintf(resp, sizeof(resp), "OK,AMP,ALL,%d", val);
            }
        }
        /* ---- AMP,<motor>,<duty> ---- */
        else if (sscanf(rx_buf, "AMP,%d,%d", &motor, &val) == 2) {
            if (motor < 1 || motor > HAPTIC_NUM_MOTORS) {
                snprintf(resp, sizeof(resp), "ERR,MOTOR");
            } else if (val < 0 || val > 100) {
                snprintf(resp, sizeof(resp), "ERR,RANGE");
            } else {
                haptic_set_amplitude(motor - 1, (uint8_t)val);
                snprintf(resp, sizeof(resp), "OK,AMP,%d,%d", motor, val);
            }
        }
        /* ---- PATTERN,ALL,<id> ---- */
        else if (sscanf(rx_buf, "PATTERN,%7[^,],%d", all_str, &val) == 2
                 && strcmp(all_str, "ALL") == 0) {
            if (val < 0 || val >= PATTERN_MAX) {
                snprintf(resp, sizeof(resp), "ERR,PATTERN_ID");
            } else {
                for (int m = 0; m < HAPTIC_NUM_MOTORS; m++)
                    haptic_play_pattern(m, (haptic_pattern_id_t)val);
                snprintf(resp, sizeof(resp), "OK,PATTERN,ALL,%d", val);
            }
        }
        /* ---- PATTERN,<motor>,<id> ---- */
        else if (sscanf(rx_buf, "PATTERN,%d,%d", &motor, &val) == 2) {
            if (motor < 1 || motor > HAPTIC_NUM_MOTORS) {
                snprintf(resp, sizeof(resp), "ERR,MOTOR");
            } else if (val < 0 || val >= PATTERN_MAX) {
                snprintf(resp, sizeof(resp), "ERR,PATTERN_ID");
            } else {
                haptic_play_pattern(motor - 1, (haptic_pattern_id_t)val);
                snprintf(resp, sizeof(resp), "OK,PATTERN,%d,%d", motor, val);
            }
        }
        /* ---- HAPTIC,ALL,<mode>,<amp> — f(amp, mode) 缩放模式 ---- */
        else if (sscanf(rx_buf, "HAPTIC,%7[^,],%d,%d", all_str, &motor, &val) == 3
                 && strcmp(all_str, "ALL") == 0) {
            /* motor 变量此处复用为 pattern_id, val 为 amp_pct */
            int pid = motor;
            if (pid < 0 || pid >= PATTERN_MAX) {
                snprintf(resp, sizeof(resp), "ERR,PATTERN_ID");
            } else if (val < 0 || val > 100) {
                snprintf(resp, sizeof(resp), "ERR,RANGE");
            } else {
                for (int m = 0; m < HAPTIC_NUM_MOTORS; m++)
                    haptic_play_scaled(m, (haptic_pattern_id_t)pid, (uint8_t)val);
                snprintf(resp, sizeof(resp), "OK,HAPTIC,ALL,%d,%d", pid, val);
            }
        }
        /* ---- HAPTIC,<motor>,<mode>,<amp> — f(amp, mode) 缩放模式 ---- */
        else if (sscanf(rx_buf, "HAPTIC,%d,%d,%d", &motor, &val, &val) == 3) {
            int m_id = 0, pid2 = 0, amp2 = 0;
            sscanf(rx_buf, "HAPTIC,%d,%d,%d", &m_id, &pid2, &amp2);
            if (m_id < 1 || m_id > HAPTIC_NUM_MOTORS) {
                snprintf(resp, sizeof(resp), "ERR,MOTOR");
            } else if (pid2 < 0 || pid2 >= PATTERN_MAX) {
                snprintf(resp, sizeof(resp), "ERR,PATTERN_ID");
            } else if (amp2 < 0 || amp2 > 100) {
                snprintf(resp, sizeof(resp), "ERR,RANGE");
            } else {
                haptic_play_scaled(m_id - 1, (haptic_pattern_id_t)pid2, (uint8_t)amp2);
                snprintf(resp, sizeof(resp), "OK,HAPTIC,%d,%d,%d", m_id, pid2, amp2);
            }
        }
        /* ---- STOP,ALL ---- */
        else if (strcmp(rx_buf, "STOP,ALL") == 0) {
            haptic_stop_all();
            snprintf(resp, sizeof(resp), "OK,STOP,ALL");
        }
        /* ---- STOP,<motor> ---- */
        else if (sscanf(rx_buf, "STOP,%d", &motor) == 1) {
            if (motor < 1 || motor > HAPTIC_NUM_MOTORS) {
                snprintf(resp, sizeof(resp), "ERR,MOTOR");
            } else {
                haptic_stop(motor - 1);
                snprintf(resp, sizeof(resp), "OK,STOP,%d", motor);
            }
        }
        /* ---- FREQ,<hz> ---- */
        else if (sscanf(rx_buf, "FREQ,%d", &val) == 1) {
            if (val < 10 || val > 1000) {
                snprintf(resp, sizeof(resp), "ERR,RANGE");
            } else {
                haptic_set_freq((uint32_t)val);
                snprintf(resp, sizeof(resp), "OK,FREQ,%d", val);
            }
        }
        /* ---- PING ---- */
        else if (strcmp(rx_buf, "PING") == 0) {
            snprintf(resp, sizeof(resp), "PONG");
        }

        sendto(sock, resp, strlen(resp), 0,
               (struct sockaddr *)&client_addr, addr_len);
    }

    close(sock);
    vTaskDelete(NULL);
}

/* ================================================================
 *  主入口
 * ================================================================ */
void app_main(void)
{
    /* 1. NVS — WiFi 需要 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 2. 触觉驱动 — LEDC + 极性翻转定时器 */
    haptic_init();

    /* 3. WiFi */
    wifi_init_sta();

    /* 4. UDP 服务器 */
    xTaskCreatePinnedToCore(udp_server_task, "udp_srv", 4096, NULL, 2, NULL, 0);

    ESP_LOGI(TAG, "System running: %d-motor haptic + UDP on port %d",
             HAPTIC_NUM_MOTORS, UDP_PORT);

    /* 心跳日志 + 周期广播 */
    for (;;) {
        ESP_LOGI(TAG, "Motor amp: M1=%d%% M2=%d%% M3=%d%% M4=%d%%",
                 haptic_get_amplitude(0), haptic_get_amplitude(1),
                 haptic_get_amplitude(2), haptic_get_amplitude(3));

        esp_netif_ip_info_t ip_info;
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif && esp_netif_get_ip_info(netif, &ip_info) == ESP_OK
            && ip_info.ip.addr != 0) {
            send_announce();
        }

        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
