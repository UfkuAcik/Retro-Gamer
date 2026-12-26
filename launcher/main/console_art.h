#pragma once

#include <stdint.h>
#include <rg_ui_fabgl.h>

/**
 * Draw a crisp 1:1 native pixel-art hardware showcase for the given system
 * short_name ("nes", "snes", "gb", "gbc", "gw", "sms", "gg", "md", "col",
 * "pce", "lnx", "doom", "msx", or NULL for Retro-Gamer overview) inside (x,y,w,h).
 * All colors are calibrated for RGB222 zero-dither sharpness.
 * anim_tick drives the lightweight per-dot color-shifting backdrop.
 */
void console_art_draw(rg_ui_canvas_t *c, int x, int y, int w, int h,
                      const char *sys_name, const rg_ui_theme_t *t,
                      const char *sub_badge, uint32_t anim_tick);
