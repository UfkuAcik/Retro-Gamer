#include "rg_system.h"

#if RG_INPUT_PS2_ENABLE

#include "ps2_fabgl.h"
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/gpio.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>
#include <esp_timer.h>
#include <esp_rom_sys.h>

#define PS2_RING_SIZE         64
#define PS2_EVT_QUEUE_SIZE    32
#define PS2_BIT_TIMEOUT_US    1500
#define PS2_MIN_CLK_PERIOD_US 35
#define PS2_MOUSE_GAP_US      4500

typedef struct {
    uint8_t byte;
    uint8_t err_before;
    uint32_t ts_us;
} ps2_rx_item_t;

typedef struct {
    gpio_num_t clk_gpio;
    gpio_num_t dat_gpio;
    volatile ps2_rx_item_t ring[PS2_RING_SIZE];
    volatile uint8_t head;
    volatile uint8_t tail;
    volatile uint8_t bit_count;
    volatile uint8_t rx_word;
    volatile uint8_t rx_ones;
    volatile uint8_t rx_err_pending;
    volatile int64_t last_bit_us;
    volatile uint32_t rx_errors;
    volatile uint32_t ring_overflows;
} ps2_port_t;

static ps2_port_t s_kbd;
static ps2_port_t s_mouse;

static bool s_initialized = false;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static rg_kbd_layout_t s_layout = RG_KBD_LAYOUT_TR_Q;
static bool s_kbd_break = false;
static bool s_kbd_ext = false;
static uint8_t s_kbd_skip = 0;
static uint8_t s_modifiers = 0;
static uint32_t s_scancode_bitmap[2][8]; // [ext 0/1][256 bits]
static uint32_t s_gamepad_mask = 0;
static uint32_t s_hotkeys_held = 0;
static uint32_t s_hotkeys_latched = 0;

static rg_kbd_event_t s_evt_queue[PS2_EVT_QUEUE_SIZE];
static uint8_t s_evt_head = 0;
static uint8_t s_evt_tail = 0;

static bool s_mouse_has_wheel = false;
static uint8_t s_mouse_id = 0;
static uint8_t s_m_pkt[4];
static uint8_t s_m_idx = 0;
static bool s_m_need_gap = false;
static bool s_m_have_ts = false;
static uint32_t s_m_last_byte_us = 0;
static uint32_t s_m_dropped_pkts = 0;
static uint32_t s_m_last_logged_errs = 0;
static uint32_t s_m_last_logged_drops = 0;
static int64_t s_m_last_err_log_us = 0;
static rg_mouse_t s_mouse_state = { .x = RG_SCREEN_WIDTH / 2, .y = RG_SCREEN_HEIGHT / 2 };
static int s_mouse_sub_x = 0;
static int s_mouse_sub_y = 0;

static void IRAM_ATTR ps2_clk_isr(void *arg)
{
    ps2_port_t *p = (ps2_port_t *)arg;

    // Reject sub-microsecond EMI / crosstalk glitches (e.g. from adjacent GPIO25 Audio DAC1)
    if (gpio_ll_get_level(&GPIO, p->clk_gpio) != 0)
        return;

    int64_t now = esp_timer_get_time();
    if (p->last_bit_us != 0 && (now - p->last_bit_us) < PS2_MIN_CLK_PERIOD_US)
        return;

    if (p->bit_count != 0 && p->last_bit_us != 0 && (now - p->last_bit_us) > PS2_BIT_TIMEOUT_US)
    {
        p->rx_errors++;
        p->rx_err_pending = 1;
        p->bit_count = 0;
        p->rx_word = 0;
        p->rx_ones = 0;
    }
    p->last_bit_us = now;

    int dat = gpio_ll_get_level(&GPIO, p->dat_gpio);
    uint8_t bit = p->bit_count;

    if (bit == 0)
    {
        if (dat != 0)
        {
            p->rx_errors++;
            p->rx_err_pending = 1;
            p->bit_count = 0;
            return;
        }
        p->rx_word = 0;
        p->rx_ones = 0;
        p->bit_count = 1;
    }
    else if (bit <= 8)
    {
        if (dat)
        {
            p->rx_word |= (uint8_t)(1U << (bit - 1));
            p->rx_ones++;
        }
        p->bit_count = bit + 1;
    }
    else if (bit == 9)
    {
        if (dat)
            p->rx_ones++;
        p->bit_count = 10;
    }
    else
    {
        if (dat == 1 && (p->rx_ones & 1))
        {
            uint8_t next = (uint8_t)((p->head + 1) & (PS2_RING_SIZE - 1));
            if (next != p->tail)
            {
                p->ring[p->head].byte = p->rx_word;
                p->ring[p->head].err_before = p->rx_err_pending;
                p->ring[p->head].ts_us = (uint32_t)now;
                p->rx_err_pending = 0;
                p->head = next;
            }
            else
            {
                p->rx_errors++;
                p->ring_overflows++;
                p->rx_err_pending = 1;
            }
        }
        else
        {
            p->rx_errors++;
            p->rx_err_pending = 1;
        }
        p->bit_count = 0;
    }
}

static bool ps2_pop_item(ps2_port_t *p, ps2_rx_item_t *out)
{
    uint8_t tail = p->tail;
    if (tail == p->head)
        return false;
    out->byte = p->ring[tail].byte;
    out->err_before = p->ring[tail].err_before;
    out->ts_us = p->ring[tail].ts_us;
    p->tail = (uint8_t)((tail + 1) & (PS2_RING_SIZE - 1));
    return true;
}

static bool ps2_pop_byte(ps2_port_t *p, uint8_t *out)
{
    ps2_rx_item_t item;
    if (!ps2_pop_item(p, &item))
        return false;
    *out = item.byte;
    return true;
}

static void ps2_flush(ps2_port_t *p)
{
    ps2_rx_item_t dummy;
    while (ps2_pop_item(p, &dummy)) {}
    p->bit_count = 0;
    p->rx_word = 0;
    p->rx_ones = 0;
    p->rx_err_pending = 0;
    p->last_bit_us = 0;
}

static bool ps2_wait_byte(ps2_port_t *p, uint8_t *out, int timeout_ms)
{
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (esp_timer_get_time() < deadline)
    {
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
    while (gpio_get_level(clk) != level)
    {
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

    ps2_line_low(p->clk_gpio);
    esp_rom_delay_us(150);

    ps2_line_low(p->dat_gpio);
    esp_rom_delay_us(15);

    ps2_line_release(p->clk_gpio);

    for (int i = 0; i < 9; ++i)
    {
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

    if (!wait_clk_level(p->clk_gpio, 0, 5000))
        goto cleanup;
    ps2_line_release(p->dat_gpio);
    if (!wait_clk_level(p->clk_gpio, 1, 5000))
        goto cleanup;

    if (!wait_clk_level(p->clk_gpio, 0, 15000))
        goto cleanup;
    bool ack_low = (gpio_get_level(p->dat_gpio) == 0);
    if (!wait_clk_level(p->clk_gpio, 1, 15000))
        goto cleanup;

    int64_t deadline = esp_timer_get_time() + 15000;
    while (gpio_get_level(p->dat_gpio) == 0 && esp_timer_get_time() < deadline) {}

    ok = ack_low;

cleanup:
    ps2_line_release(p->dat_gpio);
    ps2_line_release(p->clk_gpio);
    p->bit_count = 0;
    p->rx_word = 0;
    p->rx_ones = 0;
    p->rx_err_pending = 0;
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
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    gpio_set_intr_type(p->clk_gpio, GPIO_INTR_NEGEDGE);
    gpio_isr_handler_add(p->clk_gpio, ps2_clk_isr, p);
}

static inline void set_scancode_held(uint8_t code, bool ext, bool held)
{
    uint32_t *word = &s_scancode_bitmap[ext ? 1 : 0][code >> 5];
    uint32_t bit = 1U << (code & 31);
    if (held)
        *word |= bit;
    else
        *word &= ~bit;
}

static inline bool is_scancode_held(uint8_t code, bool ext)
{
    return (s_scancode_bitmap[ext ? 1 : 0][code >> 5] & (1U << (code & 31))) != 0;
}

static uint32_t recompute_gamepad_mask(void)
{
    uint32_t m = 0;
    // D-Pad: Arrows (E0) + WASD
    if (is_scancode_held(0x75, true)  || is_scancode_held(0x1D, false)) m |= RG_KEY_UP;
    if (is_scancode_held(0x72, true)  || is_scancode_held(0x1B, false)) m |= RG_KEY_DOWN;
    if (is_scancode_held(0x6B, true)  || is_scancode_held(0x1C, false)) m |= RG_KEY_LEFT;
    if (is_scancode_held(0x74, true)  || is_scancode_held(0x23, false)) m |= RG_KEY_RIGHT;
    // Action buttons
    if (is_scancode_held(0x1A, false) || is_scancode_held(0x29, false)) m |= RG_KEY_A;      // Z / Space
    if (is_scancode_held(0x22, false) || is_scancode_held(0x14, false)) m |= RG_KEY_B;      // X / L-Ctrl
    if (is_scancode_held(0x21, false))                                  m |= RG_KEY_X;      // C
    if (is_scancode_held(0x2A, false))                                  m |= RG_KEY_Y;      // V
    if (is_scancode_held(0x15, false))                                  m |= RG_KEY_L;      // Q
    if (is_scancode_held(0x24, false))                                  m |= RG_KEY_R;      // E
    // System buttons
    if (is_scancode_held(0x5A, false) || is_scancode_held(0x5A, true))  m |= RG_KEY_START;  // Enter / KP Enter
    if (is_scancode_held(0x59, false) || is_scancode_held(0x66, false)) m |= RG_KEY_SELECT; // R-Shift / Backspace
    if (is_scancode_held(0x76, false))                                  m |= RG_KEY_MENU;   // ESC only
    if (is_scancode_held(0x06, false))                                  m |= RG_KEY_OPTION; // F2 only
    return m;
}

typedef struct {
    uint8_t code;
    uint32_t normal;
    uint32_t shifted;
    uint32_t altgr;
    bool is_alpha;
} key_map_entry_t;

static const key_map_entry_t s_map_us[] = {
    {0x0E, '`', '~', 0, false}, {0x16, '1', '!', 0, false}, {0x1E, '2', '@', 0, false},
    {0x26, '3', '#', 0, false}, {0x25, '4', '$', 0, false}, {0x2E, '5', '%', 0, false},
    {0x36, '6', '^', 0, false}, {0x3D, '7', '&', 0, false}, {0x3E, '8', '*', 0, false},
    {0x46, '9', '(', 0, false}, {0x45, '0', ')', 0, false}, {0x4E, '-', '_', 0, false},
    {0x55, '=', '+', 0, false},
    {0x15, 'q', 'Q', 0, true},  {0x1D, 'w', 'W', 0, true},  {0x24, 'e', 'E', 0, true},
    {0x2D, 'r', 'R', 0, true},  {0x2C, 't', 'T', 0, true},  {0x35, 'y', 'Y', 0, true},
    {0x3C, 'u', 'U', 0, true},  {0x43, 'i', 'I', 0, true},  {0x44, 'o', 'O', 0, true},
    {0x4D, 'p', 'P', 0, true},  {0x54, '[', '{', 0, false}, {0x5B, ']', '}', 0, false},
    {0x5D, '\\', '|', 0, false},
    {0x1C, 'a', 'A', 0, true},  {0x1B, 's', 'S', 0, true},  {0x23, 'd', 'D', 0, true},
    {0x2B, 'f', 'F', 0, true},  {0x34, 'g', 'G', 0, true},  {0x33, 'h', 'H', 0, true},
    {0x3B, 'j', 'J', 0, true},  {0x42, 'k', 'K', 0, true},  {0x4B, 'l', 'L', 0, true},
    {0x4C, ';', ':', 0, false}, {0x52, '\'', '"', 0, false},
    {0x1A, 'z', 'Z', 0, true},  {0x22, 'x', 'X', 0, true},  {0x21, 'c', 'C', 0, true},
    {0x2A, 'v', 'V', 0, true},  {0x32, 'b', 'B', 0, true},  {0x31, 'n', 'N', 0, true},
    {0x3A, 'm', 'M', 0, true},  {0x41, ',', '<', 0, false}, {0x49, '.', '>', 0, false},
    {0x4A, '/', '?', 0, false}, {0x61, '\\', '|', 0, false},
};

static const key_map_entry_t s_map_trq[] = {
    {0x0E, '"', 0x00E9, '<', false},  {0x16, '1', '!', '>', false},     {0x1E, '2', '\'', 0x00A3, false},
    {0x26, '3', '^', '#', false},     {0x25, '4', '+', '$', false},     {0x2E, '5', '%', 0x00BD, false},
    {0x36, '6', '&', 0, false},       {0x3D, '7', '/', '{', false},     {0x3E, '8', '(', '[', false},
    {0x46, '9', ')', ']', false},     {0x45, '0', '=', '}', false},     {0x4E, '*', '?', '\\', false},
    {0x55, '-', '_', '|', false},
    {0x15, 'q', 'Q', '@', true},      {0x1D, 'w', 'W', 0, true},       {0x24, 'e', 'E', 0x20AC, true},
    {0x2D, 'r', 'R', 0, true},        {0x2C, 't', 'T', 0, true},       {0x35, 'y', 'Y', 0, true},
    {0x3C, 'u', 'U', 0, true},        {0x43, 0x0131, 'I', 0, true},    {0x44, 'o', 'O', 0, true},      // ı / I
    {0x4D, 'p', 'P', 0, true},        {0x54, 0x011F, 0x011E, 0, true}, {0x5B, 0x00FC, 0x00DC, '~', true}, // ğ/Ğ, ü/Ü
    {0x5D, ',', ';', '`', false},
    {0x1C, 'a', 'A', 0, true},        {0x1B, 's', 'S', 0, true},       {0x23, 'd', 'D', 0, true},
    {0x2B, 'f', 'F', 0, true},        {0x34, 'g', 'G', 0, true},       {0x33, 'h', 'H', 0, true},
    {0x3B, 'j', 'J', 0, true},        {0x42, 'k', 'K', 0, true},       {0x4B, 'l', 'L', 0, true},
    {0x4C, 0x015F, 0x015E, 0, true},  {0x52, 'i', 0x0130, 0, true},                                    // ş/Ş, i/İ
    {0x61, '<', '>', '|', false},
    {0x1A, 'z', 'Z', 0, true},        {0x22, 'x', 'X', 0, true},       {0x21, 'c', 'C', 0, true},
    {0x2A, 'v', 'V', 0, true},        {0x32, 'b', 'B', 0, true},       {0x31, 'n', 'N', 0, true},
    {0x3A, 'm', 'M', 0, true},        {0x41, 0x00F6, 0x00D6, 0, true}, {0x49, 0x00E7, 0x00C7, 0, true}, // ö/Ö, ç/Ç
    {0x4A, '.', ':', 0, false},
};

static uint32_t decode_codepoint(uint8_t code, bool ext, uint8_t mods)
{
    if (ext)
    {
        if (code == 0x5A) return '\n';
        if (code == 0x4A) return '/';
        return 0;
    }

    switch (code)
    {
        case 0x29: return ' ';
        case 0x5A: return '\n';
        case 0x66: return '\b';
        case 0x0D: return '\t';
        case 0x76: return 0x1B;
        case 0x70: return '0';
        case 0x69: return '1';
        case 0x72: return '2';
        case 0x7A: return '3';
        case 0x6B: return '4';
        case 0x73: return '5';
        case 0x74: return '6';
        case 0x6C: return '7';
        case 0x75: return '8';
        case 0x7D: return '9';
        case 0x71: return '.';
        case 0x79: return '+';
        case 0x7B: return '-';
        case 0x7C: return '*';
    }

    const key_map_entry_t *table = (s_layout == RG_KBD_LAYOUT_TR_Q) ? s_map_trq : s_map_us;
    size_t count = (s_layout == RG_KBD_LAYOUT_TR_Q) ? RG_COUNT(s_map_trq) : RG_COUNT(s_map_us);

    bool shift = (mods & RG_KBD_MOD_SHIFT) != 0;
    bool caps  = (mods & RG_KBD_MOD_CAPS) != 0;
    bool altgr = (mods & RG_KBD_MOD_ALTGR) != 0;

    for (size_t i = 0; i < count; ++i)
    {
        if (table[i].code == code)
        {
            if (altgr && table[i].altgr)
                return table[i].altgr;
            bool upper = table[i].is_alpha ? (shift ^ caps) : shift;
            return upper ? table[i].shifted : table[i].normal;
        }
    }
    return 0;
}

static char fold_ascii(uint32_t cp)
{
    if (cp >= 0x20 && cp <= 0x7E)
        return (char)cp;
    if (cp == '\n' || cp == '\b' || cp == '\t' || cp == 0x1B)
        return (char)cp;
    return 0;
}

static void push_key_event(uint8_t code, bool ext, bool pressed)
{
    uint32_t cp = decode_codepoint(code, ext, s_modifiers);
    rg_kbd_event_t ev = {
        .codepoint = cp,
        .ascii = fold_ascii(cp),
        .scancode = (uint16_t)(code | (ext ? 0x0100 : 0)),
        .modifiers = s_modifiers,
        .pressed = pressed,
    };

    uint8_t next = (uint8_t)((s_evt_head + 1) & (PS2_EVT_QUEUE_SIZE - 1));
    if (next == s_evt_tail)
        s_evt_tail = (uint8_t)((s_evt_tail + 1) & (PS2_EVT_QUEUE_SIZE - 1));
    s_evt_queue[s_evt_head] = ev;
    s_evt_head = next;
}

void ps2_fabgl_init(void)
{
    if (s_initialized)
        return;

    s_kbd.clk_gpio = RG_GPIO_PS2_KBD_CLK;
    s_kbd.dat_gpio = RG_GPIO_PS2_KBD_DAT;
    s_mouse.clk_gpio = RG_GPIO_PS2_MOUSE_CLK;
    s_mouse.dat_gpio = RG_GPIO_PS2_MOUSE_DAT;

    esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    RG_ASSERT(err == ESP_OK || err == ESP_ERR_INVALID_STATE, "gpio_install_isr_service failed");

    init_port_gpio(&s_kbd);
    init_port_gpio(&s_mouse);

    rg_task_delay(40);

    // Enable keyboard scanning (passive RX still works if keyboard didn't ACK)
    ps2_flush(&s_kbd);
    bool kbd_ack = ps2_cmd_expect(&s_kbd, 0xF4, 0xFA, 150);
    ps2_flush(&s_kbd);

    // Reset mouse & negotiate IntelliMouse 4-byte wheel mode
    bool mouse_bat = false;
    uint8_t mouse_id = 0;
    s_mouse_has_wheel = false;

    for (int attempt = 0; attempt < 2; ++attempt)
    {
        ps2_flush(&s_mouse);
        if (ps2_send_byte(&s_mouse, 0xFF))
        {
            uint8_t b1 = 0, b2 = 0, b3 = 0;
            bool g1 = ps2_wait_byte(&s_mouse, &b1, 250);
            bool g2 = ps2_wait_byte(&s_mouse, &b2, 600);
            bool g3 = ps2_wait_byte(&s_mouse, &b3, 250);
            if ((g1 && b1 == 0xAA) || (g2 && b2 == 0xAA))
            {
                mouse_bat = true;
                mouse_id = g3 ? b3 : 0x00;
                break;
            }
        }
        rg_task_delay(60);
    }

    if (ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 100) && ps2_cmd_expect(&s_mouse, 200, 0xFA, 100) &&
        ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 100) && ps2_cmd_expect(&s_mouse, 100, 0xFA, 100) &&
        ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 100) && ps2_cmd_expect(&s_mouse, 80, 0xFA, 100))
    {
        if (ps2_cmd_expect(&s_mouse, 0xF2, 0xFA, 100) && ps2_wait_byte(&s_mouse, &mouse_id, 100))
            s_mouse_has_wheel = (mouse_id == 0x03 || mouse_id == 0x04);
    }

    // 60 Hz sample rate matches VGA frame rate and leaves a ~13.5 ms inter-packet gap
    if (ps2_cmd_expect(&s_mouse, 0xF3, 0xFA, 100))
        ps2_cmd_expect(&s_mouse, 60, 0xFA, 100);

    bool mouse_stream = ps2_cmd_expect(&s_mouse, 0xF4, 0xFA, 150);
    ps2_flush(&s_mouse);

    s_mouse_id = mouse_id;
    s_m_idx = 0;
    s_m_need_gap = false;
    s_m_have_ts = false;
    s_m_last_byte_us = 0;
    s_m_dropped_pkts = 0;
    s_mouse_state.connected = mouse_bat || mouse_stream;
    s_mouse_state.has_wheel = s_mouse_has_wheel;
    s_initialized = true;

    RG_LOGI("PS/2 initialized: kbd(ACK=%d), mouse(BAT=%d, ID=0x%02X, wheel=%s, stream=%d)",
            kbd_ack, mouse_bat, mouse_id, s_mouse_has_wheel ? "4B" : "3B", mouse_stream);
}

void ps2_fabgl_deinit(void)
{
    if (!s_initialized)
        return;
    gpio_isr_handler_remove(s_kbd.clk_gpio);
    gpio_isr_handler_remove(s_mouse.clk_gpio);
    s_initialized = false;
}

uint32_t ps2_fabgl_poll(void)
{
    if (!s_initialized)
        return 0;

    uint8_t b;
    while (ps2_pop_byte(&s_kbd, &b))
    {
        if (s_kbd_skip > 0)
        {
            s_kbd_skip--;
            continue;
        }
        if (b == 0xE1)
        {
            s_kbd_skip = 7; // Pause/Break 8-byte sequence
            continue;
        }
        if (b == 0xE0)
        {
            s_kbd_ext = true;
            continue;
        }
        if (b == 0xF0)
        {
            s_kbd_break = true;
            continue;
        }
        if (b == 0xAA || b == 0xFA || b == 0x00)
            continue;

        bool pressed = !s_kbd_break;
        bool ext = s_kbd_ext;
        s_kbd_break = false;
        s_kbd_ext = false;

        taskENTER_CRITICAL(&s_lock);
        bool was_held = is_scancode_held(b, ext);
        set_scancode_held(b, ext, pressed);

        // Update modifier flags
        uint8_t mods = 0;
        if (is_scancode_held(0x12, false) || is_scancode_held(0x59, false)) mods |= RG_KBD_MOD_SHIFT;
        if (is_scancode_held(0x14, false) || is_scancode_held(0x14, true))  mods |= RG_KBD_MOD_CTRL;
        if (is_scancode_held(0x11, false))                                  mods |= RG_KBD_MOD_ALT;
        if (is_scancode_held(0x11, true))                                   mods |= RG_KBD_MOD_ALTGR;
        if (s_modifiers & RG_KBD_MOD_CAPS)                                  mods |= RG_KBD_MOD_CAPS;
        if (!ext && b == 0x58 && pressed && !was_held)
            mods ^= RG_KBD_MOD_CAPS;
        s_modifiers = mods;

        s_gamepad_mask = recompute_gamepad_mask();

        // In-game hotkeys (Tab = Turbo, F5 = QuickSave, F9 = QuickLoad)
        if (is_scancode_held(0x0D, false))
            s_hotkeys_held |= RG_HOTKEY_TURBO;
        else
            s_hotkeys_held &= ~RG_HOTKEY_TURBO;

        if (!ext && pressed && !was_held)
        {
            if (b == 0x05) s_hotkeys_latched |= RG_HOTKEY_ABOUT;     // F1 -> About
            if (b == 0x0C) s_hotkeys_latched |= RG_HOTKEY_THEME;     // F4 -> Cycle Theme
            if (b == 0x03) s_hotkeys_latched |= RG_HOTKEY_QUICKSAVE; // F5 -> Quick Save (in-game)
            if (b == 0x83) s_hotkeys_latched |= RG_HOTKEY_BT_MENU;   // F7 -> BT & 2P Gamepads
            if (b == 0x0A) s_hotkeys_latched |= RG_HOTKEY_WIFI_MENU; // F8 -> Wi-Fi Settings
            if (b == 0x01) s_hotkeys_latched |= RG_HOTKEY_QUICKLOAD; // F9 -> Quick Load (in-game)
        }

        push_key_event(b, ext, pressed);
        taskEXIT_CRITICAL(&s_lock);
    }

    int64_t now_us = esp_timer_get_time();
    if (s_m_have_ts && (uint32_t)((uint32_t)now_us - s_m_last_byte_us) > PS2_MOUSE_GAP_US)
    {
        s_m_idx = 0;
        s_m_need_gap = false;
    }

    uint8_t pkt_len = s_mouse_has_wheel ? 4 : 3;
    ps2_rx_item_t item;
    while (ps2_pop_item(&s_mouse, &item))
    {
        uint32_t gap_us = s_m_have_ts ? (uint32_t)(item.ts_us - s_m_last_byte_us) : 100000U;
        s_m_last_byte_us = item.ts_us;
        s_m_have_ts = true;

        if (gap_us > PS2_MOUSE_GAP_US)
        {
            s_m_idx = 0;
            s_m_need_gap = false;
        }

        if (item.err_before)
        {
            s_m_idx = 0;
            s_m_need_gap = true;
            s_m_dropped_pkts++;
            continue;
        }

        if (s_m_need_gap)
            continue;

        if (s_m_idx == 0)
        {
            // Bit 3 must be 1 (always-1 flag) and bits 7..6 (Y/X overflow) must be 0
            if ((item.byte & 0x08) == 0 || (item.byte & 0xC0) != 0)
            {
                s_m_need_gap = true;
                s_m_dropped_pkts++;
                continue;
            }
        }

        s_m_pkt[s_m_idx++] = item.byte;

        if (s_m_idx >= pkt_len)
        {
            s_m_idx = 0;

            if (pkt_len == 4)
            {
                int8_t z_signed = (int8_t)s_m_pkt[3];
                bool valid_z = (s_mouse_id == 0x03) ? (z_signed >= -8 && z_signed <= 7)
                                                    : ((s_m_pkt[3] & 0xC0) == 0);
                if (!valid_z)
                {
                    s_m_need_gap = true;
                    s_m_dropped_pkts++;
                    continue;
                }
            }

            uint8_t flags = s_m_pkt[0];
            int dx = (int)s_m_pkt[1] - ((flags & 0x10) ? 256 : 0);
            int dy = (int)s_m_pkt[2] - ((flags & 0x20) ? 256 : 0);
            if (dx < -120 || dx > 120 || dy < -120 || dy > 120)
            {
                s_m_need_gap = true;
                s_m_dropped_pkts++;
                continue;
            }

            int dz = 0;
            if (pkt_len == 4)
            {
                int8_t z4 = (int8_t)(s_m_pkt[3] & 0x0F);
                if (z4 & 0x08)
                    z4 |= (int8_t)0xF0;
                dz = -z4;
            }

            taskENTER_CRITICAL(&s_lock);
            uint8_t new_btns = flags & 0x07;
            s_mouse_state.connected = true;
            s_mouse_state.clicked |= (uint8_t)(new_btns & ~s_mouse_state.buttons);
            s_mouse_state.buttons = new_btns;
            s_mouse_state.dx += dx;
            s_mouse_state.dy -= dy;
            s_mouse_state.wheel_delta += dz;
            s_mouse_sub_x += dx;
            s_mouse_sub_y -= dy;
            int mx_step = s_mouse_sub_x / 2;
            int my_step = s_mouse_sub_y / 2;
            s_mouse_sub_x -= mx_step * 2;
            s_mouse_sub_y -= my_step * 2;
            s_mouse_state.x += mx_step;
            s_mouse_state.y += my_step;
            if (s_mouse_state.x < 0) s_mouse_state.x = 0;
            if (s_mouse_state.x >= RG_SCREEN_WIDTH) s_mouse_state.x = RG_SCREEN_WIDTH - 1;
            if (s_mouse_state.y < 0) s_mouse_state.y = 0;
            if (s_mouse_state.y >= RG_SCREEN_HEIGHT) s_mouse_state.y = RG_SCREEN_HEIGHT - 1;
            taskEXIT_CRITICAL(&s_lock);
        }
    }

    uint32_t m_errs = s_mouse.rx_errors;
    if ((m_errs != s_m_last_logged_errs || s_m_dropped_pkts != s_m_last_logged_drops) &&
        (now_us - s_m_last_err_log_us) >= 3000000)
    {
        RG_LOGW("PS/2 mouse resync: rx_errs=%lu, dropped_pkts=%lu, ovf=%lu\n",
                (unsigned long)m_errs, (unsigned long)s_m_dropped_pkts,
                (unsigned long)s_mouse.ring_overflows);
        s_m_last_logged_errs = m_errs;
        s_m_last_logged_drops = s_m_dropped_pkts;
        s_m_last_err_log_us = now_us;
    }

    if (s_mouse_state.connected)
    {
        int mx, my;
        taskENTER_CRITICAL(&s_lock);
        mx = s_mouse_state.x;
        my = s_mouse_state.y;
        taskEXIT_CRITICAL(&s_lock);
        rg_vga_move_cursor_if_visible(mx, my);
    }

    return s_gamepad_mask;
}

void ps2_fabgl_set_layout(rg_kbd_layout_t layout)
{
    taskENTER_CRITICAL(&s_lock);
    s_layout = (layout == RG_KBD_LAYOUT_US) ? RG_KBD_LAYOUT_US : RG_KBD_LAYOUT_TR_Q;
    taskEXIT_CRITICAL(&s_lock);
}

rg_kbd_layout_t ps2_fabgl_get_layout(void)
{
    return s_layout;
}

bool ps2_fabgl_pop_key_event(rg_kbd_event_t *out)
{
    bool got = false;
    taskENTER_CRITICAL(&s_lock);
    if (s_evt_tail != s_evt_head)
    {
        if (out)
            *out = s_evt_queue[s_evt_tail];
        s_evt_tail = (uint8_t)((s_evt_tail + 1) & (PS2_EVT_QUEUE_SIZE - 1));
        got = true;
    }
    taskEXIT_CRITICAL(&s_lock);
    return got;
}

bool ps2_fabgl_get_mouse(rg_mouse_t *out, bool reset_deltas)
{
    taskENTER_CRITICAL(&s_lock);
    if (out)
        *out = s_mouse_state;
    if (reset_deltas)
    {
        s_mouse_state.dx = 0;
        s_mouse_state.dy = 0;
        s_mouse_state.wheel_delta = 0;
        s_mouse_state.clicked = 0;
    }
    bool connected = s_mouse_state.connected;
    taskEXIT_CRITICAL(&s_lock);
    return connected;
}

uint32_t ps2_fabgl_get_hotkeys(void)
{
    return s_hotkeys_held | s_hotkeys_latched;
}

bool ps2_fabgl_consume_hotkey(rg_hotkey_t mask)
{
    bool hit = false;
    taskENTER_CRITICAL(&s_lock);
    if (s_hotkeys_latched & mask)
    {
        s_hotkeys_latched &= ~mask;
        hit = true;
    }
    taskEXIT_CRITICAL(&s_lock);
    return hit;
}

#endif // RG_INPUT_PS2_ENABLE
