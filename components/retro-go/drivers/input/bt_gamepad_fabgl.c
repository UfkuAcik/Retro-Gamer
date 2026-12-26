#include "rg_system.h"

#if RG_INPUT_BT_GAMEPAD_ENABLE

#include "bt_gamepad_fabgl.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <esp_bt.h>
#include <btstack_port_esp32.h>
#include <btstack_run_loop.h>
#include <uni.h>

#define BT_MAPPINGS_CFG_PATH   RG_STORAGE_ROOT "/Button_Config/mappings.cfg"
#define BT_SETTING_ENABLE      "BtEnable"
#define BT_SETTING_GAME_SLOTS  "BtGameSlots"
#define BT_TASK_STACK_BYTES    7168
#define BT_GAME_SCAN_WINDOW_MS 10000

#ifdef CONFIG_BLUEPAD32_MAX_DEVICES
#define BT_MAX_SLOTS CONFIG_BLUEPAD32_MAX_DEVICES
#else
#define BT_MAX_SLOTS 2
#endif

// Exact 64-bit unified masks matching FabGL-Gamepad-Tester-Configuration-Mapper
#define BP_MASK_DPAD_UP      (1ULL << 16)
#define BP_MASK_DPAD_DOWN    (1ULL << 17)
#define BP_MASK_DPAD_RIGHT   (1ULL << 18)
#define BP_MASK_DPAD_LEFT    (1ULL << 19)

#define BP_MASK_MISC_HOME    (1ULL << 20)
#define BP_MASK_MISC_START   (1ULL << 21)
#define BP_MASK_MISC_SELECT  (1ULL << 22)

#define BP_MASK_AXIS_L_UP    (1ULL << 32)
#define BP_MASK_AXIS_L_DOWN  (1ULL << 33)
#define BP_MASK_AXIS_L_LEFT  (1ULL << 34)
#define BP_MASK_AXIS_L_RIGHT (1ULL << 35)

#define BP_MASK_AXIS_R_UP    (1ULL << 36)
#define BP_MASK_AXIS_R_DOWN  (1ULL << 37)
#define BP_MASK_AXIS_R_LEFT  (1ULL << 38)
#define BP_MASK_AXIS_R_RIGHT (1ULL << 39)

typedef struct
{
    uint64_t a, b, x, y;
    uint64_t u, d, l, r;
    uint64_t l1, r1, l2, r2, l3, r3;
    uint64_t sel, str, home;
    uint64_t a_lu, a_ld, a_ll, a_lr;
    uint64_t a_ru, a_rd, a_rl, a_rr;
} bt_cfg_map_t;

typedef struct
{
    bool connected;
    bool using_sd_map;
    uni_hid_device_t *dev;
    int bp_idx;
    char controller_id[32];
    char model_name[32];
    char map_section[40];
    bt_cfg_map_t map;
    uint64_t raw_mask;
    uint32_t rg_keys;
    bool misc_home_used_elsewhere;
    bool prev_home;
    int64_t menu_hold_until;
    uint64_t raw_cfg_home;
    uint64_t raw_cfg_str;
    bool r2_turbo;
    bool prev_l3;
    bool prev_r3;
    bool prev_aru;
    bool prev_ard;
    bool prev_arl;
    bool prev_arr;
    uint8_t axis_latch;
} bt_slot_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_initialized = false;
static bool s_task_started = false;
static bool s_bt_ready = false;
static bool s_enabled = true;
static bool s_scanning = true;
static bool s_manual_scan = false;
static bool s_scan_suppressed = false;
static int s_game_target_slots = 1;
static bool s_scan_timer_active = false;
static btstack_timer_source_t s_scan_timeout_timer;
static bt_slot_t s_slots[BT_MAX_SLOTS];
static uint32_t s_combined_keys = 0;
static uint32_t s_hotkeys_held = 0;
static uint32_t s_hotkeys_latched = 0;

static void fill_default_map(bt_cfg_map_t *m)
{
    memset(m, 0, sizeof(*m));
    m->a    = BUTTON_A;
    m->b    = BUTTON_B;
    m->x    = BUTTON_X;
    m->y    = BUTTON_Y;
    m->u    = BP_MASK_DPAD_UP;
    m->d    = BP_MASK_DPAD_DOWN;
    m->l    = BP_MASK_DPAD_LEFT;
    m->r    = BP_MASK_DPAD_RIGHT;
    m->l1   = BUTTON_SHOULDER_L;
    m->r1   = BUTTON_SHOULDER_R;
    m->l2   = BUTTON_TRIGGER_L;
    m->r2   = BUTTON_TRIGGER_R;
    m->l3   = BUTTON_THUMB_L;
    m->r3   = BUTTON_THUMB_R;
    m->sel  = BP_MASK_MISC_SELECT;
    m->str  = BP_MASK_MISC_START;
    m->home = BP_MASK_MISC_HOME;
    m->a_lu = BP_MASK_AXIS_L_UP;
    m->a_ld = BP_MASK_AXIS_L_DOWN;
    m->a_ll = BP_MASK_AXIS_L_LEFT;
    m->a_lr = BP_MASK_AXIS_L_RIGHT;
    m->a_ru = BP_MASK_AXIS_R_UP;
    m->a_rd = BP_MASK_AXIS_R_DOWN;
    m->a_rl = BP_MASK_AXIS_R_LEFT;
    m->a_rr = BP_MASK_AXIS_R_RIGHT;
}

static char *trim_ascii(char *s)
{
    while (*s && (unsigned char)*s <= ' ')
        s++;
    size_t len = strlen(s);
    while (len > 0 && (unsigned char)s[len - 1] <= ' ')
        s[--len] = '\0';
    return s;
}

static bool assign_map_key(bt_cfg_map_t *m, const char *key, uint64_t val)
{
    if (strcasecmp(key, "A") == 0)    { m->a = val; return true; }
    if (strcasecmp(key, "B") == 0)    { m->b = val; return true; }
    if (strcasecmp(key, "X") == 0)    { m->x = val; return true; }
    if (strcasecmp(key, "Y") == 0)    { m->y = val; return true; }
    if (strcasecmp(key, "U") == 0)    { m->u = val; return true; }
    if (strcasecmp(key, "D") == 0)    { m->d = val; return true; }
    if (strcasecmp(key, "L") == 0)    { m->l = val; return true; }
    if (strcasecmp(key, "R") == 0)    { m->r = val; return true; }
    if (strcasecmp(key, "L1") == 0)   { m->l1 = val; return true; }
    if (strcasecmp(key, "R1") == 0)   { m->r1 = val; return true; }
    if (strcasecmp(key, "L2") == 0)   { m->l2 = val; return true; }
    if (strcasecmp(key, "R2") == 0)   { m->r2 = val; return true; }
    if (strcasecmp(key, "L3") == 0)   { m->l3 = val; return true; }
    if (strcasecmp(key, "R3") == 0)   { m->r3 = val; return true; }
    if (strcasecmp(key, "SEL") == 0)  { m->sel = val; return true; }
    if (strcasecmp(key, "STR") == 0)  { m->str = val; return true; }
    if (strcasecmp(key, "HOME") == 0) { m->home = val; return true; }
    if (strcasecmp(key, "A_LU") == 0) { m->a_lu = val; return true; }
    if (strcasecmp(key, "A_LD") == 0) { m->a_ld = val; return true; }
    if (strcasecmp(key, "A_LL") == 0) { m->a_ll = val; return true; }
    if (strcasecmp(key, "A_LR") == 0) { m->a_lr = val; return true; }
    if (strcasecmp(key, "A_RU") == 0) { m->a_ru = val; return true; }
    if (strcasecmp(key, "A_RD") == 0) { m->a_rd = val; return true; }
    if (strcasecmp(key, "A_RL") == 0) { m->a_rl = val; return true; }
    if (strcasecmp(key, "A_RR") == 0) { m->a_rr = val; return true; }
    return false;
}

static bool load_section_from_cfg(const char *target_section, bt_cfg_map_t *out_map, char *matched_name, size_t matched_len,
                                  uint64_t *out_raw_home, uint64_t *out_raw_str)
{
    FILE *fp = fopen(BT_MAPPINGS_CFG_PATH, "r");
    if (!fp)
        return false;

    bt_cfg_map_t parsed = {0};
    bool found_section = false;
    bool in_section = false;
    int assigned = 0;
    char line[160];

    while (fgets(line, sizeof(line), fp))
    {
        char *s = trim_ascii(line);
        if (!s[0] || s[0] == '#' || s[0] == ';')
            continue;

        if (s[0] == '[')
        {
            char *rb = strchr(s, ']');
            if (!rb)
                continue;
            *rb = '\0';
            char *sec = trim_ascii(s + 1);
            if (strcasecmp(sec, target_section) == 0)
            {
                if (found_section)
                    break;
                found_section = true;
                in_section = true;
                if (matched_name && matched_len > 0)
                    snprintf(matched_name, matched_len, "%s", sec);
            }
            else if (found_section)
            {
                break;
            }
            else
            {
                in_section = false;
            }
            continue;
        }

        if (in_section)
        {
            char *eq = strchr(s, '=');
            if (!eq)
                continue;
            *eq = '\0';
            char *k = trim_ascii(s);
            char *v = trim_ascii(eq + 1);
            if (k[0] && v[0])
            {
                uint64_t val = (uint64_t)strtoull(v, NULL, 10);
                if (assign_map_key(&parsed, k, val))
                    assigned++;
            }
        }
    }

    fclose(fp);
    if (found_section && assigned > 0)
    {
        if (out_raw_home)
            *out_raw_home = parsed.home;
        if (out_raw_str)
            *out_raw_str = parsed.str;

        // Compatibility with Bluepad32 v4 mapper files where deprecated MISC_BUTTON_HOME
        // aliased MISC_BUTTON_START (saving both bits: 3145728).
        const uint64_t alias_mask = BP_MASK_MISC_HOME | BP_MASK_MISC_START;
        uint64_t *non_home_fields[] = {
            &parsed.a, &parsed.b, &parsed.x, &parsed.y,
            &parsed.u, &parsed.d, &parsed.l, &parsed.r,
            &parsed.l1, &parsed.r1, &parsed.l2, &parsed.r2,
            &parsed.l3, &parsed.r3, &parsed.sel, &parsed.str,
            &parsed.a_lu, &parsed.a_ld, &parsed.a_ll, &parsed.a_lr,
            &parsed.a_ru, &parsed.a_rd, &parsed.a_rl, &parsed.a_rr,
        };
        for (size_t i = 0; i < sizeof(non_home_fields) / sizeof(non_home_fields[0]); ++i)
        {
            if (*non_home_fields[i] == alias_mask)
                *non_home_fields[i] = BP_MASK_MISC_START;
        }
        if (parsed.home == alias_mask)
            parsed.home = (parsed.str == BP_MASK_MISC_START) ? BP_MASK_MISC_HOME : BP_MASK_MISC_START;

        uint64_t all_non_home = parsed.a | parsed.b | parsed.x | parsed.y |
                                parsed.u | parsed.d | parsed.l | parsed.r |
                                parsed.l1 | parsed.r1 | parsed.l2 | parsed.r2 |
                                parsed.l3 | parsed.r3 | parsed.sel | parsed.str |
                                parsed.a_lu | parsed.a_ld | parsed.a_ll | parsed.a_lr |
                                parsed.a_ru | parsed.a_rd | parsed.a_rl | parsed.a_rr;
        if (parsed.home == 0 && (all_non_home & BP_MASK_MISC_HOME) == 0)
            parsed.home = BP_MASK_MISC_HOME;

        *out_map = parsed;
        return true;
    }
    return false;
}

static void log_mappings_file_inventory(void)
{
    FILE *fp = fopen(BT_MAPPINGS_CFG_PATH, "r");
    if (!fp)
    {
        RG_LOGI("BT mappings: '%s' not found on SD (using built-in defaults).\n", BT_MAPPINGS_CFG_PATH);
        return;
    }

    char sections[256] = {0};
    int count = 0;
    char line[160];
    while (fgets(line, sizeof(line), fp))
    {
        char *s = trim_ascii(line);
        if (s[0] == '[')
        {
            char *rb = strchr(s, ']');
            if (rb)
            {
                *rb = '\0';
                char *sec = trim_ascii(s + 1);
                count++;
                if (strlen(sections) + strlen(sec) + 4 < sizeof(sections))
                {
                    if (sections[0])
                        strcat(sections, ", ");
                    strcat(sections, sec);
                }
            }
        }
    }
    fclose(fp);

    RG_LOGI("BT mappings: found '%s' (%d section(s): %s)\n",
            BT_MAPPINGS_CFG_PATH, count, sections[0] ? sections : "(empty)");
}

static void build_controller_ids(const uni_hid_device_t *d, char ids[4][40], int *num_ids, char *primary_id, size_t primary_len)
{
    uint16_t vid = uni_hid_device_get_vendor_id((uni_hid_device_t *)d);
    uint16_t pid = uni_hid_device_get_product_id((uni_hid_device_t *)d);
    uint16_t type = (uint16_t)d->controller_type;
    const uint8_t *addr = d->conn.btaddr;
    int n = 0;

    if (vid == 0 && pid == 0)
        snprintf(primary_id, primary_len, "TYP_%04X_MAC_%02X%02X", type, addr[4], addr[5]);
    else
        snprintf(primary_id, primary_len, "VID_%04X_PID_%04X", vid, pid);

    if (vid != 0 || pid != 0)
        snprintf(ids[n++], 40, "VID_%04X_PID_%04X", vid, pid);

    snprintf(ids[n++], 40, "TYP_%04X_MAC_%02X%02X", type, addr[4], addr[5]);
    snprintf(ids[n++], 40, "TYP_%04X_MAC_%02X%02X%02X%02X%02X%02X",
             type, addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    snprintf(ids[n++], 40, "MAC_%02X%02X%02X%02X%02X%02X",
             addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);

    *num_ids = n;
}

static bool load_mapping_for_device(const uni_hid_device_t *d, bt_cfg_map_t *out_map,
                                    char *primary_id, size_t primary_len,
                                    char *matched_sec, size_t matched_len,
                                    uint64_t *out_raw_home, uint64_t *out_raw_str)
{
    char candidates[4][40];
    int count = 0;
    build_controller_ids(d, candidates, &count, primary_id, primary_len);

    for (int i = 0; i < count; ++i)
    {
        if (load_section_from_cfg(candidates[i], out_map, matched_sec, matched_len, out_raw_home, out_raw_str))
            return true;
    }

    fill_default_map(out_map);
    if (out_raw_home)
        *out_raw_home = out_map->home;
    if (out_raw_str)
        *out_raw_str = out_map->str;
    snprintf(matched_sec, matched_len, "Default");
    return false;
}

static inline bool mask_pressed(uint64_t all_inputs, uint64_t mapped)
{
    return (mapped != 0) && ((all_inputs & mapped) == mapped);
}

static bool map_uses_misc_home_outside_home(const bt_cfg_map_t *m)
{
    uint64_t all_non_home = m->a | m->b | m->x | m->y |
                            m->u | m->d | m->l | m->r |
                            m->l1 | m->r1 | m->l2 | m->r2 |
                            m->l3 | m->r3 | m->sel | m->str |
                            m->a_lu | m->a_ld | m->a_ll | m->a_lr |
                            m->a_ru | m->a_rd | m->a_rl | m->a_rr;
    return (all_non_home & BP_MASK_MISC_HOME) != 0;
}

static uint32_t slot_keys_locked(bt_slot_t *slot, int64_t now)
{
    uint32_t keys = slot->rg_keys;
    if (slot->menu_hold_until > 0)
    {
        if (now < slot->menu_hold_until)
            keys |= RG_KEY_MENU;
        else
            slot->menu_hold_until = 0;
    }
    return keys;
}

static void recompute_combined_locked(void)
{
    uint32_t keys = 0;
    bool turbo = false;

    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected)
        {
            keys |= s_slots[i].rg_keys;
            if (s_slots[i].r2_turbo)
                turbo = true;
        }
    }

    s_combined_keys = s_enabled ? keys : 0;
    if (s_enabled && turbo)
        s_hotkeys_held |= RG_HOTKEY_TURBO;
    else
        s_hotkeys_held &= ~RG_HOTKEY_TURBO;
}

static int find_slot_by_dev(const uni_hid_device_t *d)
{
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected && s_slots[i].dev == d)
            return i;
    }
    return -1;
}

static int count_connected_slots_locked(void)
{
    int count = 0;
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected)
            count++;
    }
    return count;
}

static int get_scan_stop_threshold(void)
{
    if (rg_system_get_app()->isLauncher)
        return BT_MAX_SLOTS;
    int t = s_game_target_slots;
    if (t < 0)
        t = 0;
    if (t > BT_MAX_SLOTS)
        t = BT_MAX_SLOTS;
    return t;
}

static void disarm_game_scan_timeout(void)
{
    if (s_scan_timer_active)
    {
        btstack_run_loop_remove_timer(&s_scan_timeout_timer);
        s_scan_timer_active = false;
    }
}

static void bt_scan_timeout_cb(btstack_timer_source_t *ts)
{
    (void)ts;
    s_scan_timer_active = false;
    if (s_bt_ready && s_enabled && s_scanning && !s_manual_scan)
    {
        RG_LOGI("BT game scan window elapsed; stopping active scan (BR/EDR reconnect still active).\n");
        uni_bt_enable_new_connections_unsafe(false);
    }
}

static void arm_game_scan_timeout(void)
{
    disarm_game_scan_timeout();
    btstack_run_loop_set_timer_handler(&s_scan_timeout_timer, bt_scan_timeout_cb);
    btstack_run_loop_set_timer(&s_scan_timeout_timer, BT_GAME_SCAN_WINDOW_MS);
    btstack_run_loop_add_timer(&s_scan_timeout_timer);
    s_scan_timer_active = true;
}

static void rg_bt_init_cb(int argc, const char **argv)
{
    (void)argc;
    (void)argv;
    RG_LOGI("Bluepad32 custom platform init\n");
}

static void rg_bt_on_init_complete(void)
{
    s_bt_ready = true;
    RG_LOGI("Bluepad32 ready (bt_enable=%d, scan=%d). Preserving paired NVS link keys.\n",
            (int)s_enabled, (int)s_scanning);
    bool should_scan = (s_enabled && s_scanning && !s_scan_suppressed);
    uni_bt_enable_new_connections_unsafe(should_scan);
    if (should_scan && !rg_system_get_app()->isLauncher && !s_manual_scan)
        arm_game_scan_timeout();
}

static uni_error_t rg_bt_on_device_discovered(bd_addr_t addr, const char *name, uint16_t cod, uint8_t rssi)
{
    (void)addr;
    (void)name;
    (void)cod;
    (void)rssi;
    return UNI_ERROR_SUCCESS;
}

static void rg_bt_on_device_connected(uni_hid_device_t *d)
{
    RG_LOGI("BT device connected: %p (%02X:%02X:%02X:%02X:%02X:%02X)\n", d,
            d->conn.btaddr[0], d->conn.btaddr[1], d->conn.btaddr[2],
            d->conn.btaddr[3], d->conn.btaddr[4], d->conn.btaddr[5]);
}

static void rg_bt_on_device_disconnected(uni_hid_device_t *d)
{
    RG_LOGI("BT device disconnected: %p\n", d);
    portENTER_CRITICAL(&s_lock);
    int idx = find_slot_by_dev(d);
    if (idx >= 0)
        memset(&s_slots[idx], 0, sizeof(s_slots[idx]));
    recompute_combined_locked();
    int remaining = count_connected_slots_locked();
    portEXIT_CRITICAL(&s_lock);

    if (remaining < get_scan_stop_threshold() && s_enabled && s_bt_ready && !s_scan_suppressed)
    {
        uni_bt_enable_new_connections_unsafe(true);
        if (!rg_system_get_app()->isLauncher && !s_manual_scan)
            arm_game_scan_timeout();
    }
}

static uni_error_t rg_bt_on_device_ready(uni_hid_device_t *d)
{
    int bp_idx = uni_hid_device_get_idx_for_instance(d);
    char cid[32] = {0};
    char sec[40] = {0};
    bt_cfg_map_t map;
    uint64_t raw_home = 0, raw_str = 0;
    bool from_sd = load_mapping_for_device(d, &map, cid, sizeof(cid), sec, sizeof(sec), &raw_home, &raw_str);
    const char *model = uni_gamepad_get_model_name(d->controller_type);

    int chosen = -1;
    int connected_count = 0;
    portENTER_CRITICAL(&s_lock);
    chosen = find_slot_by_dev(d);
    if (chosen < 0)
    {
        for (int i = 0; i < BT_MAX_SLOTS; ++i)
        {
            if (!s_slots[i].connected)
            {
                chosen = i;
                break;
            }
        }
    }
    if (chosen >= 0)
    {
        bt_slot_t *slot = &s_slots[chosen];
        memset(slot, 0, sizeof(*slot));
        slot->connected = true;
        slot->using_sd_map = from_sd;
        slot->dev = d;
        slot->bp_idx = bp_idx;
        snprintf(slot->controller_id, sizeof(slot->controller_id), "%s", cid);
        snprintf(slot->model_name, sizeof(slot->model_name), "%s", model ?: "Unknown");
        snprintf(slot->map_section, sizeof(slot->map_section), "%s", sec);
        slot->map = map;
        slot->raw_cfg_home = raw_home;
        slot->raw_cfg_str = raw_str;
        slot->misc_home_used_elsewhere = map_uses_misc_home_outside_home(&map);
        recompute_combined_locked();
    }
    connected_count = count_connected_slots_locked();
    portEXIT_CRITICAL(&s_lock);

    int threshold = get_scan_stop_threshold();
    RG_LOGI("BT device ready (slot=%d connected=%d/%d idx=%d id=%s model=%s): map=%s [%s]\n",
            chosen, connected_count, threshold, bp_idx, cid, model ?: "Unknown",
            from_sd ? "SD" : "Default", sec);
    RG_LOGI("BT map masks (slot=%d): rawHOME=0x%lX:%08lX rawSTR=0x%lX:%08lX HOME=0x%lX:%08lX STR=0x%lX:%08lX SEL=0x%lX:%08lX L2=0x%lX:%08lX R2=0x%lX:%08lX\n",
            chosen,
            (unsigned long)(raw_home >> 32), (unsigned long)(raw_home & 0xFFFFFFFFULL),
            (unsigned long)(raw_str >> 32),  (unsigned long)(raw_str & 0xFFFFFFFFULL),
            (unsigned long)(map.home >> 32), (unsigned long)(map.home & 0xFFFFFFFFULL),
            (unsigned long)(map.str >> 32),  (unsigned long)(map.str & 0xFFFFFFFFULL),
            (unsigned long)(map.sel >> 32),  (unsigned long)(map.sel & 0xFFFFFFFFULL),
            (unsigned long)(map.l2 >> 32),   (unsigned long)(map.l2 & 0xFFFFFFFFULL),
            (unsigned long)(map.r2 >> 32),   (unsigned long)(map.r2 & 0xFFFFFFFFULL));

    if (chosen >= 0 && d->report_parser.set_player_leds != NULL)
        d->report_parser.set_player_leds(d, (uni_gamepad_seat_t)(1U << chosen));

    if (chosen >= 0 && (connected_count >= threshold || s_scan_suppressed))
    {
        disarm_game_scan_timeout();
        s_manual_scan = false;
        uni_bt_enable_new_connections_unsafe(false);
    }

    return (chosen >= 0) ? UNI_ERROR_SUCCESS : UNI_ERROR_NO_SLOTS;
}

static void rg_bt_on_controller_data(uni_hid_device_t *d, uni_controller_t *ctl)
{
    if (!ctl || ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD)
        return;

    const uni_gamepad_t *gp = &ctl->gamepad;

    // Build exact 64-bit unified mask matching FabGL-Gamepad-Tester-Configuration-Mapper
    uint64_t all_inputs = (uint64_t)gp->buttons;
    if (gp->dpad & DPAD_UP)    all_inputs |= BP_MASK_DPAD_UP;
    if (gp->dpad & DPAD_DOWN)  all_inputs |= BP_MASK_DPAD_DOWN;
    if (gp->dpad & DPAD_RIGHT) all_inputs |= BP_MASK_DPAD_RIGHT;
    if (gp->dpad & DPAD_LEFT)  all_inputs |= BP_MASK_DPAD_LEFT;

    if (gp->misc_buttons & MISC_BUTTON_SYSTEM) all_inputs |= BP_MASK_MISC_HOME;
    if (gp->misc_buttons & MISC_BUTTON_START)  all_inputs |= BP_MASK_MISC_START;
    if (gp->misc_buttons & MISC_BUTTON_SELECT) all_inputs |= BP_MASK_MISC_SELECT;

    if (gp->axis_y < -256)  all_inputs |= BP_MASK_AXIS_L_UP;
    if (gp->axis_y >  256)  all_inputs |= BP_MASK_AXIS_L_DOWN;
    if (gp->axis_x < -256)  all_inputs |= BP_MASK_AXIS_L_LEFT;
    if (gp->axis_x >  256)  all_inputs |= BP_MASK_AXIS_L_RIGHT;

    if (gp->axis_ry < -256) all_inputs |= BP_MASK_AXIS_R_UP;
    if (gp->axis_ry >  256) all_inputs |= BP_MASK_AXIS_R_DOWN;
    if (gp->axis_rx < -256) all_inputs |= BP_MASK_AXIS_R_LEFT;
    if (gp->axis_rx >  256) all_inputs |= BP_MASK_AXIS_R_RIGHT;

    portENTER_CRITICAL(&s_lock);
    int idx = find_slot_by_dev(d);
    if (idx >= 0)
    {
        bt_slot_t *slot = &s_slots[idx];
        const bt_cfg_map_t *m = &slot->map;
        uint32_t k = 0;

        // Schmitt-trigger hysteresis on analog sticks (engage 320, release 220) to prevent stuck scroll drift
        uint8_t al = slot->axis_latch;
        al = (al & 0x01) ? ((gp->axis_y  < -220) ? al : (al & ~0x01)) : ((gp->axis_y  < -320) ? (al | 0x01) : al);
        al = (al & 0x02) ? ((gp->axis_y  >  220) ? al : (al & ~0x02)) : ((gp->axis_y  >  320) ? (al | 0x02) : al);
        al = (al & 0x04) ? ((gp->axis_x  < -220) ? al : (al & ~0x04)) : ((gp->axis_x  < -320) ? (al | 0x04) : al);
        al = (al & 0x08) ? ((gp->axis_x  >  220) ? al : (al & ~0x08)) : ((gp->axis_x  >  320) ? (al | 0x08) : al);
        al = (al & 0x10) ? ((gp->axis_ry < -220) ? al : (al & ~0x10)) : ((gp->axis_ry < -320) ? (al | 0x10) : al);
        al = (al & 0x20) ? ((gp->axis_ry >  220) ? al : (al & ~0x20)) : ((gp->axis_ry >  320) ? (al | 0x20) : al);
        al = (al & 0x40) ? ((gp->axis_rx < -220) ? al : (al & ~0x40)) : ((gp->axis_rx < -320) ? (al | 0x40) : al);
        al = (al & 0x80) ? ((gp->axis_rx >  220) ? al : (al & ~0x80)) : ((gp->axis_rx >  320) ? (al | 0x80) : al);
        slot->axis_latch = al;

        all_inputs &= ~(BP_MASK_AXIS_L_UP | BP_MASK_AXIS_L_DOWN | BP_MASK_AXIS_L_LEFT | BP_MASK_AXIS_L_RIGHT |
                        BP_MASK_AXIS_R_UP | BP_MASK_AXIS_R_DOWN | BP_MASK_AXIS_R_LEFT | BP_MASK_AXIS_R_RIGHT);
        if (al & 0x01) all_inputs |= BP_MASK_AXIS_L_UP;
        if (al & 0x02) all_inputs |= BP_MASK_AXIS_L_DOWN;
        if (al & 0x04) all_inputs |= BP_MASK_AXIS_L_LEFT;
        if (al & 0x08) all_inputs |= BP_MASK_AXIS_L_RIGHT;
        if (al & 0x10) all_inputs |= BP_MASK_AXIS_R_UP;
        if (al & 0x20) all_inputs |= BP_MASK_AXIS_R_DOWN;
        if (al & 0x40) all_inputs |= BP_MASK_AXIS_R_LEFT;
        if (al & 0x80) all_inputs |= BP_MASK_AXIS_R_RIGHT;

        if (mask_pressed(all_inputs, m->a)) k |= RG_KEY_A;
        if (mask_pressed(all_inputs, m->b)) k |= RG_KEY_B;
        if (mask_pressed(all_inputs, m->x)) k |= RG_KEY_X;
        if (mask_pressed(all_inputs, m->y)) k |= RG_KEY_Y;

        if (mask_pressed(all_inputs, m->u) || mask_pressed(all_inputs, m->a_lu)) k |= RG_KEY_UP;
        if (mask_pressed(all_inputs, m->d) || mask_pressed(all_inputs, m->a_ld)) k |= RG_KEY_DOWN;
        if (mask_pressed(all_inputs, m->l) || mask_pressed(all_inputs, m->a_ll)) k |= RG_KEY_LEFT;
        if (mask_pressed(all_inputs, m->r) || mask_pressed(all_inputs, m->a_lr)) k |= RG_KEY_RIGHT;

        if (mask_pressed(all_inputs, m->l1)) k |= RG_KEY_L;
        if (mask_pressed(all_inputs, m->r1)) k |= RG_KEY_R;
        if (mask_pressed(all_inputs, m->l2) || (!slot->using_sd_map && gp->brake > 256))
            k |= RG_KEY_OPTION;

        bool sel_held = mask_pressed(all_inputs, m->sel);
        bool str_held = mask_pressed(all_inputs, m->str);
        bool combo_menu = sel_held && str_held;
        if (sel_held && !combo_menu) k |= RG_KEY_SELECT;
        if (str_held && !combo_menu) k |= RG_KEY_START;

        // Virtual HOME (center Xbox/PS button) or SEL+STR simultaneously maps to RG_KEY_MENU (same as ESC).
        // Fall back to raw MISC_BUTTON_SYSTEM whenever no other action binds BP_MASK_MISC_HOME.
        bool home_held = combo_menu ||
                         mask_pressed(all_inputs, m->home) ||
                         (!slot->misc_home_used_elsewhere && (gp->misc_buttons & MISC_BUTTON_SYSTEM));
        if (home_held)
            k |= RG_KEY_MENU;
        if (s_enabled && home_held && !slot->prev_home)
            slot->menu_hold_until = rg_system_timer() + 100000; // 100 ms min pulse so brief AC_HOME pulses are never dropped
        slot->prev_home = home_held;

        bool r2_held  = mask_pressed(all_inputs, m->r2) || (!slot->using_sd_map && gp->throttle > 256);
        bool l3_held  = mask_pressed(all_inputs, m->l3);
        bool r3_held  = mask_pressed(all_inputs, m->r3);
        bool aru_held = mask_pressed(all_inputs, m->a_ru);
        bool ard_held = mask_pressed(all_inputs, m->a_rd);
        bool arl_held = mask_pressed(all_inputs, m->a_rl);
        bool arr_held = mask_pressed(all_inputs, m->a_rr);

        if (s_enabled)
        {
            bool is_launcher = rg_system_get_app()->isLauncher;
            if (l3_held && !slot->prev_l3)
                s_hotkeys_latched |= is_launcher ? RG_HOTKEY_SEARCH : RG_HOTKEY_QUICKSAVE;
            if (r3_held && !slot->prev_r3)
                s_hotkeys_latched |= is_launcher ? RG_HOTKEY_ART_SWAP : RG_HOTKEY_QUICKLOAD;
            if (aru_held && !slot->prev_aru)
                s_hotkeys_latched |= RG_HOTKEY_ABOUT;
            if (ard_held && !slot->prev_ard)
                s_hotkeys_latched |= RG_HOTKEY_BT_MENU;
            if (arl_held && !slot->prev_arl)
                s_hotkeys_latched |= RG_HOTKEY_THEME;
            if (arr_held && !slot->prev_arr)
                s_hotkeys_latched |= RG_HOTKEY_WIFI_MENU;
        }

        slot->raw_mask = all_inputs;
        slot->rg_keys = k;
        slot->r2_turbo = r2_held;
        slot->prev_l3 = l3_held;
        slot->prev_r3 = r3_held;
        slot->prev_aru = aru_held;
        slot->prev_ard = ard_held;
        slot->prev_arl = arl_held;
        slot->prev_arr = arr_held;

        recompute_combined_locked();
    }
    portEXIT_CRITICAL(&s_lock);
}

static const uni_property_t *rg_bt_get_property(uni_property_idx_t idx)
{
    (void)idx;
    return NULL;
}

static void rg_bt_on_oob_event(uni_platform_oob_event_t event, void *data)
{
    if (event == UNI_PLATFORM_OOB_BLUETOOTH_ENABLED)
    {
        bool scanning_now = (data != NULL);
        s_scanning = scanning_now;
        RG_LOGI("BT scanning state -> %d\n", (int)scanning_now);
    }
    else if (event == UNI_PLATFORM_OOB_GAMEPAD_SYSTEM_BUTTON)
    {
        RG_LOGD("BT OOB system button on %p\n", data);
        if (s_enabled && data != NULL)
        {
            portENTER_CRITICAL(&s_lock);
            int idx = find_slot_by_dev((uni_hid_device_t *)data);
            if (idx >= 0)
                s_slots[idx].menu_hold_until = rg_system_timer() + 100000;
            portEXIT_CRITICAL(&s_lock);
        }
    }
}

static struct uni_platform s_rg_bt_platform = {
    .name                 = "retro-gamer",
    .init                 = rg_bt_init_cb,
    .on_init_complete     = rg_bt_on_init_complete,
    .on_device_discovered = rg_bt_on_device_discovered,
    .on_device_connected  = rg_bt_on_device_connected,
    .on_device_disconnected = rg_bt_on_device_disconnected,
    .on_device_ready      = rg_bt_on_device_ready,
    .on_controller_data   = rg_bt_on_controller_data,
    .get_property         = rg_bt_get_property,
    .on_oob_event         = rg_bt_on_oob_event,
};

struct uni_platform *uni_platform_custom_create(void)
{
    return &s_rg_bt_platform;
}

static void bt_gamepad_task(void *arg)
{
    (void)arg;
    RG_LOGI("Starting Bluepad32/BTstack task on Core %d...\n", (int)xPortGetCoreID());

    btstack_init();
    uni_platform_set_custom(uni_platform_custom_create());
    uni_init(0, NULL);
    btstack_run_loop_execute();
    vTaskDelete(NULL);
}

static void start_bt_stack_if_needed(void)
{
    if (s_task_started)
        return;

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        RG_LOGW("Erasing NVS partition before BT init...\n");
        if (nvs_flash_erase() == ESP_OK)
            err = nvs_flash_init();
    }
    if (err != ESP_OK)
        RG_LOGW("nvs_flash_init returned 0x%x\n", (unsigned)err);

    s_task_started = true;
    BaseType_t ok = xTaskCreatePinnedToCore(
        bt_gamepad_task, "bt_gamepad", BT_TASK_STACK_BYTES, NULL, RG_TASK_PRIORITY_5, NULL, 0);
    if (ok != pdPASS)
    {
        s_task_started = false;
        RG_LOGE("Failed to create bt_gamepad task on Core 0!\n");
    }
}

void bt_gamepad_fabgl_init(void)
{
    if (s_initialized)
        return;

    s_initialized = true;
    memset(s_slots, 0, sizeof(s_slots));
    s_combined_keys = 0;
    s_hotkeys_held = 0;
    s_hotkeys_latched = 0;

    s_enabled = rg_settings_get_number(NS_GLOBAL, BT_SETTING_ENABLE, 1) != 0;
    s_manual_scan = false;
    int saved_slots = (int)rg_settings_get_number(NS_GLOBAL, BT_SETTING_GAME_SLOTS, 0);
    if (saved_slots < 0)
        saved_slots = 0;
    if (saved_slots > BT_MAX_SLOTS)
        saved_slots = BT_MAX_SLOTS;
    s_game_target_slots = saved_slots;

    if (!rg_system_get_app()->isLauncher && saved_slots == 0)
    {
        // No BT gamepad was active when launching from Launcher: skip active inquiry scan
        // to avoid RF/CPU buzz on game title screens; passive reconnect & manual scan remain available.
        s_scanning = false;
        s_scan_suppressed = true;
    }
    else
    {
        s_scanning = s_enabled;
        s_scan_suppressed = !s_enabled;
    }

    log_mappings_file_inventory();

    if (s_enabled)
        start_bt_stack_if_needed();
    else if (!rg_system_get_app()->isLauncher)
    {
        esp_err_t rel = esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
        RG_LOGI("BT Gamepad disabled via settings (released BT DRAM: %s).\n", esp_err_to_name(rel));
    }
    else
        RG_LOGI("BT Gamepad disabled via settings.\n");
}

void bt_gamepad_fabgl_deinit(void)
{
    if (!s_initialized)
        return;

    int disconnect_indices[BT_MAX_SLOTS];
    int disconnect_count = 0;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected)
            disconnect_indices[disconnect_count++] = s_slots[i].bp_idx;
    }
    s_combined_keys = 0;
    s_hotkeys_held = 0;
    s_hotkeys_latched = 0;
    portEXIT_CRITICAL(&s_lock);

    if (s_bt_ready)
    {
        uni_bt_enable_new_connections_safe(false);
        for (int i = 0; i < disconnect_count; ++i)
            uni_bt_disconnect_device_safe(disconnect_indices[i]);

        // Wait briefly for clean HCI disconnect so BLE pads don't hit supervision timeout (0x08) on reboot.
        for (int waited_ms = 0; disconnect_count > 0 && waited_ms < 250; waited_ms += 15)
        {
            portENTER_CRITICAL(&s_lock);
            int remaining = count_connected_slots_locked();
            portEXIT_CRITICAL(&s_lock);
            if (remaining == 0)
                break;
            rg_task_delay(15);
        }
    }
}

uint32_t bt_gamepad_fabgl_poll(void)
{
    if (!s_initialized || !s_enabled)
        return 0;
    uint32_t keys = 0;
    int64_t now = rg_system_timer();
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected)
            keys |= slot_keys_locked(&s_slots[i], now);
    }
    portEXIT_CRITICAL(&s_lock);
    return keys;
}

uint32_t bt_gamepad_fabgl_poll_slot(int slot, bool *connected)
{
    if (!s_initialized || !s_enabled || slot < 0 || slot >= BT_MAX_SLOTS)
    {
        if (connected)
            *connected = false;
        return 0;
    }

    uint32_t keys = 0;
    bool conn = false;
    int64_t now = rg_system_timer();
    portENTER_CRITICAL(&s_lock);
    conn = s_slots[slot].connected;
    if (conn)
        keys = slot_keys_locked(&s_slots[slot], now);
    portEXIT_CRITICAL(&s_lock);

    if (connected)
        *connected = conn;
    return keys;
}

int bt_gamepad_fabgl_connected_count(void)
{
    if (!s_initialized || !s_enabled)
        return 0;
    int count;
    portENTER_CRITICAL(&s_lock);
    count = count_connected_slots_locked();
    portEXIT_CRITICAL(&s_lock);
    return count;
}

void bt_gamepad_fabgl_save_session_slots(void)
{
    int count = bt_gamepad_fabgl_connected_count();
    if (count < 0)
        count = 0;
    if (count > BT_MAX_SLOTS)
        count = BT_MAX_SLOTS;
    rg_settings_set_number(NS_GLOBAL, BT_SETTING_GAME_SLOTS, count);
}

uint32_t bt_gamepad_fabgl_get_hotkeys(void)
{
    if (!s_initialized || !s_enabled)
        return 0;
    uint32_t hk;
    portENTER_CRITICAL(&s_lock);
    hk = s_hotkeys_held | s_hotkeys_latched;
    portEXIT_CRITICAL(&s_lock);
    return hk;
}

bool bt_gamepad_fabgl_consume_hotkey(rg_hotkey_t mask)
{
    if (!s_initialized || !s_enabled)
        return false;
    bool hit = false;
    portENTER_CRITICAL(&s_lock);
    if (s_hotkeys_latched & mask)
    {
        s_hotkeys_latched &= ~mask;
        hit = true;
    }
    portEXIT_CRITICAL(&s_lock);
    return hit;
}

bool bt_gamepad_fabgl_get_status(rg_bt_status_t *out)
{
    if (!out)
        return false;

    memset(out, 0, sizeof(*out));
    portENTER_CRITICAL(&s_lock);
    out->enabled = s_enabled;
    out->scanning = s_enabled && s_bt_ready && s_scanning;
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        bool conn = s_slots[i].connected;
        if (i < RG_BT_MAX_SLOTS)
        {
            out->slots[i].connected = conn;
            if (conn)
            {
                out->slots[i].using_sd_map = s_slots[i].using_sd_map;
                out->slots[i].raw_mask = s_slots[i].raw_mask;
                snprintf(out->slots[i].controller_id, sizeof(out->slots[i].controller_id), "%s", s_slots[i].controller_id);
                snprintf(out->slots[i].model_name, sizeof(out->slots[i].model_name), "%s", s_slots[i].model_name);
                snprintf(out->slots[i].map_section, sizeof(out->slots[i].map_section), "%s", s_slots[i].map_section);
            }
        }
        if (conn)
        {
            out->connected_count++;
            if (!out->connected)
            {
                out->connected = true;
                out->using_sd_map = s_slots[i].using_sd_map;
                out->raw_mask = s_slots[i].raw_mask;
                snprintf(out->controller_id, sizeof(out->controller_id), "%s", s_slots[i].controller_id);
                snprintf(out->model_name, sizeof(out->model_name), "%s", s_slots[i].model_name);
                snprintf(out->map_section, sizeof(out->map_section), "%s", s_slots[i].map_section);
            }
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return true;
}

void bt_gamepad_fabgl_set_enabled(bool enabled)
{
    s_enabled = enabled;
    s_scan_suppressed = !enabled;
    rg_settings_set_number(NS_GLOBAL, BT_SETTING_ENABLE, enabled ? 1 : 0);
    rg_settings_commit();

    if (enabled)
    {
        s_scanning = true;
        start_bt_stack_if_needed();
        if (s_bt_ready)
            uni_bt_enable_new_connections_safe(true);
    }
    else
    {
        s_scanning = false;
        int disconnect_indices[BT_MAX_SLOTS];
        int disconnect_count = 0;
        portENTER_CRITICAL(&s_lock);
        for (int i = 0; i < BT_MAX_SLOTS; ++i)
        {
            if (s_slots[i].connected)
            {
                disconnect_indices[disconnect_count++] = s_slots[i].bp_idx;
                memset(&s_slots[i], 0, sizeof(s_slots[i]));
            }
        }
        s_combined_keys = 0;
        s_hotkeys_held = 0;
        s_hotkeys_latched = 0;
        portEXIT_CRITICAL(&s_lock);

        if (s_bt_ready)
        {
            uni_bt_enable_new_connections_safe(false);
            for (int i = 0; i < disconnect_count; ++i)
                uni_bt_disconnect_device_safe(disconnect_indices[i]);
        }
    }
}

void bt_gamepad_fabgl_set_scanning(bool scanning)
{
    s_manual_scan = scanning;
    s_scan_suppressed = !scanning;
    s_scanning = scanning;
    if (scanning && !rg_system_get_app()->isLauncher)
        s_game_target_slots = BT_MAX_SLOTS;
    if (s_bt_ready && s_enabled)
        uni_bt_enable_new_connections_safe(scanning);
}

bool bt_gamepad_fabgl_reload_mappings(void)
{
    bool any_sd = false;
    log_mappings_file_inventory();

    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        uni_hid_device_t *dev = NULL;
        portENTER_CRITICAL(&s_lock);
        if (s_slots[i].connected)
            dev = s_slots[i].dev;
        portEXIT_CRITICAL(&s_lock);

        if (!dev)
            continue;

        char cid[32] = {0};
        char sec[40] = {0};
        bt_cfg_map_t map;
        uint64_t raw_home = 0, raw_str = 0;
        bool from_sd = load_mapping_for_device(dev, &map, cid, sizeof(cid), sec, sizeof(sec), &raw_home, &raw_str);
        if (from_sd)
            any_sd = true;

        portENTER_CRITICAL(&s_lock);
        if (s_slots[i].connected && s_slots[i].dev == dev)
        {
            s_slots[i].map = map;
            s_slots[i].raw_cfg_home = raw_home;
            s_slots[i].raw_cfg_str = raw_str;
            s_slots[i].misc_home_used_elsewhere = map_uses_misc_home_outside_home(&map);
            s_slots[i].using_sd_map = from_sd;
            snprintf(s_slots[i].controller_id, sizeof(s_slots[i].controller_id), "%s", cid);
            snprintf(s_slots[i].map_section, sizeof(s_slots[i].map_section), "%s", sec);
        }
        portEXIT_CRITICAL(&s_lock);

        RG_LOGI("BT map reloaded for slot %d (%s): %s [%s]\n",
                i, cid, from_sd ? "SD" : "Default", sec);
        RG_LOGI("BT map masks (slot=%d): rawHOME=0x%lX:%08lX rawSTR=0x%lX:%08lX HOME=0x%lX:%08lX STR=0x%lX:%08lX SEL=0x%lX:%08lX L2=0x%lX:%08lX R2=0x%lX:%08lX\n",
                i,
                (unsigned long)(raw_home >> 32), (unsigned long)(raw_home & 0xFFFFFFFFULL),
                (unsigned long)(raw_str >> 32),  (unsigned long)(raw_str & 0xFFFFFFFFULL),
                (unsigned long)(map.home >> 32), (unsigned long)(map.home & 0xFFFFFFFFULL),
                (unsigned long)(map.str >> 32),  (unsigned long)(map.str & 0xFFFFFFFFULL),
                (unsigned long)(map.sel >> 32),  (unsigned long)(map.sel & 0xFFFFFFFFULL),
                (unsigned long)(map.l2 >> 32),   (unsigned long)(map.l2 & 0xFFFFFFFFULL),
                (unsigned long)(map.r2 >> 32),   (unsigned long)(map.r2 & 0xFFFFFFFFULL));
    }

    return any_sd || rg_storage_exists(BT_MAPPINGS_CFG_PATH);
}

void bt_gamepad_fabgl_forget_keys(void)
{
    if (!s_task_started)
        return;

    int disconnect_indices[BT_MAX_SLOTS];
    int disconnect_count = 0;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < BT_MAX_SLOTS; ++i)
    {
        if (s_slots[i].connected)
            disconnect_indices[disconnect_count++] = s_slots[i].bp_idx;
    }
    portEXIT_CRITICAL(&s_lock);

    if (s_bt_ready)
    {
        for (int i = 0; i < disconnect_count; ++i)
            uni_bt_disconnect_device_safe(disconnect_indices[i]);
        uni_bt_del_keys_safe();
        if (s_enabled)
        {
            s_scan_suppressed = false;
            s_scanning = true;
            uni_bt_enable_new_connections_safe(true);
        }
    }
    RG_LOGI("BT paired keys cleared.\n");
}

#endif
