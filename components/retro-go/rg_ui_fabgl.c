#include "rg_system.h"
#include "rg_ui_fabgl.h"

#ifdef RG_TARGET_OLIMEX_FABGL

#include <string.h>

#define SETTING_UI_THEME "UiTheme"

static const rg_ui_theme_t s_themes[RG_UI_THEME_COUNT] = {
    [RG_UI_THEME_MIDNIGHT_CYAN] = {
        .name       = "Midnight Cyan",
        .bg_canvas  = RG_RGB222_565(0, 0, 0),
        .bg_bar     = RG_RGB222_565(0, 0, 1),
        .bg_sidebar = RG_RGB222_565(0, 0, 1),
        .bg_card    = RG_RGB222_565(0, 0, 1),
        .bg_input   = RG_RGB222_565(0, 0, 0),
        .bg_sel     = RG_RGB222_565(0, 1, 2),
        .bg_hover   = RG_RGB222_565(0, 0, 2),
        .border     = RG_RGB222_565(1, 1, 2),
        .border_dim = RG_RGB222_565(0, 1, 1),
        .accent     = RG_RGB222_565(0, 3, 3),
        .accent_fg  = RG_RGB222_565(0, 0, 0),
        .text_pri   = RG_RGB222_565(3, 3, 3),
        .text_sec   = RG_RGB222_565(2, 2, 2),
        .text_muted = RG_RGB222_565(1, 1, 2),
        .star       = RG_RGB222_565(3, 2, 0),
        .ok         = RG_RGB222_565(0, 3, 1),
        .warn       = RG_RGB222_565(3, 2, 0),
        .danger     = RG_RGB222_565(3, 1, 1),
    },
    [RG_UI_THEME_OBSIDIAN_AMBER] = {
        .name       = "Obsidian Amber",
        .bg_canvas  = RG_RGB222_565(0, 0, 0),
        .bg_bar     = RG_RGB222_565(1, 1, 1),
        .bg_sidebar = RG_RGB222_565(0, 0, 0),
        .bg_card    = RG_RGB222_565(0, 0, 0),
        .bg_input   = RG_RGB222_565(0, 0, 0),
        .bg_sel     = RG_RGB222_565(2, 1, 0),
        .bg_hover   = RG_RGB222_565(1, 1, 1),
        .border     = RG_RGB222_565(2, 1, 0),
        .border_dim = RG_RGB222_565(1, 1, 1),
        .accent     = RG_RGB222_565(3, 2, 0),
        .accent_fg  = RG_RGB222_565(0, 0, 0),
        .text_pri   = RG_RGB222_565(3, 3, 3),
        .text_sec   = RG_RGB222_565(3, 3, 2),
        .text_muted = RG_RGB222_565(2, 2, 1),
        .star       = RG_RGB222_565(3, 3, 1),
        .ok         = RG_RGB222_565(1, 3, 1),
        .warn       = RG_RGB222_565(3, 2, 0),
        .danger     = RG_RGB222_565(3, 1, 1),
    },
    [RG_UI_THEME_CARBON_EMERALD] = {
        .name       = "Carbon Emerald",
        .bg_canvas  = RG_RGB222_565(0, 0, 0),
        .bg_bar     = RG_RGB222_565(0, 1, 0),
        .bg_sidebar = RG_RGB222_565(0, 1, 0),
        .bg_card    = RG_RGB222_565(0, 1, 0),
        .bg_input   = RG_RGB222_565(0, 0, 0),
        .bg_sel     = RG_RGB222_565(0, 2, 1),
        .bg_hover   = RG_RGB222_565(0, 1, 1),
        .border     = RG_RGB222_565(0, 2, 1),
        .border_dim = RG_RGB222_565(0, 1, 1),
        .accent     = RG_RGB222_565(0, 3, 1),
        .accent_fg  = RG_RGB222_565(0, 0, 0),
        .text_pri   = RG_RGB222_565(3, 3, 3),
        .text_sec   = RG_RGB222_565(2, 3, 2),
        .text_muted = RG_RGB222_565(1, 2, 1),
        .star       = RG_RGB222_565(3, 3, 0),
        .ok         = RG_RGB222_565(0, 3, 1),
        .warn       = RG_RGB222_565(3, 2, 0),
        .danger     = RG_RGB222_565(3, 1, 1),
    },
    [RG_UI_THEME_NORDIC_INDIGO] = {
        .name       = "Nordic Indigo",
        .bg_canvas  = RG_RGB222_565(0, 0, 0),
        .bg_bar     = RG_RGB222_565(1, 0, 1),
        .bg_sidebar = RG_RGB222_565(1, 0, 1),
        .bg_card    = RG_RGB222_565(1, 0, 1),
        .bg_input   = RG_RGB222_565(0, 0, 0),
        .bg_sel     = RG_RGB222_565(1, 1, 2),
        .bg_hover   = RG_RGB222_565(1, 0, 2),
        .border     = RG_RGB222_565(2, 1, 2),
        .border_dim = RG_RGB222_565(1, 0, 2),
        .accent     = RG_RGB222_565(1, 2, 3),
        .accent_fg  = RG_RGB222_565(0, 0, 0),
        .text_pri   = RG_RGB222_565(3, 3, 3),
        .text_sec   = RG_RGB222_565(2, 2, 3),
        .text_muted = RG_RGB222_565(2, 1, 2),
        .star       = RG_RGB222_565(3, 2, 0),
        .ok         = RG_RGB222_565(0, 3, 2),
        .warn       = RG_RGB222_565(3, 2, 0),
        .danger     = RG_RGB222_565(3, 1, 2),
    },
};

static int s_theme_id = -1;

const rg_ui_theme_t *rg_ui_get_theme(void)
{
    if (s_theme_id < 0)
    {
        int stored = (int)rg_settings_get_number(NS_GLOBAL, SETTING_UI_THEME, RG_UI_THEME_MIDNIGHT_CYAN);
        s_theme_id = (stored >= 0 && stored < RG_UI_THEME_COUNT) ? stored : 0;
    }
    return &s_themes[s_theme_id];
}

int rg_ui_get_theme_id(void)
{
    rg_ui_get_theme();
    return s_theme_id;
}

void rg_ui_set_theme_id(int id)
{
    if (id < 0)
        id = RG_UI_THEME_COUNT - 1;
    else if (id >= RG_UI_THEME_COUNT)
        id = 0;
    s_theme_id = id;
    rg_settings_set_number(NS_GLOBAL, SETTING_UI_THEME, s_theme_id);
    rg_gui_sync_fabgl_theme();
}

const char *rg_ui_get_theme_name(int id)
{
    if (id < 0 || id >= RG_UI_THEME_COUNT)
        id = 0;
    return s_themes[id].name;
}

/* ---------- Crisp 5x7 ASCII + Turkish + UI Symbols Font (bit4=left .. bit0=right) ---------- */

static const uint8_t s_font5x7_ascii[96][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' ' 0x20
    {0x04, 0x04, 0x04, 0x04, 0x00, 0x04, 0x00}, // '!'
    {0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00}, // '"'
    {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00}, // '#'
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // '$'
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // '%'
    {0x08, 0x14, 0x14, 0x08, 0x15, 0x12, 0x0D}, // '&'
    {0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00}, // '''
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // '('
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // ')'
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, // '*'
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // '+'
    {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08}, // ','
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, // '.'
    {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}, // '/'
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // '0' 0x30
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // '1'
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}, // '2'
    {0x1F, 0x02, 0x04, 0x06, 0x01, 0x11, 0x0E}, // '3'
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // '4'
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // '5'
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // '6'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // '7'
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // '8'
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // '9'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, // ':'
    {0x00, 0x0C, 0x0C, 0x00, 0x04, 0x04, 0x08}, // ';'
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // '<'
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, // '='
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // '>'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, // '?'
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, // '@' 0x40
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'A'
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // 'B'
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // 'C'
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // 'D'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // 'E'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // 'F'
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // 'G'
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'H'
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'I'
    {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C}, // 'J'
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // 'K'
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // 'L'
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // 'M'
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, // 'N'
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'O'
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // 'P' 0x50
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // 'Q'
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // 'R'
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, // 'S'
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 'T'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'U'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'V'
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, // 'W'
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // 'X'
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // 'Y'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // 'Z'
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // '['
    {0x10, 0x08, 0x08, 0x04, 0x02, 0x02, 0x01}, // '\'
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // ']'
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // '_'
    {0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00}, // '`' 0x60
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // 'a'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E}, // 'b'
    {0x00, 0x00, 0x0E, 0x11, 0x10, 0x11, 0x0E}, // 'c'
    {0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F}, // 'd'
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // 'e'
    {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}, // 'f'
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'g'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'h'
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // 'i'
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // 'j'
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // 'k'
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'l'
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x11}, // 'm'
    {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'n'
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 'o'
    {0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10}, // 'p' 0x70
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x01}, // 'q'
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // 'r'
    {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, // 's'
    {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}, // 't'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // 'u'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'v'
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // 'w'
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // 'x'
    {0x00, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'y'
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // 'z'
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // '{'
    {0x04, 0x04, 0x04, 0x00, 0x04, 0x04, 0x04}, // '|'
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // '}'
    {0x08, 0x15, 0x02, 0x00, 0x00, 0x00, 0x00}, // '~'
    {0x1F, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1F}, // fallback box 0x7F
};

typedef struct {
    uint16_t code;
    uint8_t rows[7];
} glyph5x7_ext_t;

static const glyph5x7_ext_t s_font5x7_ext[] = {
    {0x00C7, {0x0E, 0x11, 0x10, 0x10, 0x11, 0x0E, 0x04}}, // Ç
    {0x00E7, {0x00, 0x0E, 0x10, 0x10, 0x0E, 0x04, 0x08}}, // ç
    {0x011E, {0x0E, 0x00, 0x0F, 0x10, 0x13, 0x11, 0x0E}}, // Ğ
    {0x011F, {0x0A, 0x04, 0x0F, 0x11, 0x0F, 0x01, 0x0E}}, // ğ
    {0x0130, {0x04, 0x00, 0x0E, 0x04, 0x04, 0x04, 0x0E}}, // İ
    {0x0131, {0x00, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}}, // ı
    {0x00D6, {0x0A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}}, // Ö
    {0x00F6, {0x0A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}}, // ö
    {0x015E, {0x0F, 0x10, 0x0E, 0x01, 0x11, 0x0E, 0x04}}, // Ş
    {0x015F, {0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E, 0x04}}, // ş
    {0x00DC, {0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x0E}}, // Ü
    {0x00FC, {0x0A, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}}, // ü
    {0x00D7, {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00}}, // ×
    {0x25B6, {0x10, 0x18, 0x1C, 0x1E, 0x1C, 0x18, 0x10}}, // ▶
    {0x25C0, {0x01, 0x03, 0x07, 0x0F, 0x07, 0x03, 0x01}}, // ◀
    {0x2605, {0x04, 0x04, 0x1F, 0x0E, 0x0E, 0x11, 0x00}}, // ★
    {0x2606, {0x04, 0x0A, 0x1B, 0x11, 0x0A, 0x1B, 0x00}}, // ☆
    {0x00B7, {0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00}}, // ·
};

static const uint8_t *lookup_glyph5x7(int cp, int *adv_out)
{
    int folded = rg_ui_tr_fold_lower(cp);
    *adv_out = 6;
    if (cp == '.' || cp == ',' || cp == ':' || cp == ';' || cp == '!' || cp == '\'')
        *adv_out = 4;
    else if (cp == 'i' || cp == 0x0131 || cp == 'l' || cp == 'I' || cp == 0x0130)
        *adv_out = 5;

    if (cp >= 0x20 && cp <= 0x7E)
        return s_font5x7_ascii[cp - 0x20];

    for (size_t i = 0; i < RG_COUNT(s_font5x7_ext); ++i)
    {
        if (s_font5x7_ext[i].code == (uint16_t)cp)
            return s_font5x7_ext[i].rows;
    }
    if (folded >= 0x20 && folded <= 0x7E)
        return s_font5x7_ascii[folded - 0x20];
    *adv_out = 6;
    return s_font5x7_ascii[0x7F - 0x20];
}

/* ---------- Crisp 4x6 Micro Font (bit3=left .. bit0=right) for telemetry/hints ---------- */

typedef struct {
    uint8_t ch;
    uint8_t rows[6];
} glyph4x6_t;

static const glyph4x6_t s_font4x6[] = {
    {' ', {0x0,0x0,0x0,0x0,0x0,0x0}},
    {'!', {0x4,0x4,0x4,0x4,0x0,0x4}},
    {'%', {0x9,0x2,0x4,0x4,0x9,0x0}},
    {'+', {0x0,0x4,0xE,0x4,0x0,0x0}},
    {'-', {0x0,0x0,0xE,0x0,0x0,0x0}},
    {'.', {0x0,0x0,0x0,0x0,0x0,0x4}},
    {':', {0x0,0x4,0x0,0x4,0x0,0x0}},
    {'/', {0x1,0x2,0x2,0x4,0x8,0x0}},
    {'(', {0x2,0x4,0x4,0x4,0x2,0x0}},
    {')', {0x8,0x4,0x4,0x4,0x8,0x0}},
    {'[', {0x6,0x4,0x4,0x4,0x6,0x0}},
    {']', {0x6,0x2,0x2,0x2,0x6,0x0}},
    {'*', {0xA,0x4,0xE,0x4,0xA,0x0}},
    {'=', {0x0,0xE,0x0,0xE,0x0,0x0}},
    {'|', {0x4,0x4,0x4,0x4,0x4,0x0}},
    {'_', {0x0,0x0,0x0,0x0,0x0,0xF}},
    {'0', {0x6,0x9,0xB,0xD,0x6,0x0}},
    {'1', {0x4,0xC,0x4,0x4,0xE,0x0}},
    {'2', {0xE,0x1,0x6,0x8,0xF,0x0}},
    {'3', {0xE,0x1,0x6,0x1,0xE,0x0}},
    {'4', {0x9,0x9,0xF,0x1,0x1,0x0}},
    {'5', {0xF,0x8,0xE,0x1,0xE,0x0}},
    {'6', {0x7,0x8,0xE,0x9,0x6,0x0}},
    {'7', {0xF,0x1,0x2,0x4,0x4,0x0}},
    {'8', {0x6,0x9,0x6,0x9,0x6,0x0}},
    {'9', {0x6,0x9,0x7,0x1,0xE,0x0}},
    {'A', {0x6,0x9,0xF,0x9,0x9,0x0}},
    {'B', {0xE,0x9,0xE,0x9,0xE,0x0}},
    {'C', {0x7,0x8,0x8,0x8,0x7,0x0}},
    {'D', {0xE,0x9,0x9,0x9,0xE,0x0}},
    {'E', {0xF,0x8,0xE,0x8,0xF,0x0}},
    {'F', {0xF,0x8,0xE,0x8,0x8,0x0}},
    {'G', {0x7,0x8,0xB,0x9,0x7,0x0}},
    {'H', {0x9,0x9,0xF,0x9,0x9,0x0}},
    {'I', {0xE,0x4,0x4,0x4,0xE,0x0}},
    {'J', {0x1,0x1,0x1,0x9,0x6,0x0}},
    {'K', {0x9,0xA,0xC,0xA,0x9,0x0}},
    {'L', {0x8,0x8,0x8,0x8,0xF,0x0}},
    {'M', {0x9,0xF,0xF,0x9,0x9,0x0}},
    {'N', {0x9,0xD,0xB,0x9,0x9,0x0}},
    {'O', {0x6,0x9,0x9,0x9,0x6,0x0}},
    {'P', {0xE,0x9,0xE,0x8,0x8,0x0}},
    {'Q', {0x6,0x9,0x9,0xA,0x5,0x0}},
    {'R', {0xE,0x9,0xE,0xA,0x9,0x0}},
    {'S', {0x7,0x8,0x6,0x1,0xE,0x0}},
    {'T', {0xE,0x4,0x4,0x4,0x4,0x0}},
    {'U', {0x9,0x9,0x9,0x9,0x6,0x0}},
    {'V', {0x9,0x9,0x9,0x6,0x6,0x0}},
    {'W', {0x9,0x9,0xF,0xF,0x9,0x0}},
    {'X', {0x9,0x6,0x6,0x6,0x9,0x0}},
    {'Y', {0xA,0xA,0x4,0x4,0x4,0x0}},
    {'Z', {0xF,0x2,0x4,0x8,0xF,0x0}},
    {'a', {0x0,0x6,0x7,0x9,0x7,0x0}},
    {'b', {0x8,0xE,0x9,0x9,0xE,0x0}},
    {'c', {0x0,0x7,0x8,0x8,0x7,0x0}},
    {'d', {0x1,0x7,0x9,0x9,0x7,0x0}},
    {'e', {0x0,0x6,0xF,0x8,0x6,0x0}},
    {'f', {0x3,0x4,0xE,0x4,0x4,0x0}},
    {'g', {0x0,0x7,0x9,0x7,0x1,0xE}},
    {'h', {0x8,0xE,0x9,0x9,0x9,0x0}},
    {'i', {0x4,0x0,0x4,0x4,0x4,0x0}},
    {'j', {0x2,0x0,0x2,0x2,0x2,0xC}},
    {'k', {0x8,0xA,0xC,0xA,0x9,0x0}},
    {'l', {0xC,0x4,0x4,0x4,0xE,0x0}},
    {'m', {0x0,0xA,0xF,0x9,0x9,0x0}},
    {'n', {0x0,0xE,0x9,0x9,0x9,0x0}},
    {'o', {0x0,0x6,0x9,0x9,0x6,0x0}},
    {'p', {0x0,0xE,0x9,0xE,0x8,0x8}},
    {'q', {0x0,0x7,0x9,0x7,0x1,0x1}},
    {'r', {0x0,0x7,0x8,0x8,0x8,0x0}},
    {'s', {0x0,0x7,0xC,0x3,0xE,0x0}},
    {'t', {0x4,0xE,0x4,0x4,0x3,0x0}},
    {'u', {0x0,0x9,0x9,0x9,0x7,0x0}},
    {'v', {0x0,0x9,0x9,0x6,0x6,0x0}},
    {'w', {0x0,0x9,0xF,0xF,0x6,0x0}},
    {'x', {0x0,0x9,0x6,0x6,0x9,0x0}},
    {'y', {0x0,0x9,0x9,0x7,0x1,0xE}},
    {'z', {0x0,0xF,0x2,0x4,0xF,0x0}},
};

static const uint8_t *lookup_glyph4x6(int cp, int *adv_out)
{
    int ch = cp;
    if (ch > 0x7F)
    {
        switch (cp)
        {
            case 0x00C7: ch = 'C'; break;
            case 0x00E7: ch = 'c'; break;
            case 0x011E: ch = 'G'; break;
            case 0x011F: ch = 'g'; break;
            case 0x0130: ch = 'I'; break;
            case 0x0131: ch = 'i'; break;
            case 0x00D6: ch = 'O'; break;
            case 0x00F6: ch = 'o'; break;
            case 0x015E: ch = 'S'; break;
            case 0x015F: ch = 's'; break;
            case 0x00DC: ch = 'U'; break;
            case 0x00FC: ch = 'u'; break;
            default:     ch = '?'; break;
        }
    }
    *adv_out = 5;
    if (ch == '.' || ch == ':' || ch == '!' || ch == 'i' || ch == ' ' || ch == '|')
        *adv_out = 3;
    else if (ch == '1' || ch == '/')
        *adv_out = 4;
    for (size_t i = 0; i < RG_COUNT(s_font4x6); ++i)
    {
        if (s_font4x6[i].ch == (uint8_t)ch)
            return s_font4x6[i].rows;
    }
    *adv_out = 5;
    return s_font4x6[0].rows;
}

/* ---------- Drawing Primitives ---------- */

void rg_ui_fill_rect(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t color)
{
    if (!c || !c->pixels || w <= 0 || h <= 0)
        return;
    int x0 = RG_MAX(0, x);
    int y0 = RG_MAX(0, y);
    int x1 = RG_MIN(c->width, x + w);
    int y1 = RG_MIN(c->height, y + h);
    for (int py = y0; py < y1; ++py)
    {
        uint16_t *row = &c->pixels[py * c->width];
        for (int px = x0; px < x1; ++px)
            row[px] = color;
    }
}

void rg_ui_draw_hline(rg_ui_canvas_t *c, int x, int y, int w, uint16_t color)
{
    rg_ui_fill_rect(c, x, y, w, 1, color);
}

void rg_ui_draw_vline(rg_ui_canvas_t *c, int x, int y, int h, uint16_t color)
{
    rg_ui_fill_rect(c, x, y, 1, h, color);
}

void rg_ui_draw_frame(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t border, uint16_t fill, bool has_fill)
{
    if (w <= 0 || h <= 0)
        return;
    if (has_fill)
        rg_ui_fill_rect(c, x + 1, y + 1, w - 2, h - 2, fill);
    rg_ui_draw_hline(c, x, y, w, border);
    rg_ui_draw_hline(c, x, y + h - 1, w, border);
    rg_ui_draw_vline(c, x, y, h, border);
    rg_ui_draw_vline(c, x + w - 1, y, h, border);
}

void rg_ui_fill_pill(rg_ui_canvas_t *c, int x, int y, int w, int h, uint16_t fill, uint16_t border, bool has_border)
{
    if (w < 4 || h < 4)
    {
        rg_ui_fill_rect(c, x, y, w, h, fill);
        return;
    }
    rg_ui_fill_rect(c, x + 1, y, w - 2, 1, fill);
    rg_ui_fill_rect(c, x, y + 1, w, h - 2, fill);
    rg_ui_fill_rect(c, x + 1, y + h - 1, w - 2, 1, fill);

    if (has_border)
    {
        rg_ui_draw_hline(c, x + 1, y, w - 2, border);
        rg_ui_draw_hline(c, x + 1, y + h - 1, w - 2, border);
        rg_ui_draw_vline(c, x, y + 1, h - 2, border);
        rg_ui_draw_vline(c, x + w - 1, y + 1, h - 2, border);
    }
}

void rg_ui_draw_icon16(rg_ui_canvas_t *c, int x, int y, int w, int h, const uint16_t *rows, uint16_t color)
{
    if (!c || !c->pixels || !rows)
        return;
    for (int ry = 0; ry < h; ++ry)
    {
        int py = y + ry;
        if ((unsigned)py >= (unsigned)c->height)
            continue;
        uint16_t mask = rows[ry];
        uint16_t *dst = &c->pixels[py * c->width];
        for (int rx = 0; rx < w; ++rx)
        {
            int px = x + rx;
            if ((unsigned)px >= (unsigned)c->width)
                continue;
            if (mask & (1U << (w - 1 - rx)))
                dst[px] = color;
        }
    }
}

void rg_ui_draw_icon8(rg_ui_canvas_t *c, int x, int y, int w, int h, const uint8_t *rows, uint16_t color)
{
    if (!c || !c->pixels || !rows)
        return;
    for (int ry = 0; ry < h; ++ry)
    {
        int py = y + ry;
        if ((unsigned)py >= (unsigned)c->height)
            continue;
        uint8_t mask = rows[ry];
        uint16_t *dst = &c->pixels[py * c->width];
        for (int rx = 0; rx < w; ++rx)
        {
            int px = x + rx;
            if ((unsigned)px >= (unsigned)c->width)
                continue;
            if (mask & (1U << (w - 1 - rx)))
                dst[px] = color;
        }
    }
}

static void draw_glyph5x7(rg_ui_canvas_t *c, int x, int y, const uint8_t *rows, uint16_t fg)
{
    for (int ry = 0; ry < 7; ++ry)
    {
        int py = y + ry;
        if ((unsigned)py >= (unsigned)c->height)
            continue;
        uint8_t bits = rows[ry];
        uint16_t *dst = &c->pixels[py * c->width];
        for (int rx = 0; rx < 5; ++rx)
        {
            if (bits & (0x10 >> rx))
            {
                int px = x + rx;
                if ((unsigned)px < (unsigned)c->width)
                    dst[px] = fg;
            }
        }
    }
}

static void draw_glyph4x6(rg_ui_canvas_t *c, int x, int y, const uint8_t *rows, uint16_t fg)
{
    for (int ry = 0; ry < 6; ++ry)
    {
        int py = y + ry;
        if ((unsigned)py >= (unsigned)c->height)
            continue;
        uint8_t bits = rows[ry];
        uint16_t *dst = &c->pixels[py * c->width];
        for (int rx = 0; rx < 4; ++rx)
        {
            if (bits & (0x08 >> rx))
            {
                int px = x + rx;
                if ((unsigned)px < (unsigned)c->width)
                    dst[px] = fg;
            }
        }
    }
}

int rg_ui_measure_text(const char *utf8)
{
    if (!utf8 || !*utf8)
        return 0;
    int w = 0;
    const char *p = utf8;
    while (*p)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int adv = 6;
        lookup_glyph5x7(cp, &adv);
        w += adv;
    }
    return (w > 0) ? (w - 1) : 0;
}

int rg_ui_measure_text_micro(const char *utf8)
{
    if (!utf8 || !*utf8)
        return 0;
    int w = 0;
    const char *p = utf8;
    while (*p)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int adv = 5;
        lookup_glyph4x6(cp, &adv);
        w += adv;
    }
    return (w > 0) ? (w - 1) : 0;
}

void rg_ui_draw_text(rg_ui_canvas_t *c, int x, int y, int max_w, const char *utf8,
                     uint16_t fg, rg_ui_align_t align)
{
    if (!c || !c->pixels || !utf8 || !*utf8)
        return;

    int text_w = rg_ui_measure_text(utf8);
    int cur_x = x;

    if (max_w > 0)
    {
        if (align == RG_UI_ALIGN_CENTER && text_w < max_w)
            cur_x = x + (max_w - text_w) / 2;
        else if (align == RG_UI_ALIGN_RIGHT && text_w < max_w)
            cur_x = x + (max_w - text_w);
    }
    else
    {
        max_w = c->width - x;
    }

    int limit_x = x + max_w;
    bool clipped = (text_w > max_w) && (max_w >= 14);
    int ell_limit = clipped ? (limit_x - 8) : limit_x;

    const char *p = utf8;
    while (*p)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int adv = 6;
        const uint8_t *rows = lookup_glyph5x7(cp, &adv);
        if (cur_x + (adv - 1) > ell_limit)
        {
            if (clipped)
            {
                int dot_adv = 4;
                const uint8_t *dot = lookup_glyph5x7('.', &dot_adv);
                draw_glyph5x7(c, cur_x, y, dot, fg);
                draw_glyph5x7(c, cur_x + dot_adv, y, dot, fg);
            }
            break;
        }
        draw_glyph5x7(c, cur_x, y, rows, fg);
        cur_x += adv;
    }
}

void rg_ui_draw_text_micro(rg_ui_canvas_t *c, int x, int y, int max_w, const char *utf8,
                           uint16_t fg, rg_ui_align_t align)
{
    if (!c || !c->pixels || !utf8 || !*utf8)
        return;

    int text_w = rg_ui_measure_text_micro(utf8);
    int cur_x = x;

    if (max_w > 0)
    {
        if (align == RG_UI_ALIGN_CENTER && text_w < max_w)
            cur_x = x + (max_w - text_w) / 2;
        else if (align == RG_UI_ALIGN_RIGHT && text_w < max_w)
            cur_x = x + (max_w - text_w);
    }
    else
    {
        max_w = c->width - x;
    }

    int limit_x = x + max_w;
    bool clipped = (text_w > max_w) && (max_w >= 10);
    int ell_limit = clipped ? (limit_x - 6) : limit_x;

    const char *p = utf8;
    while (*p)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int adv = 5;
        const uint8_t *rows = lookup_glyph4x6(cp, &adv);
        if (cur_x + (adv - 1) > ell_limit)
        {
            if (clipped)
            {
                int dot_adv = 3;
                const uint8_t *dot = lookup_glyph4x6('.', &dot_adv);
                draw_glyph4x6(c, cur_x, y, dot, fg);
                draw_glyph4x6(c, cur_x + dot_adv, y, dot, fg);
            }
            break;
        }
        draw_glyph4x6(c, cur_x, y, rows, fg);
        cur_x += adv;
    }
}

int rg_ui_draw_text_wrapped(rg_ui_canvas_t *c, int x, int y, int max_w, int line_h,
                            int max_lines, const char *utf8, uint16_t fg)
{
    if (!c || !utf8 || !*utf8 || max_lines <= 0 || max_w <= 6)
        return 0;

    char line[96];
    const char *p = utf8;
    int lines = 0;

    while (*p && lines < max_lines)
    {
        int len = 0;
        int w = 0;
        int last_space_len = -1;
        const char *last_space_ptr = NULL;

        while (*p)
        {
            const char *cur_start = p;
            int cp = rg_utf8_decode(&p);
            if (cp <= 0)
                continue;
            if (cp == '\n')
                break;

            int adv = 6;
            lookup_glyph5x7(cp, &adv);

            if (w + (adv - 1) > max_w)
            {
                if (lines + 1 < max_lines && last_space_len > 0)
                {
                    len = last_space_len;
                    p = last_space_ptr;
                }
                else
                {
                    p = cur_start;
                }
                break;
            }

            if (cp == ' ')
            {
                last_space_len = len;
                last_space_ptr = p;
            }

            if (len < (int)sizeof(line) - 5)
            {
                size_t bytes = (size_t)(p - cur_start);
                memcpy(&line[len], cur_start, bytes);
                len += (int)bytes;
                w += adv;
            }
        }

        while (len > 0 && line[len - 1] == ' ')
            len--;
        line[len] = '\0';

        // On the final line, if more text remains, let draw_text add ellipsis if needed
        if (lines == max_lines - 1 && *p && len < (int)sizeof(line) - 3)
        {
            line[len++] = '.';
            line[len++] = '.';
            line[len] = '\0';
        }

        rg_ui_draw_text(c, x, y + lines * line_h, max_w, line, fg, RG_UI_ALIGN_LEFT);
        lines++;
        while (*p == ' ')
            p++;
    }

    return lines;
}

void rg_ui_blit_image_fit(rg_ui_canvas_t *c, int x, int y, int w, int h, const rg_image_t *img)
{
    if (!c || !c->pixels || !img || !img->data || img->width <= 0 || img->height <= 0 || w <= 0 || h <= 0)
        return;

    int draw_w = w;
    int draw_h = (img->height * w) / img->width;
    if (draw_h > h)
    {
        draw_h = h;
        draw_w = (img->width * h) / img->height;
    }
    if (draw_w < 1) draw_w = 1;
    if (draw_h < 1) draw_h = 1;

    int dst_x0 = x + (w - draw_w) / 2;
    int dst_y0 = y + (h - draw_h) / 2;
    int stride_px = img->stride / 2;
    const uint16_t *src_base = (const uint16_t *)img->data;

    for (int dy = 0; dy < draw_h; ++dy)
    {
        int py = dst_y0 + dy;
        if ((unsigned)py >= (unsigned)c->height)
            continue;
        int sy = (dy * img->height) / draw_h;
        const uint16_t *src_row = &src_base[sy * stride_px];
        uint16_t *dst_row = &c->pixels[py * c->width];

        for (int dx = 0; dx < draw_w; ++dx)
        {
            int px = dst_x0 + dx;
            if ((unsigned)px >= (unsigned)c->width)
                continue;
            int sx = (dx * img->width) / draw_w;
            uint16_t pix = src_row[sx];
            if (pix != C_TRANSPARENT)
                dst_row[px] = pix;
        }
    }
}

int rg_ui_tr_fold_lower(int cp)
{
    if (cp >= 'A' && cp <= 'Z')
        return cp + ('a' - 'A');
    switch (cp)
    {
        case 0x00C7: case 0x00E7: return 'c'; // Ç ç
        case 0x011E: case 0x011F: return 'g'; // Ğ ğ
        case 0x0130: case 0x0131: return 'i'; // İ ı
        case 0x00D6: case 0x00F6: return 'o'; // Ö ö
        case 0x015E: case 0x015F: return 's'; // Ş ş
        case 0x00DC: case 0x00FC: return 'u'; // Ü ü
        default: return cp;
    }
}

bool rg_ui_str_contains_folded(const char *haystack, const char *needle_folded)
{
    if (!needle_folded || !*needle_folded)
        return true;
    if (!haystack || !*haystack)
        return false;

    char folded_hay[160];
    int len = 0;
    const char *p = haystack;
    while (*p && len < (int)sizeof(folded_hay) - 1)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int f = rg_ui_tr_fold_lower(cp);
        if (f >= 0x20 && f <= 0x7E)
            folded_hay[len++] = (char)f;
    }
    folded_hay[len] = '\0';
    return strstr(folded_hay, needle_folded) != NULL;
}

#endif // RG_TARGET_OLIMEX_FABGL
