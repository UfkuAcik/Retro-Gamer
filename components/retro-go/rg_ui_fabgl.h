#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "rg_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Exact zero-dither RGB222 levels quantized to RGB565_LE.
 * Pairs with vga_fabgl.h LUTs so UI chrome never triggers 2x2 Bayer checkerboard.
 */
#define RG_RGB222_565(r2, g2, b2) ((uint16_t)( \
    ((((r2) == 0 ? 0 : (r2) == 1 ? 10 : (r2) == 2 ? 21 : 31)) << 11) | \
    ((((g2) == 0 ? 0 : (g2) == 1 ? 21 : (g2) == 2 ? 42 : 63)) << 5)  | \
    (((b2) == 0 ? 0 : (b2) == 1 ? 10 : (b2) == 2 ? 21 : 31))))

typedef enum
{
    RG_UI_THEME_MIDNIGHT_CYAN = 0,
    RG_UI_THEME_OBSIDIAN_AMBER,
    RG_UI_THEME_CARBON_EMERALD,
    RG_UI_THEME_NORDIC_INDIGO,
    RG_UI_THEME_COUNT
} rg_ui_theme_id_t;

typedef struct
{
    const char *name;
    uint16_t bg_canvas;
    uint16_t bg_bar;
    uint16_t bg_sidebar;
    uint16_t bg_card;
    uint16_t bg_input;
    uint16_t bg_sel;
    uint16_t bg_hover;
    uint16_t border;
    uint16_t border_dim;
    uint16_t accent;
    uint16_t accent_fg;
    uint16_t text_pri;
    uint16_t text_sec;
    uint16_t text_muted;
    uint16_t star;
    uint16_t ok;
    uint16_t warn;
    uint16_t danger;
} rg_ui_theme_t;

typedef struct
{
    uint16_t *pixels;
    int width;
    int height;
} rg_ui_canvas_t;

typedef enum
{
    RG_UI_ALIGN_LEFT = 0,
    RG_UI_ALIGN_CENTER,
    RG_UI_ALIGN_RIGHT,
} rg_ui_align_t;

/** Initialize or retrieve active Retro-Gamer theme (persisted in NS_GLOBAL "UiTheme"). */
const rg_ui_theme_t *rg_ui_get_theme(void);
int rg_ui_get_theme_id(void);
void rg_ui_set_theme_id(int id);
const char *rg_ui_get_theme_name(int id);

/** Hook implemented in rg_gui.c to synchronize modal dialog colors with the active theme. */
void rg_gui_sync_fabgl_theme(void);

/** Drawing primitives on RGB565_LE pixel buffer. */
void rg_ui_fill_rect(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t color);
void rg_ui_draw_hline(rg_ui_canvas_t *c, int x, int y, int w, uint16_t color);
void rg_ui_draw_vline(rg_ui_canvas_t *c, int x, int y, int h, uint16_t color);
void rg_ui_draw_frame(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t border, uint16_t fill, bool has_fill);
void rg_ui_fill_pill(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t fill, uint16_t border, bool has_border);

/** 1bpp MSB-first row bitmap (row bytes padded or up to 16px wide via uint16_t row masks). */
void rg_ui_draw_icon16(rg_ui_canvas_t *c, int x, int y, int w, int h, const uint16_t *rows, uint16_t color);
void rg_ui_draw_icon8(rg_ui_canvas_t *c, int x, int y, int w, int h, const uint8_t *rows, uint16_t color);

/** Crisp UTF-8 5x7 UI text & 4x6 micro text with Turkish character support and ellipsis clipping. */
int rg_ui_measure_text(const char *utf8);
int rg_ui_measure_text_micro(const char *utf8);
void rg_ui_draw_text(rg_ui_canvas_t *c, int x, int y, int max_w, const char *utf8,
                     uint16_t fg, rg_ui_align_t align);
void rg_ui_draw_text_micro(rg_ui_canvas_t *c, int x, int y, int max_w, const char *utf8,
                           uint16_t fg, rg_ui_align_t align);
int rg_ui_draw_text_wrapped(rg_ui_canvas_t *c, int x, int y, int max_w, int line_h,
                            int max_lines, const char *utf8, uint16_t fg);

/** Blit an rg_image_t (RGB565_LE) scaled to fit inside (x, y, w, h) preserving aspect ratio. */
void rg_ui_blit_image_fit(rg_ui_canvas_t *c, int x, int y, int w, int h, const rg_image_t *img);

/** Fold Turkish/ASCII uppercase & diacritics to lowercase ASCII for case-insensitive search. */
int rg_ui_tr_fold_lower(int codepoint);
bool rg_ui_str_contains_folded(const char *haystack, const char *needle_folded);

#ifdef __cplusplus
}
#endif
