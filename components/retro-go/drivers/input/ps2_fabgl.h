#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "rg_input.h"

void ps2_fabgl_init(void);
void ps2_fabgl_deinit(void);
uint32_t ps2_fabgl_poll(void);

void ps2_fabgl_set_layout(rg_kbd_layout_t layout);
rg_kbd_layout_t ps2_fabgl_get_layout(void);

bool ps2_fabgl_pop_key_event(rg_kbd_event_t *out);
bool ps2_fabgl_get_mouse(rg_mouse_t *out, bool reset_deltas);

uint32_t ps2_fabgl_get_hotkeys(void);
bool ps2_fabgl_consume_hotkey(rg_hotkey_t mask);
