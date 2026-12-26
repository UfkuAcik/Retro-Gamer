#include <math.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <driver/gpio.h>
#include <soc/gpio_sig_map.h>
#include <soc/i2s_reg.h>
#include <soc/i2s_struct.h>
#include <soc/rtc.h>
#include <esp32/rom/lldesc.h>

// 640x480@60Hz VESA timing scaled to 320x240 DoubleScan (12.5875 MHz pixel clock)
#define VGA_H_VISIBLE      RG_SCREEN_WIDTH
#define VGA_H_FRONT_PORCH  8
#define VGA_H_SYNC_PULSE   48
#define VGA_H_BACK_PORCH   24
#define VGA_H_TOTAL        (VGA_H_VISIBLE + VGA_H_FRONT_PORCH + VGA_H_SYNC_PULSE + VGA_H_BACK_PORCH)
#define VGA_H_BLANK_TAIL   (VGA_H_FRONT_PORCH + VGA_H_SYNC_PULSE + VGA_H_BACK_PORCH)

#define VGA_V_VISIBLE      (RG_SCREEN_HEIGHT * 2)
#define VGA_V_FRONT_PORCH  10
#define VGA_V_SYNC_PULSE   2
#define VGA_V_BACK_PORCH   33
#define VGA_DMA_DESC_COUNT (VGA_V_VISIBLE * 2 + VGA_V_FRONT_PORCH + VGA_V_SYNC_PULSE + VGA_V_BACK_PORCH)

#define VGA_SYNC_NONE      0xC0 // -HSync idle (HIGH), -VSync idle (HIGH)
#define VGA_SYNC_HSYNC     0x80 // HSync pulse LOW
#define VGA_SYNC_VSYNC     0x40 // VSync pulse LOW
#define VGA_SYNC_BOTH      0x00 // Both LOW

#define VGA_PIX_IDX(x)     ((x) ^ 2)
#define VGA_STRIP_ROWS     8
#define VGA_NUM_STRIPS     (RG_SCREEN_HEIGHT / VGA_STRIP_ROWS)

#define VGA_CURSOR_W       10
#define VGA_CURSOR_H       12

static uint16_t lcd_buffer[LCD_BUFFER_LENGTH];
static uint8_t *vga_strips[VGA_NUM_STRIPS];
static uint8_t *vga_rows[RG_SCREEN_HEIGHT];
static uint8_t *vga_hblank_tail;
static uint8_t *vga_hblank_full;
static uint8_t *vga_hblank_vsync;
static uint8_t *vga_black_line;
static lldesc_t *vga_descs;
static bool vga_ready = false;
static bool vga_dither = true;
static volatile int vga_crt_mode = RG_CRT_OFF;

// RGB565_BE -> RGB222 LUTs: rows 0..3 = 2x2 Bayer phases, row 4 = rounded (dither off)
static uint8_t vga_lut_r[5][32];
static uint8_t vga_lut_g[5][64];
static uint8_t vga_lut_b[5][32];
// Gamma-boosted CRT LUTs (compensate 50% darkening from black scanlines; 1280 B total)
static uint8_t vga_lut_crt_bright_r[5][32];
static uint8_t vga_lut_crt_bright_g[5][64];
static uint8_t vga_lut_crt_bright_b[5][32];
static uint8_t vga_lut_crt_r[5][32];
static uint8_t vga_lut_crt_g[5][64];
static uint8_t vga_lut_crt_b[5][32];

static int win_left, win_top, win_width, win_height, win_x, win_y;

// Optional software mouse cursor (used by Phase 3 launcher; hidden during gameplay)
static bool cursor_visible = false;
static bool cursor_drawn = false;
static int cursor_x = RG_SCREEN_WIDTH / 2;
static int cursor_y = RG_SCREEN_HEIGHT / 2;
static uint8_t cursor_bg[VGA_CURSOR_W * VGA_CURSOR_H];
static SemaphoreHandle_t vga_fb_lock = NULL;

static const uint8_t cursor_bmp[VGA_CURSOR_H][VGA_CURSOR_W] = {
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

static void vga_build_luts(void)
{
    // True diagonal 2x2 Bayer matrix ordered by ((y & 1) << 1) | (x & 1)
    static const int thresh5[4] = {4, 20, 27, 12};
    static const int thresh6[4] = {8, 40, 55, 24};

    for (int p = 0; p < 5; ++p)
    {
        int t5 = (p < 4) ? thresh5[p] : 15;
        int t6 = (p < 4) ? thresh6[p] : 31;

        for (int v = 0; v < 32; ++v)
        {
            int q = (v * 3 + t5) / 31;
            if (q > 3) q = 3;
            vga_lut_r[p][v] = (uint8_t)(q | VGA_SYNC_NONE);
            vga_lut_b[p][v] = (uint8_t)(q << 4);

            int vn = (v > 0) ? (int)(powf((float)v / 31.0f, 0.56f) * 31.0f + 0.5f) : 0;
            if (vn > 31) vn = 31;
            int qn = (vn * 3 + t5) / 31;
            if (qn > 3) qn = 3;
            vga_lut_crt_bright_r[p][v] = (uint8_t)(qn | VGA_SYNC_NONE);
            vga_lut_crt_bright_b[p][v] = (uint8_t)(qn << 4);

            // Warm CRT gamma lift (stronger brightness compensation + subtle warm tint)
            int vr = (v > 0) ? (int)(powf((float)v / 31.0f, 0.52f) * 31.0f + 0.5f) : 0;
            if (vr > 31) vr = 31;
            int vb = (v > 0) ? (int)(powf((float)v / 31.0f, 0.66f) * 31.0f + 0.5f) : 0;
            if (vb > 31) vb = 31;
            int qr = (vr * 3 + t5) / 31;
            int qb = (vb * 3 + t5) / 31;
            if (qr > 3) qr = 3;
            if (qb > 3) qb = 3;
            vga_lut_crt_r[p][v] = (uint8_t)(qr | VGA_SYNC_NONE);
            vga_lut_crt_b[p][v] = (uint8_t)(qb << 4);
        }
        for (int v = 0; v < 64; ++v)
        {
            int q = (v * 3 + t6) / 63;
            if (q > 3) q = 3;
            vga_lut_g[p][v] = (uint8_t)(q << 2);

            int vgn = (v > 0) ? (int)(powf((float)v / 63.0f, 0.56f) * 63.0f + 0.5f) : 0;
            if (vgn > 63) vgn = 63;
            int qgn = (vgn * 3 + t6) / 63;
            if (qgn > 3) qgn = 3;
            vga_lut_crt_bright_g[p][v] = (uint8_t)(qgn << 2);

            int vg = (v > 0) ? (int)(powf((float)v / 63.0f, 0.58f) * 63.0f + 0.5f) : 0;
            if (vg > 63) vg = 63;
            int qg = (vg * 3 + t6) / 63;
            if (qg > 3) qg = 3;
            vga_lut_crt_g[p][v] = (uint8_t)(qg << 2);
        }
    }
}

static void vga_setup_gpio(gpio_num_t gpio, int bit)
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

static inline void vga_set_desc(lldesc_t *d, const void *buf, uint32_t len, lldesc_t *next)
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

static void vga_cursor_hide_internal(void)
{
    if (!cursor_drawn || !vga_ready)
        return;
    for (int cy = 0; cy < VGA_CURSOR_H; ++cy)
    {
        int py = cursor_y + cy;
        if ((unsigned)py >= RG_SCREEN_HEIGHT)
            continue;
        uint8_t *row = vga_rows[py];
        for (int cx = 0; cx < VGA_CURSOR_W; ++cx)
        {
            int px = cursor_x + cx;
            if ((unsigned)px >= RG_SCREEN_WIDTH)
                continue;
            if (cursor_bmp[cy][cx] != 0)
                row[VGA_PIX_IDX(px)] = cursor_bg[cy * VGA_CURSOR_W + cx];
        }
    }
    cursor_drawn = false;
}

static void vga_cursor_show_internal(void)
{
    if (!cursor_visible || cursor_drawn || !vga_ready)
        return;
    const uint8_t c_outline = VGA_SYNC_NONE | 0x00; // Black
    const uint8_t c_fill    = VGA_SYNC_NONE | 0x3F; // Bright White
    for (int cy = 0; cy < VGA_CURSOR_H; ++cy)
    {
        int py = cursor_y + cy;
        if ((unsigned)py >= RG_SCREEN_HEIGHT)
            continue;
        uint8_t *row = vga_rows[py];
        for (int cx = 0; cx < VGA_CURSOR_W; ++cx)
        {
            int px = cursor_x + cx;
            if ((unsigned)px >= RG_SCREEN_WIDTH)
                continue;
            uint8_t b = cursor_bmp[cy][cx];
            if (b != 0)
            {
                cursor_bg[cy * VGA_CURSOR_W + cx] = row[VGA_PIX_IDX(px)];
                row[VGA_PIX_IDX(px)] = (b == 1) ? c_outline : c_fill;
            }
        }
    }
    cursor_drawn = true;
}

uint8_t **rg_vga_get_framebuffer(void)
{
    return vga_ready ? vga_rows : NULL;
}

void rg_vga_set_cursor(bool visible, int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= RG_SCREEN_WIDTH) x = RG_SCREEN_WIDTH - 1;
    if (y >= RG_SCREEN_HEIGHT) y = RG_SCREEN_HEIGHT - 1;

    if (vga_fb_lock)
        xSemaphoreTake(vga_fb_lock, portMAX_DELAY);

    if (!(cursor_visible == visible && (!visible || (cursor_x == x && cursor_y == y && cursor_drawn))))
    {
        vga_cursor_hide_internal();
        cursor_visible = visible;
        cursor_x = x;
        cursor_y = y;
        vga_cursor_show_internal();
    }

    if (vga_fb_lock)
        xSemaphoreGive(vga_fb_lock);
}

bool rg_vga_get_cursor_visible(void)
{
    return cursor_visible;
}

void rg_vga_move_cursor_if_visible(int x, int y)
{
    if (!cursor_visible || !vga_ready || !vga_fb_lock)
        return;

    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= RG_SCREEN_WIDTH) x = RG_SCREEN_WIDTH - 1;
    if (y >= RG_SCREEN_HEIGHT) y = RG_SCREEN_HEIGHT - 1;

    if (cursor_x == x && cursor_y == y && cursor_drawn)
        return;

    if (xSemaphoreTake(vga_fb_lock, 0) != pdTRUE)
        return;

    if (cursor_visible && !(cursor_x == x && cursor_y == y && cursor_drawn))
    {
        vga_cursor_hide_internal();
        cursor_x = x;
        cursor_y = y;
        vga_cursor_show_internal();
    }

    xSemaphoreGive(vga_fb_lock);
}

void rg_vga_dim_framebuffer(void)
{
    if (!vga_ready)
        return;

    if (vga_fb_lock)
        xSemaphoreTake(vga_fb_lock, portMAX_DELAY);

    bool restore = cursor_drawn;
    if (restore)
        vga_cursor_hide_internal();

    for (int y = 0; y < RG_SCREEN_HEIGHT; ++y)
    {
        uint8_t *row = vga_rows[y];
        for (int x = 0; x < RG_SCREEN_WIDTH; ++x)
            row[x] = (uint8_t)(VGA_SYNC_NONE | ((row[x] >> 1) & 0x15));
    }

    if (restore)
        vga_cursor_show_internal();

    if (vga_fb_lock)
        xSemaphoreGive(vga_fb_lock);
}

void rg_vga_set_crt_mode(int mode)
{
    if (mode < RG_CRT_OFF || mode >= RG_CRT_COUNT)
        mode = RG_CRT_OFF;

    vga_crt_mode = mode;
    if (!vga_ready || !vga_descs || !vga_black_line)
        return;

    bool scanlines = (mode != RG_CRT_OFF);
    for (int y = 0; y < RG_SCREEN_HEIGHT; ++y)
    {
        // Odd DoubleScan line descriptor: swap between active row and black scanline (0% CPU)
        vga_descs[y * 4 + 2].buf = scanlines ? vga_black_line : vga_rows[y];
    }
}

static void lcd_init(void)
{
    if (!vga_fb_lock)
        vga_fb_lock = xSemaphoreCreateMutex();
    vga_build_luts();

    for (int s = 0; s < VGA_NUM_STRIPS; ++s)
    {
        vga_strips[s] = heap_caps_malloc(VGA_STRIP_ROWS * RG_SCREEN_WIDTH, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        RG_ASSERT(vga_strips[s], "Failed to allocate VGA framebuffer strip");
        memset(vga_strips[s], VGA_SYNC_NONE, VGA_STRIP_ROWS * RG_SCREEN_WIDTH);
        for (int r = 0; r < VGA_STRIP_ROWS; ++r)
            vga_rows[s * VGA_STRIP_ROWS + r] = vga_strips[s] + r * RG_SCREEN_WIDTH;
    }

    vga_hblank_tail  = heap_caps_malloc(VGA_H_BLANK_TAIL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    vga_hblank_full  = heap_caps_malloc(VGA_H_TOTAL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    vga_hblank_vsync = heap_caps_malloc(VGA_H_TOTAL, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    vga_black_line   = heap_caps_malloc(RG_SCREEN_WIDTH, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    vga_descs        = heap_caps_malloc(VGA_DMA_DESC_COUNT * sizeof(lldesc_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    RG_ASSERT(vga_hblank_tail && vga_hblank_full && vga_hblank_vsync && vga_black_line && vga_descs,
              "Failed to allocate VGA DMA buffers");
    memset(vga_black_line, VGA_SYNC_NONE, RG_SCREEN_WIDTH);

    for (int x = 0; x < VGA_H_BLANK_TAIL; ++x)
    {
        bool in_hsync = (x >= VGA_H_FRONT_PORCH && x < VGA_H_FRONT_PORCH + VGA_H_SYNC_PULSE);
        vga_hblank_tail[VGA_PIX_IDX(x)] = in_hsync ? VGA_SYNC_HSYNC : VGA_SYNC_NONE;
    }

    for (int x = 0; x < VGA_H_TOTAL; ++x)
    {
        bool in_hsync = (x >= VGA_H_VISIBLE + VGA_H_FRONT_PORCH && x < VGA_H_VISIBLE + VGA_H_FRONT_PORCH + VGA_H_SYNC_PULSE);
        vga_hblank_full[VGA_PIX_IDX(x)]  = in_hsync ? VGA_SYNC_HSYNC : VGA_SYNC_NONE;
        vga_hblank_vsync[VGA_PIX_IDX(x)] = in_hsync ? VGA_SYNC_BOTH  : VGA_SYNC_VSYNC;
    }

    int idx = 0;
    for (int y = 0; y < RG_SCREEN_HEIGHT; ++y)
    {
        for (int scan = 0; scan < 2; ++scan)
        {
            vga_set_desc(&vga_descs[idx], vga_rows[y], VGA_H_VISIBLE, &vga_descs[idx + 1]);
            idx++;
            vga_set_desc(&vga_descs[idx], vga_hblank_tail, VGA_H_BLANK_TAIL, &vga_descs[idx + 1]);
            idx++;
        }
    }
    for (int i = 0; i < VGA_V_FRONT_PORCH; ++i)
    {
        vga_set_desc(&vga_descs[idx], vga_hblank_full, VGA_H_TOTAL, &vga_descs[idx + 1]);
        idx++;
    }
    for (int i = 0; i < VGA_V_SYNC_PULSE; ++i)
    {
        vga_set_desc(&vga_descs[idx], vga_hblank_vsync, VGA_H_TOTAL, &vga_descs[idx + 1]);
        idx++;
    }
    for (int i = 0; i < VGA_V_BACK_PORCH; ++i)
    {
        lldesc_t *next = (i == VGA_V_BACK_PORCH - 1) ? &vga_descs[0] : &vga_descs[idx + 1];
        vga_set_desc(&vga_descs[idx], vga_hblank_full, VGA_H_TOTAL, next);
        idx++;
    }
    vga_descs[idx - 1].eof = 1;

    vga_setup_gpio(RG_GPIO_VGA_R0,    0);
    vga_setup_gpio(RG_GPIO_VGA_R1,    1);
    vga_setup_gpio(RG_GPIO_VGA_G0,    2);
    vga_setup_gpio(RG_GPIO_VGA_G1,    3);
    vga_setup_gpio(RG_GPIO_VGA_B0,    4);
    vga_setup_gpio(RG_GPIO_VGA_B1,    5);
    vga_setup_gpio(RG_GPIO_VGA_HSYNC, 6);
    vga_setup_gpio(RG_GPIO_VGA_VSYNC, 7);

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

    rtc_clk_apll_enable(true);
    rtc_clk_apll_coeff_set(6, 236, 17, 6); // 25.175 MHz APLL -> 12.5875 MHz pixel clock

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
    I2S1.out_link.addr = (uint32_t)&vga_descs[0];
    I2S1.out_link.start = 1;
    I2S1.conf.tx_start = 1;

    vga_ready = true;
    RG_LOGI("VGA initialized: %dx%d@60Hz (DoubleScan 640x480 RGB222, dither=%d)",
            RG_SCREEN_WIDTH, RG_SCREEN_HEIGHT, vga_dither);
}

static void lcd_deinit(void)
{
    if (!vga_ready)
        return;

    vga_ready = false;
    I2S1.conf.tx_start = 0;
    I2S1.out_link.stop = 1;
    I2S1.conf.tx_reset = 1;
    I2S1.conf.tx_reset = 0;
    rtc_clk_apll_enable(false);
    periph_module_disable(PERIPH_I2S1_MODULE);

    free(vga_descs);
    free(vga_black_line);
    free(vga_hblank_vsync);
    free(vga_hblank_full);
    free(vga_hblank_tail);
    for (int s = 0; s < VGA_NUM_STRIPS; ++s)
        free(vga_strips[s]);
    if (vga_fb_lock)
    {
        vSemaphoreDelete(vga_fb_lock);
        vga_fb_lock = NULL;
    }
}

static void lcd_set_rotation(int rotation)
{
    (void)rotation;
}

static void lcd_set_backlight(float percent)
{
    (void)percent;
}

static void lcd_set_window(int left, int top, int width, int height)
{
    win_left = left;
    win_top = top;
    win_width = width;
    win_height = height;
    win_x = 0;
    win_y = 0;
}

static inline uint16_t *lcd_get_buffer(size_t length)
{
    (void)length;
    return lcd_buffer;
}

static inline void lcd_send_buffer(uint16_t *buffer, size_t length)
{
    if (length == 0 || !vga_ready || win_width <= 0 || win_height <= 0)
        return;

    if (vga_fb_lock)
        xSemaphoreTake(vga_fb_lock, portMAX_DELAY);

    bool restore_cursor = cursor_drawn;
    if (restore_cursor)
        vga_cursor_hide_internal();

    size_t rem = length;
    const uint16_t *src = buffer;

    while (rem > 0 && win_y < win_height)
    {
        int py = win_top + win_y;
        int span = win_width - win_x;
        if ((size_t)span > rem)
            span = (int)rem;

        if ((unsigned)py < RG_SCREEN_HEIGHT)
        {
            int px0 = win_left + win_x;
            int start = (px0 < 0) ? -px0 : 0;
            int end = (px0 + span > RG_SCREEN_WIDTH) ? (RG_SCREEN_WIDTH - px0) : span;
            uint8_t *dst_row = vga_rows[py];
            int crt = vga_crt_mode;
            bool grille = (crt == RG_CRT_GRILLE);
            const uint8_t (*lut_r)[32] = (crt == RG_CRT_OFF) ? vga_lut_r :
                                         (crt == RG_CRT_SCANLINES) ? vga_lut_crt_bright_r : vga_lut_crt_r;
            const uint8_t (*lut_g)[64] = (crt == RG_CRT_OFF) ? vga_lut_g :
                                         (crt == RG_CRT_SCANLINES) ? vga_lut_crt_bright_g : vga_lut_crt_g;
            const uint8_t (*lut_b)[32] = (crt == RG_CRT_OFF) ? vga_lut_b :
                                         (crt == RG_CRT_SCANLINES) ? vga_lut_crt_bright_b : vga_lut_crt_b;

            if (vga_dither)
            {
                int row_phase = (py & 1) << 1;
                const uint8_t *rl[2] = { lut_r[row_phase], lut_r[row_phase | 1] };
                const uint8_t *gl[2] = { lut_g[row_phase], lut_g[row_phase | 1] };
                const uint8_t *bl[2] = { lut_b[row_phase], lut_b[row_phase | 1] };

                if (grille)
                {
                    int c3 = (px0 + start) % 3;
                    for (int i = start; i < end; ++i)
                    {
                        int px = px0 + i;
                        int p = px & 1;
                        uint16_t c = src[i];
                        uint8_t lo = c & 0xFF;
                        uint8_t hi = c >> 8;
                        uint8_t r5 = lo >> 3;
                        uint8_t g6 = ((lo & 7) << 3) | (hi >> 5);
                        uint8_t b5 = hi & 31;
                        uint8_t out = rl[p][r5] | gl[p][g6] | bl[p][b5];
                        uint8_t rgb = out & 0x3F;
                        if (rgb)
                        {
                            // Subtle RGB aperture-grille phosphor bias without crushing darks
                            if (c3 == 0 && (rgb & 0x03) < 3 && r5 > 3) rgb += 0x01;
                            else if (c3 == 1 && (rgb & 0x0C) < 0x0C && g6 > 6) rgb += 0x04;
                            else if (c3 == 2 && (rgb & 0x30) < 0x30 && b5 > 3) rgb += 0x10;
                            out = (uint8_t)(VGA_SYNC_NONE | rgb);
                        }
                        dst_row[VGA_PIX_IDX(px)] = out;
                        if (++c3 == 3) c3 = 0;
                    }
                }
                else
                {
                    for (int i = start; i < end; ++i)
                    {
                        int px = px0 + i;
                        int p = px & 1;
                        uint16_t c = src[i];
                        uint8_t lo = c & 0xFF;
                        uint8_t hi = c >> 8;
                        uint8_t r5 = lo >> 3;
                        uint8_t g6 = ((lo & 7) << 3) | (hi >> 5);
                        uint8_t b5 = hi & 31;
                        dst_row[VGA_PIX_IDX(px)] = rl[p][r5] | gl[p][g6] | bl[p][b5];
                    }
                }
            }
            else
            {
                const uint8_t *rl = lut_r[4];
                const uint8_t *gl = lut_g[4];
                const uint8_t *bl = lut_b[4];

                if (grille)
                {
                    int c3 = (px0 + start) % 3;
                    for (int i = start; i < end; ++i)
                    {
                        int px = px0 + i;
                        uint16_t c = src[i];
                        uint8_t lo = c & 0xFF;
                        uint8_t hi = c >> 8;
                        uint8_t r5 = lo >> 3;
                        uint8_t g6 = ((lo & 7) << 3) | (hi >> 5);
                        uint8_t b5 = hi & 31;
                        uint8_t out = rl[r5] | gl[g6] | bl[b5];
                        uint8_t rgb = out & 0x3F;
                        if (rgb)
                        {
                            if (c3 == 0 && (rgb & 0x03) < 3 && r5 > 3) rgb += 0x01;
                            else if (c3 == 1 && (rgb & 0x0C) < 0x0C && g6 > 6) rgb += 0x04;
                            else if (c3 == 2 && (rgb & 0x30) < 0x30 && b5 > 3) rgb += 0x10;
                            out = (uint8_t)(VGA_SYNC_NONE | rgb);
                        }
                        dst_row[VGA_PIX_IDX(px)] = out;
                        if (++c3 == 3) c3 = 0;
                    }
                }
                else
                {
                    for (int i = start; i < end; ++i)
                    {
                        int px = px0 + i;
                        uint16_t c = src[i];
                        uint8_t lo = c & 0xFF;
                        uint8_t hi = c >> 8;
                        uint8_t r5 = lo >> 3;
                        uint8_t g6 = ((lo & 7) << 3) | (hi >> 5);
                        uint8_t b5 = hi & 31;
                        dst_row[VGA_PIX_IDX(px)] = rl[r5] | gl[g6] | bl[b5];
                    }
                }
            }
        }

        src += span;
        rem -= span;
        win_x += span;
        if (win_x >= win_width)
        {
            win_x = 0;
            win_y++;
        }
    }

    if (restore_cursor)
        vga_cursor_show_internal();

    if (vga_fb_lock)
        xSemaphoreGive(vga_fb_lock);
}

static void lcd_sync(void)
{
}

const rg_display_driver_t rg_display_driver_vga_fabgl = {
    .name = "vga_fabgl",
};
