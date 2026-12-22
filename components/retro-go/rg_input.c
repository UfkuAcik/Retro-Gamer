#include "rg_system.h"
#include "rg_input.h"
#if RG_INPUT_PS2_ENABLE
#include "drivers/input/ps2_fabgl.h"
#endif
#if RG_INPUT_BT_GAMEPAD_ENABLE
#include "drivers/input/bt_gamepad_fabgl.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef ESP_PLATFORM
#include <driver/gpio.h>
#include <driver/adc.h>
// This is a lazy way to silence deprecation notices on some esp-idf versions...
// This hardcoded value is the first thing to check if something stops working!
#define ADC_ATTEN_DB_11 3
#else
#include <SDL2/SDL.h>
#endif

#if RG_BATTERY_DRIVER == 1
#include <esp_adc_cal.h>
static esp_adc_cal_characteristics_t adc_chars;
#endif

#ifdef RG_GAMEPAD_ADC_MAP
static rg_keymap_adc_t keymap_adc[] = RG_GAMEPAD_ADC_MAP;
#endif
#ifdef RG_GAMEPAD_GPIO_MAP
static rg_keymap_gpio_t keymap_gpio[] = RG_GAMEPAD_GPIO_MAP;
#endif
#ifdef RG_GAMEPAD_I2C_MAP
static rg_keymap_i2c_t keymap_i2c[] = RG_GAMEPAD_I2C_MAP;
#endif
#ifdef RG_GAMEPAD_KBD_MAP
static rg_keymap_kbd_t keymap_kbd[] = RG_GAMEPAD_KBD_MAP;
#endif
#ifdef RG_GAMEPAD_SERIAL_MAP
static rg_keymap_serial_t keymap_serial[] = RG_GAMEPAD_SERIAL_MAP;
#endif
#ifdef RG_GAMEPAD_VIRT_MAP
static rg_keymap_virt_t keymap_virt[] = RG_GAMEPAD_VIRT_MAP;
#endif
static bool input_task_running = false;
static volatile uint32_t gamepad_state = -1; // _Atomic
static volatile uint32_t gamepad_state_p1 = 0;
static volatile uint32_t gamepad_state_p2 = 0;
static rg_mp_mode_t mp_mode = RG_MP_MODE_AUTO;
static uint32_t gamepad_mapped = 0;
static rg_battery_t battery_state = {0};

#define SETTING_MP_MODE "MpMode"

#define UPDATE_GLOBAL_MAP(keymap)                 \
    for (size_t i = 0; i < RG_COUNT(keymap); ++i) \
        gamepad_mapped |= keymap[i].key;          \

#ifdef ESP_PLATFORM
static inline int adc_get_raw(adc_unit_t unit, adc_channel_t channel)
{
    if (unit == ADC_UNIT_1)
    {
        return adc1_get_raw(channel);
    }
    else if (unit == ADC_UNIT_2)
    {
        int adc_raw_value = -1;
        if (adc2_get_raw(channel, ADC_WIDTH_MAX - 1, &adc_raw_value) != ESP_OK)
            RG_LOGE("ADC2 reading failed, this can happen while wifi is active.");
        return adc_raw_value;
    }
    RG_LOGE("Invalid ADC unit %d", (int)unit);
    return -1;
}
#endif

bool rg_input_read_battery_raw(rg_battery_t *out)
{
    uint32_t raw_value = 0;
    bool present = true;
    bool charging = false;
    (void)raw_value;

#if RG_BATTERY_DRIVER == 1 /* ADC */
    for (int i = 0; i < 4; ++i)
    {
        int value = adc_get_raw(RG_BATTERY_ADC_UNIT, RG_BATTERY_ADC_CHANNEL);
        if (value < 0)
            return false;
        raw_value += esp_adc_cal_raw_to_voltage(value, &adc_chars);
    }
    raw_value /= 4;
#elif RG_BATTERY_DRIVER == 2 /* I2C */
    uint8_t data[5];
    if (!rg_i2c_read(0x20, -1, &data, 5))
        return false;
    raw_value = data[4];
    charging = data[4] == 255;
#else
    return false;
#endif

    if (!out)
        return true;

    *out = (rg_battery_t){
        .level = RG_MAX(0.f, RG_MIN(100.f, RG_BATTERY_CALC_PERCENT(raw_value))),
        .volts = RG_BATTERY_CALC_VOLTAGE(raw_value),
        .present = present,
        .charging = charging,
    };
    return true;
}

static inline uint32_t apply_virt_map(uint32_t state)
{
#if defined(RG_GAMEPAD_VIRT_MAP)
    for (size_t i = 0; i < RG_COUNT(keymap_virt); ++i)
    {
        if (state == keymap_virt[i].src)
            return keymap_virt[i].key;
    }
#endif
    return state;
}

static bool read_gamepad_players_raw(uint32_t *out_combined, uint32_t *out_p1, uint32_t *out_p2)
{
    uint32_t base = 0;

#if defined(RG_GAMEPAD_ADC_MAP)
    static int old_adc_values[RG_COUNT(keymap_adc)];
    for (size_t i = 0; i < RG_COUNT(keymap_adc); ++i)
    {
        const rg_keymap_adc_t *mapping = &keymap_adc[i];
        int value = adc_get_raw(mapping->unit, mapping->channel);
        if (value >= mapping->min && value <= mapping->max)
        {
            if (abs(old_adc_values[i] - value) < RG_GAMEPAD_ADC_FILTER_WINDOW)
                base |= mapping->key;
            old_adc_values[i] = value;
        }
    }
#endif

#if defined(RG_GAMEPAD_GPIO_MAP)
    for (size_t i = 0; i < RG_COUNT(keymap_gpio); ++i)
    {
        const rg_keymap_gpio_t *mapping = &keymap_gpio[i];
        if (gpio_get_level(mapping->num) == mapping->level)
            base |= mapping->key;
    }
#endif

#if defined(RG_GAMEPAD_I2C_MAP)
    uint32_t buttons = 0;
#if defined(RG_I2C_GPIO_DRIVER)
    int data0 = rg_i2c_gpio_read_port(0), data1 = rg_i2c_gpio_read_port(1);
    if (data0 > -1) // && data1 > -1)
    {
        buttons = (data1 << 8) | (data0);
#elif defined(RG_TARGET_T_DECK_PLUS)
    uint8_t data[5];
    if (rg_i2c_read(T_DECK_KBD_ADDRESS, -1, &data, 5))
    {
        buttons = ((data[0] << 25) | (data[1] << 18) | (data[2] << 11) | ((data[3] & 0xF8) << 4) | (data[4]));
#else
    uint8_t data[5];
    if (rg_i2c_read(RG_I2C_GPIO_ADDR, -1, &data, 5))
    {
        buttons = (data[2] << 8) | (data[1]);
#endif
        for (size_t i = 0; i < RG_COUNT(keymap_i2c); ++i)
        {
            const rg_keymap_i2c_t *mapping = &keymap_i2c[i];
            if (((buttons >> mapping->num) & 1) == mapping->level)
                base |= mapping->key;
        }
    }
#endif

#if defined(RG_GAMEPAD_KBD_MAP)
#ifdef RG_TARGET_SDL2
    int numkeys = 0;
    const uint8_t *keys = SDL_GetKeyboardState(&numkeys);
    for (size_t i = 0; i < RG_COUNT(keymap_kbd); ++i)
    {
        const rg_keymap_kbd_t *mapping = &keymap_kbd[i];
        if (mapping->src < 0 || mapping->src >= numkeys)
            continue;
        if (keys[mapping->src])
            base |= mapping->key;
    }
#else
#warning "not implemented"
#endif
#endif

#if defined(RG_GAMEPAD_SERIAL_MAP)
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 0);
    rg_usleep(5);
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 1);
    rg_usleep(1);
    uint32_t buttons = 0;
    for (int i = 0; i < 16; i++)
    {
        buttons |= gpio_get_level(RG_GPIO_GAMEPAD_DATA) << (15 - i);
        gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 0);
        rg_usleep(1);
        gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 1);
        rg_usleep(1);
    }
    for (size_t i = 0; i < RG_COUNT(keymap_serial); ++i)
    {
        const rg_keymap_serial_t *mapping = &keymap_serial[i];
        if (((buttons >> mapping->num) & 1) == mapping->level)
            base |= mapping->key;
    }
#endif

    uint32_t kbd = 0;
#if RG_INPUT_PS2_ENABLE
    kbd = ps2_fabgl_poll();
#endif

    uint32_t bt0 = 0, bt1 = 0;
    bool bt0_conn = false, bt1_conn = false;
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt0 = bt_gamepad_fabgl_poll_slot(0, &bt0_conn);
    bt1 = bt_gamepad_fabgl_poll_slot(1, &bt1_conn);
#endif

    int bt_count = (bt0_conn ? 1 : 0) + (bt1_conn ? 1 : 0);
    uint32_t bt_primary = bt0_conn ? bt0 : (bt1_conn ? bt1 : 0);
    uint32_t bt_secondary = (bt0_conn && bt1_conn) ? bt1 : 0;
    uint32_t p1 = 0;
    uint32_t p2 = 0;

    switch (mp_mode)
    {
        case RG_MP_MODE_AUTO:
            if (bt_count == 0)
            {
                p1 = base | kbd;
                p2 = 0;
            }
            else
            {
                // Whenever any BT gamepad is connected, BT is always Player 1;
                // Player 2 combines the 2nd BT gamepad (if any) and PS/2 keyboard.
                p1 = base | bt_primary;
                p2 = bt_secondary | kbd;
            }
            break;
        case RG_MP_MODE_SWAP:
            if (bt_count == 0)
            {
                p1 = base | kbd;
                p2 = 0;
            }
            else if (bt_count == 1)
            {
                p1 = base | bt_primary;
                p2 = kbd;
            }
            else
            {
                p1 = base | bt1;
                p2 = bt0 | kbd;
            }
            break;
        case RG_MP_MODE_SOLO:
        default:
            p1 = base | bt_primary | kbd;
            p2 = bt_secondary;
            break;
    }

    uint32_t combined = apply_virt_map(base | kbd | bt0 | bt1);
    p1 = apply_virt_map(p1);
    p2 = apply_virt_map(p2);

    if (out_combined)
        *out_combined = combined;
    if (out_p1)
        *out_p1 = p1;
    if (out_p2)
        *out_p2 = p2;
    return true;
}

bool rg_input_read_gamepad_raw(uint32_t *out)
{
    return read_gamepad_players_raw(out, NULL, NULL);
}

static inline uint32_t debounce_keys(uint8_t hist[RG_KEY_COUNT], uint32_t raw, uint32_t cur)
{
    const uint32_t press_mask = (1U << RG_GAMEPAD_DEBOUNCE_PRESS) - 1;
    const uint32_t release_mask = (1U << RG_GAMEPAD_DEBOUNCE_RELEASE) - 1;

    for (int i = 0; i < RG_KEY_COUNT; ++i)
    {
        uint32_t val = ((uint32_t)hist[i] << 1) | ((raw >> i) & 1U);
        hist[i] = (uint8_t)(val & 0xFF);

        if ((val & press_mask) == press_mask)
            cur |= (1U << i);
        else if ((val & release_mask) == 0)
            cur &= ~(1U << i);
    }
    return cur;
}

static void input_task(void *arg)
{
    uint8_t debounce[3][RG_KEY_COUNT];
    uint32_t local_gamepad_state = 0;
    uint32_t local_p1 = 0;
    uint32_t local_p2 = 0;
    uint32_t state = 0, raw_p1 = 0, raw_p2 = 0;
    int64_t next_battery_update = 0;

    // Start the combined mask with debounce history full to detect a button held during boot,
    // while keeping per-player masks clean at startup.
    memset(debounce[0], 0xFF, sizeof(debounce[0]));
    memset(debounce[1], 0x00, sizeof(debounce[1]));
    memset(debounce[2], 0x00, sizeof(debounce[2]));
    input_task_running = true;

    while (input_task_running)
    {
        if (read_gamepad_players_raw(&state, &raw_p1, &raw_p2))
        {
            local_gamepad_state = debounce_keys(debounce[0], state, local_gamepad_state);
            local_p1 = debounce_keys(debounce[1], raw_p1, local_p1);
            local_p2 = debounce_keys(debounce[2], raw_p2, local_p2);
            gamepad_state_p1 = local_p1;
            gamepad_state_p2 = local_p2;
            gamepad_state = local_gamepad_state;
        }

        if (rg_system_timer() >= next_battery_update)
        {
            rg_battery_t temp = {0};
            if (rg_input_read_battery_raw(&temp))
            {
                if (fabsf(battery_state.level - temp.level) < RG_BATTERY_UPDATE_THRESHOLD)
                    temp.level = battery_state.level;
                if (fabsf(battery_state.volts - temp.volts) < RG_BATTERY_UPDATE_THRESHOLD_VOLT)
                    temp.volts = battery_state.volts;
            }
            battery_state = temp;
            next_battery_update = rg_system_timer() + 2 * 1000000; // update every 2 seconds
        }

        rg_task_delay(10);
    }

    input_task_running = false;
    gamepad_state_p1 = 0;
    gamepad_state_p2 = 0;
    gamepad_state = -1;
}

void rg_input_init(void)
{
    RG_ASSERT(!input_task_running, "Input already initialized!");

#if defined(RG_GAMEPAD_ADC_MAP)
    RG_LOGI("Initializing ADC gamepad driver...");
    adc1_config_width(ADC_WIDTH_MAX - 1);
    for (size_t i = 0; i < RG_COUNT(keymap_adc); ++i)
    {
        const rg_keymap_adc_t *mapping = &keymap_adc[i];
        if (mapping->unit == ADC_UNIT_1)
            adc1_config_channel_atten(mapping->channel, mapping->atten);
        else if (mapping->unit == ADC_UNIT_2)
            adc2_config_channel_atten(mapping->channel, mapping->atten);
        else
            RG_LOGE("Invalid ADC unit %d!", (int)mapping->unit);
    }
    UPDATE_GLOBAL_MAP(keymap_adc);
#endif

#if defined(RG_GAMEPAD_GPIO_MAP)
    RG_LOGI("Initializing GPIO gamepad driver...");
    for (size_t i = 0; i < RG_COUNT(keymap_gpio); ++i)
    {
        const rg_keymap_gpio_t *mapping = &keymap_gpio[i];
        gpio_set_direction(mapping->num, GPIO_MODE_INPUT);
        if (mapping->pullup && mapping->pulldown)
            gpio_set_pull_mode(mapping->num, GPIO_PULLUP_PULLDOWN);
        else if (mapping->pullup || mapping->pulldown)
            gpio_set_pull_mode(mapping->num, mapping->pullup ? GPIO_PULLUP_ONLY : GPIO_PULLDOWN_ONLY);
        else
            gpio_set_pull_mode(mapping->num, GPIO_FLOATING);
    }
    UPDATE_GLOBAL_MAP(keymap_gpio);
#endif

#if defined(RG_GAMEPAD_I2C_MAP)
    RG_LOGI("Initializing I2C gamepad driver...");
    rg_i2c_init();
#if defined(RG_I2C_GPIO_DRIVER)
    for (size_t i = 0; i < RG_COUNT(keymap_i2c); ++i)
    {
        const rg_keymap_i2c_t *mapping = &keymap_i2c[i];
        if (mapping->pullup)
            rg_i2c_gpio_set_direction(mapping->num, RG_GPIO_INPUT_PULLUP);
        else
            rg_i2c_gpio_set_direction(mapping->num, RG_GPIO_INPUT);
    }
#elif defined(RG_TARGET_T_DECK_PLUS)
    rg_i2c_write_byte(T_DECK_KBD_ADDRESS, -1, T_DECK_KBD_MODE_RAW_CMD);
#endif
    UPDATE_GLOBAL_MAP(keymap_i2c);
#endif

#if defined(RG_GAMEPAD_KBD_MAP)
    RG_LOGI("Initializing KBD gamepad driver...");
    UPDATE_GLOBAL_MAP(keymap_kbd);
#endif

#if defined(RG_GAMEPAD_SERIAL_MAP)
    RG_LOGI("Initializing SERIAL gamepad driver...");
    gpio_set_direction(RG_GPIO_GAMEPAD_CLOCK, GPIO_MODE_OUTPUT);
    gpio_set_direction(RG_GPIO_GAMEPAD_LATCH, GPIO_MODE_OUTPUT);
    gpio_set_direction(RG_GPIO_GAMEPAD_DATA, GPIO_MODE_INPUT);
    gpio_set_level(RG_GPIO_GAMEPAD_LATCH, 0);
    gpio_set_level(RG_GPIO_GAMEPAD_CLOCK, 1);
    UPDATE_GLOBAL_MAP(keymap_serial);
#endif

#if RG_INPUT_PS2_ENABLE
    RG_LOGI("Initializing PS/2 keyboard & mouse driver...");
    ps2_fabgl_init();
#endif
#if RG_INPUT_PS2_ENABLE || RG_INPUT_BT_GAMEPAD_ENABLE
    gamepad_mapped |= RG_KEY_UP | RG_KEY_DOWN | RG_KEY_LEFT | RG_KEY_RIGHT |
                      RG_KEY_A | RG_KEY_B | RG_KEY_X | RG_KEY_Y |
                      RG_KEY_L | RG_KEY_R | RG_KEY_START | RG_KEY_SELECT |
                      RG_KEY_MENU | RG_KEY_OPTION;
#endif


#if RG_BATTERY_DRIVER == 1 /* ADC */
    RG_LOGI("Initializing ADC battery driver...");
    if (RG_BATTERY_ADC_UNIT == ADC_UNIT_1)
    {
        adc1_config_width(ADC_WIDTH_MAX - 1); // there is no adc2_config_width
        adc1_config_channel_atten(RG_BATTERY_ADC_CHANNEL, ADC_ATTEN_DB_11);
        esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_MAX - 1, 1100, &adc_chars);
    }
    else if (RG_BATTERY_ADC_UNIT == ADC_UNIT_2)
    {
        adc2_config_channel_atten(RG_BATTERY_ADC_CHANNEL, ADC_ATTEN_DB_11);
        esp_adc_cal_characterize(ADC_UNIT_2, ADC_ATTEN_DB_11, ADC_WIDTH_MAX - 1, 1100, &adc_chars);
    }
    else
    {
        RG_LOGE("Only ADC1 and ADC2 are supported for ADC battery driver!");
    }
#endif

    int stored_mp = (int)rg_settings_get_number(NS_GLOBAL, SETTING_MP_MODE, RG_MP_MODE_AUTO);
    if (stored_mp < 0 || stored_mp >= RG_MP_MODE_COUNT)
        stored_mp = RG_MP_MODE_AUTO;
    mp_mode = (rg_mp_mode_t)stored_mp;

    // The first read returns bogus data in some drivers, waste it.
    rg_input_read_gamepad_raw(NULL);

    // Start background polling
    rg_task_create("rg_input", &input_task, NULL, 3 * 1024, RG_TASK_PRIORITY_6, 1);
    while (gamepad_state == -1)
        rg_task_yield();
    RG_LOGI("Input ready. state=" PRINTF_BINARY_16 "\n", PRINTF_BINVAL_16(gamepad_state));
}

void rg_input_deinit(void)
{
    input_task_running = false;
#if RG_INPUT_PS2_ENABLE
    ps2_fabgl_deinit();
#endif
    // while (gamepad_state != -1)
    //     rg_task_yield();
    RG_LOGI("Input terminated.\n");
}

bool rg_input_key_is_present(rg_key_t mask)
{
    return (gamepad_mapped & mask) == mask;
}

uint32_t rg_input_read_gamepad(void)
{
#ifdef RG_TARGET_SDL2
    SDL_PumpEvents();
#endif
    return gamepad_state;
}

uint32_t rg_input_read_gamepad_player(int player)
{
    if (player == 0)
        return gamepad_state_p1;
    if (player == 1)
        return gamepad_state_p2;
    return 0;
}

void rg_input_set_mp_mode(rg_mp_mode_t mode)
{
    if ((int)mode < 0 || mode >= RG_MP_MODE_COUNT)
        mode = RG_MP_MODE_AUTO;
    mp_mode = mode;
    rg_settings_set_number(NS_GLOBAL, SETTING_MP_MODE, (double)mode);
}

rg_mp_mode_t rg_input_get_mp_mode(void)
{
    return mp_mode;
}

const char *rg_input_get_mp_mode_name(rg_mp_mode_t mode)
{
    switch (mode)
    {
        case RG_MP_MODE_AUTO: return "Auto (2P)";
        case RG_MP_MODE_SWAP: return "Swap BT";
        case RG_MP_MODE_SOLO: return "1P Solo";
        default:              return "Auto (2P)";
    }
}

void rg_input_format_mp_route(char *buf, size_t len)
{
    if (!buf || len == 0)
        return;

    int bt_count = 0;
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_count = bt_gamepad_fabgl_connected_count();
#endif

    const char *str = "P1:Kbd P2:Off";
    switch (mp_mode)
    {
        case RG_MP_MODE_AUTO:
            if (bt_count >= 2)      str = "P1:BT1 P2:BT2+Kbd";
            else if (bt_count == 1) str = "P1:BT1 P2:Kbd";
            else                    str = "P1:Kbd P2:Off";
            break;
        case RG_MP_MODE_SWAP:
            if (bt_count >= 2)      str = "P1:BT2 P2:BT1+Kbd";
            else if (bt_count == 1) str = "P1:BT1 P2:Kbd";
            else                    str = "P1:Kbd P2:Off";
            break;
        case RG_MP_MODE_SOLO:
        default:
            str = (bt_count >= 2) ? "P1:BT1+Kbd P2:BT2" : (bt_count == 1 ? "P1:BT1+Kbd P2:Off" : "P1:Kbd P2:Off");
            break;
    }
    snprintf(buf, len, "%s", str);
}

bool rg_input_key_is_pressed(rg_key_t mask)
{
    return (bool)(rg_input_read_gamepad() & mask);
}

bool rg_input_wait_for_key(rg_key_t mask, bool pressed, int timeout_ms)
{
    int64_t expiration = timeout_ms < 0 ? INT64_MAX : (rg_system_timer() + timeout_ms * 1000);
    while (rg_input_key_is_pressed(mask) != pressed)
    {
        if (rg_system_timer() > expiration)
            return false;
        rg_task_delay(10);
    }
    return true;
}

rg_battery_t rg_input_read_battery(void)
{
    return battery_state;
}

const char *rg_input_get_key_name(rg_key_t key)
{
    switch (key)
    {
    case RG_KEY_UP: return "Up";
    case RG_KEY_RIGHT: return "Right";
    case RG_KEY_DOWN: return "Down";
    case RG_KEY_LEFT: return "Left";
    case RG_KEY_SELECT: return "Select";
    case RG_KEY_START: return "Start";
    case RG_KEY_MENU: return "Menu";
    case RG_KEY_OPTION: return "Option";
    case RG_KEY_A: return "A";
    case RG_KEY_B: return "B";
    case RG_KEY_X: return "X";
    case RG_KEY_Y: return "Y";
    case RG_KEY_L: return "Left Shoulder";
    case RG_KEY_R: return "Right Shoulder";
    case RG_KEY_NONE: return "None";
    default: return "Unknown";
    }
}

void rg_input_set_kbd_layout(rg_kbd_layout_t layout)
{
#if RG_INPUT_PS2_ENABLE
    ps2_fabgl_set_layout(layout);
#else
    (void)layout;
#endif
}

rg_kbd_layout_t rg_input_get_kbd_layout(void)
{
#if RG_INPUT_PS2_ENABLE
    return ps2_fabgl_get_layout();
#else
    return RG_KBD_LAYOUT_US;
#endif
}

bool rg_input_pop_key_event(rg_kbd_event_t *out)
{
#if RG_INPUT_PS2_ENABLE
    return ps2_fabgl_pop_key_event(out);
#else
    (void)out;
    return false;
#endif
}

bool rg_input_get_mouse(rg_mouse_t *out, bool reset_deltas)
{
#if RG_INPUT_PS2_ENABLE
    return ps2_fabgl_get_mouse(out, reset_deltas);
#else
    if (out)
        *out = (rg_mouse_t){0};
    (void)reset_deltas;
    return false;
#endif
}

uint32_t rg_input_get_hotkeys(void)
{
    uint32_t hk = 0;
#if RG_INPUT_PS2_ENABLE
    hk |= ps2_fabgl_get_hotkeys();
#endif
#if RG_INPUT_BT_GAMEPAD_ENABLE
    hk |= bt_gamepad_fabgl_get_hotkeys();
#endif
    return hk;
}

bool rg_input_consume_hotkey(rg_hotkey_t mask)
{
    bool hit = false;
#if RG_INPUT_PS2_ENABLE
    if (ps2_fabgl_consume_hotkey(mask))
        hit = true;
#endif
#if RG_INPUT_BT_GAMEPAD_ENABLE
    if (bt_gamepad_fabgl_consume_hotkey(mask))
        hit = true;
#endif
    return hit;
}

void rg_bt_gamepad_init(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_init();
#endif
}

void rg_bt_gamepad_deinit(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_deinit();
#endif
}

uint32_t rg_input_get_bt_gamepad(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    return bt_gamepad_fabgl_poll();
#else
    return 0;
#endif
}

bool rg_bt_gamepad_get_status(rg_bt_status_t *out)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    return bt_gamepad_fabgl_get_status(out);
#else
    if (out)
        memset(out, 0, sizeof(*out));
    return false;
#endif
}

void rg_bt_gamepad_set_enabled(bool enabled)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_set_enabled(enabled);
#else
    (void)enabled;
#endif
}

void rg_bt_gamepad_set_scanning(bool scanning)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_set_scanning(scanning);
#else
    (void)scanning;
#endif
}

void rg_bt_gamepad_save_session_slots(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_save_session_slots();
#endif
}

bool rg_bt_gamepad_reload_mappings(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    return bt_gamepad_fabgl_reload_mappings();
#else
    return false;
#endif
}

void rg_bt_gamepad_forget_keys(void)
{
#if RG_INPUT_BT_GAMEPAD_ENABLE
    bt_gamepad_fabgl_forget_keys();
#endif
}
