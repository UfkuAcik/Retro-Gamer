#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "rg_input.h"

void bt_gamepad_fabgl_init(void);
void bt_gamepad_fabgl_deinit(void);
uint32_t bt_gamepad_fabgl_poll(void);
uint32_t bt_gamepad_fabgl_poll_slot(int slot, bool *connected);
int bt_gamepad_fabgl_connected_count(void);
void bt_gamepad_fabgl_save_session_slots(void);
uint32_t bt_gamepad_fabgl_get_hotkeys(void);
bool bt_gamepad_fabgl_consume_hotkey(rg_hotkey_t mask);

bool bt_gamepad_fabgl_get_status(rg_bt_status_t *out);
void bt_gamepad_fabgl_set_enabled(bool enabled);
void bt_gamepad_fabgl_set_scanning(bool scanning);
bool bt_gamepad_fabgl_reload_mappings(void);
void bt_gamepad_fabgl_forget_keys(void);
