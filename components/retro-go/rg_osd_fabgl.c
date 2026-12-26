#include "rg_system.h"
#include "rg_ui_fabgl.h"
#include "rg_osd_fabgl.h"

#ifdef RG_TARGET_OLIMEX_FABGL

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OSD_X 16
#define OSD_Y 14
#define OSD_W 288
#define OSD_H 212

#define PICK_X 24
#define PICK_Y 32
#define PICK_W 272
#define PICK_H 176

static bool pt_in(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < (x + w) && py >= y && py < (y + h);
}

typedef struct
{
    uint32_t prev;
    int64_t repeat_due_us;
} osd_bt_nav_t;

static uint32_t poll_bt_nav(osd_bt_nav_t *nav, uint32_t *out_edge)
{
    uint32_t now_bt = rg_input_get_bt_gamepad();
    uint32_t edge = now_bt & ~nav->prev;
    uint32_t act = edge;
    nav->prev = now_bt;

    const uint32_t rep_mask = RG_KEY_UP | RG_KEY_DOWN | RG_KEY_LEFT | RG_KEY_RIGHT;
    int64_t now = rg_system_timer();
    if (edge & rep_mask)
        nav->repeat_due_us = now + 350000;
    else if ((now_bt & rep_mask) && now >= nav->repeat_due_us)
    {
        act |= (now_bt & rep_mask);
        nav->repeat_due_us = now + 100000;
    }

    if (out_edge)
        *out_edge = edge;
    return act;
}

static void drain_input(rg_mouse_t *out_mouse, osd_bt_nav_t *bt_nav)
{
    rg_kbd_event_t ev;
    rg_input_wait_for_key(RG_KEY_ALL, false, 600);
    while (rg_input_pop_key_event(&ev)) {}

    rg_mouse_t m = {0};
    int wait_ms = 0;
    while (rg_input_get_mouse(&m, true) && (m.buttons & (RG_MOUSE_BTN_LEFT | RG_MOUSE_BTN_RIGHT)) && wait_ms < 400)
    {
        rg_task_delay(15);
        wait_ms += 15;
    }
    rg_input_get_mouse(&m, true);
    if (out_mouse)
        *out_mouse = m;
    if (bt_nav)
    {
        bt_nav->prev = rg_input_get_bt_gamepad();
        bt_nav->repeat_due_us = rg_system_timer() + 350000;
    }
    rg_input_consume_hotkey(0xFFFF);
}

static rg_image_t *load_slot_preview(const rg_emu_states_t *states, int slot_id)
{
    if (!states || slot_id < 0 || (size_t)slot_id >= states->total)
        return NULL;
    if (!states->slots[slot_id].is_used || !states->slots[slot_id].preview[0])
        return NULL;
    return rg_surface_load_image_file(states->slots[slot_id].preview, 0);
}

static const char *scaling_label(display_scaling_t s)
{
    switch (s)
    {
        case RG_DISPLAY_SCALING_OFF:  return "Original";
        case RG_DISPLAY_SCALING_FIT:  return "Fit";
        case RG_DISPLAY_SCALING_FULL: return "Full";
        case RG_DISPLAY_SCALING_ZOOM: return "Zoom";
        default:                      return "?";
    }
}

/* ---------------- Save State Visual Slot Picker ---------------- */

static void draw_slot_picker(rg_ui_canvas_t *c, const rg_ui_theme_t *t, const char *title,
                             const rg_emu_states_t *states, const rg_image_t *preview,
                             int sel_slot, int hover_item)
{
    rg_ui_draw_frame(c, 0, 0, c->width, c->height, t->border, t->bg_card, true);
    rg_ui_fill_rect(c, 1, 1, c->width - 2, 18, t->bg_bar);
    rg_ui_draw_hline(c, 1, 19, c->width - 2, t->border_dim);

    rg_ui_fill_pill(c, 5, 4, 68, 12, t->accent, 0, false);
    rg_ui_draw_text(c, 5, 6, 68, "RETRO-GAMER", t->accent_fg, RG_UI_ALIGN_CENTER);
    rg_ui_draw_text(c, 79, 6, c->width - 85, title ?: "Pick Save Slot", t->text_pri, RG_UI_ALIGN_LEFT);

    // 4 slot rows on left (x=6..126)
    for (int i = 0; i < 4; ++i)
    {
        int ry = 25 + i * 24;
        bool is_sel = (i == sel_slot);
        bool is_hov = (i == hover_item);
        bool used = states->slots[i].is_used;
        bool last = states->slots[i].is_lastused;

        uint16_t fill = is_sel ? t->bg_sel : (is_hov ? t->bg_hover : t->bg_bar);
        uint16_t brd  = is_sel ? t->accent : t->border_dim;
        rg_ui_fill_pill(c, 6, ry, 118, 21, fill, brd, true);
        if (is_sel)
            rg_ui_fill_rect(c, 7, ry + 3, 2, 15, t->accent);

        char label[32];
        snprintf(label, sizeof(label), "Slot %d%s", i, last ? " *" : "");
        rg_ui_draw_text(c, 13, ry + 4, 72, label, is_sel ? t->text_pri : t->text_sec, RG_UI_ALIGN_LEFT);

        char meta[24];
        if (used)
            snprintf(meta, sizeof(meta), "%d KB", (int)((states->slots[i].size + 1023) / 1024));
        else
            strcpy(meta, "Empty");
        rg_ui_draw_text_micro(c, 13, ry + 13, 104, used ? (last ? "Last Save" : "Used") : "Empty Slot",
                              used ? t->ok : t->text_muted, RG_UI_ALIGN_LEFT);
        if (used)
            rg_ui_draw_text_micro(c, 78, ry + 6, 40, meta, t->text_sec, RG_UI_ALIGN_RIGHT);
    }

    // Bottom buttons under slots
    rg_ui_fill_pill(c, 6, 127, 57, 19, hover_item == 10 ? t->accent : t->bg_sel, t->accent, true);
    rg_ui_draw_text(c, 6, 133, 57, "Select", hover_item == 10 ? t->accent_fg : t->text_pri, RG_UI_ALIGN_CENTER);

    rg_ui_fill_pill(c, 67, 127, 57, 19, hover_item == 11 ? t->danger : t->bg_bar, t->border, true);
    rg_ui_draw_text(c, 67, 133, 57, "Cancel", hover_item == 11 ? t->accent_fg : t->text_sec, RG_UI_ALIGN_CENTER);

    // Right preview frame (x=130..265, y=25..146)
    rg_ui_draw_frame(c, 130, 25, 135, 121, t->border, t->bg_input, true);
    if (preview)
    {
        rg_ui_blit_image_fit(c, 132, 27, 131, 104, preview);
        char info[32];
        snprintf(info, sizeof(info), "Slot %d Preview", sel_slot);
        rg_ui_draw_text_micro(c, 132, 136, 131, info, t->text_sec, RG_UI_ALIGN_CENTER);
    }
    else
    {
        rg_ui_draw_text(c, 134, 72, 127, states->slots[sel_slot].is_used ? "No Preview" : "Slot Empty",
                        t->text_muted, RG_UI_ALIGN_CENTER);
    }

    // Footer hint
    rg_ui_fill_rect(c, 1, c->height - 17, c->width - 2, 16, t->bg_bar);
    rg_ui_draw_hline(c, 1, c->height - 18, c->width - 2, t->border_dim);
    rg_ui_draw_text_micro(c, 6, c->height - 12, c->width - 12,
                          "Up/Dn: Slot | Ent/Clk: Select | ESC/RClk: Cancel",
                          t->text_muted, RG_UI_ALIGN_CENTER);
}

int rg_osd_fabgl_slot_picker(const char *title, const char *rom_path)
{
    rg_emu_states_t *states = rg_emu_get_states(rom_path, 4);
    if (!states)
        return -1;

    uint16_t *buf = rg_alloc(PICK_W * PICK_H * 2, MEM_SLOW);
    rg_ui_canvas_t canvas = { .pixels = buf, .width = PICK_W, .height = PICK_H };
    const rg_ui_theme_t *t = rg_ui_get_theme();

    int sel = states->lastused ? states->lastused->id : 0;
    int prev_loaded = -1;
    rg_image_t *preview = NULL;
    int hover = -1;
    int result = -1;
    bool prev_cur = rg_vga_get_cursor_visible();

    rg_mouse_t m = {0};
    osd_bt_nav_t bt_nav = {0};
    drain_input(&m, &bt_nav);
    uint8_t prev_btn = m.buttons;
    rg_vga_set_cursor(true, m.x, m.y);

    bool dirty = true;
    int last_clicked_slot = -1;
    int64_t last_click_us = 0;

    while (true)
    {
        if (sel != prev_loaded)
        {
            rg_surface_free(preview);
            preview = load_slot_preview(states, sel);
            prev_loaded = sel;
            dirty = true;
        }

        if (dirty)
        {
            draw_slot_picker(&canvas, t, title, states, preview, sel, hover);
            rg_display_write_rect(PICK_X, PICK_Y, PICK_W, PICK_H, PICK_W * 2, buf, 0);
            dirty = false;
        }

        rg_input_read_gamepad();

        bool done = false;
        rg_kbd_event_t ev;
        while (rg_input_pop_key_event(&ev))
        {
            if (!ev.pressed)
                continue;
            if (ev.scancode == 0x0175) { sel = (sel + 3) % 4; }
            else if (ev.scancode == 0x0172) { sel = (sel + 1) % 4; }
            else if (ev.scancode == 0x005A || ev.scancode == 0x015A || ev.ascii == ' ') { result = sel; done = true; break; }
            else if (ev.scancode == 0x0076 || ev.scancode == 0x0066) { result = -1; done = true; break; }
            else if (ev.ascii >= '0' && ev.ascii <= '3') { sel = ev.ascii - '0'; }
        }
        if (done)
            break;

        {
            uint32_t bt_edge = 0;
            uint32_t bt_act = poll_bt_nav(&bt_nav, &bt_edge);
            if (bt_act & RG_KEY_UP)      { sel = (sel + 3) % 4; }
            else if (bt_act & RG_KEY_DOWN) { sel = (sel + 1) % 4; }
            if (bt_edge & (RG_KEY_A | RG_KEY_START)) { result = sel; break; }
            if (bt_edge & (RG_KEY_B | RG_KEY_MENU | RG_KEY_OPTION)) { result = -1; break; }
        }

        if (rg_input_get_mouse(&m, true))
        {
            rg_vga_set_cursor(true, m.x, m.y);
            int lx = m.x - PICK_X;
            int ly = m.y - PICK_Y;

            int new_hover = -1;
            for (int i = 0; i < 4; ++i)
            {
                if (pt_in(lx, ly, 6, 25 + i * 24, 118, 21))
                    new_hover = i;
            }
            if (pt_in(lx, ly, 6, 127, 57, 19))
                new_hover = 10;
            else if (pt_in(lx, ly, 67, 127, 57, 19))
                new_hover = 11;

            if ((m.dx != 0 || m.dy != 0) && new_hover != hover)
            {
                hover = new_hover;
                if (hover >= 0 && hover < 4)
                    sel = hover;
                dirty = true;
            }
            if (m.wheel_delta > 0) sel = (sel + 3) % 4;
            else if (m.wheel_delta < 0) sel = (sel + 1) % 4;

            uint8_t pressed_btn = (m.buttons & ~prev_btn) | m.clicked;
            prev_btn = m.buttons;

            if (pressed_btn & RG_MOUSE_BTN_RIGHT)
            {
                result = -1;
                break;
            }
            if (pressed_btn & RG_MOUSE_BTN_LEFT)
            {
                if (!pt_in(m.x, m.y, PICK_X, PICK_Y, PICK_W, PICK_H))
                {
                    result = -1;
                    break;
                }
                if (new_hover >= 0 && new_hover < 4)
                {
                    int64_t now = rg_system_timer();
                    if (last_clicked_slot == new_hover && (now - last_click_us) < 450000)
                    {
                        result = sel;
                        break;
                    }
                    sel = new_hover;
                    last_clicked_slot = new_hover;
                    last_click_us = now;
                }
                else if (new_hover == 10)
                {
                    result = sel;
                    break;
                }
                else if (new_hover == 11)
                {
                    result = -1;
                    break;
                }
            }
        }

        rg_task_delay(15);
        rg_system_tick(0);
    }

    drain_input(NULL, NULL);
    rg_vga_set_cursor(prev_cur, m.x, m.y);
    rg_surface_free(preview);
    free(buf);
    free(states);
    rg_display_force_redraw();
    return result;
}

/* ---------------- Modern In-Game OSD ---------------- */

enum
{
    OSD_ROW_RESUME = 0,
    OSD_ROW_SLOT,
    OSD_ROW_SAVE,
    OSD_ROW_LOAD,
    OSD_ROW_SCALING,
    OSD_ROW_DITHER,
    OSD_ROW_CRT,
    OSD_ROW_VOLUME,
    OSD_ROW_SPEED,
    OSD_ROW_MP_MODE,
    OSD_ROW_EMU_OPTS,
    OSD_ROW_RESET,
    OSD_ROW_QUIT,
    OSD_ROW_COUNT
};

static const char *s_osd_labels[OSD_ROW_COUNT] = {
    "Resume",
    "Save Slot",
    "Save State",
    "Load State",
    "Scaling",
    "VGA Dither",
    "CRT TV",
    "Volume",
    "Turbo / Speed",
    "2P Control",
    "Palette & Emu",
    "Reset",
    "Main Menu",
};

static const char *crt_label(rg_crt_mode_t mode)
{
    switch (mode)
    {
        case RG_CRT_SCANLINES: return "Scanlines";
        case RG_CRT_WARM:      return "CRT Warm";
        case RG_CRT_GRILLE:    return "CRT Grille";
        default:               return "Off";
    }
}

// Interactive hit IDs beyond OSD_ROW_COUNT
enum
{
    OSD_HIT_SLOT_BTN0 = 100,
    OSD_HIT_SLOT_BTN1 = 101,
    OSD_HIT_SLOT_BTN2 = 102,
    OSD_HIT_SLOT_BTN3 = 103,
    OSD_HIT_QUICK_SAVE = 110,
    OSD_HIT_QUICK_LOAD = 111,
    OSD_HIT_SAVE_QUIT  = 112,
};

static void draw_game_osd(rg_ui_canvas_t *c, const rg_ui_theme_t *t, const rg_app_t *app,
                          const rg_emu_states_t *states, const rg_image_t *preview,
                          int sel, int hover, int active_slot, bool hard_reset,
                          bool has_emu_opts, const char *toast)
{
    rg_stats_t stats = rg_system_get_stats();
    rg_ui_draw_frame(c, 0, 0, c->width, c->height, t->border, t->bg_card, true);

    // Header
    rg_ui_fill_rect(c, 1, 1, c->width - 2, 18, t->bg_bar);
    rg_ui_draw_hline(c, 1, 19, c->width - 2, t->border_dim);
    rg_ui_fill_pill(c, 5, 4, 66, 12, t->accent, 0, false);
    rg_ui_draw_text(c, 5, 6, 66, "RETRO-GAMER", t->accent_fg, RG_UI_ALIGN_CENTER);

    // ROM name (strip extension for clean display)
    char rom_name[48];
    const char *base = (app->romPath && *app->romPath) ? rg_basename(app->romPath) : (app->name ?: "Game");
    snprintf(rom_name, sizeof(rom_name), "%s", base);
    char *dot = strrchr(rom_name, '.');
    if (dot && dot != rom_name)
        *dot = '\0';
    rg_ui_draw_text(c, 75, 6, 145, rom_name, t->text_pri, RG_UI_ALIGN_LEFT);

    char perf[28];
    snprintf(perf, sizeof(perf), "%dFPS %.1fM", (int)roundf(stats.totalFPS), stats.freeMemoryExt / (1024.0f * 1024.0f));
    rg_ui_draw_text_micro(c, 222, 7, 61, perf, t->text_sec, RG_UI_ALIGN_RIGHT);

    // Left menu rows (x=5..164, y=22..190, 13 * 13px = 169px)
    bool slot_used = states && states->slots[active_slot].is_used;
    for (int i = 0; i < OSD_ROW_COUNT; ++i)
    {
        int ry = 22 + i * 13;
        bool is_sel = (i == sel);
        bool is_hov = (i == hover);
        bool disabled = (i == OSD_ROW_LOAD && !slot_used) || (i == OSD_ROW_EMU_OPTS && !has_emu_opts);

        uint16_t fill = is_sel ? t->bg_sel : (is_hov ? t->bg_hover : t->bg_card);
        rg_ui_fill_rect(c, 5, ry, 159, 12, fill);
        if (is_sel)
            rg_ui_fill_rect(c, 5, ry + 1, 2, 10, t->accent);

        uint16_t fg = disabled ? t->text_muted : (is_sel ? t->text_pri : t->text_sec);
        if (i == OSD_ROW_QUIT && !disabled)
            fg = is_sel ? t->danger : t->text_sec;

        char label_buf[24];
        if (i == OSD_ROW_RESUME)
            snprintf(label_buf, sizeof(label_buf), "▶ %s", s_osd_labels[i]);
        else
            snprintf(label_buf, sizeof(label_buf), "%s", s_osd_labels[i]);

        rg_ui_draw_text(c, 10, ry + 2, 94, label_buf, fg, RG_UI_ALIGN_LEFT);

        // Right value column (x=100..161)
        char val[20] = "";
        uint16_t vfg = is_sel ? t->accent : t->text_sec;
        switch (i)
        {
            case OSD_ROW_SLOT:
                snprintf(val, sizeof(val), "< %d >", active_slot);
                break;
            case OSD_ROW_SCALING:
                snprintf(val, sizeof(val), "%s", scaling_label(rg_display_get_scaling()));
                break;
            case OSD_ROW_DITHER:
                snprintf(val, sizeof(val), "%s", rg_display_get_dithering() ? "On" : "Off");
                vfg = rg_display_get_dithering() ? t->ok : t->text_muted;
                break;
            case OSD_ROW_CRT:
                snprintf(val, sizeof(val), "%s", crt_label(rg_display_get_crt_mode()));
                vfg = (rg_display_get_crt_mode() != RG_CRT_OFF) ? t->ok : t->text_muted;
                break;
            case OSD_ROW_VOLUME:
            {
                int vol = rg_audio_get_volume();
                int base_w = (RG_MIN(vol, 100) * 32) / 100;
                rg_ui_draw_frame(c, 106, ry + 3, 34, 6, (vol > 100) ? t->warn : t->border, t->bg_input, true);
                if (base_w > 0)
                    rg_ui_fill_rect(c, 107, ry + 4, base_w, 4, t->accent);
                if (vol > 100)
                {
                    int boost_w = ((RG_MIN(vol, 300) - 100) * 32) / 200;
                    if (boost_w > 0)
                        rg_ui_fill_rect(c, 107, ry + 4, boost_w, 4, t->warn);
                    vfg = t->warn;
                }
                snprintf(val, sizeof(val), "%d%%", vol);
                rg_ui_draw_text_micro(c, 141, ry + 4, 21, val, vfg, RG_UI_ALIGN_RIGHT);
                val[0] = '\0';
                break;
            }
            case OSD_ROW_SPEED:
                snprintf(val, sizeof(val), "%.1fx", rg_system_get_app_speed());
                break;
            case OSD_ROW_MP_MODE:
                snprintf(val, sizeof(val), "%s", rg_input_get_mp_mode_name(rg_input_get_mp_mode()));
                break;
            case OSD_ROW_EMU_OPTS:
                strcpy(val, has_emu_opts ? "Open >" : "-");
                if (!has_emu_opts) vfg = t->text_muted;
                break;
            case OSD_ROW_RESET:
                strcpy(val, hard_reset ? "Hard" : "Soft");
                break;
        }
        if (val[0])
            rg_ui_draw_text(c, 100, ry + 2, 61, val, vfg, RG_UI_ALIGN_RIGHT);
    }

    // Vertical divider
    rg_ui_draw_vline(c, 166, 22, OSD_H - 40, t->border_dim);

    // Right panel: 4 slot selector pills (x=170..283, y=23..37)
    for (int s = 0; s < 4; ++s)
    {
        int bx = 170 + s * 29;
        bool act = (s == active_slot);
        bool used = states && states->slots[s].is_used;
        bool hov = (hover == OSD_HIT_SLOT_BTN0 + s);
        uint16_t fill = act ? t->accent : (hov ? t->bg_hover : t->bg_bar);
        uint16_t brd  = act ? t->accent : (used ? t->ok : t->border_dim);
        rg_ui_fill_pill(c, bx, 23, 26, 14, fill, brd, true);

        char sbuf[4];
        snprintf(sbuf, sizeof(sbuf), "%d", s);
        rg_ui_draw_text(c, bx, 26, 26, sbuf, act ? t->accent_fg : (used ? t->text_pri : t->text_muted), RG_UI_ALIGN_CENTER);
        if (used && !act)
            rg_ui_fill_rect(c, bx + 20, 26, 3, 3, t->ok);
    }

    // Save preview box (x=170..283, y=41..127 -> 114x87)
    rg_ui_draw_frame(c, 170, 41, 113, 86, t->border, t->bg_input, true);
    if (preview)
        rg_ui_blit_image_fit(c, 172, 43, 109, 82, preview);
    else
        rg_ui_draw_text(c, 172, 80, 109, slot_used ? "No Preview" : "Slot Empty", t->text_muted, RG_UI_ALIGN_CENTER);

    // Slot status or feedback toast (y=131..147)
    rg_ui_fill_rect(c, 170, 130, 113, 16, t->bg_bar);
    if (toast && toast[0])
    {
        rg_ui_draw_text(c, 172, 134, 109, toast, t->ok, RG_UI_ALIGN_CENTER);
    }
    else
    {
        char st[32];
        if (slot_used)
            snprintf(st, sizeof(st), "Slot %d%s (%d KB)", active_slot,
                     states->slots[active_slot].is_lastused ? "*" : "",
                     (int)((states->slots[active_slot].size + 1023) / 1024));
        else
            snprintf(st, sizeof(st), "Slot %d: Empty", active_slot);
        rg_ui_draw_text_micro(c, 172, 135, 109, st, slot_used ? t->text_pri : t->text_muted, RG_UI_ALIGN_CENTER);
    }

    // Quick action buttons (y=150..168 and y=172..188)
    uint16_t sav_fill = (hover == OSD_HIT_QUICK_SAVE) ? t->accent : t->bg_sel;
    uint16_t sav_fg   = (hover == OSD_HIT_QUICK_SAVE) ? t->accent_fg : t->text_pri;
    rg_ui_fill_pill(c, 170, 150, 55, 18, sav_fill, t->accent, true);
    rg_ui_draw_text(c, 170, 155, 55, "Save", sav_fg, RG_UI_ALIGN_CENTER);

    uint16_t lod_fill = (slot_used && hover == OSD_HIT_QUICK_LOAD) ? t->ok : (slot_used ? t->bg_sel : t->bg_bar);
    uint16_t lod_fg   = !slot_used ? t->text_muted : ((hover == OSD_HIT_QUICK_LOAD) ? t->accent_fg : t->text_pri);
    rg_ui_fill_pill(c, 228, 150, 55, 18, lod_fill, slot_used ? t->ok : t->border_dim, true);
    rg_ui_draw_text(c, 228, 155, 55, "Load", lod_fg, RG_UI_ALIGN_CENTER);

    uint16_t sq_fill = (hover == OSD_HIT_SAVE_QUIT) ? t->warn : t->bg_bar;
    uint16_t sq_fg   = (hover == OSD_HIT_SAVE_QUIT) ? t->accent_fg : t->text_sec;
    rg_ui_fill_pill(c, 170, 172, 113, 16, sq_fill, t->border, true);
    rg_ui_draw_text(c, 170, 176, 113, "Save & Quit", sq_fg, RG_UI_ALIGN_CENTER);

    // Footer hints
    rg_ui_fill_rect(c, 1, OSD_H - 17, OSD_W - 2, 16, t->bg_bar);
    rg_ui_draw_hline(c, 1, OSD_H - 18, OSD_W - 2, t->border_dim);
    rg_ui_draw_text_micro(c, 6, OSD_H - 12, OSD_W - 12,
                          "Arrows: Nav | L/R: Adj | Ent/Clk: Apply | ESC/RClk: Back",
                          t->text_muted, RG_UI_ALIGN_CENTER);
}

static bool adjust_row(int row, int dir, int *active_slot, bool *hard_reset, bool *need_redim,
                       char *toast, size_t toast_len, int64_t *toast_until)
{
    switch (row)
    {
        case OSD_ROW_SLOT:
            *active_slot = (*active_slot + dir + 4) % 4;
            return true;
        case OSD_ROW_SCALING:
        {
            int s = (int)rg_display_get_scaling() + dir;
            if (s < 0) s = RG_DISPLAY_SCALING_COUNT - 1;
            else if (s >= RG_DISPLAY_SCALING_COUNT) s = 0;
            rg_display_set_scaling((display_scaling_t)s);
            rg_display_force_redraw();
            *need_redim = true;
            return true;
        }
        case OSD_ROW_DITHER:
            rg_display_set_dithering(!rg_display_get_dithering());
            *need_redim = true;
            return true;
        case OSD_ROW_CRT:
        {
            int m = ((int)rg_display_get_crt_mode() + dir + RG_CRT_COUNT) % RG_CRT_COUNT;
            rg_display_set_crt_mode((rg_crt_mode_t)m);
            *need_redim = true;
            return true;
        }
        case OSD_ROW_VOLUME:
        {
            int v = rg_audio_get_volume();
            if (dir > 0)
            {
                if (v < 100)
                    v = ((v / 5) + 1) * 5;
                else
                    v = ((v / 25) + 1) * 25;
            }
            else if (dir < 0)
            {
                if (v > 100)
                {
                    v = ((v - 1) / 25) * 25;
                    if (v < 100) v = 100;
                }
                else
                {
                    v = ((v - 1) / 5) * 5;
                }
            }
            if (v < 0) v = 0;
            if (v > 300) v = 300;
            rg_audio_set_volume(v);
            return true;
        }
        case OSD_ROW_SPEED:
        {
            float sp = rg_system_get_app_speed() + dir * 0.5f;
            rg_system_set_app_speed(sp);
            return true;
        }
        case OSD_ROW_MP_MODE:
        {
            int m_idx = ((int)rg_input_get_mp_mode() + dir + RG_MP_MODE_COUNT) % RG_MP_MODE_COUNT;
            rg_input_set_mp_mode((rg_mp_mode_t)m_idx);
            if (toast && toast_len > 0)
            {
                rg_input_format_mp_route(toast, toast_len);
                if (toast_until)
                    *toast_until = rg_system_timer() + 2000000;
            }
            return true;
        }
        case OSD_ROW_RESET:
            *hard_reset = !(*hard_reset);
            return true;
    }
    return false;
}

void rg_osd_fabgl_game_menu(void)
{
    const rg_app_t *app = rg_system_get_app();
    const char *rom_path = app->romPath;
    bool has_emu_opts = (app->handlers.options != NULL);

    rg_audio_set_mute(true);
    rg_display_sync(true);
    rg_vga_dim_framebuffer();

    uint16_t *buf = rg_alloc(OSD_W * OSD_H * 2, MEM_SLOW);
    rg_ui_canvas_t canvas = { .pixels = buf, .width = OSD_W, .height = OSD_H };
    const rg_ui_theme_t *t = rg_ui_get_theme();

    rg_emu_states_t *states = (rom_path && *rom_path) ? rg_emu_get_states(rom_path, 4) : NULL;
    int active_slot = (states && states->lastused) ? states->lastused->id : 0;
    int loaded_slot = -1;
    rg_image_t *preview = NULL;

    int sel = OSD_ROW_RESUME;
    int hover = -1;
    bool hard_reset = false;
    bool dirty = true;
    bool need_redim = false;
    char toast[32] = "";
    int64_t toast_until = 0;

    rg_mouse_t m = {0};
    osd_bt_nav_t bt_nav = {0};
    drain_input(&m, &bt_nav);
    uint8_t prev_btn = m.buttons;
    rg_vga_set_cursor(true, m.x, m.y);

    while (true)
    {
        if (toast[0] && rg_system_timer() >= toast_until)
        {
            toast[0] = '\0';
            dirty = true;
        }

        if (active_slot != loaded_slot)
        {
            rg_surface_free(preview);
            preview = load_slot_preview(states, active_slot);
            loaded_slot = active_slot;
            dirty = true;
        }

        if (need_redim)
        {
            rg_vga_dim_framebuffer();
            need_redim = false;
            dirty = true;
        }

        if (dirty)
        {
            draw_game_osd(&canvas, t, app, states, preview, sel, hover, active_slot, hard_reset, has_emu_opts, toast);
            rg_display_write_rect(OSD_X, OSD_Y, OSD_W, OSD_H, OSD_W * 2, buf, 0);
            dirty = false;
        }

        rg_input_read_gamepad();

        int action_id = -1;
        bool exit_osd = false;

        rg_kbd_event_t ev;
        while (rg_input_pop_key_event(&ev))
        {
            if (!ev.pressed)
                continue;
            if (ev.scancode == 0x0175) { sel = (sel + OSD_ROW_COUNT - 1) % OSD_ROW_COUNT; dirty = true; }
            else if (ev.scancode == 0x0172) { sel = (sel + 1) % OSD_ROW_COUNT; dirty = true; }
            else if (ev.scancode == 0x016B) { if (adjust_row(sel, -1, &active_slot, &hard_reset, &need_redim, toast, sizeof(toast), &toast_until)) dirty = true; }
            else if (ev.scancode == 0x0174) { if (adjust_row(sel, 1, &active_slot, &hard_reset, &need_redim, toast, sizeof(toast), &toast_until)) dirty = true; }
            else if (ev.scancode == 0x005A || ev.scancode == 0x015A || ev.ascii == ' ') { action_id = sel; break; }
            else if (ev.scancode == 0x0076) { exit_osd = true; break; }
            else if (ev.ascii >= '0' && ev.ascii <= '3') { active_slot = ev.ascii - '0'; }
        }
        if (exit_osd)
            break;

        {
            uint32_t bt_edge = 0;
            uint32_t bt_act = poll_bt_nav(&bt_nav, &bt_edge);
            if (bt_act & RG_KEY_UP)
            {
                sel = (sel + OSD_ROW_COUNT - 1) % OSD_ROW_COUNT;
                dirty = true;
            }
            else if (bt_act & RG_KEY_DOWN)
            {
                sel = (sel + 1) % OSD_ROW_COUNT;
                dirty = true;
            }
            else if (bt_act & RG_KEY_LEFT)
            {
                if (adjust_row(sel, -1, &active_slot, &hard_reset, &need_redim, toast, sizeof(toast), &toast_until))
                    dirty = true;
            }
            else if (bt_act & RG_KEY_RIGHT)
            {
                if (adjust_row(sel, 1, &active_slot, &hard_reset, &need_redim, toast, sizeof(toast), &toast_until))
                    dirty = true;
            }
            if (bt_edge & (RG_KEY_A | RG_KEY_START))
                action_id = sel;
            else if (bt_edge & (RG_KEY_B | RG_KEY_MENU | RG_KEY_OPTION))
                break;
        }

        if (rg_input_get_mouse(&m, true))
        {
            rg_vga_set_cursor(true, m.x, m.y);
            int lx = m.x - OSD_X;
            int ly = m.y - OSD_Y;

            int new_hover = -1;
            if (pt_in(lx, ly, 5, 22, 159, OSD_ROW_COUNT * 13))
                new_hover = (ly - 22) / 13;
            else
            {
                for (int s = 0; s < 4; ++s)
                {
                    if (pt_in(lx, ly, 170 + s * 29, 23, 26, 14))
                        new_hover = OSD_HIT_SLOT_BTN0 + s;
                }
                if (pt_in(lx, ly, 170, 150, 55, 18))      new_hover = OSD_HIT_QUICK_SAVE;
                else if (pt_in(lx, ly, 228, 150, 55, 18)) new_hover = OSD_HIT_QUICK_LOAD;
                else if (pt_in(lx, ly, 170, 172, 113, 16)) new_hover = OSD_HIT_SAVE_QUIT;
            }

            if ((m.dx != 0 || m.dy != 0) && new_hover != hover)
            {
                hover = new_hover;
                if (hover >= 0 && hover < OSD_ROW_COUNT)
                    sel = hover;
                dirty = true;
            }

            if (m.wheel_delta > 0)
            {
                sel = (sel + OSD_ROW_COUNT - 1) % OSD_ROW_COUNT;
                dirty = true;
            }
            else if (m.wheel_delta < 0)
            {
                sel = (sel + 1) % OSD_ROW_COUNT;
                dirty = true;
            }

            uint8_t pressed_btn = (m.buttons & ~prev_btn) | m.clicked;
            prev_btn = m.buttons;

            if (pressed_btn & RG_MOUSE_BTN_RIGHT)
                break;

            if (pressed_btn & RG_MOUSE_BTN_LEFT)
            {
                if (!pt_in(m.x, m.y, OSD_X, OSD_Y, OSD_W, OSD_H))
                    break;
                if (new_hover >= 0)
                {
                    if (new_hover >= OSD_HIT_SLOT_BTN0 && new_hover <= OSD_HIT_SLOT_BTN3)
                        active_slot = new_hover - OSD_HIT_SLOT_BTN0;
                    else
                        action_id = new_hover;
                }
            }
        }

        if (action_id >= 0)
        {
            if (action_id == OSD_ROW_RESUME)
            {
                break;
            }
            else if (action_id == OSD_ROW_SLOT || action_id == OSD_ROW_SCALING ||
                     action_id == OSD_ROW_DITHER || action_id == OSD_ROW_CRT ||
                     action_id == OSD_ROW_VOLUME || action_id == OSD_ROW_SPEED ||
                     action_id == OSD_ROW_MP_MODE)
            {
                adjust_row(action_id, 1, &active_slot, &hard_reset, &need_redim, toast, sizeof(toast), &toast_until);
                dirty = true;
            }
            else if (action_id == OSD_ROW_SAVE || action_id == OSD_HIT_QUICK_SAVE)
            {
                if (rg_emu_save_state((uint8_t)active_slot))
                {
                    free(states);
                    states = (rom_path && *rom_path) ? rg_emu_get_states(rom_path, 4) : NULL;
                    loaded_slot = -1;
                    snprintf(toast, sizeof(toast), "Slot %d saved!", active_slot);
                    toast_until = rg_system_timer() + 1800000;
                }
                need_redim = true;
                dirty = true;
                drain_input(&m, &bt_nav);
                prev_btn = m.buttons;
            }
            else if (action_id == OSD_ROW_LOAD || action_id == OSD_HIT_QUICK_LOAD)
            {
                if (states && states->slots[active_slot].is_used)
                {
                    if (rg_emu_load_state((uint8_t)active_slot))
                        break;
                    need_redim = true;
                    dirty = true;
                    drain_input(&m, &bt_nav);
                    prev_btn = m.buttons;
                }
            }
            else if (action_id == OSD_HIT_SAVE_QUIT)
            {
                if (rg_emu_save_state((uint8_t)active_slot))
                {
                    rg_vga_set_cursor(false, 0, 0);
                    rg_surface_free(preview);
                    free(states);
                    free(buf);
                    rg_settings_commit();
                    rg_system_exit();
                }
                need_redim = true;
                dirty = true;
            }
            else if (action_id == OSD_ROW_EMU_OPTS && has_emu_opts)
            {
                static rg_gui_option_t emu_opts[16];
                emu_opts[0] = (rg_gui_option_t){0, "No Options", NULL, RG_DIALOG_FLAG_MESSAGE, NULL};
                emu_opts[1] = (rg_gui_option_t)RG_DIALOG_END;
                app->handlers.options(emu_opts);
                intptr_t dlg_res = rg_gui_dialog("Emulator Options", emu_opts, 0);
                rg_settings_commit();
                if (dlg_res == 0x7D00)
                    break;
                rg_display_force_redraw();
                need_redim = true;
                dirty = true;
                drain_input(&m, &bt_nav);
                prev_btn = m.buttons;
            }
            else if (action_id == OSD_ROW_RESET)
            {
                rg_emu_reset(hard_reset);
                break;
            }
            else if (action_id == OSD_ROW_QUIT)
            {
                rg_vga_set_cursor(false, 0, 0);
                rg_surface_free(preview);
                free(states);
                free(buf);
                rg_settings_commit();
                rg_system_exit();
            }
        }

        rg_task_delay(15);
        rg_system_tick(0);
    }

    drain_input(NULL, NULL);
    rg_vga_set_cursor(false, 0, 0);
    rg_surface_free(preview);
    free(states);
    free(buf);
    rg_settings_commit();
    rg_display_force_redraw();
    rg_audio_set_mute(false);
}

#endif // RG_TARGET_OLIMEX_FABGL
