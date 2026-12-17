#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    bool initialized;
    bool ack_ok;
    uint32_t rx_bytes;
    uint32_t rx_errors;
} ps2_kbd_status_t;

typedef struct {
    bool initialized;
    bool bat_ok;
    bool stream_ok;
    bool has_wheel;
    uint8_t device_id;
    uint32_t rx_packets;
    uint32_t rx_errors;
} ps2_mouse_status_t;

typedef struct {
    uint8_t raw[3];
    uint8_t raw_len;
    bool pressed;
    bool extended;
    const char *name;
    char ascii;
} ps2_key_event_t;

typedef struct {
    int x;
    int y;
    int z;
    bool left;
    bool right;
    bool middle;
    bool moved;
    bool btn_changed;
} ps2_mouse_state_t;

esp_err_t ps2_init(int screen_w, int screen_h);
ps2_kbd_status_t ps2_get_kbd_status(void);
ps2_mouse_status_t ps2_get_mouse_status(void);

bool ps2_poll_key(ps2_key_event_t *out);
bool ps2_poll_mouse(ps2_mouse_state_t *out);
