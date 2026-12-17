#include "vga_test.h"

#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_private/periph_ctrl.h"
#include "esp_rom_gpio.h"
#include "driver/gpio.h"
#include "soc/gpio_sig_map.h"
#include "soc/i2s_reg.h"
#include "soc/i2s_struct.h"
#include "soc/rtc.h"
#include "esp32/rom/lldesc.h"

static const char *TAG = "VGA";

// Olimex ESP32-SBC-FabGL VGA pinout
#define PIN_VGA_R0     GPIO_NUM_21
#define PIN_VGA_R1     GPIO_NUM_22
#define PIN_VGA_G0     GPIO_NUM_18
#define PIN_VGA_G1     GPIO_NUM_19
#define PIN_VGA_B0     GPIO_NUM_4
#define PIN_VGA_B1     GPIO_NUM_5
#define PIN_VGA_HSYNC  GPIO_NUM_23
#define PIN_VGA_VSYNC  GPIO_NUM_15

// 640x480@60Hz VESA timing scaled to 320x240 DoubleScan (12.5875 MHz pixel clock)
#define H_VISIBLE      320
#define H_FRONT_PORCH  8
#define H_SYNC_PULSE   48
#define H_BACK_PORCH   24
#define H_TOTAL        (H_VISIBLE + H_FRONT_PORCH + H_SYNC_PULSE + H_BACK_PORCH) // 400
#define H_BLANK_TAIL   (H_FRONT_PORCH + H_SYNC_PULSE + H_BACK_PORCH)             // 80

#define V_VISIBLE      480
#define V_FRONT_PORCH  10
#define V_SYNC_PULSE   2
#define V_BACK_PORCH   33
// Descriptors: 480 * 2 (visible + hblank_tail) + 10 + 2 + 33 = 1005
#define DMA_DESC_COUNT (V_VISIBLE * 2 + V_FRONT_PORCH + V_SYNC_PULSE + V_BACK_PORCH)

// Sync polarity: -HSync -VSync (active LOW)
#define SYNC_NONE      0xC0 // HSYNC=1, VSYNC=1
#define SYNC_HSYNC     0x80 // HSYNC=0, VSYNC=1
#define SYNC_VSYNC     0x40 // HSYNC=1, VSYNC=0
#define SYNC_BOTH      0x00 // HSYNC=0, VSYNC=0

// ESP32 I2S1 8-bit parallel DMA byte lane order
#define PIX_IDX(x)     ((x) ^ 2)

#define STRIP_ROWS     8
#define NUM_STRIPS     (VGA_HEIGHT / STRIP_ROWS)

static uint8_t *s_strips[NUM_STRIPS];
static uint8_t *s_rows[VGA_HEIGHT];
static uint8_t *s_hblank_tail;
static uint8_t *s_hblank_full;
static uint8_t *s_hblank_vsync;
static lldesc_t *s_descs;

// Cursor save/restore state (10x12 arrow)
#define CURSOR_W 10
#define CURSOR_H 12
static bool s_cursor_visible = false;
static bool s_cursor_drawn = false;
static int s_cursor_x = VGA_WIDTH / 2;
static int s_cursor_y = VGA_HEIGHT / 2;
static uint8_t s_cursor_bg[CURSOR_W * CURSOR_H];

// Compact 5x7 font for ASCII 32..126 (5 columns per glyph, LSB = top row)
static const uint8_t s_font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' ' (32)
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0' (48)
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A' (65)
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a' (97)
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x7F,0x10,0x28,0x44,0x00}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x10,0x08,0x08,0x10,0x08}, // '~'
};

// 10x12 arrow cursor bitmap: 0=transparent, 1=black outline, 2=white/cyan fill
static const uint8_t s_cursor_bmp[CURSOR_H][CURSOR_W] = {
    {1,0,0,0,0,0,0,0,0,0},
    {1,1,0,0,0,0,0,0,0,0},
    {1,2,1,0,0,0,0,0,0,0},
    {1,2,2,1,0,0,0,0,0,0},
    {1,2,2,2,1,0,0,0,0,0},
    {1,2,2,2,2,1,0,0,0,0},
    {1,2,2,2,2,2,1,0,0,0},
    {1,2,2,2,2,2,2,1,0,0},
    {1,2,2,2,1,1,1,1,1,0},
    {1,2,1,2,1,0,0,0,0,0},
    {1,1,0,1,2,1,0,0,0,0},
    {0,0,0,0,1,1,0,0,0,0},
};

static void setup_vga_gpio(gpio_num_t gpio, int bit)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << gpio),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    esp_rom_gpio_connect_out_signal(gpio, I2S1O_DATA_OUT0_IDX + bit, false, false);
}

static inline void set_desc(lldesc_t *d, const void *buf, uint32_t len, lldesc_t *next)
{
    d->size = len;
    d->length = len;
    d->offset = 0;
    d->sosf = 0;
    d->eof = 0;
    d->owner = 1;
    d->buf = (uint8_t *)buf;
    d->qe.stqe_next = next;
}

static void cursor_restore_bg(void)
{
    if (!s_cursor_drawn)
        return;
    for (int cy = 0; cy < CURSOR_H; cy++) {
        int py = s_cursor_y + cy;
        if (py < 0 || py >= VGA_HEIGHT)
            continue;
        uint8_t *row = s_rows[py];
        for (int cx = 0; cx < CURSOR_W; cx++) {
            int px = s_cursor_x + cx;
            if (px < 0 || px >= VGA_WIDTH)
                continue;
            if (s_cursor_bmp[cy][cx] != 0) {
                row[PIX_IDX(px)] = s_cursor_bg[cy * CURSOR_W + cx];
            }
        }
    }
    s_cursor_drawn = false;
}

static void cursor_save_and_draw(void)
{
    if (!s_cursor_visible || s_cursor_drawn)
        return;
    uint8_t c_outline = SYNC_NONE | RGB222(0, 0, 0);
    uint8_t c_fill    = SYNC_NONE | RGB222(1, 3, 3);
    for (int cy = 0; cy < CURSOR_H; cy++) {
        int py = s_cursor_y + cy;
        if (py < 0 || py >= VGA_HEIGHT)
            continue;
        uint8_t *row = s_rows[py];
        for (int cx = 0; cx < CURSOR_W; cx++) {
            int px = s_cursor_x + cx;
            if (px < 0 || px >= VGA_WIDTH)
                continue;
            uint8_t b = s_cursor_bmp[cy][cx];
            if (b != 0) {
                s_cursor_bg[cy * CURSOR_W + cx] = row[PIX_IDX(px)];
                row[PIX_IDX(px)] = (b == 1) ? c_outline : c_fill;
            }
        }
    }
    s_cursor_drawn = true;
}

esp_err_t vga_init(void)
{
    // Allocate framebuffer in 8-row contiguous DMA strips
    for (int s = 0; s < NUM_STRIPS; s++) {
        s_strips[s] = heap_caps_malloc(STRIP_ROWS * VGA_WIDTH, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (!s_strips[s]) {
            ESP_LOGE(TAG, "Failed to allocate framebuffer strip %d", s);
            return ESP_ERR_NO_MEM;
        }
        memset(s_strips[s], SYNC_NONE, STRIP_ROWS * VGA_WIDTH);
        for (int r = 0; r < STRIP_ROWS; r++) {
            s_rows[s * STRIP_ROWS + r] = s_strips[s] + r * VGA_WIDTH;
        }
    }

    s_hblank_tail  = heap_caps_malloc(H_BLANK_TAIL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_hblank_full  = heap_caps_malloc(H_TOTAL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_hblank_vsync = heap_caps_malloc(H_TOTAL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_descs        = heap_caps_malloc(DMA_DESC_COUNT * sizeof(lldesc_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_hblank_tail || !s_hblank_full || !s_hblank_vsync || !s_descs) {
        ESP_LOGE(TAG, "Failed to allocate VGA DMA blank/descriptor buffers");
        return ESP_ERR_NO_MEM;
    }

    // Build HBlank tail buffer (FP=8, HSync=48, BP=24)
    for (int x = 0; x < H_BLANK_TAIL; x++) {
        uint8_t val = (x >= H_FRONT_PORCH && x < H_FRONT_PORCH + H_SYNC_PULSE) ? SYNC_HSYNC : SYNC_NONE;
        s_hblank_tail[PIX_IDX(x)] = val;
    }

    // Build full blank lines for vertical porches & vsync
    for (int x = 0; x < H_TOTAL; x++) {
        bool in_hsync = (x >= H_VISIBLE + H_FRONT_PORCH && x < H_VISIBLE + H_FRONT_PORCH + H_SYNC_PULSE);
        s_hblank_full[PIX_IDX(x)]  = in_hsync ? SYNC_HSYNC : SYNC_NONE;
        s_hblank_vsync[PIX_IDX(x)] = in_hsync ? SYNC_BOTH  : SYNC_VSYNC;
    }

    // Build circular DMA descriptor chain
    int idx = 0;
    for (int y = 0; y < VGA_HEIGHT; y++) {
        for (int scan = 0; scan < 2; scan++) {
            set_desc(&s_descs[idx], s_rows[y], H_VISIBLE, &s_descs[idx + 1]);
            idx++;
            set_desc(&s_descs[idx], s_hblank_tail, H_BLANK_TAIL, &s_descs[idx + 1]);
            idx++;
        }
    }
    for (int i = 0; i < V_FRONT_PORCH; i++) {
        set_desc(&s_descs[idx], s_hblank_full, H_TOTAL, &s_descs[idx + 1]);
        idx++;
    }
    for (int i = 0; i < V_SYNC_PULSE; i++) {
        set_desc(&s_descs[idx], s_hblank_vsync, H_TOTAL, &s_descs[idx + 1]);
        idx++;
    }
    for (int i = 0; i < V_BACK_PORCH; i++) {
        lldesc_t *next = (i == V_BACK_PORCH - 1) ? &s_descs[0] : &s_descs[idx + 1];
        set_desc(&s_descs[idx], s_hblank_full, H_TOTAL, next);
        idx++;
    }
    s_descs[idx - 1].eof = 1;

    // Route 8-bit I2S1 parallel bus to VGA pins
    setup_vga_gpio(PIN_VGA_R0,    0);
    setup_vga_gpio(PIN_VGA_R1,    1);
    setup_vga_gpio(PIN_VGA_G0,    2);
    setup_vga_gpio(PIN_VGA_G1,    3);
    setup_vga_gpio(PIN_VGA_B0,    4);
    setup_vga_gpio(PIN_VGA_B1,    5);
    setup_vga_gpio(PIN_VGA_HSYNC, 6);
    setup_vga_gpio(PIN_VGA_VSYNC, 7);

    // Initialize I2S1 in LCD parallel 8-bit TX mode
    periph_module_enable(PERIPH_I2S1_MODULE);

    I2S1.conf.tx_reset = 1;
    I2S1.conf.tx_reset = 0;
    I2S1.lc_conf.out_rst = 1;
    I2S1.lc_conf.out_rst = 0;
    I2S1.conf.tx_fifo_reset = 1;
    I2S1.conf.tx_fifo_reset = 0;

    I2S1.conf2.val = 0;
    I2S1.conf2.lcd_en = 1;
    I2S1.conf2.lcd_tx_wrx2_en = 1;
    I2S1.conf2.lcd_tx_sdx2_en = 0;

    I2S1.sample_rate_conf.val = 0;
    I2S1.sample_rate_conf.tx_bits_mod = 8;
    I2S1.sample_rate_conf.tx_bck_div_num = 1;

    // Lock APLL to 25.175 MHz -> pixel clock = 12.5875 MHz
    rtc_clk_apll_enable(true);
    rtc_clk_apll_coeff_set(6, 236, 17, 6);

    I2S1.clkm_conf.val = 0;
    I2S1.clkm_conf.clkm_div_num = 2;
    I2S1.clkm_conf.clkm_div_b = 0;
    I2S1.clkm_conf.clkm_div_a = 1;
    I2S1.clkm_conf.clka_en = 1;

    I2S1.fifo_conf.val = 0;
    I2S1.fifo_conf.tx_fifo_mod_force_en = 1;
    I2S1.fifo_conf.tx_fifo_mod = 1;
    I2S1.fifo_conf.tx_data_num = 32;
    I2S1.fifo_conf.dscr_en = 1;

    I2S1.conf1.val = 0;
    I2S1.conf1.tx_stop_en = 0;
    I2S1.conf1.tx_pcm_bypass = 1;

    I2S1.conf_chan.val = 0;
    I2S1.conf_chan.tx_chan_mod = 1;

    I2S1.conf.tx_right_first = 1;
    I2S1.timing.val = 0;

    I2S1.lc_conf.ahbm_rst = 1;
    I2S1.lc_conf.ahbm_fifo_rst = 1;
    I2S1.lc_conf.ahbm_rst = 0;
    I2S1.lc_conf.ahbm_fifo_rst = 0;

    I2S1.lc_conf.val = I2S_OUT_DATA_BURST_EN | I2S_OUTDSCR_BURST_EN;
    I2S1.out_link.addr = (uint32_t)&s_descs[0];
    I2S1.out_link.start = 1;
    I2S1.conf.tx_start = 1;

    ESP_LOGI(TAG, "VGA initialized: 320x240@60Hz (DoubleScan 640x480, RGB222, %d DMA descs)", idx);
    return ESP_OK;
}

void vga_clear(uint8_t color)
{
    bool was_drawn = s_cursor_drawn;
    if (was_drawn)
        cursor_restore_bg();
    uint8_t raw = (uint8_t)((color & 0x3F) | SYNC_NONE);
    for (int s = 0; s < NUM_STRIPS; s++) {
        memset(s_strips[s], raw, STRIP_ROWS * VGA_WIDTH);
    }
    if (was_drawn)
        cursor_save_and_draw();
}

void vga_set_pixel(int x, int y, uint8_t color)
{
    if ((unsigned)x >= VGA_WIDTH || (unsigned)y >= VGA_HEIGHT)
        return;
    s_rows[y][PIX_IDX(x)] = (uint8_t)((color & 0x3F) | SYNC_NONE);
}

void vga_fill_rect(int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0)
        return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = (x + w) > VGA_WIDTH ? VGA_WIDTH : (x + w);
    int y1 = (y + h) > VGA_HEIGHT ? VGA_HEIGHT : (y + h);
    if (x0 >= x1 || y0 >= y1)
        return;

    bool restore = s_cursor_drawn;
    if (restore)
        cursor_restore_bg();

    uint8_t raw = (uint8_t)((color & 0x3F) | SYNC_NONE);
    for (int py = y0; py < y1; py++) {
        uint8_t *row = s_rows[py];
        for (int px = x0; px < x1; px++) {
            row[PIX_IDX(px)] = raw;
        }
    }

    if (restore)
        cursor_save_and_draw();
}

void vga_draw_rect(int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0)
        return;
    vga_fill_rect(x, y, w, 1, color);
    vga_fill_rect(x, y + h - 1, w, 1, color);
    vga_fill_rect(x, y, 1, h, color);
    vga_fill_rect(x + w - 1, y, 1, h, color);
}

void vga_draw_char(int x, int y, char c, uint8_t fg, uint8_t bg, bool transparent_bg)
{
    if (c < 32 || c > 126)
        c = '?';
    const uint8_t *glyph = s_font5x7[c - 32];
    uint8_t raw_fg = (uint8_t)((fg & 0x3F) | SYNC_NONE);
    uint8_t raw_bg = (uint8_t)((bg & 0x3F) | SYNC_NONE);

    for (int col = 0; col < 6; col++) {
        int px = x + col;
        if ((unsigned)px >= VGA_WIDTH)
            continue;
        uint8_t bits = (col < 5) ? glyph[col] : 0;
        for (int row_i = 0; row_i < 7; row_i++) {
            int py = y + row_i;
            if ((unsigned)py >= VGA_HEIGHT)
                continue;
            if (bits & (1 << row_i)) {
                s_rows[py][PIX_IDX(px)] = raw_fg;
            } else if (!transparent_bg) {
                s_rows[py][PIX_IDX(px)] = raw_bg;
            }
        }
    }
}

void vga_draw_text(int x, int y, const char *str, uint8_t fg, uint8_t bg, bool transparent_bg)
{
    if (!str)
        return;
    bool restore = s_cursor_drawn;
    if (restore)
        cursor_restore_bg();

    int cx = x;
    int cy = y;
    for (const char *p = str; *p; p++) {
        if (*p == '\n') {
            cx = x;
            cy += 9;
            continue;
        }
        if (cx + 6 > VGA_WIDTH)
            break;
        vga_draw_char(cx, cy, *p, fg, bg, transparent_bg);
        cx += 6;
    }

    if (restore)
        cursor_save_and_draw();
}

void vga_cursor_set_visible(bool visible)
{
    if (visible == s_cursor_visible)
        return;
    if (!visible) {
        cursor_restore_bg();
        s_cursor_visible = false;
    } else {
        s_cursor_visible = true;
        cursor_save_and_draw();
    }
}

void vga_cursor_move(int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= VGA_WIDTH) x = VGA_WIDTH - 1;
    if (y >= VGA_HEIGHT) y = VGA_HEIGHT - 1;

    if (x == s_cursor_x && y == s_cursor_y && s_cursor_drawn)
        return;

    cursor_restore_bg();
    s_cursor_x = x;
    s_cursor_y = y;
    cursor_save_and_draw();
}
