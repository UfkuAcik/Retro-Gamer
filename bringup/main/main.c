#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "sdmmc_cmd.h"

#include "vga_test.h"
#include "audio_test.h"
#include "ps2_test.h"

static const char *TAG = "BRINGUP";

// Olimex ESP32-SBC-FabGL MicroSD HSPI pins
#define PIN_SD_MISO  GPIO_NUM_35
#define PIN_SD_MOSI  GPIO_NUM_12
#define PIN_SD_CLK   GPIO_NUM_14
#define PIN_SD_CS    GPIO_NUM_13

// UI palette
#define C_BG         RGB222(0, 0, 1)
#define C_PANEL      RGB222(0, 1, 1)
#define C_HDR        RGB222(0, 1, 2)
#define C_BORDER     RGB222(1, 2, 3)
#define C_WHITE      RGB222(3, 3, 3)
#define C_GRAY       RGB222(2, 2, 2)
#define C_GREEN      RGB222(0, 3, 1)
#define C_AMBER      RGB222(3, 2, 0)
#define C_RED        RGB222(3, 0, 0)
#define C_CYAN       RGB222(1, 3, 3)

typedef struct {
    bool mounted;
    char name[16];
    uint32_t mb;
    char files[4][24];
    int file_count;
    esp_err_t err;
} sd_info_t;

static sd_info_t s_sd_info;
static char s_key_hist[32] = "(wait key)";

static void draw_test_pattern(size_t psram_bytes, size_t dma_free)
{
    vga_clear(C_BG);

    // 1 px white outer border for alignment / overscan check
    vga_draw_rect(0, 0, VGA_WIDTH, VGA_HEIGHT, C_WHITE);

    // Top header bar
    vga_fill_rect(2, 2, VGA_WIDTH - 4, 14, C_HDR);
    vga_draw_text(6, 5, "OLIMEX ESP32-SBC-FABGL | PHASE 1 BRING-UP", C_WHITE, C_HDR, false);

    // Left top panel: 64-color RGB222 grid (8x8 swatches of 10x9 px)
    vga_fill_rect(4, 19, 108, 126, C_PANEL);
    vga_draw_rect(4, 19, 108, 126, C_BORDER);
    vga_draw_text(8, 22, "64 COLORS RGB222", C_CYAN, C_PANEL, false);

    for (int i = 0; i < 64; i++) {
        int col = i & 7;
        int row = i >> 3;
        int sx = 10 + col * 12;
        int sy = 32 + row * 9;
        vga_fill_rect(sx, sy, 11, 8, (uint8_t)i);
    }

    // 4-step R / G / B / Gray gradient bars below palette grid
    vga_draw_text(8, 106, "R:", C_WHITE, C_PANEL, false);
    vga_draw_text(8, 115, "G:", C_WHITE, C_PANEL, false);
    vga_draw_text(8, 124, "B:", C_WHITE, C_PANEL, false);
    vga_draw_text(8, 133, "W:", C_WHITE, C_PANEL, false);
    for (int step = 0; step < 4; step++) {
        int bx = 22 + step * 21;
        vga_fill_rect(bx, 106, 20, 7, RGB222(step, 0, 0));
        vga_fill_rect(bx, 115, 20, 7, RGB222(0, step, 0));
        vga_fill_rect(bx, 124, 20, 7, RGB222(0, 0, step));
        vga_fill_rect(bx, 133, 20, 7, RGB222(step, step, step));
    }

    // Right top panel: System + PSRAM + SD Card
    vga_fill_rect(116, 19, 200, 126, C_PANEL);
    vga_draw_rect(116, 19, 200, 126, C_BORDER);

    char line[48];
    snprintf(line, sizeof(line), "PSRAM: %u KB  DMA: %u KB",
             (unsigned)(psram_bytes / 1024), (unsigned)(dma_free / 1024));
    vga_draw_text(122, 23, line, C_GREEN, C_PANEL, false);
    vga_draw_text(122, 34, "VGA  : 320x240@60Hz I2S1 OK", C_GREEN, C_PANEL, false);
    vga_draw_text(122, 45, "AUDIO: GPIO25 I2S0 DAC1 OK", C_GREEN, C_PANEL, false);
    vga_draw_text(122, 58, "SD   : mounting...", C_AMBER, C_PANEL, false);

    // Bottom panel: PS/2 Keyboard & Mouse + Audio keys
    vga_fill_rect(4, 148, 312, 88, C_PANEL);
    vga_draw_rect(4, 148, 312, 88, C_BORDER);
    vga_draw_text(10, 153, "PS/2 KEYBOARD:", C_CYAN, C_PANEL, false);
    vga_draw_text(10, 179, "PS/2 MOUSE   :", C_CYAN, C_PANEL, false);
    vga_draw_text(10, 217, "KEYS: [SPACE] Beep  [1/2/3] Notes  [Click] Tone", C_AMBER, C_PANEL, false);
}

static void update_sd_panel(void)
{
    char line[48];
    vga_fill_rect(120, 56, 192, 84, C_PANEL);
    if (s_sd_info.mounted) {
        snprintf(line, sizeof(line), "SD OK: %s (%lu MB)",
                 s_sd_info.name, (unsigned long)s_sd_info.mb);
        vga_draw_text(122, 58, line, C_GREEN, C_PANEL, false);
        vga_draw_text(122, 70, "ROOT FILES:", C_CYAN, C_PANEL, false);
        for (int i = 0; i < s_sd_info.file_count && i < 4; i++) {
            snprintf(line, sizeof(line), " %s", s_sd_info.files[i]);
            vga_draw_text(122, 81 + i * 11, line, C_WHITE, C_PANEL, false);
        }
        if (s_sd_info.file_count == 0) {
            vga_draw_text(122, 81, " (empty root)", C_GRAY, C_PANEL, false);
        }
    } else {
        snprintf(line, sizeof(line), "SD ERR: %s", esp_err_to_name(s_sd_info.err));
        vga_draw_text(122, 58, line, C_RED, C_PANEL, false);
    }
}

static void update_kbd_panel(const ps2_key_event_t *ev)
{
    char line[56];
    vga_fill_rect(100, 152, 212, 22, C_PANEL);

    if (ev) {
        if (ev->raw_len == 3)
            snprintf(line, sizeof(line), "%s %s [%02X %02X %02X]",
                     ev->name, ev->pressed ? "DN" : "UP", ev->raw[0], ev->raw[1], ev->raw[2]);
        else if (ev->raw_len == 2)
            snprintf(line, sizeof(line), "%s %s [%02X %02X]",
                     ev->name, ev->pressed ? "DN" : "UP", ev->raw[0], ev->raw[1]);
        else
            snprintf(line, sizeof(line), "%s %s [%02X]",
                     ev->name, ev->pressed ? "DN" : "UP", ev->raw[0]);
        vga_draw_text(100, 153, line, C_WHITE, C_PANEL, false);

        if (ev->pressed && ev->ascii >= 32 && ev->ascii <= 126) {
            size_t len = strlen(s_key_hist);
            if (strcmp(s_key_hist, "(wait key)") == 0 || len >= 28) {
                s_key_hist[0] = ev->ascii;
                s_key_hist[1] = '\0';
            } else {
                s_key_hist[len] = ev->ascii;
                s_key_hist[len + 1] = '\0';
            }
        }
        vga_draw_text(100, 164, s_key_hist, C_GREEN, C_PANEL, false);
    } else {
        ps2_kbd_status_t st = ps2_get_kbd_status();
        snprintf(line, sizeof(line), "READY (ACK:%s) - type key", st.ack_ok ? "OK" : "PASSIVE");
        vga_draw_text(100, 153, line, C_GREEN, C_PANEL, false);
        vga_draw_text(100, 164, s_key_hist, C_GRAY, C_PANEL, false);
    }
}

static void update_mouse_panel(const ps2_mouse_state_t *m)
{
    char line[56];
    ps2_mouse_status_t st = ps2_get_mouse_status();
    vga_fill_rect(100, 178, 212, 32, C_PANEL);

    snprintf(line, sizeof(line), "ID:0x%02X %s BAT:%s STR:%s",
             st.device_id, st.has_wheel ? "4B" : "3B",
             st.bat_ok ? "OK" : "NO", st.stream_ok ? "ON" : "NO");
    vga_draw_text(100, 179, line, st.initialized ? C_GREEN : C_RED, C_PANEL, false);

    snprintf(line, sizeof(line), "X:%3d Y:%3d Z:%3d [%c%c%c]",
             m->x, m->y, m->z,
             m->left ? 'L' : '-', m->middle ? 'M' : '-', m->right ? 'R' : '-');
    vga_draw_text(100, 191, line, C_WHITE, C_PANEL, false);
}

static void mount_sd_card(void)
{
    memset(&s_sd_info, 0, sizeof(s_sd_info));

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_SD_MOSI,
        .miso_io_num = PIN_SD_MISO,
        .sclk_io_num = PIN_SD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };

    esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "HSPI bus init failed: %s", esp_err_to_name(err));
        s_sd_info.err = err;
        return;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = 19000;

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = PIN_SD_CS;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 0,
    };

    sdmmc_card_t *card = NULL;
    err = esp_vfs_fat_sdspi_mount("/sd", &host, &slot, &mount_cfg, &card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount at 19 MHz failed (%s), retrying probing speed...", esp_err_to_name(err));
        host.max_freq_khz = SDMMC_FREQ_PROBING;
        err = esp_vfs_fat_sdspi_mount("/sd", &host, &slot, &mount_cfg, &card);
    }

    s_sd_info.err = err;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MicroSD mount FAILED: %s", esp_err_to_name(err));
        return;
    }

    s_sd_info.mounted = true;
    snprintf(s_sd_info.name, sizeof(s_sd_info.name), "%s", card->cid.name);
    s_sd_info.mb = (uint32_t)(((uint64_t)card->csd.capacity * card->csd.sector_size) / (1024ULL * 1024ULL));

    ESP_LOGI(TAG, "MicroSD mounted at /sd: name='%s', size=%lu MB, max_freq=%d kHz",
             s_sd_info.name, (unsigned long)s_sd_info.mb, card->max_freq_khz);

    DIR *dir = opendir("/sd");
    if (dir) {
        struct dirent *ent;
        int total = 0;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;
            ESP_LOGI(TAG, "  /sd/%s%s", ent->d_name, (ent->d_type == DT_DIR) ? "/" : "");
            if (s_sd_info.file_count < 4) {
                snprintf(s_sd_info.files[s_sd_info.file_count], sizeof(s_sd_info.files[0]),
                         "%.20s%s", ent->d_name, (ent->d_type == DT_DIR) ? "/" : "");
                s_sd_info.file_count++;
            }
            total++;
        }
        closedir(dir);
        ESP_LOGI(TAG, "MicroSD root entry count: %d", total);
    }
}

void app_main(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);
    size_t psram_size = esp_psram_get_size();
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t dma_free_pre = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, "Olimex ESP32-SBC-FabGL Phase 1 Hardware Bring-Up");
    ESP_LOGI(TAG, "Chip: ESP32 rev v%d.%d, cores=%d, Flash=%lu MB",
             chip_info.revision / 100, chip_info.revision % 100,
             chip_info.cores, (unsigned long)(flash_size / (1024 * 1024)));
    ESP_LOGI(TAG, "PSRAM: total=%u KB (%u bytes), free=%u KB",
             (unsigned)(psram_size / 1024), (unsigned)psram_size, (unsigned)(psram_free / 1024));
    ESP_LOGI(TAG, "Internal DMA free (before VGA): %u bytes", (unsigned)dma_free_pre);

    // 1. Initialize Audio I2S0 DAC1 (GPIO25) FIRST (before VGA APLL and Mouse GPIO26)
    ESP_ERROR_CHECK(audio_init());

    // 2. Initialize VGA I2S1 320x240@60Hz (locks APLL cleanly after I2S0)
    ESP_ERROR_CHECK(vga_init());

    size_t dma_free_post = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ESP_LOGI(TAG, "Internal DMA free (after VGA): %u bytes", (unsigned)dma_free_post);

    // 3. Render test pattern on VGA
    draw_test_pattern(psram_size, dma_free_post);

    // 4. Mount MicroSD on HSPI (SPI2_HOST)
    mount_sd_card();
    update_sd_panel();

    // 5. Initialize PS/2 Keyboard (GPIO33/32) & Mouse (GPIO26/27) AFTER Audio DAC1
    ESP_ERROR_CHECK(ps2_init(VGA_WIDTH, VGA_HEIGHT));

    ps2_mouse_state_t mouse = { .x = VGA_WIDTH / 2, .y = VGA_HEIGHT / 2 };
    update_kbd_panel(NULL);
    update_mouse_panel(&mouse);

    // Show software mouse cursor
    vga_cursor_move(mouse.x, mouse.y);
    vga_cursor_set_visible(true);

    // 6. Play startup chime via GPIO25 DAC1
    audio_play_chime();
    ESP_LOGI(TAG, "Bring-up active! Waiting for PS/2 keyboard & mouse input...");

    int64_t last_hb_us = esp_timer_get_time();
    int64_t last_mouse_log_us = 0;
    bool prev_left = false, prev_right = false;

    while (1) {
        ps2_key_event_t kev;
        while (ps2_poll_key(&kev)) {
            ESP_LOGI(TAG, "KBD %s name=%s ascii='%c' len=%d [%02X %02X %02X]",
                     kev.pressed ? "MAKE " : "BREAK",
                     kev.name,
                     (kev.ascii >= 32 && kev.ascii <= 126) ? kev.ascii : '.',
                     kev.raw_len, kev.raw[0], kev.raw[1], kev.raw[2]);
            update_kbd_panel(&kev);

            if (kev.pressed) {
                if (kev.ascii == ' ') audio_play_tone(880, 70, 70);
                else if (kev.ascii == '1') audio_play_tone(440, 120, 70);
                else if (kev.ascii == '2') audio_play_tone(554, 120, 70);
                else if (kev.ascii == '3') audio_play_tone(659, 120, 70);
            }
        }

        if (ps2_poll_mouse(&mouse)) {
            if (mouse.moved)
                vga_cursor_move(mouse.x, mouse.y);
            update_mouse_panel(&mouse);

            if (mouse.left && !prev_left)
                audio_play_tone(1000, 35, 65);
            if (mouse.right && !prev_right)
                audio_play_tone(600, 45, 65);
            prev_left = mouse.left;
            prev_right = mouse.right;

            int64_t now = esp_timer_get_time();
            if (mouse.btn_changed || (now - last_mouse_log_us) > 200000) {
                ESP_LOGI(TAG, "MOUSE X=%d Y=%d Z=%d L=%d M=%d R=%d",
                         mouse.x, mouse.y, mouse.z, mouse.left, mouse.middle, mouse.right);
                last_mouse_log_us = now;
            }
        }

        int64_t now = esp_timer_get_time();
        if ((now - last_hb_us) >= 5000000) {
            ps2_kbd_status_t ks = ps2_get_kbd_status();
            ps2_mouse_status_t ms = ps2_get_mouse_status();
            ESP_LOGI(TAG, "HEARTBEAT: dma_free=%u KB, kbd_rx=%lu (err=%lu), mouse_pkt=%lu (err=%lu)",
                     (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) / 1024),
                     (unsigned long)ks.rx_bytes, (unsigned long)ks.rx_errors,
                     (unsigned long)ms.rx_packets, (unsigned long)ms.rx_errors);
            last_hb_us = now;
        }

        vTaskDelay(pdMS_TO_TICKS(16));
    }
}
