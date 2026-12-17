#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#define VGA_WIDTH   320
#define VGA_HEIGHT  240

// RGB222 color helper: r, g, b in 0..3
#define RGB222(r, g, b) ((uint8_t)(((r) & 3) | (((g) & 3) << 2) | (((b) & 3) << 4)))

esp_err_t vga_init(void);
void vga_clear(uint8_t color);
void vga_set_pixel(int x, int y, uint8_t color);
void vga_fill_rect(int x, int y, int w, int h, uint8_t color);
void vga_draw_rect(int x, int y, int w, int h, uint8_t color);
void vga_draw_char(int x, int y, char c, uint8_t fg, uint8_t bg, bool transparent_bg);
void vga_draw_text(int x, int y, const char *str, uint8_t fg, uint8_t bg, bool transparent_bg);

// Tear-free software cursor with background save/restore
void vga_cursor_set_visible(bool visible);
void vga_cursor_move(int x, int y);
