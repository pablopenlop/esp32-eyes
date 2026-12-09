/*
 * SPDX-FileCopyrightText: 2010-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include "sdkconfig.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"

enum {
    OLED_WIDTH = 128,
    OLED_HEIGHT = 64,
    OLED_PAGES = OLED_HEIGHT / 8,
    // Shift all eye poses down so even the tallest pose stays below the 16 px yellow band.
    EYE_OFFSET_Y = 7,
};

static uint8_t pixels[1 + OLED_WIDTH * OLED_PAGES] = {0x40};

typedef struct {
    int width, height, offset_y;
    int top_tilt, bottom_tilt;
    int top_radius, bottom_radius;
    int bottom_arch;
} eye_shape_t;

typedef struct {
    const char *name;
    eye_shape_t left, right;
    int gaze;
    int hold_ms;
} eye_pose_t;

// Eye geometry for this panel. Tilt is measured from the outer to the inner edge.
#define MATCHING_EYES(w, h, y, tt, bt, tr, br, arch) \
    {w, h, y, tt, bt, tr, br, arch}, {w, h, y, tt, bt, tr, br, arch}

static const eye_pose_t poses[] = {
    {"Normal", MATCHING_EYES(36, 34, 0, 0, 0, 8, 8, 0), 0, 1200},
    {"Blink", MATCHING_EYES(36, 2, 0, 0, 0, 1, 1, 0), 0, 50},
    {"Look right", MATCHING_EYES(36, 34, 0, 0, 0, 8, 8, 0), 9, 600},
    {"Happy", MATCHING_EYES(36, 12, 0, 0, 0, 11, 0, 0), 0, 950},
    {"Glee", MATCHING_EYES(36, 12, -3, 0, 0, 11, 0, 7), 0, 950},
    {"Sad", MATCHING_EYES(36, 19, 3, -9, 0, 2, 8, 0), 0, 950},
    {"Worried", {36, 28, -1, -6, 0, 6, 9, 0}, {36, 22, 1, -4, 0, 6, 9, 0}, 0, 950},
    {"Focused", MATCHING_EYES(36, 13, 0, 4, 0, 3, 2, 0), 0, 950},
    {"Annoyed", {36, 7, 0, 0, 0, 0, 4, 0}, {36, 13, 0, 0, 0, 0, 8, 0}, 0, 950},
    {"Surprised", MATCHING_EYES(41, 43, -1, 0, 0, 15, 15, 0), 0, 950},
    {"Skeptic", {36, 23, -5, 6, 0, 2, 8, 0}, {36, 34, 0, 0, 0, 9, 9, 0}, 0, 950},
    {"Frustrated", MATCHING_EYES(36, 12, -5, 0, 0, 0, 8, 0), 3, 950},
    {"Unimpressed", {36, 20, -3, 0, 0, 1, 12, 0}, {36, 12, 0, 0, 0, 1, 8, 0}, 3, 950},
    {"Sleepy", {36, 8, 4, -7, -7, 3, 3, 0}, {36, 13, 4, -7, -7, 3, 3, 0}, 0, 950},
    {"Suspicious", {36, 16, -3, 0, 0, 7, 3, 0}, {36, 21, 0, 0, 0, 7, 3, 0}, -5, 950},
    {"Squint", {19, 17, 5, 0, 0, 5, 5, 0}, {32, 30, 0, 0, 0, 7, 7, 0}, -3, 950},
    {"Angry", MATCHING_EYES(36, 22, 0, 9, 0, 3, 8, 0), 0, 950},
    {"Furious", MATCHING_EYES(36, 26, 1, 12, 0, 2, 7, 0), 0, 950},
    {"Scared", MATCHING_EYES(36, 36, 0, -4, 0, 11, 7, 0), 0, 950},
    {"Awe", MATCHING_EYES(41, 31, -5, -4, 4, 11, 11, 0), 0, 950},
    {"Look left", MATCHING_EYES(36, 34, 0, 0, 0, 8, 8, 0), -9, 600},
};

#undef MATCHING_EYES

static int corner_inset(int radius, int edge_distance)
{
    if (edge_distance >= radius) {
        return 0;
    }
    const int dx = radius - edge_distance - 1;
    int dy = radius - 1;
    while (dx * dx + dy * dy >= radius * radius) {
        --dy;
    }
    return radius - 1 - dy;
}

static int blend(int from, int to, int step, int steps)
{
    return from + (to - from) * step / steps;
}

static void draw_eye(int center_x, bool mirrored, eye_shape_t from, eye_shape_t to,
                     int step, int steps)
{
    const int width = blend(from.width, to.width, step, steps);
    const int height = blend(from.height, to.height, step, steps);
    const int center_y = 33 + EYE_OFFSET_Y + blend(from.offset_y, to.offset_y, step, steps);
    const int top_tilt = blend(from.top_tilt, to.top_tilt, step, steps);
    const int bottom_tilt = blend(from.bottom_tilt, to.bottom_tilt, step, steps);
    const int top_radius = blend(from.top_radius, to.top_radius, step, steps);
    const int bottom_radius = blend(from.bottom_radius, to.bottom_radius, step, steps);
    const int arch = blend(from.bottom_arch, to.bottom_arch, step, steps);
    const int half_width = width / 2;

    for (int x = 0; x < width; ++x) {
        const int col = center_x - half_width + x;
        if (col < 0 || col >= OLED_WIDTH) {
            continue;
        }
        const int edge = x < half_width ? x : width - 1 - x;
        const int slope_x = mirrored ? half_width - x : x - half_width;
        const int top = center_y - height / 2 + top_tilt * slope_x / half_width
                        + corner_inset(top_radius, edge);
        const int arch_inset = arch * (half_width * half_width - slope_x * slope_x)
                               / (half_width * half_width);
        const int bottom = center_y - height / 2 + height + bottom_tilt * slope_x / half_width
                           - corner_inset(bottom_radius, edge) - arch_inset;
        for (int row = top < 0 ? 0 : top; row < bottom && row < OLED_HEIGHT; ++row) {
            pixels[1 + (row / 8) * OLED_WIDTH + col] |= 1U << (row % 8);
        }
    }
}

static esp_err_t animate_eyes(void)
{
    const i2c_master_bus_config_t config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = GPIO_NUM_8,
        .scl_io_num = GPIO_NUM_9,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&config, &bus), "oled", "I2C bus setup failed");

    const i2c_device_config_t oled_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x3C,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t oled;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &oled_config, &oled), "oled", "OLED setup failed");
    vTaskDelay(pdMS_TO_TICKS(100));

    // SSD1306-style initialization for a 128 x 64 panel.
    const uint8_t init[] = {
        0x00, 0xAE, 0xD5, 0x80, 0xA8, 63, 0xD3, 0, 0x40,
        0x8D, 0x14, 0x20, 0, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0x7F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6,
        0x21, 0, 127, 0x22, 0, 7,
    };
    ESP_RETURN_ON_ERROR(i2c_master_transmit(oled, init, sizeof(init), 100), "oled", "OLED initialization failed");

    // Clear the entire panel before enabling it.
    ESP_RETURN_ON_ERROR(i2c_master_transmit(oled, pixels, sizeof(pixels), 100), "oled", "OLED clear failed");
    const uint8_t display_on[] = {0x00, 0xAF};
    ESP_RETURN_ON_ERROR(i2c_master_transmit(oled, display_on, sizeof(display_on), 100), "oled", "OLED enable failed");

    const uint8_t window[] = {0x00, 0x21, 0, OLED_WIDTH - 1, 0x22, 0, OLED_PAGES - 1};
    const eye_pose_t *previous = &poses[0];
    puts("Animating OLED eyes at 0x3C (SDA 8, SCL 9)");

    while (true) {
        for (size_t i = 0; i < sizeof(poses) / sizeof(poses[0]); ++i) {
            const eye_pose_t *pose = &poses[i];
            const int steps = (i == 1 || i == 2) ? 3 : 7;
            printf("Eyes: %s\n", pose->name);
            for (int step = 1; step <= steps; ++step) {
                const int gaze = blend(previous->gaze, pose->gaze, step, steps);
                memset(pixels + 1, 0, sizeof(pixels) - 1);
                draw_eye(39 + gaze, false, previous->left, pose->left, step, steps);
                draw_eye(89 + gaze, true, previous->right, pose->right, step, steps);
                ESP_RETURN_ON_ERROR(i2c_master_transmit(oled, window, sizeof(window), 100), "oled", "OLED window setup failed");
                ESP_RETURN_ON_ERROR(i2c_master_transmit(oled, pixels, sizeof(pixels), 100), "oled", "OLED frame transfer failed");
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            previous = pose;
            vTaskDelay(pdMS_TO_TICKS(pose->hold_ms));
        }
    }
}

void app_main(void)
{
    printf("Eyes firmware starting\n");

    /* Print chip information */
    esp_chip_info_t chip_info;
    uint32_t flash_size;
    esp_chip_info(&chip_info);
    printf("This is %s chip with %d CPU core(s), %s%s%s%s%s%s, ",
           CONFIG_IDF_TARGET,
           chip_info.cores,
           (chip_info.features & CHIP_FEATURE_WIFI_BGN) ? "WiFi" : "",
           ((chip_info.features & CHIP_FEATURE_WIFI_BGN) && (chip_info.features & (CHIP_FEATURE_BT | CHIP_FEATURE_BLE))) ? "/" : "",
           (chip_info.features & CHIP_FEATURE_BT) ? "BT" : "",
           ((chip_info.features & CHIP_FEATURE_BT) && (chip_info.features & CHIP_FEATURE_BLE)) ? "/" : "",
           (chip_info.features & CHIP_FEATURE_BLE) ? "BLE" : "",
           (chip_info.features & CHIP_FEATURE_IEEE802154) ? ", 802.15.4 (Zigbee/Thread)" : "");

    unsigned major_rev = chip_info.revision / 100;
    unsigned minor_rev = chip_info.revision % 100;
    printf("silicon revision v%d.%d, ", major_rev, minor_rev);
    if(esp_flash_get_size(NULL, &flash_size) != ESP_OK) {
        printf("Get flash size failed");
        return;
    }

    printf("%" PRIu32 "MB %s flash\n", flash_size / (uint32_t)(1024 * 1024),
           (chip_info.features & CHIP_FEATURE_EMB_FLASH) ? "embedded" : "external");

    printf("Minimum free heap size: %" PRIu32 " bytes\n", esp_get_minimum_free_heap_size());

    esp_err_t oled_result = animate_eyes();
    printf("OLED display failed: %s\n", esp_err_to_name(oled_result));
}
