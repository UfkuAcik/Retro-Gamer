#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    RG_KEY_UP      = (1 << 0),
    RG_KEY_RIGHT   = (1 << 1),
    RG_KEY_DOWN    = (1 << 2),
    RG_KEY_LEFT    = (1 << 3),
    RG_KEY_SELECT  = (1 << 4),
    RG_KEY_START   = (1 << 5),
    RG_KEY_MENU    = (1 << 6),
    RG_KEY_OPTION  = (1 << 7),
    RG_KEY_A       = (1 << 8),
    RG_KEY_B       = (1 << 9),
    RG_KEY_X       = (1 << 10),
    RG_KEY_Y       = (1 << 11),
    RG_KEY_L       = (1 << 12),
    RG_KEY_R       = (1 << 13),
    RG_KEY_COUNT   = 14,
    RG_KEY_ANY     = 0xFFFF,
    RG_KEY_ALL     = 0xFFFF,
    RG_KEY_NONE    = 0,
} rg_key_t;

// #define RG_GAMEPAD_ADC_MAP {{}, ...} to use ADC driver
typedef struct
{
    rg_key_t key;
    int unit;   // adc_unit_t
    int channel;// adc_channel_t
    int atten;  // adc_atten_t
    int min, max;
} rg_keymap_adc_t;

// #define RG_GAMEPAD_GPIO_MAP {{}, ...} to use GPIO driver
typedef struct
{
    rg_key_t key;
    int num;      // gpio_num_t
    int pullup;   // Enable pullup (if supported by pin)
    int pulldown; // Enable pulldown (if supported by pin)
    int level;    // 0-1
} rg_keymap_gpio_t;

// #define RG_GAMEPAD_I2C_MAP {{}, ...} to use I2C driver
typedef struct
{
    rg_key_t key;
    int num;      // pin (or bit) number
    int pullup;   // Enable pullup (if supported by chip, currently MCP23017)
    int pulldown; // Enable pullup (if supported by chip, currently none)
    int level;    // 0-1
} rg_keymap_i2c_t;

// #define RG_GAMEPAD_KBD_MAP {{}, ...} for Keyboard driver
typedef struct
{
    rg_key_t key;
    uint32_t src;
} rg_keymap_kbd_t;

// #define RG_GAMEPAD_SERIAL_MAP {{}, ...} to use Serial (74164, SNES, etc) driver
typedef struct
{
    rg_key_t key;
    int num;    // pin (or bit) number
    int level;  // 0-1
} rg_keymap_serial_t;

// #define RG_GAMEPAD_VIRT_MAP {{}, ...} to add virtual buttons (eg start+select = menu)
typedef struct
{
    rg_key_t key;
    uint32_t src;
} rg_keymap_virt_t;

// FIXME: Create a single unified keymap...
// ...

typedef struct
{
    float level;
    float volts;
    bool present;
    bool charging;
} rg_battery_t;

void rg_input_init(void);
void rg_input_deinit(void);
bool rg_input_key_is_present(rg_key_t mask);
bool rg_input_key_is_pressed(rg_key_t mask);
bool rg_input_wait_for_key(rg_key_t mask, bool pressed, int timeout_ms);
uint32_t rg_input_read_gamepad(void);
rg_battery_t rg_input_read_battery(void);
bool rg_input_read_gamepad_raw(uint32_t *out);
bool rg_input_read_battery_raw(rg_battery_t *out);
const char *rg_input_get_key_name(rg_key_t key);

typedef enum
{
    RG_KBD_LAYOUT_TR_Q = 0,
    RG_KBD_LAYOUT_US = 1,
    RG_KBD_LAYOUT_COUNT
} rg_kbd_layout_t;

enum
{
    RG_KBD_MOD_SHIFT = (1 << 0),
    RG_KBD_MOD_CTRL  = (1 << 1),
    RG_KBD_MOD_ALT   = (1 << 2),
    RG_KBD_MOD_ALTGR = (1 << 3),
    RG_KBD_MOD_CAPS  = (1 << 4),
};

typedef struct
{
    uint32_t codepoint;
    char ascii;
    uint16_t scancode;
    uint8_t modifiers;
    bool pressed;
} rg_kbd_event_t;

enum
{
    RG_MOUSE_BTN_LEFT   = (1 << 0),
    RG_MOUSE_BTN_RIGHT  = (1 << 1),
    RG_MOUSE_BTN_MIDDLE = (1 << 2),
};

typedef struct
{
    int16_t x;
    int16_t y;
    int16_t dx;
    int16_t dy;
    int8_t wheel_delta;
    uint8_t buttons;
    bool connected;
    bool has_wheel;
} rg_mouse_t;

typedef enum
{
    RG_HOTKEY_NONE      = 0,
    RG_HOTKEY_TURBO     = (1 << 0),
    RG_HOTKEY_QUICKSAVE = (1 << 1),
    RG_HOTKEY_QUICKLOAD = (1 << 2),
} rg_hotkey_t;

void rg_input_set_kbd_layout(rg_kbd_layout_t layout);
rg_kbd_layout_t rg_input_get_kbd_layout(void);
bool rg_input_pop_key_event(rg_kbd_event_t *out);
bool rg_input_get_mouse(rg_mouse_t *out, bool reset_deltas);
uint32_t rg_input_get_hotkeys(void);
bool rg_input_consume_hotkey(rg_hotkey_t mask);
