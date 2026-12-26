#include <rg_system.h>
#include <rg_ui_fabgl.h>
#include <rg_osd_fabgl.h>

#ifdef RG_TARGET_OLIMEX_FABGL

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#include "applications.h"
#include "bookmarks.h"
#include "console_art.h"
#include "dashboard.h"
#include "dashboard_icons.h"
#include "gui.h"
#include "webui.h"

#define SETTING_WEBUI "HTTPFileServer"

typedef enum
{
    VIEW_MODE_ALL = 0,
    VIEW_MODE_FAV,
    VIEW_MODE_RECENT,
    VIEW_MODE_COUNT
} view_mode_t;

typedef enum
{
    ITEM_PARENT_DIR = 0,
    ITEM_FOLDER,
    ITEM_GAME,
} list_entry_type_t;

typedef struct
{
    retro_file_t *file;
    const char *sys_name;
    uint8_t kind;
    uint8_t saves;
} dash_item_t;

// Interactive hit zones for hover/click
typedef enum
{
    HIT_NONE = 0,
    HIT_TAB_ALL,
    HIT_TAB_FAV,
    HIT_TAB_REC,
    HIT_WIFI_BAR,
    HIT_BT_BAR,
    HIT_SETTINGS_BTN,
    HIT_SD_BAR,
    HIT_MEM_BAR,
    HIT_CLOCK_BAR,
    HIT_DATE_BAR,
    HIT_SEARCH_BOX,
    HIT_SEARCH_CLEAR,
    HIT_ART_BOX,
    HIT_BTN_PRIMARY,
    HIT_BTN_PLAY_NEW,
    HIT_BTN_FAV,
    HIT_BTN_MENU,
    HIT_SIDEBAR_BASE = 100,
    HIT_LIST_BASE    = 200,
    HIT_STAR_BASE    = 300,
} dash_hit_t;

#define SIDEBAR_VISIBLE_ROWS 12
#define LIST_VISIBLE_ROWS    13

static struct
{
    view_mode_t mode;
    int sys_index;      // -1 = All systems, else 0..apps_count-1
    int sys_scroll;
    const char *navpath;

    dash_item_t *items;
    int items_count;
    int items_cap;
    int list_sel;
    int list_scroll;
    bool focus_sidebar;

    int app_rom_counts[24];
    int total_rom_count;

    char search[48];
    int search_len;

    // Selected item media & metadata (loaded lazily)
    char loaded_key[RG_PATH_MAX];
    rg_image_t *cover_img;
    rg_image_t *save_img;
    bool preview_swap;
    int sel_saves;
    int sel_last_slot;
    size_t sel_size_bytes;
    bool sel_meta_ready;
    int64_t media_due_us;

    int hover_id;
    bool redraw_pending;
    bool immediate_redraw;
    int64_t hover_redraw_due_us;
    bool webui_enabled;
    int64_t last_clock_refresh_us;
    int last_tm_min;
    int last_tm_day;
    int last_net_state;
    char last_ip[16];
    bool last_sd_ok;
    uint8_t last_bt_count;
    bool last_bt_scanning;
    bool last_bt_enabled;

    // Double-click tracking
    int last_click_row;
    int64_t last_click_us;

    // Idle console-art animation
    uint32_t art_anim_tick;
    int64_t last_art_anim_us;
    int64_t last_input_us;
} s_dash;

/* ---------------- Helpers ---------------- */

static bool pt_in(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < (x + w) && py >= y && py < (y + h);
}

static inline void mark_dirty(bool immediate)
{
    s_dash.redraw_pending = true;
    if (immediate)
        s_dash.immediate_redraw = true;
}

static void free_selected_media(void)
{
    rg_surface_free(s_dash.cover_img);
    s_dash.cover_img = NULL;
    rg_surface_free(s_dash.save_img);
    s_dash.save_img = NULL;
    s_dash.loaded_key[0] = '\0';
    s_dash.sel_meta_ready = false;
    s_dash.sel_saves = 0;
    s_dash.sel_last_slot = -1;
    s_dash.sel_size_bytes = 0;
    s_dash.preview_swap = false;
}

static void schedule_media_load(void)
{
    s_dash.media_due_us = rg_system_timer() + 150000;
}

static void make_folded_query(const char *src, char *dst, size_t dst_len)
{
    size_t out = 0;
    const char *p = src;
    while (*p && out + 1 < dst_len)
    {
        int cp = rg_utf8_decode(&p);
        if (cp <= 0)
            continue;
        int f = rg_ui_tr_fold_lower(cp);
        if (f >= 0x20 && f <= 0x7E)
            dst[out++] = (char)f;
    }
    dst[out] = '\0';
}

static void ensure_items_capacity(int needed)
{
    if (needed <= s_dash.items_cap)
        return;
    int new_cap = RG_MAX(needed + 32, s_dash.items_cap ? s_dash.items_cap * 2 : 128);
    dash_item_t *new_buf = rg_alloc(new_cap * sizeof(dash_item_t), MEM_SLOW);
    if (s_dash.items && s_dash.items_count > 0)
        memcpy(new_buf, s_dash.items, s_dash.items_count * sizeof(dash_item_t));
    free(s_dash.items);
    s_dash.items = new_buf;
    s_dash.items_cap = new_cap;
}

static void strip_ext(const char *name, char *out, size_t out_len)
{
    snprintf(out, out_len, "%s", name);
    char *dot = strrchr(out, '.');
    if (dot && dot != out)
        *dot = '\0';
}

static void get_item_label(const dash_item_t *it, char *out, size_t out_len)
{
    if (!it || out_len == 0)
        return;
    if (it->kind == ITEM_PARENT_DIR)
        snprintf(out, out_len, ".. (Parent Dir)");
    else if (it->kind == ITEM_FOLDER)
        snprintf(out, out_len, "[%s]", (it->file && it->file->name) ? it->file->name : "");
    else if (it->file && it->file->name)
        strip_ext(it->file->name, out, out_len);
    else
        out[0] = '\0';
}

static int cmp_dash_items(const void *pa, const void *pb)
{
    const dash_item_t *a = (const dash_item_t *)pa;
    const dash_item_t *b = (const dash_item_t *)pb;
    if (a->kind != b->kind)
        return (int)a->kind - (int)b->kind;
    const char *na = (a->file && a->file->name) ? a->file->name : "";
    const char *nb = (b->file && b->file->name) ? b->file->name : "";
    return strcasecmp(na, nb);
}

static int count_app_roms(const retro_app_t *app)
{
    if (!app || !app->initialized)
        return 0;
    int n = 0;
    for (size_t i = 0; i < app->files_count; ++i)
        if (app->files[i].type == RETRO_TYPE_FILE)
            n++;
    return n;
}

static void cache_rom_counts(void)
{
    int total = 0;
    int cnt = RG_MIN(applications_get_count(), (int)RG_COUNT(s_dash.app_rom_counts));
    for (int i = 0; i < cnt; ++i)
    {
        int n = count_app_roms(applications_get(i));
        s_dash.app_rom_counts[i] = n;
        total += n;
    }
    s_dash.total_rom_count = total;
}

static void clamp_list_selection(void)
{
    if (s_dash.items_count <= 0)
    {
        s_dash.list_sel = 0;
        s_dash.list_scroll = 0;
        return;
    }
    if (s_dash.list_sel < 0)
        s_dash.list_sel = 0;
    if (s_dash.list_sel >= s_dash.items_count)
        s_dash.list_sel = s_dash.items_count - 1;
    if (s_dash.list_sel < s_dash.list_scroll)
        s_dash.list_scroll = s_dash.list_sel;
    if (s_dash.list_sel >= s_dash.list_scroll + LIST_VISIBLE_ROWS)
        s_dash.list_scroll = s_dash.list_sel - LIST_VISIBLE_ROWS + 1;
    if (s_dash.list_scroll < 0)
        s_dash.list_scroll = 0;
}

static void clamp_sidebar_scroll(void)
{
    int total_rows = 1 + applications_get_count();
    int cur_row = 1 + s_dash.sys_index;
    if (cur_row < s_dash.sys_scroll)
        s_dash.sys_scroll = cur_row;
    if (cur_row >= s_dash.sys_scroll + SIDEBAR_VISIBLE_ROWS)
        s_dash.sys_scroll = cur_row - SIDEBAR_VISIBLE_ROWS + 1;
    int max_scroll = RG_MAX(0, total_rows - SIDEBAR_VISIBLE_ROWS);
    if (s_dash.sys_scroll > max_scroll)
        s_dash.sys_scroll = max_scroll;
    if (s_dash.sys_scroll < 0)
        s_dash.sys_scroll = 0;
}

static void rebuild_filtered_list(const char *prefer_path)
{
    char needle[64];
    make_folded_query(s_dash.search, needle, sizeof(needle));
    bool has_search = (needle[0] != '\0');

    s_dash.items_count = 0;
    s_dash.last_click_row = -1;

    retro_app_t *filter_app = (s_dash.sys_index >= 0) ? applications_get(s_dash.sys_index) : NULL;

    int est_cap = 128;
    if (s_dash.mode == VIEW_MODE_ALL)
    {
        if (s_dash.sys_index < 0)
            est_cap = s_dash.total_rom_count;
        else if (s_dash.sys_index < (int)RG_COUNT(s_dash.app_rom_counts))
            est_cap = s_dash.app_rom_counts[s_dash.sys_index];
    }
    ensure_items_capacity(RG_MAX(64, est_cap + 8));

    // Parent directory entry when browsing a subfolder without active search
    if (s_dash.mode == VIEW_MODE_ALL && filter_app && s_dash.navpath && !has_search)
    {
        const char *base_rom_dir = rg_unique_string(filter_app->paths.roms);
        if (strcmp(s_dash.navpath, base_rom_dir) != 0)
        {
            ensure_items_capacity(s_dash.items_count + 1);
            dash_item_t *it = &s_dash.items[s_dash.items_count++];
            it->kind = ITEM_PARENT_DIR;
            it->file = NULL;
            it->sys_name = filter_app->short_name;
            it->saves = 0;
        }
        else
        {
            s_dash.navpath = NULL;
        }
    }

    if (s_dash.mode == VIEW_MODE_FAV || s_dash.mode == VIEW_MODE_RECENT)
    {
        const book_t *book = bookmark_get(s_dash.mode == VIEW_MODE_FAV ? BOOK_TYPE_FAVORITE : BOOK_TYPE_RECENT);
        if (book)
        {
            int start = (s_dash.mode == VIEW_MODE_RECENT) ? ((int)book->capacity - 1) : 0;
            int step  = (s_dash.mode == VIEW_MODE_RECENT) ? -1 : 1;
            int end   = (s_dash.mode == VIEW_MODE_RECENT) ? -1 : (int)book->capacity;

            for (int i = start; i != end; i += step)
            {
                retro_file_t *file = &book->items[i];
                if (file->type != RETRO_TYPE_FILE || !file->name)
                    continue;
                if (filter_app && file->app != filter_app)
                    continue;

                if (has_search)
                {
                    char clean[96];
                    strip_ext(file->name, clean, sizeof(clean));
                    if (!rg_ui_str_contains_folded(clean, needle))
                        continue;
                }

                ensure_items_capacity(s_dash.items_count + 1);
                dash_item_t *it = &s_dash.items[s_dash.items_count++];
                it->kind = ITEM_GAME;
                it->file = file;
                it->sys_name = file->app ? file->app->short_name : "?";
                it->saves = (uint8_t)RG_MIN(file->saves, 255);
            }
        }
        if (s_dash.mode == VIEW_MODE_FAV && s_dash.items_count > 1)
            qsort(s_dash.items, s_dash.items_count, sizeof(dash_item_t), cmp_dash_items);
    }
    else
    {
        int app_start = filter_app ? s_dash.sys_index : 0;
        int app_end = filter_app ? (s_dash.sys_index + 1) : applications_get_count();

        for (int a = app_start; a < app_end; ++a)
        {
            retro_app_t *app = applications_get(a);
            if (!app || !app->initialized)
                continue;

            const char *folder_filter = NULL;
            if (filter_app && !has_search)
                folder_filter = rg_unique_string(s_dash.navpath ?: app->paths.roms);

            for (size_t i = 0; i < app->files_count; ++i)
            {
                retro_file_t *file = &app->files[i];
                if (file->type == RETRO_TYPE_INVALID || !file->name)
                    continue;

                if (file->type == RETRO_TYPE_FOLDER)
                {
                    if (!filter_app || has_search)
                        continue;
                    if (file->folder != folder_filter && strcmp(file->folder, folder_filter) != 0)
                        continue;

                    ensure_items_capacity(s_dash.items_count + 1);
                    dash_item_t *it = &s_dash.items[s_dash.items_count++];
                    it->kind = ITEM_FOLDER;
                    it->file = file;
                    it->sys_name = app->short_name;
                    it->saves = 0;
                }
                else if (file->type == RETRO_TYPE_FILE)
                {
                    if (folder_filter && file->folder != folder_filter && strcmp(file->folder, folder_filter) != 0)
                        continue;

                    if (has_search)
                    {
                        char clean[96];
                        strip_ext(file->name, clean, sizeof(clean));
                        if (!rg_ui_str_contains_folded(clean, needle))
                            continue;
                    }

                    ensure_items_capacity(s_dash.items_count + 1);
                    dash_item_t *it = &s_dash.items[s_dash.items_count++];
                    it->kind = ITEM_GAME;
                    it->file = file;
                    it->sys_name = app->short_name;
                    it->saves = (uint8_t)RG_MIN(file->saves, 255);
                }
            }
        }

        if (s_dash.items_count > 1)
        {
            int sort_off = (s_dash.items[0].kind == ITEM_PARENT_DIR) ? 1 : 0;
            if (s_dash.items_count - sort_off > 1)
                qsort(&s_dash.items[sort_off], s_dash.items_count - sort_off, sizeof(dash_item_t), cmp_dash_items);
        }
    }

    if (prefer_path && *prefer_path)
    {
        for (int i = 0; i < s_dash.items_count; ++i)
        {
            if (s_dash.items[i].kind == ITEM_GAME && s_dash.items[i].file)
            {
                char p[RG_PATH_MAX];
                application_get_file_path(s_dash.items[i].file, p, sizeof(p));
                if (strcmp(p, prefer_path) == 0)
                {
                    s_dash.list_sel = i;
                    break;
                }
            }
        }
    }

    clamp_list_selection();
    schedule_media_load();
}

static void load_selected_media(void)
{
    if (s_dash.items_count == 0 || s_dash.list_sel < 0 || s_dash.list_sel >= s_dash.items_count)
    {
        free_selected_media();
        return;
    }

    dash_item_t *it = &s_dash.items[s_dash.list_sel];
    if (it->kind != ITEM_GAME || !it->file || !it->file->app)
    {
        free_selected_media();
        return;
    }

    retro_file_t *file = it->file;
    retro_app_t *app = file->app;
    char rom_path[RG_PATH_MAX];
    application_get_file_path(file, rom_path, sizeof(rom_path));

    if (strcmp(s_dash.loaded_key, rom_path) == 0 && s_dash.sel_meta_ready)
        return;

    free_selected_media();
    snprintf(s_dash.loaded_key, sizeof(s_dash.loaded_key), "%s", rom_path);

    // File size
    rg_stat_t st = rg_storage_stat(rom_path);
    s_dash.sel_size_bytes = st.exists ? st.size : 0;

    // Save state metadata & screenshot preview
    rg_emu_states_t *states = rg_emu_get_states(rom_path, 4);
    if (states)
    {
        s_dash.sel_saves = (int)states->used;
        s_dash.sel_last_slot = states->lastused ? states->lastused->id : -1;
        it->saves = s_dash.sel_saves;
        file->saves = (uint8_t)RG_MIN(s_dash.sel_saves, 254);

        if (s_dash.sel_last_slot >= 0 && states->slots[s_dash.sel_last_slot].preview[0])
            s_dash.save_img = rg_surface_load_image_file(states->slots[s_dash.sel_last_slot].preview, 0);
        else
        {
            for (int s = 0; s < 4; ++s)
            {
                if (states->slots[s].is_used && states->slots[s].preview[0])
                {
                    s_dash.save_img = rg_surface_load_image_file(states->slots[s].preview, 0);
                    if (s_dash.sel_last_slot < 0)
                        s_dash.sel_last_slot = s;
                    break;
                }
            }
        }
        free(states);
    }

    // Cover art lookup (filename.png, then CRC32.png / CRC32.art if /romart/<sys>/0 exists)
    if (!gui.low_memory_mode)
    {
        char cov_path[RG_PATH_MAX * 2];
        snprintf(cov_path, sizeof(cov_path), "%s/%s", app->paths.covers, file->name);
        const char *ext = rg_extension(file->name);
        if (ext && strlen(cov_path) >= strlen(ext))
            strcpy(cov_path + strlen(cov_path) - strlen(ext), "png");
        s_dash.cover_img = rg_surface_load_image_file(cov_path, 0);

        if (!s_dash.cover_img && app->use_crc_covers && !(file->missing_cover & 0x06))
        {
            if (application_get_file_crc32(file))
            {
                snprintf(cov_path, sizeof(cov_path), "%s/%X/%08X.png",
                         app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
                s_dash.cover_img = rg_surface_load_image_file(cov_path, 0);
                if (!s_dash.cover_img)
                {
                    snprintf(cov_path, sizeof(cov_path), "%s/%X/%08X.art",
                             app->paths.covers, (int)(file->checksum >> 28), (int)file->checksum);
                    s_dash.cover_img = rg_surface_load_image_file(cov_path, 0);
                }
                if (!s_dash.cover_img)
                    file->missing_cover |= 0x06;
            }
        }
    }

    s_dash.sel_meta_ready = true;
    mark_dirty(true);
}

/* ---------------- Modals & Actions ---------------- */

static rg_gui_event_t set_theme_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    int id = rg_ui_get_theme_id();
    if (event == RG_DIALOG_PREV)
        rg_ui_set_theme_id(id - 1);
    else if (event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
        rg_ui_set_theme_id(id + 1);
    snprintf(option->value, 31, "%s", rg_ui_get_theme_name(rg_ui_get_theme_id()));
    return (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
               ? RG_DIALOG_REDRAW
               : RG_DIALOG_VOID;
}

static rg_gui_event_t set_dither_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        rg_display_set_dithering(!rg_display_get_dithering());
        return RG_DIALOG_REDRAW;
    }
    strcpy(option->value, rg_display_get_dithering() ? "On" : "Off");
    return RG_DIALOG_VOID;
}

static rg_gui_event_t set_crt_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    static const char *crt_names[RG_CRT_COUNT] = {"Off", "Scanlines", "CRT Warm", "CRT Grille"};
    int mode = (int)rg_display_get_crt_mode();
    if (event == RG_DIALOG_PREV)
        mode = (mode + RG_CRT_COUNT - 1) % RG_CRT_COUNT;
    else if (event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
        mode = (mode + 1) % RG_CRT_COUNT;
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        rg_display_set_crt_mode((rg_crt_mode_t)mode);
        snprintf(option->value, 31, "%s", crt_names[mode]);
        return RG_DIALOG_REDRAW;
    }
    snprintf(option->value, 31, "%s", crt_names[mode]);
    return RG_DIALOG_VOID;
}

static rg_gui_event_t set_kbd_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        rg_kbd_layout_t next = (rg_input_get_kbd_layout() == RG_KBD_LAYOUT_TR_Q)
                                   ? RG_KBD_LAYOUT_US
                                   : RG_KBD_LAYOUT_TR_Q;
        rg_input_set_kbd_layout(next);
        rg_settings_set_number(NS_GLOBAL, "KbdLayout", next);
    }
    strcpy(option->value, (rg_input_get_kbd_layout() == RG_KBD_LAYOUT_TR_Q) ? "TR-Q" : "US");
    return RG_DIALOG_VOID;
}

static rg_gui_event_t set_volume_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    int lvl = rg_audio_get_volume();
    if (event == RG_DIALOG_PREV)
    {
        if (lvl > 100)
        {
            lvl = ((lvl - 1) / 25) * 25;
            if (lvl < 100) lvl = 100;
        }
        else
        {
            lvl = ((lvl - 1) / 5) * 5;
        }
    }
    else if (event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        if (lvl >= 300)
            lvl = (event == RG_DIALOG_ENTER) ? 0 : 300;
        else if (lvl < 100)
            lvl = ((lvl / 5) + 1) * 5;
        else
            lvl = ((lvl / 25) + 1) * 25;
    }
    if (lvl < 0) lvl = 0;
    if (lvl > 300) lvl = 300;
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
        rg_audio_set_volume(lvl);
    sprintf(option->value, "%d%%", rg_audio_get_volume());
    return RG_DIALOG_VOID;
}

#ifdef RG_ENABLE_NETWORKING
static rg_gui_event_t set_webui_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    bool enabled = rg_settings_get_number(NS_APP, SETTING_WEBUI, 1);
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        enabled = !enabled;
        webui_stop();
        if (enabled)
            webui_start();
        rg_settings_set_number(NS_APP, SETTING_WEBUI, enabled);
        s_dash.webui_enabled = enabled;
    }
    strcpy(option->value, enabled ? "On" : "Off");
    return RG_DIALOG_VOID;
}
#endif

static rg_gui_event_t set_startup_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
        gui.startup_mode = (gui.startup_mode == 0) ? 1 : 0;
    strcpy(option->value, gui.startup_mode ? "Launcher" : "Last Game");
    return RG_DIALOG_VOID;
}

static rg_gui_event_t set_tz_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    static const char *tz_vals[] = {"UTC+00:00", "UTC-01:00", "UTC-02:00", "UTC-03:00", "UTC-04:00", "UTC+05:00", "UTC+08:00"};
    static const char *tz_disp[] = {"UTC+0", "UTC+1", "UTC+2", "UTC+3", "UTC+4", "UTC-5", "UTC-8"};
    int idx = 3;
    char *cur = rg_system_get_timezone();
    if (cur)
    {
        for (int i = 0; i < (int)RG_COUNT(tz_vals); ++i)
            if (strcmp(cur, tz_vals[i]) == 0) { idx = i; break; }
        free(cur);
    }
    if (event == RG_DIALOG_PREV)
        idx = (idx + RG_COUNT(tz_vals) - 1) % RG_COUNT(tz_vals);
    else if (event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
        idx = (idx + 1) % RG_COUNT(tz_vals);
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT || event == RG_DIALOG_ENTER)
    {
        rg_system_set_timezone(tz_vals[idx]);
        mark_dirty(true);
    }
    strcpy(option->value, tz_disp[idx]);
    return RG_DIALOG_VOID;
}

static void format_size_human(int64_t bytes, char *out, size_t out_len)
{
    if (bytes < 0)
        snprintf(out, out_len, "N/A");
    else if (bytes >= (int64_t)1024 * 1024 * 1024)
        snprintf(out, out_len, "%.2f GB", bytes / (1024.0 * 1024.0 * 1024.0));
    else if (bytes >= 1024 * 1024)
        snprintf(out, out_len, "%.1f MB", bytes / (1024.0 * 1024.0));
    else
        snprintf(out, out_len, "%d KB", (int)RG_MAX(0, bytes / 1024));
}

static void open_storage_info_modal(void)
{
    bool sd_ok = rg_storage_ready();
    int64_t sd_total = -1, sd_free = -1;
    if (sd_ok)
        rg_storage_get_info(&sd_total, &sd_free);

    char total_s[24], free_s[24], used_s[32], roms_s[24], psram_s[32], dram_s[32];
    format_size_human(sd_total, total_s, sizeof(total_s));
    format_size_human(sd_free, free_s, sizeof(free_s));
    if (sd_total > 0 && sd_free >= 0)
    {
        int64_t used = sd_total - sd_free;
        char u_tmp[20];
        format_size_human(used, u_tmp, sizeof(u_tmp));
        int pct = (int)((used * 100) / sd_total);
        snprintf(used_s, sizeof(used_s), "%s (%d%%)", u_tmp, pct);
    }
    else
    {
        strcpy(used_s, "N/A");
    }

    rg_stats_t st = rg_system_get_stats();
    snprintf(roms_s, sizeof(roms_s), "%d games", s_dash.total_rom_count);
    snprintf(psram_s, sizeof(psram_s), "%.2f / %.2f MB",
             st.freeMemoryExt / (1024.0 * 1024.0),
             st.totalMemoryExt / (1024.0 * 1024.0));
    snprintf(dram_s, sizeof(dram_s), "%d / %d KB",
             (int)(st.freeMemoryInt / 1024),
             (int)(st.totalMemoryInt / 1024));

    const rg_gui_option_t info_opts[] = {
        {0, "SD Card",     sd_ok ? "Mounted" : "Not Ready", RG_DIALOG_FLAG_NORMAL, NULL},
        {0, "SD Capacity", total_s, RG_DIALOG_FLAG_NORMAL, NULL},
        {0, "SD Used",     used_s,  RG_DIALOG_FLAG_NORMAL, NULL},
        {0, "SD Free",     free_s,  RG_DIALOG_FLAG_NORMAL, NULL},
        {0, "ROM Library", roms_s,  RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_SEPARATOR,
        {0, "Free PSRAM",  psram_s, RG_DIALOG_FLAG_NORMAL, NULL},
        {0, "Free DRAM",   dram_s,  RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_SEPARATOR,
        {1, "Close",       NULL,    RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_END,
    };

    rg_gui_dialog("Storage & Memory", info_opts, 0);
    mark_dirty(true);
}

static struct tm s_dt_edit;

static int days_in_month(int year, int mon1)
{
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (mon1 < 1 || mon1 > 12) return 31;
    int d = dim[mon1 - 1];
    if (mon1 == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)))
        d = 29;
    return d;
}

static void clamp_dt_day(void)
{
    int maxd = days_in_month(s_dt_edit.tm_year + 1900, s_dt_edit.tm_mon + 1);
    if (s_dt_edit.tm_mday < 1) s_dt_edit.tm_mday = 1;
    if (s_dt_edit.tm_mday > maxd) s_dt_edit.tm_mday = maxd;
}

static rg_gui_event_t dt_year_cb(rg_gui_option_t *opt, rg_gui_event_t ev)
{
    int y = s_dt_edit.tm_year + 1900;
    if (ev == RG_DIALOG_PREV) y = (y <= 2024) ? 2035 : y - 1;
    else if (ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) y = (y >= 2035) ? 2024 : y + 1;
    s_dt_edit.tm_year = y - 1900;
    clamp_dt_day();
    snprintf(opt->value, 31, "%04d", y);
    return (ev == RG_DIALOG_PREV || ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) ? RG_DIALOG_REDRAW : RG_DIALOG_VOID;
}

static rg_gui_event_t dt_mon_cb(rg_gui_option_t *opt, rg_gui_event_t ev)
{
    int m = s_dt_edit.tm_mon + 1;
    if (ev == RG_DIALOG_PREV) m = (m <= 1) ? 12 : m - 1;
    else if (ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) m = (m >= 12) ? 1 : m + 1;
    s_dt_edit.tm_mon = m - 1;
    clamp_dt_day();
    snprintf(opt->value, 31, "%02d", m);
    return (ev == RG_DIALOG_PREV || ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) ? RG_DIALOG_REDRAW : RG_DIALOG_VOID;
}

static rg_gui_event_t dt_day_cb(rg_gui_option_t *opt, rg_gui_event_t ev)
{
    int maxd = days_in_month(s_dt_edit.tm_year + 1900, s_dt_edit.tm_mon + 1);
    int d = s_dt_edit.tm_mday;
    if (ev == RG_DIALOG_PREV) d = (d <= 1) ? maxd : d - 1;
    else if (ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) d = (d >= maxd) ? 1 : d + 1;
    s_dt_edit.tm_mday = d;
    snprintf(opt->value, 31, "%02d", d);
    return (ev == RG_DIALOG_PREV || ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) ? RG_DIALOG_REDRAW : RG_DIALOG_VOID;
}

static rg_gui_event_t dt_hour_cb(rg_gui_option_t *opt, rg_gui_event_t ev)
{
    int h = s_dt_edit.tm_hour;
    if (ev == RG_DIALOG_PREV) h = (h <= 0) ? 23 : h - 1;
    else if (ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) h = (h >= 23) ? 0 : h + 1;
    s_dt_edit.tm_hour = h;
    snprintf(opt->value, 31, "%02d", h);
    return (ev == RG_DIALOG_PREV || ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) ? RG_DIALOG_REDRAW : RG_DIALOG_VOID;
}

static rg_gui_event_t dt_min_cb(rg_gui_option_t *opt, rg_gui_event_t ev)
{
    int mn = s_dt_edit.tm_min;
    if (ev == RG_DIALOG_PREV) mn = (mn <= 0) ? 59 : mn - 1;
    else if (ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) mn = (mn >= 59) ? 0 : mn + 1;
    s_dt_edit.tm_min = mn;
    snprintf(opt->value, 31, "%02d", mn);
    return (ev == RG_DIALOG_PREV || ev == RG_DIALOG_NEXT || ev == RG_DIALOG_ENTER) ? RG_DIALOG_REDRAW : RG_DIALOG_VOID;
}

static void open_datetime_modal(void)
{
    time_t now = time(NULL);
    struct tm *cur = localtime(&now);
    if (cur && cur->tm_year + 1900 >= 2024)
        s_dt_edit = *cur;
    else
    {
        memset(&s_dt_edit, 0, sizeof(s_dt_edit));
        s_dt_edit.tm_year = 2026 - 1900;
        s_dt_edit.tm_mon  = 0;
        s_dt_edit.tm_mday = 1;
        s_dt_edit.tm_hour = 12;
        s_dt_edit.tm_min  = 0;
    }

    const rg_gui_option_t dt_opts[] = {
        {1, "Year",   "-", RG_DIALOG_FLAG_NORMAL, &dt_year_cb},
        {2, "Month",  "-", RG_DIALOG_FLAG_NORMAL, &dt_mon_cb},
        {3, "Day",    "-", RG_DIALOG_FLAG_NORMAL, &dt_day_cb},
        {4, "Hour",   "-", RG_DIALOG_FLAG_NORMAL, &dt_hour_cb},
        {5, "Minute", "-", RG_DIALOG_FLAG_NORMAL, &dt_min_cb},
        RG_DIALOG_SEPARATOR,
        {10, "Apply & Save", NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {0,  "Cancel",       NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_END,
    };

    if ((int)rg_gui_dialog("Set Date & Time", dt_opts, 0) == 10)
    {
        s_dt_edit.tm_sec = 0;
        s_dt_edit.tm_isdst = -1;
        time_t new_t = mktime(&s_dt_edit);
        if (new_t > 0)
        {
            struct timeval tv = {.tv_sec = new_t, .tv_usec = 0};
            settimeofday(&tv, NULL);
            rg_system_save_time();
        }
        s_dash.last_tm_min = -1;
        s_dash.last_tm_day = -1;
    }
    mark_dirty(true);
}

static void open_bt_gamepad_menu(void)
{
    rg_gui_bt_gamepad_menu();
    mark_dirty(true);
}

static void open_settings_modal(void)
{
    const rg_gui_option_t options[] = {
        {1, "UI Theme",           "-", RG_DIALOG_FLAG_NORMAL, &set_theme_cb},
        {2, "VGA Dithering",      "-", RG_DIALOG_FLAG_NORMAL, &set_dither_cb},
        {15, "CRT TV Effect",     "-", RG_DIALOG_FLAG_NORMAL, &set_crt_cb},
        {3, "Keyboard Layout",    "-", RG_DIALOG_FLAG_NORMAL, &set_kbd_cb},
        {4, "Volume",             "-", RG_DIALOG_FLAG_NORMAL, &set_volume_cb},
        {5, "Timezone (NTP)",     "-", RG_DIALOG_FLAG_NORMAL, &set_tz_cb},
    #ifdef RG_ENABLE_NETWORKING
        {6, "Web File Server",    "-", RG_DIALOG_FLAG_NORMAL, &set_webui_cb},
    #endif
        {7, "Startup App",        "-", RG_DIALOG_FLAG_NORMAL, &set_startup_cb},
        RG_DIALOG_SEPARATOR,
        {16, "Set Date & Time...",           NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {17, "Storage & Memory Info...",     NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {14, "BT & 2P Gamepads...",          NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {10, "Wi-Fi Settings...",            NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {13, "Advanced System Options...",   NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {11, "Build CRC32 Cache",            NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {12, "About Retro-Gamer",            NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_END,
    };

    int sel = (int)rg_gui_dialog("Retro-Gamer Settings", options, 0);
    if (sel == 16)
    {
        open_datetime_modal();
    }
    else if (sel == 17)
    {
        open_storage_info_modal();
    }
    else if (sel == 14)
    {
        open_bt_gamepad_menu();
    }
    else if (sel == 10)
    {
        rg_gui_wifi_menu();
    }
    else if (sel == 13)
    {
        rg_gui_options_menu();
    }
    else if (sel == 11)
    {
    #ifdef RG_ENABLE_NETWORKING
        webui_stop();
    #endif
        crc_cache_prebuild();
    #ifdef RG_ENABLE_NETWORKING
        if (rg_settings_get_number(NS_APP, SETTING_WEBUI, 1))
            webui_start();
    #endif
        s_dash.loaded_key[0] = '\0';
        schedule_media_load();
    }
    else if (sel == 12)
    {
        rg_gui_about_menu();
    }

    gui_save_config();
    rg_settings_commit();
    mark_dirty(true);
}

static void toggle_selected_favorite(dash_item_t *it)
{
    if (!it || it->kind != ITEM_GAME || !it->file)
        return;

    char rom_path[RG_PATH_MAX];
    application_get_file_path(it->file, rom_path, sizeof(rom_path));

    if (bookmark_exists(BOOK_TYPE_FAVORITE, it->file))
        bookmark_remove(BOOK_TYPE_FAVORITE, it->file);
    else
        bookmark_add(BOOK_TYPE_FAVORITE, it->file);

    rebuild_filtered_list(rom_path);
    mark_dirty(true);
}

static void launch_item(dash_item_t *it, bool resume_mode)
{
    if (!it)
        return;

    if (it->kind == ITEM_PARENT_DIR)
    {
        s_dash.navpath = s_dash.navpath ? rg_unique_string(rg_dirname(s_dash.navpath)) : NULL;
        s_dash.list_sel = 0;
        rebuild_filtered_list(NULL);
        mark_dirty(true);
        return;
    }

    if (it->kind == ITEM_FOLDER && it->file)
    {
        char fpath[RG_PATH_MAX];
        application_get_file_path(it->file, fpath, sizeof(fpath));
        s_dash.navpath = rg_unique_string(fpath);
        s_dash.list_sel = 0;
        rebuild_filtered_list(NULL);
        mark_dirty(true);
        return;
    }

    if (it->kind != ITEM_GAME || !it->file)
        return;

    char rom_path[RG_PATH_MAX];
    application_get_file_path(it->file, rom_path, sizeof(rom_path));

    int slot = -1;
    if (resume_mode)
    {
        rg_emu_states_t *states = rg_emu_get_states(rom_path, 4);
        int used = states ? (int)states->used : 0;
        int last = (states && states->lastused) ? states->lastused->id : -1;
        if (last < 0 && states)
        {
            for (int s = 0; s < 4; ++s)
                if (states->slots[s].is_used) { last = s; break; }
        }
        free(states);

        if (used > 1)
        {
            slot = rg_osd_fabgl_slot_picker("Resume - Pick Slot", rom_path);
            mark_dirty(true);
            if (slot < 0)
                return;
        }
        else if (used == 1 && last >= 0)
        {
            slot = last;
        }
    }

    rg_bt_gamepad_save_session_slots();
    rg_vga_set_cursor(false, 0, 0);
    free_selected_media();
    application_launch(it->file, slot);
}

static void open_context_menu(dash_item_t *it)
{
    if (!it || it->kind != ITEM_GAME || !it->file)
        return;

    char title[96];
    get_item_label(it, title, sizeof(title));

    char rom_path[RG_PATH_MAX];
    application_get_file_path(it->file, rom_path, sizeof(rom_path));
    char *sram_path = rg_emu_get_path(RG_PATH_SAVE_SRAM, rom_path);
    rg_emu_states_t *savestates = rg_emu_get_states(rom_path, 4);

    bool has_save = savestates && savestates->used > 0;
    bool has_sram = sram_path && rg_storage_exists(sram_path);
    bool is_fav = bookmark_exists(BOOK_TYPE_FAVORITE, it->file);

    const rg_gui_option_t choices[] = {
        {0, "Resume (Pick Slot)", NULL, has_save ? RG_DIALOG_FLAG_NORMAL : RG_DIALOG_FLAG_DISABLED, NULL},
        {1, "Play (New Game)",    NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_SEPARATOR,
        {3, is_fav ? "Remove Favorite" : "Add to Favorites", NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {2, "Delete Save Data",   NULL, (has_save || has_sram) ? RG_DIALOG_FLAG_NORMAL : RG_DIALOG_FLAG_DISABLED, NULL},
        RG_DIALOG_SEPARATOR,
        {4, "Properties & CRC32", NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        {5, "Delete ROM File",    NULL, RG_DIALOG_FLAG_NORMAL, NULL},
        RG_DIALOG_END,
    };

    int sel = (int)rg_gui_dialog(title, choices, has_save ? 0 : 1);

    if (sel == 0)
    {
        int slot = rg_osd_fabgl_slot_picker("Resume", rom_path);
        if (slot >= 0)
        {
            free(sram_path);
            free(savestates);
            rg_vga_set_cursor(false, 0, 0);
            free_selected_media();
            application_launch(it->file, slot);
        }
    }
    else if (sel == 1)
    {
        free(sram_path);
        free(savestates);
        launch_item(it, false);
        return;
    }
    else if (sel == 2 && savestates)
    {
        int slot;
        while ((slot = rg_osd_fabgl_slot_picker("Delete Which Slot?", rom_path)) >= 0)
        {
            remove(savestates->slots[slot].preview);
            remove(savestates->slots[slot].file);
            free(savestates);
            savestates = rg_emu_get_states(rom_path, 4);
        }
        if (has_sram && rg_gui_confirm("Delete SRAM?", "Delete in-game battery save (SRAM)?", false))
            remove(sram_path);
        application_rescan_saves(it->file->app);
        s_dash.loaded_key[0] = '\0';
        schedule_media_load();
        rebuild_filtered_list(rom_path);
    }
    else if (sel == 3)
    {
        toggle_selected_favorite(it);
    }
    else if (sel == 4)
    {
        application_show_properties(it->file);
        rebuild_filtered_list(rom_path);
    }
    else if (sel == 5)
    {
        if (rg_gui_confirm("Delete File?", it->file->name, false))
        {
            application_delete_file(it->file);
            cache_rom_counts();
            free_selected_media();
            rebuild_filtered_list(NULL);
        }
    }

    free(sram_path);
    free(savestates);
    mark_dirty(true);
}

/* ---------------- 3-Region Dashboard Rendering ---------------- */

static void draw_topbar(rg_ui_canvas_t *c, const rg_ui_theme_t *t)
{
    rg_ui_fill_rect(c, 0, 0, 320, 19, t->bg_bar);
    rg_ui_draw_hline(c, 0, 19, 320, t->border);

    // Logo / Brand name
    rg_ui_draw_text(c, 2, 6, 65, "RETRO-GAMER", t->accent, RG_UI_ALIGN_LEFT);

    // Mode pills: All / Fav / Recent (x=69..152)
    struct { const char *txt; int x; int w; view_mode_t mode; dash_hit_t hit; } tabs[3] = {
        {"All",    69,  21, VIEW_MODE_ALL,    HIT_TAB_ALL},
        {"Fav",    91,  22, VIEW_MODE_FAV,    HIT_TAB_FAV},
        {"Recent", 114, 39, VIEW_MODE_RECENT, HIT_TAB_REC},
    };
    for (int i = 0; i < 3; ++i)
    {
        bool act = (s_dash.mode == tabs[i].mode);
        bool hov = (s_dash.hover_id == (int)tabs[i].hit);
        uint16_t fill = act ? t->accent : (hov ? t->bg_hover : t->bg_card);
        uint16_t fg   = act ? t->accent_fg : t->text_sec;
        uint16_t brd  = act ? t->accent : t->border_dim;
        rg_ui_fill_pill(c, tabs[i].x, 3, tabs[i].w, 13, fill, brd, !act);
        rg_ui_draw_text(c, tabs[i].x, 6, tabs[i].w, tabs[i].txt, fg, RG_UI_ALIGN_CENTER);
    }

    // Right status tray: contiguous boxed pills (y=3, h=13, 1px gap between pills)
    // 1. Wi-Fi pill (x=158..181, green=connected, yellow=connecting, red=off)
    rg_network_t net = rg_network_get_info();
    bool wifi_hov = (s_dash.hover_id == HIT_WIFI_BAR);
    uint16_t wcol = (net.state == RG_NETWORK_CONNECTED) ? t->ok :
                    (net.state == RG_NETWORK_CONNECTING ? t->warn : t->danger);
    rg_ui_fill_pill(c, 158, 3, 24, 13, wifi_hov ? t->accent : t->bg_card, wcol, !wifi_hov);
    rg_ui_draw_text_micro(c, 158, 7, 24, "WiFi", wifi_hov ? t->accent_fg : wcol, RG_UI_ALIGN_CENTER);

    // 2. BT pill (x=183..199)
    rg_bt_status_t bt;
    rg_bt_gamepad_get_status(&bt);
    bool bt_hov = (s_dash.hover_id == HIT_BT_BAR);
    uint16_t btcol = bt.connected_count ? t->ok : (bt.scanning ? t->warn : t->text_muted);
    uint16_t btbrd = bt.connected_count ? t->ok : (bt.scanning ? t->warn : t->text_sec);
    char bt_lbl[6];
    if (bt.connected_count >= 2)      strcpy(bt_lbl, "BT2");
    else if (bt.connected_count == 1) strcpy(bt_lbl, "BT1");
    else                              strcpy(bt_lbl, "BT");
    rg_ui_fill_pill(c, 183, 3, 17, 13, bt_hov ? t->accent : t->bg_card, btbrd, !bt_hov);
    rg_ui_draw_text_micro(c, 183, 7, 17, bt_lbl, bt_hov ? t->accent_fg : btcol, RG_UI_ALIGN_CENTER);

    // 3. SD card pill (x=201..214) -> Storage & Memory Info
    bool sd_ok = rg_storage_ready();
    bool sd_hov = (s_dash.hover_id == HIT_SD_BAR);
    uint16_t sd_col = sd_ok ? t->ok : t->danger;
    rg_ui_fill_pill(c, 201, 3, 14, 13, sd_hov ? t->accent : t->bg_card, sd_col, !sd_hov);
    rg_ui_draw_text_micro(c, 201, 7, 14, "SD", sd_hov ? t->accent_fg : sd_col, RG_UI_ALIGN_CENTER);

    // 4. PSRAM free pill (x=216..236, green/yellow/red) -> Storage & Memory Info
    rg_stats_t stats = rg_system_get_stats();
    float free_mb = stats.freeMemoryExt / (1024.0f * 1024.0f);
    uint16_t mcol = (free_mb >= 1.5f) ? t->ok : ((free_mb >= 0.8f) ? t->warn : t->danger);
    bool mem_hov = (s_dash.hover_id == HIT_MEM_BAR);
    char mem_txt[12];
    snprintf(mem_txt, sizeof(mem_txt), "%.1fM", free_mb);
    rg_ui_fill_pill(c, 216, 3, 21, 13, mem_hov ? t->accent : t->bg_card, mcol, !mem_hov);
    rg_ui_draw_text_micro(c, 216, 7, 21, mem_txt, mem_hov ? t->accent_fg : mcol, RG_UI_ALIGN_CENTER);

    // 5. Time pill (x=238..263, always crisp gray box) -> Set Date & Time
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    bool clk_hov = (s_dash.hover_id == HIT_CLOCK_BAR);
    char clk[16];
    snprintf(clk, sizeof(clk), "%02d:%02d", tm_info->tm_hour, tm_info->tm_min);
    rg_ui_fill_pill(c, 238, 3, 26, 13, clk_hov ? t->accent : t->bg_card, t->text_sec, !clk_hov);
    rg_ui_draw_text_micro(c, 238, 7, 26, clk, clk_hov ? t->accent_fg : t->text_pri, RG_UI_ALIGN_CENTER);

    // 6. Date pill GG/AA/YY (x=265..305, always crisp gray box) -> Set Date & Time
    bool dt_hov = (s_dash.hover_id == HIT_DATE_BAR);
    char dt[32];
    int yr2 = (tm_info->tm_year >= 0 ? tm_info->tm_year : 0) % 100;
    snprintf(dt, sizeof(dt), "%02d/%02d/%02d", tm_info->tm_mday, tm_info->tm_mon + 1, yr2);
    rg_ui_fill_pill(c, 265, 3, 41, 13, dt_hov ? t->accent : t->bg_card, t->text_sec, !dt_hov);
    rg_ui_draw_text_micro(c, 265, 7, 41, dt, dt_hov ? t->accent_fg : t->text_pri, RG_UI_ALIGN_CENTER);

    // 7. Settings gear pill (x=307..317, crisp gray box)
    bool gear_hov = (s_dash.hover_id == HIT_SETTINGS_BTN);
    rg_ui_fill_pill(c, 307, 3, 11, 13, gear_hov ? t->accent : t->bg_card, t->text_sec, !gear_hov);
    rg_ui_draw_icon8(c, 309, 6, 8, 8, ICON_UI_GEAR, gear_hov ? t->accent_fg : t->text_sec);
}

static void draw_sidebar(rg_ui_canvas_t *c, const rg_ui_theme_t *t)
{
    rg_ui_fill_rect(c, 0, 20, 72, 203, t->bg_sidebar);
    rg_ui_draw_vline(c, 72, 20, 203, t->border);

    int total_apps = applications_get_count();
    int total_rows = 1 + total_apps;

    for (int r = 0; r < SIDEBAR_VISIBLE_ROWS; ++r)
    {
        int row_idx = s_dash.sys_scroll + r;
        if (row_idx >= total_rows)
            break;

        int sys_i = row_idx - 1; // -1 = ALL
        int ry = 23 + r * 16;
        bool act = (s_dash.sys_index == sys_i);
        bool hov = (s_dash.hover_id == HIT_SIDEBAR_BASE + r);

        if (act)
        {
            rg_ui_fill_rect(c, 1, ry, 69, 15, t->bg_sel);
            rg_ui_fill_rect(c, 1, ry + 1, 2, 13, (s_dash.focus_sidebar || act) ? t->accent : t->border);
        }
        else if (hov)
        {
            rg_ui_fill_rect(c, 1, ry, 69, 15, t->bg_hover);
        }

        const char *short_name = NULL;
        char label[20];
        int count = 0;

        if (sys_i < 0)
        {
            strcpy(label, "ALL");
            count = s_dash.total_rom_count;
        }
        else
        {
            retro_app_t *app = applications_get(sys_i);
            short_name = app ? app->short_name : "";
            snprintf(label, sizeof(label), "%s", short_name);
            rg_strtoupper(label);
            count = (sys_i < (int)RG_COUNT(s_dash.app_rom_counts)) ? s_dash.app_rom_counts[sys_i] : count_app_roms(app);
        }

        uint16_t fg = act ? t->text_pri : ((count > 0 || sys_i < 0) ? t->text_sec : t->text_muted);
        rg_ui_draw_icon16(c, 4, ry + 2, 10, 10, dashboard_get_sys_icon(short_name), act ? t->accent : fg);
        rg_ui_draw_text(c, 16, ry + 4, 31, label, fg, RG_UI_ALIGN_LEFT);

        char cbuf[16];
        if (count > 999) strcpy(cbuf, "999+");
        else snprintf(cbuf, sizeof(cbuf), "%d", count);

        uint16_t bbg = act ? t->accent : t->bg_card;
        uint16_t bfg = act ? t->accent_fg : (count > 0 ? t->text_sec : t->text_muted);
        rg_ui_fill_rect(c, 48, ry + 3, 20, 9, bbg);
        rg_ui_draw_text_micro(c, 48, ry + 5, 20, cbuf, bfg, RG_UI_ALIGN_CENTER);
    }

    if (total_rows > SIDEBAR_VISIBLE_ROWS)
    {
        int track_h = SIDEBAR_VISIBLE_ROWS * 16;
        int thumb_h = RG_MAX(12, (track_h * SIDEBAR_VISIBLE_ROWS) / total_rows);
        int thumb_y = 23 + ((track_h - thumb_h) * s_dash.sys_scroll) / (total_rows - SIDEBAR_VISIBLE_ROWS);
        rg_ui_fill_rect(c, 70, 23, 2, track_h, t->bg_input);
        rg_ui_fill_rect(c, 70, thumb_y, 2, thumb_h, t->accent);
    }
}

static void draw_game_list(rg_ui_canvas_t *c, const rg_ui_theme_t *t)
{
    // Search box (x=75..204, y=23..37)
    bool srch_hov = (s_dash.hover_id == HIT_SEARCH_BOX || s_dash.hover_id == HIT_SEARCH_CLEAR);
    uint16_t srch_brd = (s_dash.search_len > 0 || srch_hov) ? t->accent : t->border;
    rg_ui_draw_frame(c, 75, 23, 130, 15, srch_brd, t->bg_input, true);
    rg_ui_draw_icon8(c, 78, 27, 8, 8, ICON_UI_SEARCH, s_dash.search_len > 0 ? t->accent : t->text_muted);

    if (s_dash.search_len > 0)
    {
        char disp[52];
        snprintf(disp, sizeof(disp), "%s_", s_dash.search);
        rg_ui_draw_text(c, 89, 27, 102, disp, t->text_pri, RG_UI_ALIGN_LEFT);

        bool clr_hov = (s_dash.hover_id == HIT_SEARCH_CLEAR);
        rg_ui_fill_rect(c, 193, 25, 10, 11, clr_hov ? t->danger : t->bg_card);
        rg_ui_draw_text(c, 193, 27, 10, "×", clr_hov ? t->accent_fg : t->text_sec, RG_UI_ALIGN_CENTER);
    }
    else
    {
        rg_ui_draw_text(c, 89, 27, 112, "Search (type)...", t->text_muted, RG_UI_ALIGN_LEFT);
    }

    // List area (x=75..204, y=40..221)
    if (s_dash.items_count == 0)
    {
        rg_ui_draw_frame(c, 75, 40, 130, 181, t->border_dim, t->bg_card, true);
        if (s_dash.search_len > 0)
        {
            rg_ui_draw_text(c, 80, 102, 120, "No matches found", t->text_sec, RG_UI_ALIGN_CENTER);
            rg_ui_draw_text_micro(c, 80, 116, 120, "Press ESC to clear", t->text_muted, RG_UI_ALIGN_CENTER);
        }
        else if (s_dash.mode == VIEW_MODE_FAV)
        {
            rg_ui_draw_text(c, 80, 102, 120, "No favorites yet", t->text_sec, RG_UI_ALIGN_CENTER);
            rg_ui_draw_text_micro(c, 80, 116, 120, "Press F5 or star icon", t->text_muted, RG_UI_ALIGN_CENTER);
        }
        else if (s_dash.mode == VIEW_MODE_RECENT)
        {
            rg_ui_draw_text(c, 80, 102, 120, "No recent games", t->text_sec, RG_UI_ALIGN_CENTER);
        }
        else
        {
            rg_ui_draw_text(c, 80, 96, 120, "No ROMs found", t->text_sec, RG_UI_ALIGN_CENTER);
            retro_app_t *app = applications_get(s_dash.sys_index);
            rg_ui_draw_text_micro(c, 80, 110, 120,
                                  app ? rg_relpath(app->paths.roms) : "/sd/roms",
                                  t->accent, RG_UI_ALIGN_CENTER);
            rg_ui_draw_text_micro(c, 80, 122, 120, "Upload via SD or WebUI", t->text_muted, RG_UI_ALIGN_CENTER);
        }
        return;
    }

    bool show_sys_tag = (s_dash.mode != VIEW_MODE_ALL || s_dash.sys_index < 0);
    bool show_scroll = (s_dash.items_count > LIST_VISIBLE_ROWS);
    int row_w = show_scroll ? 126 : 130;

    for (int i = 0; i < LIST_VISIBLE_ROWS; ++i)
    {
        int idx = s_dash.list_scroll + i;
        if (idx >= s_dash.items_count)
            break;

        const dash_item_t *it = &s_dash.items[idx];
        char lbl[96];
        get_item_label(it, lbl, sizeof(lbl));

        int ry = 40 + i * 14;
        bool is_sel = (idx == s_dash.list_sel);
        bool is_hov = (s_dash.hover_id == HIT_LIST_BASE + i || s_dash.hover_id == HIT_STAR_BASE + i);

        uint16_t fill = is_sel ? t->bg_sel : (is_hov ? t->bg_hover : ((i & 1) ? t->bg_canvas : t->bg_card));
        rg_ui_fill_rect(c, 75, ry, row_w, 13, fill);
        if (is_sel)
            rg_ui_fill_rect(c, 75, ry + 1, 2, 11, s_dash.focus_sidebar ? t->border : t->accent);

        if (it->kind == ITEM_PARENT_DIR || it->kind == ITEM_FOLDER)
        {
            rg_ui_draw_icon8(c, 79, ry + 3, 8, 8, ICON_UI_FOLDER, t->warn);
            rg_ui_draw_text(c, 89, ry + 3, row_w - 16, lbl, is_sel ? t->text_pri : t->warn, RG_UI_ALIGN_LEFT);
            continue;
        }

        int text_x = 79;
        if (show_sys_tag && it->sys_name)
        {
            char tag[20];
            snprintf(tag, sizeof(tag), "%s", it->sys_name);
            rg_strtoupper(tag);
            rg_ui_fill_rect(c, 79, ry + 2, 22, 9, is_sel ? t->accent : t->bg_bar);
            rg_ui_draw_text_micro(c, 79, ry + 4, 22, tag, is_sel ? t->accent_fg : t->accent, RG_UI_ALIGN_CENTER);
            text_x = 103;
        }

        int star_x = 75 + row_w - 12;
        int text_max_w = (star_x - 3) - text_x;
        rg_ui_draw_text(c, text_x, ry + 3, text_max_w, lbl, is_sel ? t->text_pri : t->text_sec, RG_UI_ALIGN_LEFT);

        if (it->saves > 0 && it->saves != 0xFF)
            rg_ui_fill_rect(c, star_x - 3, ry + 5, 2, 3, t->ok);

        bool is_fav = it->file && bookmark_exists(BOOK_TYPE_FAVORITE, it->file);
        bool star_hov = (s_dash.hover_id == HIT_STAR_BASE + i);
        if (is_fav || is_sel || star_hov)
        {
            rg_ui_draw_icon8(c, star_x, ry + 3, 8, 8,
                             is_fav ? ICON_UI_STAR_F : ICON_UI_STAR_E,
                             is_fav ? t->star : (star_hov ? t->accent : t->text_muted));
        }
    }

    if (show_scroll)
    {
        int track_h = 180;
        int thumb_h = RG_MAX(12, (track_h * LIST_VISIBLE_ROWS) / s_dash.items_count);
        int max_sc = s_dash.items_count - LIST_VISIBLE_ROWS;
        int thumb_y = 40 + ((track_h - thumb_h) * s_dash.list_scroll) / max_sc;
        rg_ui_fill_rect(c, 202, 40, 3, track_h, t->bg_input);
        rg_ui_fill_rect(c, 202, thumb_y, 3, thumb_h, t->accent);
    }
}

static void draw_detail_panel(rg_ui_canvas_t *c, const rg_ui_theme_t *t)
{
    rg_ui_draw_frame(c, 207, 23, 111, 198, t->border, t->bg_card, true);

    if (s_dash.items_count == 0 || s_dash.list_sel < 0 || s_dash.list_sel >= s_dash.items_count)
    {
        rg_ui_draw_frame(c, 211, 27, 103, 91, t->border_dim, t->bg_input, true);
        retro_app_t *cur_app = (s_dash.sys_index >= 0) ? applications_get(s_dash.sys_index) : NULL;
        console_art_draw(c, 213, 29, 99, 87, cur_app ? cur_app->short_name : NULL, t, NULL, s_dash.art_anim_tick);
        rg_ui_draw_text_micro(c, 213, 130, 99, "Select a system", t->text_muted, RG_UI_ALIGN_CENTER);
        return;
    }

    const dash_item_t *it = &s_dash.items[s_dash.list_sel];
    char lbl[96];
    get_item_label(it, lbl, sizeof(lbl));

    if (it->kind != ITEM_GAME || !it->file)
    {
        rg_ui_draw_frame(c, 211, 27, 103, 91, t->border_dim, t->bg_input, true);
        console_art_draw(c, 213, 29, 99, 87, it->sys_name, t,
                         it->kind == ITEM_PARENT_DIR ? "Parent Folder" : "Folder",
                         s_dash.art_anim_tick);
        rg_ui_draw_text_wrapped(c, 211, 125, 103, 9, 2, lbl, t->text_pri);
        rg_ui_fill_pill(c, 211, 169, 103, 20, s_dash.hover_id == HIT_BTN_PRIMARY ? t->accent : t->bg_sel, t->accent, true);
        rg_ui_draw_text(c, 211, 175, 103, "Open Folder", s_dash.hover_id == HIT_BTN_PRIMARY ? t->accent_fg : t->text_pri, RG_UI_ALIGN_CENTER);
        return;
    }

    // Cover / Save art box (x=211..313, y=27..117 -> 103x91)
    bool art_hov = (s_dash.hover_id == HIT_ART_BOX);
    rg_ui_draw_frame(c, 211, 27, 103, 91, art_hov ? t->accent : t->border_dim, t->bg_input, true);

    const rg_image_t *main_img = NULL;
    const rg_image_t *pip_img = NULL;
    if (s_dash.cover_img && s_dash.save_img)
    {
        main_img = s_dash.preview_swap ? s_dash.save_img : s_dash.cover_img;
        pip_img  = s_dash.preview_swap ? s_dash.cover_img : s_dash.save_img;
    }
    else if (s_dash.cover_img)
    {
        main_img = s_dash.cover_img;
    }
    else if (s_dash.save_img)
    {
        main_img = s_dash.save_img;
    }

    if (main_img)
    {
        rg_ui_blit_image_fit(c, 213, 29, 99, 87, main_img);
        if (pip_img)
        {
            rg_ui_draw_frame(c, 276, 89, 36, 27, t->accent, t->bg_canvas, true);
            rg_ui_blit_image_fit(c, 277, 90, 34, 25, pip_img);
        }
    }
    else
    {
        console_art_draw(c, 213, 29, 99, 87, it->sys_name, t,
                         s_dash.sel_meta_ready ? NULL : "Loading...",
                         s_dash.art_anim_tick);
    }

    // Wrapped title (2 lines, y=121..138)
    rg_ui_draw_text_wrapped(c, 211, 121, 103, 9, 2, lbl, t->text_pri);

    // Metadata pills (y=142..163)
    char sys_up[16] = "?";
    if (it->sys_name)
    {
        snprintf(sys_up, sizeof(sys_up), "%s", it->sys_name);
        rg_strtoupper(sys_up);
    }
    rg_ui_fill_rect(c, 211, 142, 28, 10, t->bg_sel);
    rg_ui_draw_text_micro(c, 211, 144, 28, sys_up, t->accent, RG_UI_ALIGN_CENTER);

    char size_txt[32];
    if (!s_dash.sel_meta_ready)
        strcpy(size_txt, "...");
    else if (s_dash.sel_size_bytes >= 1024 * 1024)
        snprintf(size_txt, sizeof(size_txt), "%.1f MB", s_dash.sel_size_bytes / (1024.0f * 1024.0f));
    else
        snprintf(size_txt, sizeof(size_txt), "%d KB", (int)RG_MAX(1, (s_dash.sel_size_bytes + 512) / 1024));
    rg_ui_draw_text_micro(c, 242, 144, 71, size_txt, t->text_sec, RG_UI_ALIGN_RIGHT);

    char save_txt[48];
    if (!s_dash.sel_meta_ready)
        strcpy(save_txt, "Scanning saves...");
    else if (s_dash.sel_saves > 0)
        snprintf(save_txt, sizeof(save_txt), "%d Save%s (Slot %d)",
                 s_dash.sel_saves, s_dash.sel_saves > 1 ? "s" : "",
                 s_dash.sel_last_slot >= 0 ? s_dash.sel_last_slot : 0);
    else
        strcpy(save_txt, "No Saves");
    rg_ui_draw_text_micro(c, 211, 156, 103, save_txt, s_dash.sel_saves > 0 ? t->ok : t->text_muted, RG_UI_ALIGN_LEFT);

    // Clickable Action Buttons (y=169..214)
    bool has_saves = (s_dash.sel_saves > 0);
    bool is_fav = bookmark_exists(BOOK_TYPE_FAVORITE, it->file);
    bool pri_hov = (s_dash.hover_id == HIT_BTN_PRIMARY);
    uint16_t pri_fill = pri_hov ? t->text_pri : t->accent;
    rg_ui_fill_pill(c, 211, 169, 103, 20, pri_fill, t->accent, false);
    rg_ui_draw_text(c, 211, 175, 103, has_saves ? "▶ Resume" : "▶ Play", t->accent_fg, RG_UI_ALIGN_CENTER);

    if (has_saves)
    {
        bool new_hov = (s_dash.hover_id == HIT_BTN_PLAY_NEW);
        bool fav_hov = (s_dash.hover_id == HIT_BTN_FAV);
        bool mnu_hov = (s_dash.hover_id == HIT_BTN_MENU);

        rg_ui_fill_pill(c, 211, 193, 49, 19, new_hov ? t->bg_hover : t->bg_bar, new_hov ? t->accent : t->border, true);
        rg_ui_draw_text(c, 211, 199, 49, "Play", t->text_pri, RG_UI_ALIGN_CENTER);

        rg_ui_fill_pill(c, 263, 193, 23, 19, fav_hov ? t->bg_hover : t->bg_bar, is_fav ? t->star : t->border, true);
        rg_ui_draw_text(c, 263, 199, 23, is_fav ? "★" : "☆", is_fav ? t->star : t->text_sec, RG_UI_ALIGN_CENTER);

        rg_ui_fill_pill(c, 289, 193, 25, 19, mnu_hov ? t->bg_hover : t->bg_bar, mnu_hov ? t->accent : t->border, true);
        rg_ui_draw_text(c, 289, 199, 25, "...", t->text_pri, RG_UI_ALIGN_CENTER);
    }
    else
    {
        bool fav_hov = (s_dash.hover_id == HIT_BTN_FAV);
        bool mnu_hov = (s_dash.hover_id == HIT_BTN_MENU);

        rg_ui_fill_pill(c, 211, 193, 75, 19, fav_hov ? t->bg_hover : t->bg_bar, is_fav ? t->star : t->border, true);
        rg_ui_draw_text(c, 211, 199, 75, is_fav ? "★ Unfav" : "☆ Fav", is_fav ? t->star : t->text_pri, RG_UI_ALIGN_CENTER);

        rg_ui_fill_pill(c, 289, 193, 25, 19, mnu_hov ? t->bg_hover : t->bg_bar, mnu_hov ? t->accent : t->border, true);
        rg_ui_draw_text(c, 289, 199, 25, "...", t->text_pri, RG_UI_ALIGN_CENTER);
    }
}

static void draw_bottom_bar(rg_ui_canvas_t *c, const rg_ui_theme_t *t)
{
    rg_ui_draw_hline(c, 0, 223, 320, t->border);
    rg_ui_fill_rect(c, 0, 224, 320, 16, t->bg_bar);

    const char *hint = (s_dash.search_len > 0)
        ? "Search | ESC/HOME: Clear | Bksp: Del | Ent/A: Play | F5/Y: Fav"
        : "Ent/A:Play | F2/L2:Opts | F4/RL:Theme | F7/RD:BT | F8/RR:WiFi";
    rg_ui_draw_text_micro(c, 4, 229, 312, hint, t->text_sec, RG_UI_ALIGN_CENTER);
}

void dashboard_redraw(void)
{
    if (!gui.surface || !gui.surface->data)
        return;

    rg_display_sync(true);
    const rg_ui_theme_t *t = rg_ui_get_theme();
    rg_ui_canvas_t c = {
        .pixels = (uint16_t *)gui.surface->data,
        .width = gui.width,
        .height = gui.height,
    };

    rg_ui_fill_rect(&c, 0, 0, gui.width, gui.height, t->bg_canvas);
    draw_topbar(&c, t);
    draw_sidebar(&c, t);
    draw_game_list(&c, t);
    draw_detail_panel(&c, t);
    draw_bottom_bar(&c, t);

    rg_display_submit(gui.surface, 0);
}

void dashboard_request_redraw(void)
{
    mark_dirty(true);
}

static void scan_all_systems_splash(void)
{
    const rg_ui_theme_t *t = rg_ui_get_theme();
    rg_ui_canvas_t c = {
        .pixels = (uint16_t *)gui.surface->data,
        .width = gui.width,
        .height = gui.height,
    };

    int total = applications_get_count();
    for (int i = 0; i < total; ++i)
    {
        retro_app_t *app = applications_get(i);
        rg_ui_fill_rect(&c, 0, 0, gui.width, gui.height, t->bg_canvas);
        rg_ui_draw_frame(&c, 60, 78, 200, 84, t->border, t->bg_card, true);
        rg_ui_draw_text(&c, 60, 90, 200, "RETRO-GAMER", t->accent, RG_UI_ALIGN_CENTER);

        char msg[64];
        snprintf(msg, sizeof(msg), "Scanning: %s (%d/%d)", app ? app->short_name : "...", i + 1, total);
        rg_ui_draw_text(&c, 68, 112, 184, msg, t->text_pri, RG_UI_ALIGN_CENTER);

        rg_ui_draw_frame(&c, 80, 132, 160, 10, t->border, t->bg_input, true);
        int fill_w = ((i + 1) * 156) / RG_MAX(1, total);
        rg_ui_fill_rect(&c, 82, 134, fill_w, 6, t->accent);
        rg_display_submit(gui.surface, 0);

        application_ensure_init(app);
        rg_system_tick(0);
    }
}

static bool art_box_showing_placeholder(void)
{
    if (s_dash.items_count == 0 || s_dash.list_sel < 0 || s_dash.list_sel >= s_dash.items_count)
        return true;
    const dash_item_t *it = &s_dash.items[s_dash.list_sel];
    if (it->kind != ITEM_GAME || !it->file)
        return true;
    return (!s_dash.cover_img && !s_dash.save_img);
}

static void refresh_art_placeholder_anim(void)
{
    if (!gui.surface || !gui.surface->data)
        return;
    rg_display_sync(true); // Prevent display_task from scanning the footer mid-redraw
    const rg_ui_theme_t *t = rg_ui_get_theme();
    rg_ui_canvas_t c = {
        .pixels = (uint16_t *)gui.surface->data,
        .width = gui.width,
        .height = gui.height,
    };

    const char *sys_name = NULL;
    const char *badge = NULL;
    if (s_dash.items_count == 0 || s_dash.list_sel < 0 || s_dash.list_sel >= s_dash.items_count)
    {
        retro_app_t *cur_app = (s_dash.sys_index >= 0) ? applications_get(s_dash.sys_index) : NULL;
        sys_name = cur_app ? cur_app->short_name : NULL;
    }
    else
    {
        const dash_item_t *it = &s_dash.items[s_dash.list_sel];
        sys_name = it->sys_name;
        if (it->kind != ITEM_GAME || !it->file)
            badge = (it->kind == ITEM_PARENT_DIR) ? "Parent Folder" : "Folder";
        else if (!s_dash.sel_meta_ready)
            badge = "Loading...";
    }

    console_art_draw(&c, 213, 29, 99, 87, sys_name, t, badge, s_dash.art_anim_tick);
    rg_display_write_rect(213, 29, 99, 87, gui.width * 2,
                          &c.pixels[29 * gui.width + 213],
                          0); // gui.surface is RG_PIXEL_565_LE, must byte-swap to RGB565_BE for VGA
}

static int hit_test(int mx, int my)
{
    if (pt_in(mx, my, 69, 0, 21, 19))   return HIT_TAB_ALL;
    if (pt_in(mx, my, 91, 0, 22, 19))   return HIT_TAB_FAV;
    if (pt_in(mx, my, 114, 0, 39, 19))  return HIT_TAB_REC;
    if (pt_in(mx, my, 158, 0, 24, 19))  return HIT_WIFI_BAR;
    if (pt_in(mx, my, 183, 0, 17, 19))  return HIT_BT_BAR;
    if (pt_in(mx, my, 201, 0, 14, 19))  return HIT_SD_BAR;
    if (pt_in(mx, my, 216, 0, 21, 19))  return HIT_MEM_BAR;
    if (pt_in(mx, my, 238, 0, 26, 19))  return HIT_CLOCK_BAR;
    if (pt_in(mx, my, 265, 0, 41, 19))  return HIT_DATE_BAR;
    if (pt_in(mx, my, 307, 0, 13, 19))  return HIT_SETTINGS_BTN;

    if (s_dash.search_len > 0 && pt_in(mx, my, 193, 25, 10, 11))
        return HIT_SEARCH_CLEAR;
    if (pt_in(mx, my, 75, 23, 130, 15))
        return HIT_SEARCH_BOX;

    int total_rows = 1 + applications_get_count();
    for (int r = 0; r < SIDEBAR_VISIBLE_ROWS; ++r)
    {
        if (s_dash.sys_scroll + r >= total_rows)
            break;
        if (pt_in(mx, my, 1, 23 + r * 16, 69, 15))
            return HIT_SIDEBAR_BASE + r;
    }

    int row_w = (s_dash.items_count > LIST_VISIBLE_ROWS) ? 126 : 130;
    int star_x = 75 + row_w - 14;
    for (int i = 0; i < LIST_VISIBLE_ROWS; ++i)
    {
        int idx = s_dash.list_scroll + i;
        if (idx >= s_dash.items_count)
            break;
        int ry = 40 + i * 14;
        if (pt_in(mx, my, star_x, ry, 14, 13) && s_dash.items[idx].kind == ITEM_GAME)
            return HIT_STAR_BASE + i;
        if (pt_in(mx, my, 75, ry, row_w, 13))
            return HIT_LIST_BASE + i;
    }

    if (s_dash.items_count > 0 && s_dash.list_sel >= 0 && s_dash.list_sel < s_dash.items_count)
    {
        const dash_item_t *it = &s_dash.items[s_dash.list_sel];
        if (it->kind == ITEM_GAME)
        {
            if (pt_in(mx, my, 211, 27, 103, 91))
                return HIT_ART_BOX;
            if (pt_in(mx, my, 211, 169, 103, 20))
                return HIT_BTN_PRIMARY;
            if (s_dash.sel_saves > 0)
            {
                if (pt_in(mx, my, 211, 193, 49, 19)) return HIT_BTN_PLAY_NEW;
                if (pt_in(mx, my, 263, 193, 23, 19)) return HIT_BTN_FAV;
                if (pt_in(mx, my, 289, 193, 25, 19)) return HIT_BTN_MENU;
            }
            else
            {
                if (pt_in(mx, my, 211, 193, 75, 19)) return HIT_BTN_FAV;
                if (pt_in(mx, my, 289, 193, 25, 19)) return HIT_BTN_MENU;
            }
        }
        else if (pt_in(mx, my, 211, 169, 103, 20))
        {
            return HIT_BTN_PRIMARY;
        }
    }

    return HIT_NONE;
}

static void select_system(int sys_idx)
{
    int min_i = -1;
    int max_i = applications_get_count() - 1;
    if (sys_idx < min_i) sys_idx = max_i;
    if (sys_idx > max_i) sys_idx = min_i;

    if (s_dash.sys_index != sys_idx)
    {
        s_dash.sys_index = sys_idx;
        s_dash.navpath = NULL;
        s_dash.list_sel = 0;
        clamp_sidebar_scroll();
        rebuild_filtered_list(NULL);
        mark_dirty(true);
    }
}

static void select_mode(view_mode_t mode)
{
    mode = (view_mode_t)(mode % VIEW_MODE_COUNT);
    if (s_dash.mode != mode)
    {
        s_dash.mode = mode;
        s_dash.navpath = NULL;
        s_dash.list_sel = 0;
        rebuild_filtered_list(NULL);
        mark_dirty(true);
    }
}

static void move_list_cursor(int delta)
{
    if (s_dash.items_count <= 0)
        return;
    int next = s_dash.list_sel + delta;
    if (delta == -1 && next < 0)
        next = s_dash.items_count - 1;
    else if (delta == 1 && next >= s_dash.items_count)
        next = 0;
    else if (next < 0)
        next = 0;
    else if (next >= s_dash.items_count)
        next = s_dash.items_count - 1;

    if (next != s_dash.list_sel)
    {
        s_dash.list_sel = next;
        clamp_list_selection();
        schedule_media_load();
        mark_dirty(true);
    }
}

static uint32_t s_bt_prev = 0;
static bool s_bt_r2_prev = false;
static int64_t s_bt_repeat_due_us = 0;

static void sync_after_modal(rg_mouse_t *m, uint8_t *prev_btn)
{
    rg_kbd_event_t kev;
    while (rg_input_pop_key_event(&kev)) {}
    rg_input_consume_hotkey(0xFFFF);
    rg_input_get_mouse(m, true);
    *prev_btn = m->buttons;
    s_bt_prev = rg_input_get_bt_gamepad();
    s_bt_r2_prev = (rg_input_get_hotkeys() & RG_HOTKEY_TURBO) != 0;
    s_bt_repeat_due_us = 0; // Require fresh edge after closing any modal to prevent stuck scroll
    s_dash.last_input_us = rg_system_timer();
    rg_vga_set_cursor(true, m->x, m->y);
}

void dashboard_run(void)
{
    const rg_app_t *app = rg_system_get_app();
    gui_init(app->isColdBoot);
    rg_gui_sync_fabgl_theme();

    applications_init();
    bookmarks_init();

#ifdef RG_ENABLE_NETWORKING
    rg_network_init();
    s_dash.webui_enabled = rg_settings_get_number(NS_APP, SETTING_WEBUI, 1);
    if (s_dash.webui_enabled)
        webui_start();
#endif

    scan_all_systems_splash();

    memset(&s_dash, 0, sizeof(s_dash));
    s_dash.sys_index = -1; // Default to ALL systems view
    s_dash.sel_last_slot = -1;
    s_dash.last_click_row = -1;
    s_dash.last_tm_min = -1;
    s_dash.last_tm_day = -1;
    s_dash.last_net_state = -1;
    s_dash.webui_enabled = rg_settings_get_number(NS_APP, SETTING_WEBUI, 1);
    cache_rom_counts();
    mark_dirty(true);

    rebuild_filtered_list(NULL);
    dashboard_redraw();

    rg_mouse_t mouse = {0};
    rg_input_get_mouse(&mouse, true);
    uint8_t prev_btn = mouse.buttons;
    rg_vga_set_cursor(true, mouse.x, mouse.y);

    // Drain any boot key presses
    {
        rg_kbd_event_t kev;
        while (rg_input_pop_key_event(&kev)) {}
    }
    s_bt_prev = rg_input_get_bt_gamepad();
    s_bt_repeat_due_us = 0;

    while (true)
    {
        if (gui.http_lock)
        {
            rg_gui_draw_message("Web File Server Busy...");
            mark_dirty(true);
            rg_task_delay(100);
            continue;
        }

        if (gui.dirty)
        {
            gui.dirty = false;
            free_selected_media();
            application_deinit_all();
            scan_all_systems_splash();
            cache_rom_counts();
            bookmarks_reload();
            rebuild_filtered_list(NULL);
            mark_dirty(true);
        }

        int64_t now = rg_system_timer();
        rg_bt_status_t bt_chk;
        rg_bt_gamepad_get_status(&bt_chk);
        bool bt_changed = (bt_chk.connected_count != s_dash.last_bt_count ||
                           bt_chk.scanning        != s_dash.last_bt_scanning ||
                           bt_chk.enabled         != s_dash.last_bt_enabled);
        if (bt_changed)
        {
            s_dash.last_bt_count    = bt_chk.connected_count;
            s_dash.last_bt_scanning = bt_chk.scanning;
            s_dash.last_bt_enabled  = bt_chk.enabled;
            mark_dirty(true);
        }

        if (now - s_dash.last_clock_refresh_us >= 1000000)
        {
            s_dash.last_clock_refresh_us = now;
            time_t tsec = time(NULL);
            struct tm *tm_now = localtime(&tsec);
            int cur_min = tm_now ? (tm_now->tm_hour * 60 + tm_now->tm_min) : -1;
            int cur_day = tm_now ? (tm_now->tm_year * 400 + tm_now->tm_yday) : -1;
            rg_network_t net = rg_network_get_info();
            bool sd_ok = rg_storage_ready();

        #ifdef RG_ENABLE_NETWORKING
            if (s_dash.webui_enabled && net.state == RG_NETWORK_CONNECTED)
                webui_start();
        #endif

            if (cur_min != s_dash.last_tm_min || cur_day != s_dash.last_tm_day ||
                (int)net.state != s_dash.last_net_state ||
                strcmp(net.ip_addr, s_dash.last_ip) != 0 || sd_ok != s_dash.last_sd_ok)
            {
                s_dash.last_tm_min = cur_min;
                s_dash.last_tm_day = cur_day;
                s_dash.last_net_state = (int)net.state;
                snprintf(s_dash.last_ip, sizeof(s_dash.last_ip), "%s", net.ip_addr);
                s_dash.last_sd_ok = sd_ok;
                mark_dirty(true);
            }
        }

        rg_input_read_gamepad();

        // Handle Bluetooth Gamepad Navigation (strictly decoupled from PS/2 letter search)
        {
            uint32_t bt_now = rg_input_get_bt_gamepad();
            uint32_t bt_edge = bt_now & ~s_bt_prev;
            uint32_t bt_act = bt_edge;
            s_bt_prev = bt_now;

            const uint32_t nav_mask = RG_KEY_UP | RG_KEY_DOWN | RG_KEY_LEFT | RG_KEY_RIGHT | RG_KEY_L | RG_KEY_R;
            if ((bt_now & nav_mask) == 0)
            {
                s_bt_repeat_due_us = 0;
            }
            else if (bt_edge & nav_mask)
            {
                s_bt_repeat_due_us = now + 350000;
                s_dash.last_input_us = now;
            }
            else if (s_bt_repeat_due_us > 0 && now >= s_bt_repeat_due_us)
            {
                bt_act |= (bt_now & nav_mask);
                s_bt_repeat_due_us = now + 100000;
                s_dash.last_input_us = now;
            }
            if ((bt_now & nav_mask) && !s_dash.sel_meta_ready)
                s_dash.media_due_us = now + 180000;

            if (bt_edge & RG_KEY_OPTION) // L2 -> Settings (same as F2)
            {
                open_settings_modal();
                sync_after_modal(&mouse, &prev_btn);
            }
            else if (bt_edge & RG_KEY_MENU) // HOME -> Back / Clear Search (same as ESC)
            {
                if (s_dash.search_len > 0)
                {
                    s_dash.search[0] = '\0';
                    s_dash.search_len = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.navpath)
                {
                    s_dash.navpath = rg_unique_string(rg_dirname(s_dash.navpath));
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
            }
            else if (bt_act & RG_KEY_UP)
            {
                if (s_dash.focus_sidebar)
                    select_system(s_dash.sys_index - 1);
                else
                    move_list_cursor(-1);
            }
            else if (bt_act & RG_KEY_DOWN)
            {
                if (s_dash.focus_sidebar)
                    select_system(s_dash.sys_index + 1);
                else
                    move_list_cursor(1);
            }
            else if (bt_act & RG_KEY_LEFT)
            {
                if (!s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = true;
                    mark_dirty(true);
                }
                else
                    select_mode((view_mode_t)((s_dash.mode + VIEW_MODE_COUNT - 1) % VIEW_MODE_COUNT));
            }
            else if (bt_act & RG_KEY_RIGHT)
            {
                if (s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = false;
                    mark_dirty(true);
                }
                else
                    move_list_cursor(LIST_VISIBLE_ROWS);
            }
            else if (bt_act & RG_KEY_L)
            {
                if (s_dash.focus_sidebar)
                    select_mode((view_mode_t)((s_dash.mode + VIEW_MODE_COUNT - 1) % VIEW_MODE_COUNT));
                else
                    select_system(s_dash.sys_index - 1);
            }
            else if (bt_act & RG_KEY_R)
            {
                if (s_dash.focus_sidebar)
                    select_mode((view_mode_t)((s_dash.mode + 1) % VIEW_MODE_COUNT));
                else
                    select_system(s_dash.sys_index + 1);
            }
            else if (bt_edge & (RG_KEY_A | RG_KEY_START))
            {
                if (s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = false;
                    mark_dirty(true);
                }
                else if (s_dash.list_sel < s_dash.items_count)
                {
                    load_selected_media();
                    launch_item(&s_dash.items[s_dash.list_sel], s_dash.sel_saves > 0);
                    sync_after_modal(&mouse, &prev_btn);
                }
            }
            else if (bt_edge & RG_KEY_B)
            {
                if (s_dash.search_len > 0)
                {
                    s_dash.search[0] = '\0';
                    s_dash.search_len = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.navpath)
                {
                    s_dash.navpath = rg_unique_string(rg_dirname(s_dash.navpath));
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (!s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = true;
                    mark_dirty(true);
                }
            }
            else if (bt_edge & RG_KEY_Y)
            {
                if (s_dash.list_sel < s_dash.items_count)
                    toggle_selected_favorite(&s_dash.items[s_dash.list_sel]);
            }
            else if (bt_edge & RG_KEY_SELECT) // SEL -> Cycle Top Tab (same as F3)
            {
                select_mode((view_mode_t)((s_dash.mode + 1) % VIEW_MODE_COUNT));
            }
            else if (bt_edge & RG_KEY_X) // X -> Context Menu (same as F6 / RClk)
            {
                if (s_dash.list_sel < s_dash.items_count)
                {
                    open_context_menu(&s_dash.items[s_dash.list_sel]);
                    sync_after_modal(&mouse, &prev_btn);
                }
            }
        }

        // Unified Launcher Hotkeys (same keys & virtual gamepad buttons open the exact same menus)
        {
            bool r2_now = (rg_input_get_hotkeys() & RG_HOTKEY_TURBO) != 0;
            if (r2_now && !s_bt_r2_prev) // R2 -> Toggle Sidebar <-> List (same as Tab)
            {
                s_dash.focus_sidebar = !s_dash.focus_sidebar;
                mark_dirty(true);
            }
            s_bt_r2_prev = r2_now;

            if (rg_input_consume_hotkey(RG_HOTKEY_ABOUT)) // F1 / Right-Stick Up
            {
                rg_gui_about_menu();
                sync_after_modal(&mouse, &prev_btn);
                mark_dirty(true);
            }
            else if (rg_input_consume_hotkey(RG_HOTKEY_BT_MENU)) // F7 / Right-Stick Down
            {
                open_bt_gamepad_menu();
                sync_after_modal(&mouse, &prev_btn);
            }
            else if (rg_input_consume_hotkey(RG_HOTKEY_WIFI_MENU)) // F8 / Right-Stick Right
            {
                rg_gui_wifi_menu();
                sync_after_modal(&mouse, &prev_btn);
                mark_dirty(true);
            }
            else if (rg_input_consume_hotkey(RG_HOTKEY_THEME)) // F4 / Right-Stick Left
            {
                rg_ui_set_theme_id(rg_ui_get_theme_id() + 1);
                rg_settings_commit();
                mark_dirty(true);
            }
            else if (rg_input_consume_hotkey(RG_HOTKEY_SEARCH)) // Gamepad L3 -> Virtual Keyboard Search
            {
                char *q = rg_gui_input_str("Search Games", "Filter by title:", s_dash.search);
                if (q)
                {
                    snprintf(s_dash.search, sizeof(s_dash.search), "%s", q);
                    s_dash.search_len = (int)strlen(s_dash.search);
                    s_dash.focus_sidebar = false;
                    s_dash.list_sel = 0;
                    rebuild_filtered_list(NULL);
                    free(q);
                }
                sync_after_modal(&mouse, &prev_btn);
                mark_dirty(true);
            }
            else if (rg_input_consume_hotkey(RG_HOTKEY_ART_SWAP)) // Gamepad R3 -> Swap Cover / Save Art
            {
                if (s_dash.cover_img && s_dash.save_img)
                {
                    s_dash.preview_swap = !s_dash.preview_swap;
                    mark_dirty(true);
                }
            }
        }

        // Handle PS/2 Keyboard Events (zero conflict between typing and game controls)
        rg_kbd_event_t ev;
        while (rg_input_pop_key_event(&ev))
        {
            if (!ev.pressed)
                continue;

            bool ctrl_alt = (ev.modifiers & (RG_KBD_MOD_CTRL | RG_KBD_MOD_ALT)) != 0;

            if (ev.scancode == 0x0006) // F2 -> Settings
            {
                open_settings_modal();
                sync_after_modal(&mouse, &prev_btn);
            }
            else if (ev.scancode == 0x0004) // F3 -> Switch Top Tab
            {
                select_mode((view_mode_t)((s_dash.mode + 1) % VIEW_MODE_COUNT));
            }
            else if (ev.scancode == 0x0003) // F5 -> Toggle Favorite
            {
                if (s_dash.list_sel < s_dash.items_count)
                    toggle_selected_favorite(&s_dash.items[s_dash.list_sel]);
            }
            else if (ev.scancode == 0x000B) // F6 -> Context Menu
            {
                if (s_dash.list_sel < s_dash.items_count)
                {
                    open_context_menu(&s_dash.items[s_dash.list_sel]);
                    sync_after_modal(&mouse, &prev_btn);
                }
            }
            else if (ev.scancode == 0x000D) // Tab -> Toggle focus Sidebar <-> List
            {
                s_dash.focus_sidebar = !s_dash.focus_sidebar;
                mark_dirty(true);
            }
            else if (ev.scancode == 0x0175) // Arrow Up
            {
                if (s_dash.focus_sidebar)
                    select_system(s_dash.sys_index - 1);
                else
                    move_list_cursor(-1);
            }
            else if (ev.scancode == 0x0172) // Arrow Down
            {
                if (s_dash.focus_sidebar)
                    select_system(s_dash.sys_index + 1);
                else
                    move_list_cursor(1);
            }
            else if (ev.scancode == 0x016B) // Arrow Left
            {
                if (!s_dash.focus_sidebar && s_dash.items_count <= LIST_VISIBLE_ROWS)
                {
                    s_dash.focus_sidebar = true;
                    mark_dirty(true);
                }
                else if (s_dash.focus_sidebar)
                    select_mode((view_mode_t)((s_dash.mode + VIEW_MODE_COUNT - 1) % VIEW_MODE_COUNT));
                else
                    move_list_cursor(-LIST_VISIBLE_ROWS);
            }
            else if (ev.scancode == 0x0174) // Arrow Right
            {
                if (s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = false;
                    mark_dirty(true);
                }
                else
                    move_list_cursor(LIST_VISIBLE_ROWS);
            }
            else if (ev.scancode == 0x017D) // PgUp
            {
                move_list_cursor(-LIST_VISIBLE_ROWS);
            }
            else if (ev.scancode == 0x017A) // PgDn
            {
                move_list_cursor(LIST_VISIBLE_ROWS);
            }
            else if (ev.scancode == 0x016C) // Home
            {
                move_list_cursor(-s_dash.items_count);
            }
            else if (ev.scancode == 0x0169) // End
            {
                move_list_cursor(s_dash.items_count);
            }
            else if (ev.scancode == 0x005A || ev.scancode == 0x015A) // Enter
            {
                if (s_dash.focus_sidebar)
                {
                    s_dash.focus_sidebar = false;
                    mark_dirty(true);
                }
                else if (s_dash.list_sel < s_dash.items_count)
                {
                    dash_item_t *it = &s_dash.items[s_dash.list_sel];
                    load_selected_media();
                    launch_item(&s_dash.items[s_dash.list_sel], s_dash.sel_saves > 0);
                    sync_after_modal(&mouse, &prev_btn);
                    (void)it;
                }
            }
            else if (ev.scancode == 0x0076) // ESC -> Clear Search or Parent Dir (never opens F2 Settings)
            {
                if (s_dash.search_len > 0)
                {
                    s_dash.search[0] = '\0';
                    s_dash.search_len = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.navpath)
                {
                    s_dash.navpath = rg_unique_string(rg_dirname(s_dash.navpath));
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
            }
            else if (ev.scancode == 0x0066) // Backspace
            {
                if (s_dash.search_len > 0)
                {
                    while (s_dash.search_len > 0)
                    {
                        const char *p = &s_dash.search[--s_dash.search_len];
                        if (rg_utf8_decode(&p) != -1)
                            break;
                    }
                    s_dash.search[s_dash.search_len] = '\0';
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.navpath)
                {
                    s_dash.navpath = rg_unique_string(rg_dirname(s_dash.navpath));
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
            }
            else if (!ctrl_alt && ev.codepoint >= 0x20) // Type-to-search!
            {
                if (s_dash.search_len < (int)sizeof(s_dash.search) - 5)
                {
                    s_dash.focus_sidebar = false;
                    s_dash.search_len += (int)rg_utf8_encode(&s_dash.search[s_dash.search_len], (int)ev.codepoint);
                    s_dash.search[s_dash.search_len] = '\0';
                    s_dash.list_sel = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
            }
        }

        // Handle PS/2 Mouse Events
        if (rg_input_get_mouse(&mouse, true))
        {
            uint8_t pressed_btn = (mouse.buttons & ~prev_btn) | mouse.clicked;
            prev_btn = mouse.buttons;

            if (mouse.dx != 0 || mouse.dy != 0 || mouse.wheel_delta != 0 || pressed_btn != 0)
                s_dash.last_input_us = now;

            if (mouse.dx != 0 || mouse.dy != 0)
                rg_vga_move_cursor_if_visible(mouse.x, mouse.y);
            int h = hit_test(mouse.x, mouse.y);

            if ((mouse.dx != 0 || mouse.dy != 0) && h != s_dash.hover_id)
            {
                s_dash.hover_id = h;
                mark_dirty(false);
            }

            if (mouse.wheel_delta != 0)
            {
                int wstep = (mouse.wheel_delta > 0) ? -1 : 1;
                if (mouse.x <= 72)
                    select_system(s_dash.sys_index + wstep);
                else
                    move_list_cursor(wstep);
            }

            if (pressed_btn & RG_MOUSE_BTN_RIGHT)
            {
                if (h >= HIT_LIST_BASE && h < HIT_LIST_BASE + LIST_VISIBLE_ROWS)
                {
                    int row = s_dash.list_scroll + (h - HIT_LIST_BASE);
                    if (row >= 0 && row < s_dash.items_count)
                    {
                        s_dash.list_sel = row;
                        load_selected_media();
                        if (s_dash.items[row].kind == ITEM_GAME)
                        {
                            open_context_menu(&s_dash.items[row]);
                            sync_after_modal(&mouse, &prev_btn);
                        }
                    }
                }
                else if (s_dash.search_len > 0)
                {
                    s_dash.search[0] = '\0';
                    s_dash.search_len = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.navpath)
                {
                    s_dash.navpath = rg_unique_string(rg_dirname(s_dash.navpath));
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (s_dash.items_count > 0 && s_dash.list_sel < s_dash.items_count &&
                         s_dash.items[s_dash.list_sel].kind == ITEM_GAME)
                {
                    open_context_menu(&s_dash.items[s_dash.list_sel]);
                    sync_after_modal(&mouse, &prev_btn);
                }
            }
            else if (pressed_btn & RG_MOUSE_BTN_LEFT)
            {
                if (h == HIT_TAB_ALL)       select_mode(VIEW_MODE_ALL);
                else if (h == HIT_TAB_FAV)  select_mode(VIEW_MODE_FAV);
                else if (h == HIT_TAB_REC)  select_mode(VIEW_MODE_RECENT);
                else if (h == HIT_WIFI_BAR)
                {
                    rg_gui_wifi_menu();
                    sync_after_modal(&mouse, &prev_btn);
                    mark_dirty(true);
                }
                else if (h == HIT_BT_BAR)
                {
                    open_bt_gamepad_menu();
                    sync_after_modal(&mouse, &prev_btn);
                    mark_dirty(true);
                }
                else if (h == HIT_SD_BAR || h == HIT_MEM_BAR)
                {
                    open_storage_info_modal();
                    sync_after_modal(&mouse, &prev_btn);
                }
                else if (h == HIT_CLOCK_BAR || h == HIT_DATE_BAR)
                {
                    open_datetime_modal();
                    sync_after_modal(&mouse, &prev_btn);
                }
                else if (h == HIT_SETTINGS_BTN)
                {
                    open_settings_modal();
                    sync_after_modal(&mouse, &prev_btn);
                }
                else if (h == HIT_SEARCH_CLEAR)
                {
                    s_dash.search[0] = '\0';
                    s_dash.search_len = 0;
                    rebuild_filtered_list(NULL);
                    mark_dirty(true);
                }
                else if (h >= HIT_SIDEBAR_BASE && h < HIT_SIDEBAR_BASE + SIDEBAR_VISIBLE_ROWS)
                {
                    int target_sys = (s_dash.sys_scroll + (h - HIT_SIDEBAR_BASE)) - 1;
                    s_dash.focus_sidebar = false;
                    select_system(target_sys);
                }
                else if (h >= HIT_STAR_BASE && h < HIT_STAR_BASE + LIST_VISIBLE_ROWS)
                {
                    int row = s_dash.list_scroll + (h - HIT_STAR_BASE);
                    if (row >= 0 && row < s_dash.items_count)
                    {
                        s_dash.list_sel = row;
                        toggle_selected_favorite(&s_dash.items[row]);
                    }
                }
                else if (h >= HIT_LIST_BASE && h < HIT_LIST_BASE + LIST_VISIBLE_ROWS)
                {
                    int row = s_dash.list_scroll + (h - HIT_LIST_BASE);
                    if (row >= 0 && row < s_dash.items_count)
                    {
                        s_dash.focus_sidebar = false;
                        int64_t tnow = rg_system_timer();
                        if (s_dash.list_sel == row && s_dash.last_click_row == row && (tnow - s_dash.last_click_us) < 450000)
                        {
                            load_selected_media();
                            launch_item(&s_dash.items[row], s_dash.sel_saves > 0);
                        }
                        else
                        {
                            s_dash.list_sel = row;
                            s_dash.last_click_row = row;
                            s_dash.last_click_us = tnow;
                            clamp_list_selection();
                            schedule_media_load();
                            mark_dirty(true);
                        }
                    }
                }
                else if (h == HIT_ART_BOX)
                {
                    if (s_dash.cover_img && s_dash.save_img)
                    {
                        s_dash.preview_swap = !s_dash.preview_swap;
                        mark_dirty(true);
                    }
                }
                else if (h == HIT_BTN_PRIMARY)
                {
                    if (s_dash.list_sel < s_dash.items_count)
                    {
                        load_selected_media();
                        launch_item(&s_dash.items[s_dash.list_sel], s_dash.sel_saves > 0);
                        sync_after_modal(&mouse, &prev_btn);
                    }
                }
                else if (h == HIT_BTN_PLAY_NEW)
                {
                    if (s_dash.list_sel < s_dash.items_count)
                    {
                        load_selected_media();
                        launch_item(&s_dash.items[s_dash.list_sel], false);
                        sync_after_modal(&mouse, &prev_btn);
                    }
                }
                else if (h == HIT_BTN_FAV)
                {
                    if (s_dash.list_sel < s_dash.items_count)
                        toggle_selected_favorite(&s_dash.items[s_dash.list_sel]);
                }
                else if (h == HIT_BTN_MENU)
                {
                    if (s_dash.list_sel < s_dash.items_count)
                    {
                        open_context_menu(&s_dash.items[s_dash.list_sel]);
                        sync_after_modal(&mouse, &prev_btn);
                    }
                }
            }
        }

        // Lazy-load cover art & save preview once selection has stabilized
        if (!s_dash.sel_meta_ready && s_dash.items_count > 0 && rg_system_timer() >= s_dash.media_due_us)
            load_selected_media();

        now = rg_system_timer();
        if (s_dash.redraw_pending && (s_dash.immediate_redraw || now >= s_dash.hover_redraw_due_us))
        {
            s_dash.redraw_pending = false;
            s_dash.immediate_redraw = false;
            s_dash.hover_redraw_due_us = now + 33000;
            dashboard_redraw();
        }
        else if (!s_dash.redraw_pending && s_dash.sel_meta_ready && art_box_showing_placeholder() &&
                 (now - s_dash.last_input_us) > 150000 && (now - s_dash.last_art_anim_us) >= 250000)
        {
            s_dash.art_anim_tick++;
            s_dash.last_art_anim_us = now;
            refresh_art_placeholder_anim();
        }

        rg_task_delay(15);
        rg_system_tick(0);
    }
}

#endif // RG_TARGET_OLIMEX_FABGL
