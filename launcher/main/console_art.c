#include "console_art.h"

#ifdef RG_TARGET_OLIMEX_FABGL

#include <stddef.h>
#include <string.h>
#include <strings.h>

/* Strictly calibrated RGB222 colors (never trigger 2x2 Bayer dithering) */
#define C_BLK   RG_RGB222_565(0, 0, 0)
#define C_DK1   RG_RGB222_565(1, 1, 1)
#define C_GR2   RG_RGB222_565(2, 2, 2)
#define C_WHT   RG_RGB222_565(3, 3, 3)

#define C_NAVY  RG_RGB222_565(0, 0, 1)
#define C_BLUE  RG_RGB222_565(0, 0, 2)
#define C_BLU3  RG_RGB222_565(0, 1, 3)
#define C_SKY   RG_RGB222_565(1, 2, 3)
#define C_SLATE RG_RGB222_565(1, 1, 2)
#define C_COOLW RG_RGB222_565(2, 2, 3)

#define C_TEAL0 RG_RGB222_565(0, 1, 1)
#define C_TEAL1 RG_RGB222_565(0, 1, 2)
#define C_TEAL2 RG_RGB222_565(0, 2, 2)
#define C_CYAN  RG_RGB222_565(0, 3, 3)

#define C_PURP0 RG_RGB222_565(1, 0, 2)
#define C_PURP1 RG_RGB222_565(2, 1, 3)
#define C_MAG   RG_RGB222_565(2, 0, 1)
#define C_PINK  RG_RGB222_565(3, 1, 2)

#define C_RED0  RG_RGB222_565(1, 0, 0)
#define C_RED1  RG_RGB222_565(2, 0, 0)
#define C_RED2  RG_RGB222_565(3, 0, 0)
#define C_ORN   RG_RGB222_565(3, 1, 0)
#define C_GOLD  RG_RGB222_565(3, 2, 0)
#define C_GOLDH RG_RGB222_565(3, 3, 1)
#define C_BRN   RG_RGB222_565(2, 1, 0)
#define C_YEL   RG_RGB222_565(3, 3, 0)
#define C_CREAM RG_RGB222_565(3, 3, 2)
#define C_KHAKI RG_RGB222_565(2, 2, 1)

#define C_GRN0  RG_RGB222_565(0, 1, 0)
#define C_GRN1  RG_RGB222_565(0, 2, 0)
#define C_OLV0  RG_RGB222_565(1, 2, 0)
#define C_OLV1  RG_RGB222_565(2, 3, 1)
#define C_MINT  RG_RGB222_565(1, 3, 1)

typedef struct
{
    rg_ui_canvas_t *c;
    int clip_x;
    int clip_y;
    int clip_w;
    int clip_h;
} ca_ctx_t;

static inline void ca_px(const ca_ctx_t *g, int x, int y, uint16_t col)
{
    if (x < g->clip_x || y < g->clip_y ||
        x >= g->clip_x + g->clip_w || y >= g->clip_y + g->clip_h)
        return;
    if (x < 0 || y < 0 || x >= g->c->width || y >= g->c->height)
        return;
    g->c->pixels[y * g->c->width + x] = col;
}

static void ca_hline(const ca_ctx_t *g, int x, int y, int w, uint16_t col)
{
    for (int i = 0; i < w; ++i)
        ca_px(g, x + i, y, col);
}

static void ca_vline(const ca_ctx_t *g, int x, int y, int h, uint16_t col)
{
    for (int i = 0; i < h; ++i)
        ca_px(g, x, y + i, col);
}

static void ca_rect(const ca_ctx_t *g, int x, int y, int w, int h, uint16_t col)
{
    for (int py = 0; py < h; ++py)
        ca_hline(g, x, y + py, w, col);
}

static void ca_frame(const ca_ctx_t *g, int x, int y, int w, int h, uint16_t col)
{
    if (w <= 0 || h <= 0)
        return;
    ca_hline(g, x, y, w, col);
    ca_hline(g, x, y + h - 1, w, col);
    ca_vline(g, x, y, h, col);
    ca_vline(g, x + w - 1, y, h, col);
}

static void ca_bevel(const ca_ctx_t *g, int x, int y, int w, int h, uint16_t fill, uint16_t hi, uint16_t lo)
{
    ca_rect(g, x, y, w, h, fill);
    ca_hline(g, x, y, w - 1, hi);
    ca_vline(g, x, y, h - 1, hi);
    ca_hline(g, x + 1, y + h - 1, w - 1, lo);
    ca_vline(g, x + w - 1, y + 1, h - 1, lo);
}

static void ca_shadow(const ca_ctx_t *g, int cx, int y, int w)
{
    ca_hline(g, cx - w / 2 + 2, y, w - 4, C_BLK);
    ca_hline(g, cx - w / 2 + 5, y + 1, w - 10, C_BLK);
}

static void ca_dpad(const ca_ctx_t *g, int cx, int cy, uint16_t col, uint16_t hi)
{
    ca_rect(g, cx - 1, cy - 4, 3, 9, col);
    ca_rect(g, cx - 4, cy - 1, 9, 3, col);
    ca_px(g, cx, cy, hi);
}

static void ca_btn3(const ca_ctx_t *g, int cx, int cy, uint16_t col, uint16_t hi)
{
    ca_rect(g, cx - 1, cy - 1, 3, 3, col);
    ca_px(g, cx, cy - 1, hi);
}

static void ca_circle_outline(const ca_ctx_t *g, int cx, int cy, int r, uint16_t col)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y)
    {
        ca_px(g, cx + x, cy + y, col);
        ca_px(g, cx + y, cy + x, col);
        ca_px(g, cx - y, cy + x, col);
        ca_px(g, cx - x, cy + y, col);
        ca_px(g, cx - x, cy - y, col);
        ca_px(g, cx - y, cy - x, col);
        ca_px(g, cx + y, cy - x, col);
        ca_px(g, cx + x, cy - y, col);
        ++y;
        if (err < 0)
            err += 2 * y + 1;
        else
        {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
}

/* ---------------- Per-Console 1:1 Pixel-Art Portraits ---------------- */

static void art_nes(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 41, y0 = cy - 17;
    ca_shadow(g, cx, y0 + 35, 84);

    // Top-half light gray shell & cooling slats on right
    ca_rect(g, x0 + 1, y0, 80, 19, C_GR2);
    ca_hline(g, x0 + 2, y0, 78, C_WHT);
    ca_rect(g, x0 + 50, y0, 14, 19, C_DK1);
    for (int i = 0; i < 6; ++i)
        ca_hline(g, x0 + 51, y0 + 2 + i * 3, 12, C_BLK);

    // Cartridge door on left with crisp red stripe
    ca_bevel(g, x0 + 5, y0 + 4, 41, 14, C_GR2, C_WHT, C_DK1);
    ca_hline(g, x0 + 8, y0 + 14, 34, C_RED2);
    ca_hline(g, x0 + 8, y0 + 15, 22, C_RED1);
    ca_hline(g, x0 + 5, y0 + 18, 41, C_BLK);

    // Lower dark-gray console skirt
    ca_rect(g, x0 + 3, y0 + 19, 76, 15, C_DK1);
    ca_hline(g, x0 + 3, y0 + 19, 76, C_BLK);

    // Power/Reset block & glowing red LED
    ca_bevel(g, x0 + 5, y0 + 21, 41, 11, C_BLK, C_DK1, C_BLK);
    ca_px(g, x0 + 7, y0 + 28, C_RED2);
    ca_px(g, x0 + 8, y0 + 28, C_RED1);
    ca_bevel(g, x0 + 11, y0 + 23, 10, 6, C_GR2, C_WHT, C_DK1); // POWER
    ca_bevel(g, x0 + 23, y0 + 23, 10, 6, C_GR2, C_WHT, C_DK1); // RESET

    // Right controller port recess (Ports 1 & 2)
    ca_rect(g, x0 + 50, y0 + 20, 26, 12, C_BLK);
    ca_frame(g, x0 + 52, y0 + 21, 9, 10, C_GR2);
    ca_frame(g, x0 + 65, y0 + 21, 9, 10, C_GR2);
    for (int r = 0; r < 3; ++r)
    {
        ca_px(g, x0 + 54, y0 + 23 + r * 2, C_DK1);
        ca_px(g, x0 + 57, y0 + 23 + r * 2, C_DK1);
        ca_px(g, x0 + 67, y0 + 23 + r * 2, C_DK1);
        ca_px(g, x0 + 70, y0 + 23 + r * 2, C_DK1);
    }
}

static void art_snes(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 39, y0 = cy - 17;
    ca_shadow(g, cx, y0 + 36, 80);

    // Inserted gray cartridge at top
    ca_bevel(g, x0 + 21, y0 - 4, 36, 12, C_DK1, C_GR2, C_BLK);
    ca_rect(g, x0 + 25, y0 - 1, 28, 7, C_NAVY);
    ca_hline(g, x0 + 27, y0 + 1, 24, C_RED2);
    ca_hline(g, x0 + 27, y0 + 3, 18, C_GOLD);

    // Main sculpted light-gray deck
    ca_bevel(g, x0 + 1, y0 + 7, 76, 26, C_GR2, C_WHT, C_DK1);
    ca_rect(g, x0 + 3, y0 + 32, 72, 3, C_DK1);

    // Cartridge bay & center deck insert
    ca_rect(g, x0 + 14, y0 + 6, 50, 7, C_DK1);
    ca_bevel(g, x0 + 10, y0 + 13, 58, 15, C_COOLW, C_WHT, C_SLATE);

    // Purple Power/Reset toggles & Eject lever
    ca_bevel(g, x0 + 15, y0 + 16, 11, 7, C_PURP1, C_WHT, C_PURP0);
    ca_bevel(g, x0 + 29, y0 + 18, 20, 4, C_GR2, C_WHT, C_DK1); // EJECT
    ca_bevel(g, x0 + 52, y0 + 16, 11, 7, C_PURP1, C_WHT, C_PURP0);
    ca_px(g, x0 + 12, y0 + 18, C_RED2); // LED

    // 4-color tiny accents (SNES/SFC nod) + twin controller ports
    ca_px(g, x0 + 35, y0 + 15, C_RED2);
    ca_px(g, x0 + 38, y0 + 15, C_YEL);
    ca_px(g, x0 + 41, y0 + 15, C_GRN1);
    ca_px(g, x0 + 44, y0 + 15, C_BLU3);

    ca_rect(g, x0 + 15, y0 + 29, 20, 6, C_DK1);
    ca_rect(g, x0 + 17, y0 + 30, 16, 4, C_BLK);
    ca_rect(g, x0 + 43, y0 + 29, 20, 6, C_DK1);
    ca_rect(g, x0 + 45, y0 + 30, 16, 4, C_BLK);
}

static void art_gb(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 20, y0 = cy - 27;
    ca_shadow(g, cx, y0 + 54, 40);

    // DMG-01 beige/gray upright shell with bottom-right curve
    ca_bevel(g, x0, y0, 40, 53, C_GR2, C_CREAM, C_DK1);
    ca_px(g, x0 + 39, y0 + 52, C_BLK);
    ca_px(g, x0 + 38, y0 + 52, C_BLK);
    ca_px(g, x0 + 39, y0 + 51, C_BLK);

    // Top bezel groove
    ca_hline(g, x0 + 1, y0 + 3, 38, C_DK1);
    ca_vline(g, x0 + 6, y0, 3, C_DK1);
    ca_vline(g, x0 + 33, y0, 3, C_DK1);

    // Screen lens
    ca_rect(g, x0 + 4, y0 + 5, 32, 24, C_DK1);
    ca_px(g, x0 + 35, y0 + 28, C_GR2);
    ca_hline(g, x0 + 6, y0 + 7, 28, C_MAG);
    ca_hline(g, x0 + 6, y0 + 8, 28, C_BLUE);
    ca_rect(g, x0 + 6, y0 + 13, 2, 2, C_RED2); // Battery LED

    // Olive DMG LCD screen + tiny platform scene
    ca_rect(g, x0 + 10, y0 + 10, 22, 16, C_OLV1);
    ca_frame(g, x0 + 10, y0 + 10, 22, 16, C_OLV0);
    ca_hline(g, x0 + 11, y0 + 23, 20, C_GRN0);
    ca_rect(g, x0 + 14, y0 + 18, 3, 5, C_OLV0); // block
    ca_rect(g, x0 + 24, y0 + 16, 4, 7, C_GRN0); // pipe

    // D-pad & iconic magenta B/A buttons
    ca_dpad(g, x0 + 10, y0 + 37, C_BLK, C_DK1);
    ca_btn3(g, x0 + 26, y0 + 39, C_MAG, C_PINK);
    ca_btn3(g, x0 + 33, y0 + 36, C_MAG, C_PINK);

    // Select/Start tilted pills & speaker slots
    ca_hline(g, x0 + 13, y0 + 46, 5, C_DK1);
    ca_hline(g, x0 + 20, y0 + 46, 5, C_DK1);
    for (int s = 0; s < 4; ++s)
    {
        ca_px(g, x0 + 28 + s * 2, y0 + 49, C_DK1);
        ca_px(g, x0 + 29 + s * 2, y0 + 48, C_DK1);
        ca_px(g, x0 + 30 + s * 2, y0 + 47, C_DK1);
    }
}

static void art_gbc(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 19, y0 = cy - 27;
    ca_shadow(g, cx, y0 + 54, 38);

    // Berry/Teal GBC rounded upright shell (Teal!)
    ca_bevel(g, x0, y0, 38, 53, C_TEAL2, C_CYAN, C_TEAL0);
    ca_px(g, x0, y0 + 52, C_BLK);
    ca_px(g, x0 + 37, y0 + 52, C_BLK);

    // Glossy black bezel + power LED
    ca_rect(g, x0 + 4, y0 + 4, 30, 23, C_BLK);
    ca_px(g, x0 + 6, y0 + 12, C_RED2);
    ca_px(g, x0 + 6, y0 + 13, C_ORN);

    // Vibrant color GBC LCD preview
    ca_rect(g, x0 + 9, y0 + 7, 21, 16, C_SKY);
    ca_rect(g, x0 + 9, y0 + 18, 21, 5, C_GRN1);
    ca_rect(g, x0 + 22, y0 + 9, 4, 4, C_YEL);  // sun
    ca_rect(g, x0 + 12, y0 + 14, 4, 4, C_RED2); // sprite

    // Black D-pad, black A/B buttons, Start/Select & speaker grid
    ca_dpad(g, x0 + 10, y0 + 35, C_BLK, C_DK1);
    ca_btn3(g, x0 + 25, y0 + 37, C_BLK, C_DK1);
    ca_btn3(g, x0 + 31, y0 + 34, C_BLK, C_DK1);
    ca_hline(g, x0 + 13, y0 + 45, 5, C_TEAL0);
    ca_hline(g, x0 + 20, y0 + 45, 5, C_TEAL0);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            ca_px(g, x0 + 27 + c * 2, y0 + 44 + r * 2, C_TEAL0);
}

static void art_gw(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 39, y0 = cy - 22;
    ca_shadow(g, cx, y0 + 44, 78);

    // Dark brown trim + brushed gold aluminum plate
    ca_bevel(g, x0, y0, 78, 43, C_RED0, C_BRN, C_BLK);
    ca_bevel(g, x0 + 3, y0 + 3, 72, 37, C_GOLD, C_GOLDH, C_BRN);
    ca_frame(g, x0 + 5, y0 + 5, 68, 33, C_BRN);

    // Silver LCD frame + olive-khaki LCD + crisp sprite dots
    ca_bevel(g, x0 + 17, y0 + 8, 44, 27, C_GR2, C_WHT, C_DK1);
    ca_rect(g, x0 + 20, y0 + 11, 38, 21, C_KHAKI);
    ca_frame(g, x0 + 20, y0 + 11, 38, 21, C_DK1);
    // Crisp dark LCD characters
    ca_rect(g, x0 + 25, y0 + 22, 4, 7, C_BLK);
    ca_rect(g, x0 + 37, y0 + 14, 3, 3, C_BLK);
    ca_rect(g, x0 + 47, y0 + 20, 5, 9, C_BLK);
    ca_hline(g, x0 + 23, y0 + 13, 8, C_DK1); // score segments

    // Left/Right red round buttons + Game A/B/Time mini pills
    ca_frame(g, x0 + 7, y0 + 26, 7, 7, C_CREAM);
    ca_btn3(g, x0 + 10, y0 + 29, C_RED2, C_ORN);
    ca_frame(g, x0 + 64, y0 + 26, 7, 7, C_CREAM);
    ca_btn3(g, x0 + 67, y0 + 29, C_RED2, C_ORN);

    ca_hline(g, x0 + 65, y0 + 10, 5, C_GR2);
    ca_hline(g, x0 + 65, y0 + 14, 5, C_GR2);
    ca_hline(g, x0 + 65, y0 + 18, 5, C_GR2);
}

static void art_sms(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 41, y0 = cy - 17;
    ca_shadow(g, cx, y0 + 35, 84);

    // Subtle dark-gray outer rim + original angular black Master System chassis
    ca_frame(g, x0 - 1, y0 + 1, 84, 33, C_DK1);
    ca_bevel(g, x0, y0 + 2, 82, 31, C_BLK, C_DK1, C_BLK);
    ca_hline(g, x0 + 1, y0 + 2, 80, C_GR2);
    ca_hline(g, x0 + 4, y0 + 18, 74, C_RED2);
    ca_hline(g, x0 + 4, y0 + 24, 74, C_RED1);

    // Left iconic white/red geometric Sega graphic grid
    ca_rect(g, x0 + 5, y0 + 5, 19, 11, C_DK1);
    for (int i = 0; i < 4; ++i)
        ca_vline(g, x0 + 7 + i * 4, y0 + 6, 9, C_GR2);
    ca_hline(g, x0 + 6, y0 + 10, 17, C_WHT);
    ca_hline(g, x0 + 21, y0 + 6, 3, C_RED2);

    // Center cartridge trap
    ca_bevel(g, x0 + 28, y0 + 3, 25, 12, C_DK1, C_GR2, C_BLK);
    ca_hline(g, x0 + 31, y0 + 9, 19, C_BLK);

    // Sega Card slot + Pause/Reset buttons
    ca_rect(g, x0 + 57, y0 + 7, 20, 4, C_DK1);
    ca_hline(g, x0 + 59, y0 + 8, 16, C_BLK);
    ca_bevel(g, x0 + 58, y0 + 14, 7, 4, C_RED2, C_WHT, C_RED0);
    ca_bevel(g, x0 + 68, y0 + 14, 7, 4, C_GR2, C_WHT, C_DK1);
    ca_px(g, x0 + 55, y0 + 15, C_RED2); // LED

    // Twin front controller ports
    ca_rect(g, x0 + 12, y0 + 27, 13, 5, C_DK1);
    ca_rect(g, x0 + 56, y0 + 27, 13, 5, C_DK1);
}

static void art_gg(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 42, y0 = cy - 21;
    ca_shadow(g, cx, y0 + 42, 82);

    // Wide ergonomic black Game Gear silhouette with subtle edge rim
    ca_hline(g, x0 + 3, y0 - 1, 78, C_DK1);
    ca_hline(g, x0 + 3, y0 + 40, 78, C_DK1);
    ca_vline(g, x0 - 1, y0 + 4, 32, C_DK1);
    ca_vline(g, x0 + 84, y0 + 4, 32, C_DK1);
    ca_bevel(g, x0 + 2, y0, 80, 40, C_BLK, C_DK1, C_BLK);
    ca_rect(g, x0, y0 + 4, 84, 32, C_BLK);
    ca_hline(g, x0 + 4, y0, 76, C_GR2);
    ca_hline(g, x0 + 4, y0 + 39, 76, C_DK1);

    // Center glossy screen bezel & bright LCD
    ca_frame(g, x0 + 22, y0 + 4, 40, 32, C_DK1);
    ca_rect(g, x0 + 26, y0 + 9, 32, 21, C_BLU3);
    ca_rect(g, x0 + 26, y0 + 24, 32, 6, C_GRN1);
    ca_hline(g, x0 + 26, y0 + 23, 32, C_OLV1);
    ca_rect(g, x0 + 39, y0 + 17, 5, 5, C_BLU3);
    ca_rect(g, x0 + 40, y0 + 18, 3, 4, C_GOLD); // gold ring!

    // Left round control dish + D-pad + 3 RGB prism dots
    ca_circle_outline(g, x0 + 11, y0 + 21, 7, C_DK1);
    ca_dpad(g, x0 + 11, y0 + 21, C_DK1, C_GR2);
    ca_px(g, x0 + 13, y0 + 33, C_RED2);
    ca_px(g, x0 + 15, y0 + 33, C_GRN1);
    ca_px(g, x0 + 17, y0 + 33, C_BLU3);

    // Blue Start button & 1/2 action buttons
    ca_hline(g, x0 + 67, y0 + 12, 6, C_BLU3);
    ca_hline(g, x0 + 67, y0 + 13, 6, C_BLUE);
    ca_btn3(g, x0 + 68, y0 + 24, C_DK1, C_GR2);
    ca_btn3(g, x0 + 75, y0 + 21, C_DK1, C_GR2);
}

static void art_md(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 41, y0 = cy - 19;
    ca_shadow(g, cx, y0 + 39, 84);

    // Subtle dark-gray outer rim + sleek black Model 1 deck + right cooling louvers
    ca_frame(g, x0 - 1, y0 + 2, 84, 36, C_DK1);
    ca_bevel(g, x0, y0 + 3, 82, 34, C_BLK, C_DK1, C_BLK);
    for (int i = 0; i < 6; ++i)
        ca_hline(g, x0 + 57, y0 + 5 + i * 2, 20, C_DK1);

    // Signature central raised circular platter
    ca_rect(g, cx - 15, y0 + 1, 30, 31, C_BLK);
    ca_circle_outline(g, cx, y0 + 16, 15, C_GR2);
    ca_circle_outline(g, cx, y0 + 16, 14, C_DK1);
    ca_hline(g, cx - 7, y0 + 1, 15, C_WHT);
    // Cartridge slot inside platter
    ca_rect(g, cx - 11, y0 + 11, 22, 5, C_DK1);
    ca_hline(g, cx - 9, y0 + 13, 18, C_BLK);
    // 16-BIT accent badge
    ca_hline(g, cx - 6, y0 + 26, 13, C_GOLD);

    // Left Power/Volume sliders & glowing red LED
    ca_rect(g, x0 + 6, y0 + 12, 10, 12, C_DK1);
    ca_hline(g, x0 + 8, y0 + 15, 6, C_GR2);
    ca_hline(g, x0 + 8, y0 + 20, 6, C_WHT);
    ca_px(g, x0 + 19, y0 + 13, C_RED2);
    ca_px(g, x0 + 20, y0 + 13, C_RED1);

    // Blue/white Reset button & front ports
    ca_bevel(g, x0 + 55, y0 + 25, 9, 5, C_BLU3, C_SKY, C_BLUE);
    ca_rect(g, x0 + 15, y0 + 32, 12, 4, C_DK1);
    ca_rect(g, x0 + 55, y0 + 32, 12, 4, C_DK1);
}

static void art_col(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 42, y0 = cy - 18;
    ca_shadow(g, cx, y0 + 37, 86);

    // Dark charcoal body
    ca_bevel(g, x0, y0, 84, 35, C_DK1, C_GR2, C_BLK);

    // Dual recessed controller docks (left & right)
    for (int side = 0; side < 2; ++side)
    {
        int dx = (side == 0) ? (x0 + 4) : (x0 + 64);
        ca_rect(g, dx, y0 + 4, 16, 28, C_BLK);
        // Mini handset + top mushroom knob + gold keypad grid
        ca_rect(g, dx + 3, y0 + 6, 10, 24, C_DK1);
        ca_rect(g, dx + 6, y0 + 8, 4, 4, C_GR2);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                ca_px(g, dx + 5 + c * 2, y0 + 16 + r * 3, C_GOLD);
    }

    // Center cartridge bay & vents
    for (int i = 0; i < 4; ++i)
        ca_hline(g, x0 + 25, y0 + 4 + i * 2, 34, C_BLK);
    ca_bevel(g, x0 + 25, y0 + 14, 34, 7, C_BLK, C_DK1, C_BLK);

    // Retro red -> orange -> yellow front trim band
    ca_hline(g, x0 + 25, y0 + 26, 34, C_RED2);
    ca_hline(g, x0 + 25, y0 + 27, 34, C_ORN);
    ca_hline(g, x0 + 25, y0 + 28, 34, C_GOLD);
    ca_hline(g, x0 + 25, y0 + 29, 34, C_YEL);
}

static void art_pce(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 28, y0 = cy - 22;
    ca_shadow(g, cx, y0 + 45, 58);

    // Compact bright white square PC Engine deck
    ca_bevel(g, x0, y0, 56, 44, C_WHT, C_WHT, C_GR2);
    // Top-back gray expansion fin block
    ca_rect(g, x0 + 4, y0 + 2, 48, 10, C_GR2);
    for (int i = 0; i < 8; ++i)
        ca_vline(g, x0 + 7 + i * 6, y0 + 3, 8, C_DK1);

    // Signature black & orange-red HuCard slot + protruding white HuCard
    ca_rect(g, x0 + 16, y0 + 18, 25, 9, C_DK1);
    ca_hline(g, x0 + 17, y0 + 19, 23, C_ORN);
    ca_rect(g, x0 + 19, y0 + 21, 19, 9, C_COOLW);
    ca_hline(g, x0 + 21, y0 + 26, 15, C_RED2);

    // Power switch & single left round controller port
    ca_bevel(g, x0 + 5, y0 + 18, 8, 5, C_DK1, C_GR2, C_BLK);
    ca_circle_outline(g, x0 + 9, y0 + 35, 4, C_DK1);
    ca_rect(g, x0 + 7, y0 + 33, 5, 5, C_BLK);
}

static void art_lnx(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 43, y0 = cy - 17;
    ca_shadow(g, cx, y0 + 36, 86);

    // Wide sculpted Atari Lynx shell
    ca_bevel(g, x0, y0 + 2, 86, 32, C_DK1, C_GR2, C_BLK);
    ca_rect(g, x0 + 18, y0, 50, 34, C_DK1);
    ca_hline(g, x0 + 19, y0, 48, C_GR2);

    // Recessed glossy color LCD + Lynx orange bar
    ca_frame(g, x0 + 24, y0 + 4, 38, 24, C_BLK);
    ca_rect(g, x0 + 26, y0 + 6, 34, 19, C_SLATE);
    ca_rect(g, x0 + 26, y0 + 15, 34, 10, C_BRN);
    ca_hline(g, x0 + 26, y0 + 15, 34, C_GOLD); // horizon
    ca_hline(g, x0 + 26, y0 + 29, 34, C_ORN);

    // Left D-pad, vertical option switches, right dual A/B button sets
    ca_dpad(g, x0 + 10, y0 + 17, C_BLK, C_DK1);
    ca_vline(g, x0 + 21, y0 + 10, 4, C_GR2);
    ca_vline(g, x0 + 21, y0 + 17, 4, C_GR2);
    ca_btn3(g, x0 + 69, y0 + 12, C_BLK, C_DK1);
    ca_btn3(g, x0 + 76, y0 + 10, C_BLK, C_DK1);
    ca_btn3(g, x0 + 69, y0 + 22, C_BLK, C_DK1);
    ca_btn3(g, x0 + 76, y0 + 20, C_BLK, C_DK1);
}

static void art_doom(const ca_ctx_t *g, int cx, int cy)
{
    static const char *const k_doom_bmp[14] = {
        "#######......######.....######....###......###",
        "########....########...########...####....####",
        "###...###..###....###.###....###..#####..#####",
        "###....###.###....###.###....###..######.######",
        "###....###.###....###.###....###..###.####.###",
        "###....###.###....###.###....###..###..##..###",
        "###....###.###....###.###....###..###......###",
        "###....###.###....###.###....###..###......###",
        "###....###.###....###.###....###..###......###",
        "###...###..###....###.###....###..###......###",
        "########...###....###.###....###..###......###",
        "#######.....########...########...###......###",
        "###..........######.....######....###......###",
        "##............####.......####.....###......###",
    };
    static const uint16_t k_doom_grad[14] = {
        C_SKY, C_SKY, C_COOLW, C_YEL, C_YEL, C_GOLD, C_GOLD,
        C_ORN, C_ORN, C_RED2, C_RED2, C_RED1, C_RED1, C_RED0
    };

    const int x0 = cx - 41, y0 = cy - 22;
    ca_shadow(g, cx, y0 + 44, 84);

    // Industrial UAC gunmetal CRT frame with corner rivets
    ca_bevel(g, x0, y0, 82, 43, C_DK1, C_GR2, C_BLK);
    ca_rect(g, x0 + 4, y0 + 4, 74, 35, C_BLK);
    ca_frame(g, x0 + 4, y0 + 4, 74, 35, C_RED0);
    ca_px(g, x0 + 2, y0 + 2, C_WHT);
    ca_px(g, x0 + 79, y0 + 2, C_WHT);
    ca_px(g, x0 + 2, y0 + 40, C_WHT);
    ca_px(g, x0 + 79, y0 + 40, C_WHT);

    // Subtle dark crimson scanline glow across lower half
    for (int r = 24; r < 38; r += 2)
        ca_hline(g, x0 + 5, y0 + r, 72, C_RED0);

    // Centered crisp fiery DOOM logo + drop shadow (46x14)
    const int lx = cx - 23, ly = y0 + 14;
    for (int r = 0; r < 14; ++r)
    {
        const char *row = k_doom_bmp[r];
        for (int col = 0; row[col]; ++col)
        {
            if (row[col] == '#')
                ca_px(g, lx + col + 1, ly + r + 1, C_BLK);
        }
    }
    for (int r = 0; r < 14; ++r)
    {
        const char *row = k_doom_bmp[r];
        for (int col = 0; row[col]; ++col)
        {
            if (row[col] == '#')
                ca_px(g, lx + col, ly + r, k_doom_grad[r]);
        }
    }
}

static void art_msx(const ca_ctx_t *g, int cx, int cy)
{
    const int x0 = cx - 42, y0 = cy - 19;
    ca_shadow(g, cx, y0 + 38, 86);

    // 1983 Dark slate MSX micro-computer wedge chassis
    ca_bevel(g, x0, y0, 84, 37, C_DK1, C_GR2, C_BLK);
    ca_hline(g, x0 + 1, y0 + 12, 82, C_BLK);

    // Twin top-right cartridge slots + red power LED + cyan MSX stripe
    ca_rect(g, x0 + 50, y0 + 3, 13, 6, C_BLK);
    ca_rect(g, x0 + 66, y0 + 3, 13, 6, C_BLK);
    ca_hline(g, x0 + 5, y0 + 5, 16, C_CYAN);
    ca_px(g, x0 + 25, y0 + 5, C_RED2);

    // Keyboard recessed well + cyan function keys
    ca_rect(g, x0 + 4, y0 + 14, 76, 20, C_BLK);
    for (int f = 0; f < 5; ++f)
        ca_rect(g, x0 + 6 + f * 9, y0 + 15, 7, 2, C_TEAL2);

    // QWERTY keycaps (3 rows + spacebar + orange arrows)
    for (int r = 0; r < 3; ++r)
    {
        int kx = x0 + 6 + r * 2;
        for (int k = 0; k < 14; ++k)
            ca_rect(g, kx + k * 4, y0 + 19 + r * 4, 3, 3, (k == 0 || k == 13) ? C_GR2 : C_COOLW);
    }
    ca_rect(g, x0 + 20, y0 + 31, 30, 2, C_WHT); // Spacebar
    ca_rect(g, x0 + 68, y0 + 28, 3, 2, C_ORN);
    ca_rect(g, x0 + 65, y0 + 30, 9, 2, C_ORN);
}

static void art_default(const ca_ctx_t *g, int cx, int cy, const rg_ui_theme_t *t)
{
    const int x0 = cx - 28, y0 = cy - 23;
    ca_shadow(g, cx, y0 + 46, 58);

    // Retro CRT monitor bezel
    ca_bevel(g, x0 + 6, y0, 44, 32, C_GR2, C_WHT, C_DK1);
    ca_rect(g, x0 + 10, y0 + 4, 36, 23, C_BLK);
    for (int r = 0; r < 19; r += 2)
        ca_hline(g, x0 + 12, y0 + 6 + r, 32, (r == 8 || r == 10) ? t->accent : C_SLATE);
    ca_rect(g, x0 + 22, y0 + 32, 12, 3, C_DK1);

    // Classic gamepad in front of CRT
    ca_bevel(g, x0 + 12, y0 + 35, 32, 11, C_GR2, C_WHT, C_DK1);
    ca_dpad(g, x0 + 19, y0 + 40, C_BLK, C_DK1);
    ca_btn3(g, x0 + 34, y0 + 41, C_RED2, C_ORN);
    ca_btn3(g, x0 + 39, y0 + 39, C_RED2, C_ORN);
}

/* ---------------- Public Entry Point ---------------- */

void console_art_draw(rg_ui_canvas_t *c, int x, int y, int w, int h,
                      const char *sys_name, const rg_ui_theme_t *t,
                      const char *sub_badge, uint32_t anim_tick)
{
    if (!c || !c->pixels || !t || w < 48 || h < 48)
        return;

    const int foot_h = 20;
    const int stage_h = h - foot_h;

    // Pure black stage + dense 1x1 independently color-shifting RGB222 dot matrix
    static const uint16_t k_dot_pal[] = {
        C_NAVY,  C_BLUE,  C_BLU3, C_TEAL1, C_TEAL2, C_CYAN,
        C_PURP0, C_PURP1, C_MAG,  C_RED1,  C_ORN,   C_GOLD,
        C_GRN1,  C_SLATE,
    };
    const uint32_t pal_n = (uint32_t)(sizeof(k_dot_pal) / sizeof(k_dot_pal[0]));
    rg_ui_fill_rect(c, x, y, w, stage_h, C_BLK);
    for (int py = 2; py < stage_h - 2; py += 4)
    {
        for (int px = 2; px < w - 2; px += 4)
        {
            uint32_t hash = ((uint32_t)px * 2654435761u) ^ ((uint32_t)py * 2246822519u);
            uint32_t phase = (hash >> 24);
            uint32_t speed = 1u + ((hash >> 20) & 3u);
            uint16_t dcol = k_dot_pal[(phase + ((anim_tick * speed) >> 1)) % pal_n];
            int dy = y + py;
            int dx = x + px;
            if (dx < c->width && dy < c->height)
                c->pixels[dy * c->width + dx] = dcol;
        }
    }

    // Bottom info strip inside art frame
    rg_ui_draw_hline(c, x, y + stage_h, w, t->border_dim);
    rg_ui_fill_rect(c, x, y + stage_h + 1, w, foot_h - 1, t->bg_card);

    ca_ctx_t g = {
        .c = c,
        .clip_x = x + 2,
        .clip_y = y + 2,
        .clip_w = w - 4,
        .clip_h = stage_h - 4,
    };

    const int cx = x + w / 2;
    const int cy = y + stage_h / 2;
    const char *title = "RETRO-GAMER";
    const char *tag = "FABGL | VGA";

    if (sys_name && *sys_name)
    {
        if (strcasecmp(sys_name, "nes") == 0)
        {
            art_nes(&g, cx, cy);
            title = "NINTENDO NES";
            tag = "1985 | 8-BIT";
        }
        else if (strcasecmp(sys_name, "snes") == 0)
        {
            art_snes(&g, cx, cy);
            title = "SUPER NES";
            tag = "1990 | 16-BIT";
        }
        else if (strcasecmp(sys_name, "gb") == 0)
        {
            art_gb(&g, cx, cy);
            title = "GAME BOY";
            tag = "1989 | DMG";
        }
        else if (strcasecmp(sys_name, "gbc") == 0)
        {
            art_gbc(&g, cx, cy);
            title = "GB COLOR";
            tag = "1998 | 8-BIT";
        }
        else if (strcasecmp(sys_name, "gw") == 0)
        {
            art_gw(&g, cx, cy);
            title = "GAME & WATCH";
            tag = "1980 | LCD";
        }
        else if (strcasecmp(sys_name, "sms") == 0 || strcasecmp(sys_name, "sg1") == 0)
        {
            art_sms(&g, cx, cy);
            title = "MASTER SYS";
            tag = "1985 | SEGA";
        }
        else if (strcasecmp(sys_name, "gg") == 0)
        {
            art_gg(&g, cx, cy);
            title = "GAME GEAR";
            tag = "1991 | SEGA";
        }
        else if (strcasecmp(sys_name, "md") == 0)
        {
            art_md(&g, cx, cy);
            title = "MEGA DRIVE";
            tag = "1988 | 16-BIT";
        }
        else if (strcasecmp(sys_name, "col") == 0)
        {
            art_col(&g, cx, cy);
            title = "COLECOVISION";
            tag = "1982 | 8-BIT";
        }
        else if (strcasecmp(sys_name, "pce") == 0)
        {
            art_pce(&g, cx, cy);
            title = "PC ENGINE";
            tag = "1987 | NEC";
        }
        else if (strcasecmp(sys_name, "lnx") == 0)
        {
            art_lnx(&g, cx, cy);
            title = "ATARI LYNX";
            tag = "1989 | 16-BIT";
        }
        else if (strcasecmp(sys_name, "doom") == 0)
        {
            art_doom(&g, cx, cy);
            title = "DOOM";
            tag = "1993 | ID";
        }
        else if (strcasecmp(sys_name, "msx") == 0)
        {
            art_msx(&g, cx, cy);
            title = "MSX / MSX2";
            tag = "1983 | HOME";
        }
        else
        {
            art_default(&g, cx, cy, t);
            title = sys_name;
        }
    }
    else
    {
        art_default(&g, cx, cy, t);
    }

    const char *sub = (sub_badge && *sub_badge) ? sub_badge : tag;
    uint16_t sub_col = (sub_badge && *sub_badge) ? t->warn : t->accent;
    rg_ui_draw_text(c, x + 2, y + stage_h + 3, w - 4, title, t->text_pri, RG_UI_ALIGN_CENTER);
    rg_ui_draw_text_micro(c, x + 2, y + stage_h + 12, w - 4, sub, sub_col, RG_UI_ALIGN_CENTER);
}

#endif // RG_TARGET_OLIMEX_FABGL
