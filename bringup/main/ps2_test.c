#include "ps2_test.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"

static const char *TAG = "PS2";

#define PIN_KBD_CLK    GPIO_NUM_33
#define PIN_KBD_DAT    GPIO_NUM_32
#define PIN_MOUSE_CLK  GPIO_NUM_26
#define PIN_MOUSE_DAT  GPIO_NUM_27

#define PS2_RING_SIZE  64
#define PS2_BIT_TIMEOUT_US 2500

typedef struct {
    gpio_num_t clk_gpio;
    gpio_num_t dat_gpio;
    volatile uint8_t ring[PS2_RING_SIZE];
    volatile uint8_t head;
    volatile uint8_t tail;
    volatile uint8_t bit_count;
    volatile uint8_t rx_word;
    volatile uint8_t rx_ones;
    volatile int64_t last_bit_us;
    volatile uint32_t rx_bytes;
    volatile uint32_t rx_errors;
} ps2_port_t;

static ps2_port_t s_kbd = { .clk_gpio = PIN_KBD_CLK, .dat_gpio = PIN_KBD_DAT };
static ps2_port_t s_mouse = { .clk_gpio = PIN_MOUSE_CLK, .dat_gpio = PIN_MOUSE_DAT };

static ps2_kbd_status_t s_kbd_status;
static ps2_mouse_status_t s_mouse_status;

static int s_screen_w = 320;
static int s_screen_h = 240;
static ps2_mouse_state_t s_mouse_state = { .x = 160, .y = 120 };

// Keyboard Set 2 decoder state
static bool s_kbd_break = false;
static bool s_kbd_ext = false;
static bool s_kbd_shift = false;
static uint8_t s_raw_hist[3];
static uint8_t s_raw_len = 0;

// Mouse packet assembly
static uint8_t s_m_pkt[4];
static uint8_t s_m_idx = 0;

static void IRAM_ATTR ps2_clk_isr(void *arg)
{
    ps2_port_t *p = (ps2_port_t *)arg;
    int64_t now = esp_timer_get_time();

    if (p->last_bit_us != 0 && (now - p->last_bit_us) > PS2_BIT_TIMEOUT_US) {
        p->bit_count = 0;
        p->rx_word = 0;
        p->rx_ones = 0;
    }
    p->last_bit_us = now;

    int dat = gpio_ll_get_level(&GPIO, p->dat_gpio);
    uint8_t bit = p->bit_count;

    if (bit == 0) {
        if (dat != 0) {
            p->rx_errors++;
            p->bit_count = 0;
            return;
        }
        p->rx_word = 0;
        p->rx_ones = 0;
        p->bit_count = 1;
    } else if (bit <= 8) {
        if (dat) {
            p->rx_word |= (uint8_t)(1U << (bit - 1));
            p->rx_ones++;
        }
        p->bit_count = bit + 1;
    } else if (bit == 9) {
        if (dat) {
            p->rx_ones++;
        }
        p->bit_count = 10;
    } else {
        // bit == 10: stop bit (must be 1) + odd parity check
        if (dat == 1 && (p->rx_ones & 1)) {
            uint8_t next = (uint8_t)((p->head + 1) & (PS2_RING_SIZE - 1));
            if (next != p->tail) {
                p->ring[p->head] = p->rx_word;
                p->head = next;
                p->rx_bytes++;
            }
        } else {
            p->rx_errors++;
        }
        p->bit_count = 0;
    }
}

static bool ps2_pop_byte(ps2_port_t *p, uint8_t *out)
{
    if (p->tail == p->head)
        return false;
    *out = p->ring[p->tail];
    p->tail = (uint8_t)((p->tail + 1) & (PS2_RING_SIZE - 1));
    return true;
}

static void ps2_flush(ps2_port_t *p)
{
    uint8_t dummy;
    while (ps2_pop_byte(p, &dummy)) {}
    p->bit_count = 0;
    p->rx_word = 0;
    p->rx_ones = 0;
    p->last_bit_us = 0;
}

static bool ps2_wait_byte(ps2_port_t *p, uint8_t *out, int timeout_ms)
{
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (esp_timer_get_time() < deadline) {
        if (ps2_pop_byte(p, out))
            return true;
        vTaskDelay(1);
    }
    return false;
}

static inline void ps2_line_low(gpio_num_t gpio)
{
    gpio_set_level(gpio, 0);
    gpio_set_direction(gpio, GPIO_MODE_OUTPUT_OD);
}

static inline void ps2_line_release(gpio_num_t gpio)
{
    gpio_set_direction(gpio, GPIO_MODE_INPUT);
}

static bool wait_clk_level(gpio_num_t clk, int level, int timeout_us)
{
    int64_t deadline = esp_timer_get_time() + timeout_us;
    while (gpio_get_level(clk) != level) {
        if (esp_timer_get_time() >= deadline)
            return false;
    }
    return true;
}

static bool ps2_send_byte(ps2_port_t *p, uint8_t data)
{
    bool ok = false;
    uint8_t odd_parity = (uint8_t)((__builtin_parity(data) ^ 1) & 1);

    gpio_intr_disable(p->clk_gpio);

    // Inhibit bus (>= 100 us)
    ps2_line_low(p->clk_gpio);
    esp_rom_delay_us(150);

    // Request-to-send (Start bit LOW on DAT)
    ps2_line_low(p->dat_gpio);
    esp_rom_delay_us(15);

    // Release CLK so device generates clock pulses
    ps2_line_release(p->clk_gpio);

    for (int i = 0; i < 9; i++) {
        uint8_t bit = (i < 8) ? ((data >> i) & 1U) : odd_parity;
        if (!wait_clk_level(p->clk_gpio, 0, 25000))
            goto cleanup;
        if (bit)
            ps2_line_release(p->dat_gpio);
        else
            ps2_line_low(p->dat_gpio);
        if (!wait_clk_level(p->clk_gpio, 1, 5000))
            goto cleanup;
    }

    // Stop bit (release DAT = 1)
    if (!wait_clk_level(p->clk_gpio, 0, 5000))
        goto cleanup;
    ps2_line_release(p->dat_gpio);
    if (!wait_clk_level(p->clk_gpio, 1, 5000))
        goto cleanup;

    // Wait for device ACK (DAT=0 at CLK=0)
    if (!wait_clk_level(p->clk_gpio, 0, 15000))
        goto cleanup;
    bool ack_low = (gpio_get_level(p->dat_gpio) == 0);
    if (!wait_clk_level(p->clk_gpio, 1, 15000))
        goto cleanup;

    // Wait for DAT release
    int64_t deadline = esp_timer_get_time() + 15000;
    while (gpio_get_level(p->dat_gpio) == 0 && esp_timer_get_time() < deadline) {}

    ok = ack_low;

cleanup:
    ps2_line_release(p->dat_gpio);
    ps2_line_release(p->clk_gpio);
    p->bit_count = 0;
    p->rx_word = 0;
    p->rx_ones = 0;
    p->last_bit_us = 0;
    gpio_intr_enable(p->clk_gpio);
    return ok;
}

static bool ps2_cmd_expect(ps2_port_t *p, uint8_t cmd, uint8_t expected, int timeout_ms)
{
    ps2_flush(p);
    if (!ps2_send_byte(p, cmd))
        return false;
    uint8_t resp = 0;
    if (!ps2_wait_byte(p, &resp, timeout_ms))
        return false;
    return resp == expected;
}

static void init_port_gpio(ps2_port_t *p)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << p->clk_gpio) | (1ULL << p->dat_gpio),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,   // Board has external 5V pull-up network
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    gpio_set_intr_type(p->clk_gpio, GPIO_INTR_NEGEDGE);
    gpio_isr_handler_add(p->clk_gpio, ps2_clk_isr, p);
}

static void init_keyboard(void)
{
    ps2_flush(&s_kbd);
    bool ack = ps2_cmd_expect(&s_kbd, 0xF4, 0xFA, 200);
    if (!ack) {
        vTaskDelay(pdMS_TO_TICKS(50));
        ack = ps2_cmd_expect(&s_kbd, 0xF4, 0xFA, 200);
    }
    ps2_flush(&s_kbd);
    s_kbd_status.initialized = true;
    s_kbd_status.ack_ok = ack;
    ESP_LOGI(TAG, "Keyboard ready (CLK=%d, DAT=%d, 0xF4 ACK=%s)",
             PIN_KBD_CLK, PIN_KBD_DAT, ack ? "OK" : "NONE (passive RX active)");
}

static void init_mouse(void)
{
    s_mouse_status.initialized = false;
    s_mouse_status.bat_ok = false;
    s_mouse_status.stream_ok = false;
    s_mouse_status.has_wheel = false;
    s_mouse_status.device_id = 0xFF;

    for (int attempt = 0; attempt < 2; attempt++) {
        ps2_flush(&s_mouse);
        if (ps2_send_byte(&s_mouse, 0xFF)) {
            uint8_t b1 = 0, b2 = 0, b3 = 0;
            bool got1 = ps2_wait_byte(&s_mouse, &b1, 300);
            bool got2 = ps2_wait_byte(&s_mouse, &b2, 700);
            bool got3 = ps2_wait_byte(&s_mouse, &b3, 300);
            ESP_LOGI(TAG, "Mouse reset resp (try %d): got=%d/%d/%d [%02X %02X %02X]",
                     attempt + 1, got1, got2, got3, b1, b2, b3);
            if ((got1 && b1 == 0xAA) || (got2 && b2 == 0xAA)) {
                s_mouse_status.bat_ok = true;
                s_mouse_status.device_id = got3 ? b3 : 0x00;
                break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Try IntelliMouse magic knock (200, 100, 80 -> Get ID 0xF2 -> 0x03)
    if (ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 150) && ps2_cmd_expect(&s_mouse, 200, 0xFA, 150) &&
        ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 150) && ps2_cmd_expect(&s_mouse, 100, 0xFA, 150) &&
        ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 150) && ps2_cmd_expect(&s_mouse, 80, 0xFA, 150)) {
        if (ps2_cmd_expect(&s_mouse, 0xF2, 0xFA, 150)) {
            uint8_t id = 0;
            if (ps2_wait_byte(&s_mouse, &id, 150)) {
                s_mouse_status.device_id = id;
                s_mouse_status.has_wheel = (id == 0x03 || id == 0x04);
            }
        }
    }

    // Set sample rate 100 Hz and enable data reporting (0xF4)
    if (ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 150)) {
        ps2_cmd_expect(&s_mouse, 100, 0xFA, 150);
    }
    s_mouse_status.stream_ok = ps2_cmd_expect(&s_mouse, 0xF4, 0xFA, 200);
    s_mouse_status.initialized = s_mouse_status.stream_ok || s_mouse_status.bat_ok;
    ps2_flush(&s_mouse);

    ESP_LOGI(TAG, "Mouse ready (CLK=%d, DAT=%d, BAT=%s, ID=0x%02X, wheel=%s, stream=%s)",
             PIN_MOUSE_CLK, PIN_MOUSE_DAT,
             s_mouse_status.bat_ok ? "OK" : "NO",
             s_mouse_status.device_id,
             s_mouse_status.has_wheel ? "4B" : "3B",
             s_mouse_status.stream_ok ? "ON" : "ERR");
}

esp_err_t ps2_init(int screen_w, int screen_h)
{
    s_screen_w = screen_w;
    s_screen_h = screen_h;
    s_mouse_state.x = screen_w / 2;
    s_mouse_state.y = screen_h / 2;

    esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "gpio_install_isr_service failed: %s", esp_err_to_name(err));
        return err;
    }

    init_port_gpio(&s_kbd);
    init_port_gpio(&s_mouse);

    vTaskDelay(pdMS_TO_TICKS(50));
    init_keyboard();
    init_mouse();
    return ESP_OK;
}

ps2_kbd_status_t ps2_get_kbd_status(void)
{
    s_kbd_status.rx_bytes = s_kbd.rx_bytes;
    s_kbd_status.rx_errors = s_kbd.rx_errors;
    return s_kbd_status;
}

ps2_mouse_status_t ps2_get_mouse_status(void)
{
    s_mouse_status.rx_errors = s_mouse.rx_errors;
    return s_mouse_status;
}

static void decode_set2(uint8_t code, bool ext, const char **name, char *ascii)
{
    *ascii = 0;
    *name = NULL;

    if (ext) {
        switch (code) {
            case 0x75: *name = "UP"; return;
            case 0x72: *name = "DOWN"; return;
            case 0x6B: *name = "LEFT"; return;
            case 0x74: *name = "RIGHT"; return;
            case 0x5A: *name = "KP_ENTER"; *ascii = '\n'; return;
            case 0x14: *name = "RCTRL"; return;
            case 0x11: *name = "RALT"; return;
            case 0x70: *name = "INS"; return;
            case 0x71: *name = "DEL"; return;
            case 0x6C: *name = "HOME"; return;
            case 0x69: *name = "END"; return;
            case 0x7D: *name = "PGUP"; return;
            case 0x7A: *name = "PGDN"; return;
            default:   *name = "EXT"; return;
        }
    }

    switch (code) {
        case 0x1C: *name = "A"; *ascii = s_kbd_shift ? 'A' : 'a'; break;
        case 0x32: *name = "B"; *ascii = s_kbd_shift ? 'B' : 'b'; break;
        case 0x21: *name = "C"; *ascii = s_kbd_shift ? 'C' : 'c'; break;
        case 0x23: *name = "D"; *ascii = s_kbd_shift ? 'D' : 'd'; break;
        case 0x24: *name = "E"; *ascii = s_kbd_shift ? 'E' : 'e'; break;
        case 0x2B: *name = "F"; *ascii = s_kbd_shift ? 'F' : 'f'; break;
        case 0x34: *name = "G"; *ascii = s_kbd_shift ? 'G' : 'g'; break;
        case 0x33: *name = "H"; *ascii = s_kbd_shift ? 'H' : 'h'; break;
        case 0x43: *name = "I"; *ascii = s_kbd_shift ? 'I' : 'i'; break;
        case 0x3B: *name = "J"; *ascii = s_kbd_shift ? 'J' : 'j'; break;
        case 0x42: *name = "K"; *ascii = s_kbd_shift ? 'K' : 'k'; break;
        case 0x4B: *name = "L"; *ascii = s_kbd_shift ? 'L' : 'l'; break;
        case 0x3A: *name = "M"; *ascii = s_kbd_shift ? 'M' : 'm'; break;
        case 0x31: *name = "N"; *ascii = s_kbd_shift ? 'N' : 'n'; break;
        case 0x44: *name = "O"; *ascii = s_kbd_shift ? 'O' : 'o'; break;
        case 0x4D: *name = "P"; *ascii = s_kbd_shift ? 'P' : 'p'; break;
        case 0x15: *name = "Q"; *ascii = s_kbd_shift ? 'Q' : 'q'; break;
        case 0x2D: *name = "R"; *ascii = s_kbd_shift ? 'R' : 'r'; break;
        case 0x1B: *name = "S"; *ascii = s_kbd_shift ? 'S' : 's'; break;
        case 0x2C: *name = "T"; *ascii = s_kbd_shift ? 'T' : 't'; break;
        case 0x3C: *name = "U"; *ascii = s_kbd_shift ? 'U' : 'u'; break;
        case 0x2A: *name = "V"; *ascii = s_kbd_shift ? 'V' : 'v'; break;
        case 0x1D: *name = "W"; *ascii = s_kbd_shift ? 'W' : 'w'; break;
        case 0x22: *name = "X"; *ascii = s_kbd_shift ? 'X' : 'x'; break;
        case 0x35: *name = "Y"; *ascii = s_kbd_shift ? 'Y' : 'y'; break;
        case 0x1A: *name = "Z"; *ascii = s_kbd_shift ? 'Z' : 'z'; break;
        case 0x45: *name = "0"; *ascii = '0'; break;
        case 0x16: *name = "1"; *ascii = '1'; break;
        case 0x1E: *name = "2"; *ascii = '2'; break;
        case 0x26: *name = "3"; *ascii = '3'; break;
        case 0x25: *name = "4"; *ascii = '4'; break;
        case 0x2E: *name = "5"; *ascii = '5'; break;
        case 0x36: *name = "6"; *ascii = '6'; break;
        case 0x3D: *name = "7"; *ascii = '7'; break;
        case 0x3E: *name = "8"; *ascii = '8'; break;
        case 0x46: *name = "9"; *ascii = '9'; break;
        case 0x29: *name = "SPACE"; *ascii = ' '; break;
        case 0x5A: *name = "ENTER"; *ascii = '\n'; break;
        case 0x76: *name = "ESC"; break;
        case 0x66: *name = "BKSP"; break;
        case 0x0D: *name = "TAB"; break;
        case 0x12: *name = "LSHIFT"; break;
        case 0x59: *name = "RSHIFT"; break;
        case 0x14: *name = "LCTRL"; break;
        case 0x11: *name = "LALT"; break;
        case 0x05: *name = "F1"; break;
        case 0x06: *name = "F2"; break;
        case 0x04: *name = "F3"; break;
        case 0x0C: *name = "F4"; break;
        case 0x03: *name = "F5"; break;
        case 0x0B: *name = "F6"; break;
        case 0x83: *name = "F7"; break;
        case 0x0A: *name = "F8"; break;
        case 0x01: *name = "F9"; break;
        case 0x09: *name = "F10"; break;
        case 0x78: *name = "F11"; break;
        case 0x07: *name = "F12"; break;
        default:   *name = "KEY"; break;
    }
}

bool ps2_poll_key(ps2_key_event_t *out)
{
    uint8_t b;
    while (ps2_pop_byte(&s_kbd, &b)) {
        if (b == 0xAA || b == 0xFA || b == 0x00)
            continue;

        if (s_raw_len < 3)
            s_raw_hist[s_raw_len++] = b;

        if (b == 0xE0) {
            s_kbd_ext = true;
            continue;
        }
        if (b == 0xF0) {
            s_kbd_break = true;
            continue;
        }

        bool pressed = !s_kbd_break;
        bool ext = s_kbd_ext;
        if (!ext && (b == 0x12 || b == 0x59))
            s_kbd_shift = pressed;

        memset(out, 0, sizeof(*out));
        memcpy(out->raw, s_raw_hist, s_raw_len);
        out->raw_len = s_raw_len;
        out->pressed = pressed;
        out->extended = ext;
        decode_set2(b, ext, &out->name, &out->ascii);

        s_kbd_break = false;
        s_kbd_ext = false;
        s_raw_len = 0;
        return true;
    }
    return false;
}

bool ps2_poll_mouse(ps2_mouse_state_t *out)
{
    uint8_t b;
    bool updated = false;
    uint8_t pkt_len = s_mouse_status.has_wheel ? 4 : 3;

    s_mouse_state.moved = false;
    s_mouse_state.btn_changed = false;

    while (ps2_pop_byte(&s_mouse, &b)) {
        if (s_m_idx == 0) {
            // Byte 0 MUST have sync bit 3 == 1
            if ((b & 0x08) == 0)
                continue;
        }
        s_m_pkt[s_m_idx++] = b;

        if (s_m_idx >= pkt_len) {
            s_m_idx = 0;
            uint8_t flags = s_m_pkt[0];
            int dx = (int)s_m_pkt[1] - ((flags & 0x10) ? 256 : 0);
            int dy = (int)s_m_pkt[2] - ((flags & 0x20) ? 256 : 0);
            int dz = 0;
            if (pkt_len == 4) {
                int8_t z4 = (int8_t)(s_m_pkt[3] & 0x0F);
                if (z4 & 0x08)
                    z4 |= (int8_t)0xF0;
                dz = -z4;
            }

            bool nl = (flags & 0x01) != 0;
            bool nr = (flags & 0x02) != 0;
            bool nm = (flags & 0x04) != 0;

            if (nl != s_mouse_state.left || nr != s_mouse_state.right || nm != s_mouse_state.middle) {
                s_mouse_state.btn_changed = true;
            }
            s_mouse_state.left = nl;
            s_mouse_state.right = nr;
            s_mouse_state.middle = nm;

            if (dx != 0 || dy != 0) {
                s_mouse_state.x += dx;
                s_mouse_state.y -= dy; // PS/2 +Y is up, screen +Y is down
                if (s_mouse_state.x < 0) s_mouse_state.x = 0;
                if (s_mouse_state.x >= s_screen_w) s_mouse_state.x = s_screen_w - 1;
                if (s_mouse_state.y < 0) s_mouse_state.y = 0;
                if (s_mouse_state.y >= s_screen_h) s_mouse_state.y = s_screen_h - 1;
                s_mouse_state.moved = true;
            }
            s_mouse_state.z += dz;

            s_mouse_status.rx_packets++;
            updated = true;
        }
    }

    if (updated && out)
        *out = s_mouse_state;
    return updated;
}
