#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Modern Retro-Gamer In-Game OSD overlay (triggered by ESC / F1 in emulators).
 * Supports PS/2 keyboard navigation and mouse interaction with 4 save slots & previews.
 */
void rg_osd_fabgl_game_menu(void);

/**
 * Modern 4-slot Save State picker modal with thumbnail previews (used by Launcher & OSD).
 * Returns slot index 0..3, or -1 if cancelled.
 */
int rg_osd_fabgl_slot_picker(const char *title, const char *rom_path);

#ifdef __cplusplus
}
#endif
