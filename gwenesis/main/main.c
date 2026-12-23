#include <rg_system.h>
#include <stdio.h>
#include <stdlib.h>

#include <gwenesis.h>
#include <sdkconfig.h>
#ifdef CONFIG_SPIRAM_BANKSWITCH_ENABLE
#include "esp32/himem.h"
#endif

#define AUDIO_SAMPLE_RATE (53267)
#define AUDIO_BUFFER_LENGTH (AUDIO_SAMPLE_RATE / 60 + 1)

extern unsigned char* VRAM;
extern int zclk;
int system_clock;
int scan_line;

int16_t gwenesis_sn76489_buffer[AUDIO_BUFFER_LENGTH];
int sn76489_index;
int sn76489_clock;
int16_t gwenesis_ym2612_buffer[AUDIO_BUFFER_LENGTH];
int ym2612_index;
int ym2612_clock;

static FILE *savestate_fp = NULL;
static int savestate_errors = 0;

static bool yfm_enabled = true;
static bool z80_enabled = true;
static bool sn76489_enabled = true;

static rg_surface_t *updates[2];
static rg_surface_t *currentUpdate;
static rg_app_t *app;

static const char *SETTING_YFM_EMULATION = "yfm_enable";
static const char *SETTING_Z80_EMULATION = "z80_enable";
static const char *SETTING_SN76489_EMULATION = "sn_enable";
// --- MAIN

typedef struct {
    char key[28];
    uint32_t length;
} svar_t;

SaveState* saveGwenesisStateOpenForRead(const char* fileName)
{
    return (void*)1;
}

SaveState* saveGwenesisStateOpenForWrite(const char* fileName)
{
    return (void*)1;
}

int saveGwenesisStateGet(SaveState* state, const char* tagName)
{
    int value = 0;
    saveGwenesisStateGetBuffer(state, tagName, &value, sizeof(int));
    return value;
}

void saveGwenesisStateSet(SaveState* state, const char* tagName, int value)
{
    saveGwenesisStateSetBuffer(state, tagName, &value, sizeof(int));
}

void saveGwenesisStateGetBuffer(SaveState* state, const char* tagName, void* buffer, int length)
{
    size_t initial_pos = ftell(savestate_fp);
    bool from_start = false;
    svar_t var;

    // Odds are that calls to this func will be in order, so try searching from current file position.
    while (!from_start || ftell(savestate_fp) < initial_pos)
    {
        if (!fread(&var, sizeof(svar_t), 1, savestate_fp))
        {
            if (!from_start)
            {
                fseek(savestate_fp, 0, SEEK_SET);
                from_start = true;
                continue;
            }
            break;
        }
        if (strncmp(var.key, tagName, sizeof(var.key)) == 0)
        {
            fread(buffer, RG_MIN(var.length, length), 1, savestate_fp);
            RG_LOGI("Loaded key '%s'\n", tagName);
            return;
        }
        fseek(savestate_fp, var.length, SEEK_CUR);
    }
    RG_LOGW("Key %s NOT FOUND!\n", tagName);
    savestate_errors++;
}

void saveGwenesisStateSetBuffer(SaveState* state, const char* tagName, void* buffer, int length)
{
    // TO DO: seek the file to find if the key already exists. It's possible it could be written twice.
    svar_t var = {{0}, length};
    strncpy(var.key, tagName, sizeof(var.key) - 1);
    fwrite(&var, sizeof(var), 1, savestate_fp);
    fwrite(buffer, length, 1, savestate_fp);
    RG_LOGI("Saved key '%s'\n", tagName);
}

void gwenesis_io_get_buttons()
{
}


static rg_gui_event_t yfm_update_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
    {
        yfm_enabled = !yfm_enabled;
        rg_settings_set_number(NS_APP, SETTING_YFM_EMULATION, yfm_enabled);
    }
    strcpy(option->value, yfm_enabled ? _("On") : _("Off"));

    return RG_DIALOG_VOID;
}

static rg_gui_event_t sn76489_update_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
    {
        sn76489_enabled = !sn76489_enabled;
        rg_settings_set_number(NS_APP, SETTING_SN76489_EMULATION, sn76489_enabled);
    }
    strcpy(option->value, sn76489_enabled ? _("On") : _("Off"));

    return RG_DIALOG_VOID;
}

static rg_gui_event_t z80_update_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    if (event == RG_DIALOG_PREV || event == RG_DIALOG_NEXT)
    {
        z80_enabled = !z80_enabled;
        rg_settings_set_number(NS_APP, SETTING_Z80_EMULATION, z80_enabled);
    }
    strcpy(option->value, z80_enabled ? _("On") : _("Off"));

    return RG_DIALOG_VOID;
}

static bool screenshot_handler(const char *filename, int width, int height)
{
    return rg_surface_save_image_file(currentUpdate, filename, width, height);
}

static bool save_state_handler(const char *filename)
{
    if ((savestate_fp = fopen(filename, "wb")))
    {
        savestate_errors = 0;
        gwenesis_save_state();
        fclose(savestate_fp);
        return savestate_errors == 0;
    }
    return false;
}

static bool load_state_handler(const char *filename)
{
    if ((savestate_fp = fopen(filename, "rb")))
    {
        savestate_errors = 0;
        gwenesis_load_state();
        fclose(savestate_fp);
        if (savestate_errors == 0)
            return true;
    }
    reset_emulation();
    return false;
}

static bool reset_handler(bool hard)
{
    reset_emulation();
    return true;
}

static void event_handler(int event, void *arg)
{
    if (event == RG_EVENT_REDRAW)
    {
        rg_display_submit(currentUpdate, 0);
    }
}

static void options_handler(rg_gui_option_t *dest)
{
    *dest++ = (rg_gui_option_t){0, _("YM2612 audio "), "-", RG_DIALOG_FLAG_NORMAL, &yfm_update_cb};
    *dest++ = (rg_gui_option_t){0, _("SN76489 audio"), "-", RG_DIALOG_FLAG_NORMAL, &sn76489_update_cb};
    *dest++ = (rg_gui_option_t){0, _("Z80 emulation"), "-", RG_DIALOG_FLAG_NORMAL, &z80_update_cb};
    *dest++ = (rg_gui_option_t)RG_DIALOG_END;
}

#ifdef RG_UNIFIED_APP
void gwenesis_app_main(void)
#else
void app_main(void)
#endif
{
    const rg_handlers_t handlers = {
        .loadState = &load_state_handler,
        .saveState = &save_state_handler,
        .reset = &reset_handler,
        .screenshot = &screenshot_handler,
        .event = &event_handler,
        .options = &options_handler,
    };

#ifdef RG_UNIFIED_APP
    app = rg_system_reinit(AUDIO_SAMPLE_RATE / 2, &handlers, NULL);
#else
    app = rg_system_init(AUDIO_SAMPLE_RATE / 2, &handlers, NULL);
#endif

    yfm_enabled = rg_settings_get_number(NS_APP, SETTING_YFM_EMULATION, 1);
    sn76489_enabled = rg_settings_get_number(NS_APP, SETTING_SN76489_EMULATION, 0);
    z80_enabled = rg_settings_get_number(NS_APP, SETTING_Z80_EMULATION, 1);

    updates[0] = rg_surface_create(320, 241, RG_PIXEL_PAL565_BE, MEM_FAST);
    // updates[1] = rg_surface_create(320, 241, RG_PIXEL_PAL565_BE, MEM_FAST);
    currentUpdate = updates[0];

    // This is a hack because our new surface format doesn't yet support overdraw space easily
    updates[0]->data += 160;
    updates[0]->height = 240;
    // updates[1]->data += 160;
    // updates[1]->height = 240;

    VRAM = rg_alloc(VRAM_MAX_SIZE, MEM_FAST);

    RG_LOGI("Genesis start\n");

    size_t rom_size = 0;
    void *rom_data = NULL;

    if (rg_extension_match(app->romPath, "zip"))
    {
        if (!rg_storage_unzip_file(app->romPath, NULL, &rom_data, &rom_size, RG_FILE_ALIGN_64KB))
        {
            rg_gui_alert("ROM Load Error", "ROM file unzipping failed.\nReturning to Launcher.");
            rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
            return;
        }
        RG_LOGI("load_cartridge(%p, %d)\n", rom_data, rom_size);
        load_cartridge(rom_data, rom_size);
    }
    else
    {
        FILE *fp = fopen(app->romPath, "rb");
        if (!fp)
        {
            rg_gui_alert("ROM Load Error", "Failed to open ROM file.\nReturning to Launcher.");
            rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
            return;
        }
        fseek(fp, 0, SEEK_END);
        long fsize = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (fsize <= 0)
        {
            fclose(fp);
            rg_gui_alert("ROM Load Error", "Invalid ROM file size.\nReturning to Launcher.");
            rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
            return;
        }
        rom_size = (size_t)fsize;

        if (rom_size <= 0x280000)
        {
            fclose(fp);
            if (!rg_storage_read_file(app->romPath, &rom_data, &rom_size, RG_FILE_ALIGN_64KB))
            {
                rg_gui_alert("ROM Load Error", "ROM load failed.\nReturning to Launcher.");
                rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                return;
            }
            RG_LOGI("load_cartridge(%p, %d)\n", rom_data, rom_size);
            load_cartridge(rom_data, rom_size);
        }
        else
        {
#ifdef CONFIG_SPIRAM_BANKSWITCH_ENABLE
            const size_t low_size = 0x200000; // 2.0 MB direct PSRAM
            const size_t hi_size = ((rom_size - low_size) + (ESP_HIMEM_BLKSZ - 1)) & ~(ESP_HIMEM_BLKSZ - 1);
            size_t himem_free = esp_himem_get_free_size();
            RG_LOGI("Large MD ROM: %u B (low=%u, hi=%u, himem_free=%u)\n",
                    (unsigned)rom_size, (unsigned)low_size, (unsigned)hi_size, (unsigned)himem_free);

            if (hi_size > himem_free)
            {
                fclose(fp);
                char msg[96];
                snprintf(msg, sizeof(msg), "ROM is %.1f MB (max 6.2 MB with himem).\nReturning to Launcher.",
                         (double)rom_size / (1024.0 * 1024.0));
                rg_gui_alert("ROM Too Large", msg);
                rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                return;
            }

            unsigned char *low_buf = malloc(low_size);
            if (!low_buf)
            {
                fclose(fp);
                rg_gui_alert("ROM Load Error", "Out of PSRAM for ROM buffer.\nReturning to Launcher.");
                rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                return;
            }

            size_t got = fread(low_buf, 1, low_size, fp);
            if (got != low_size)
            {
                free(low_buf);
                fclose(fp);
                rg_gui_alert("ROM Load Error", "Failed reading ROM header/low bank.\nReturning to Launcher.");
                rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                return;
            }
            for (size_t i = 0; i < low_size; i += 2)
            {
                unsigned char tmp = low_buf[i];
                low_buf[i] = low_buf[i + 1];
                low_buf[i + 1] = tmp;
            }

            esp_himem_handle_t himem_handle = NULL;
            esp_himem_rangehandle_t himem_range = NULL;
            if (esp_himem_alloc(hi_size, &himem_handle) != ESP_OK ||
                esp_himem_alloc_map_range(8 * ESP_HIMEM_BLKSZ, &himem_range) != ESP_OK)
            {
                if (himem_handle)
                    esp_himem_free(himem_handle);
                free(low_buf);
                fclose(fp);
                rg_gui_alert("ROM Load Error", "Failed allocating himem for ROM.\nReturning to Launcher.");
                rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                return;
            }

            size_t remaining = rom_size - low_size;
            for (size_t off = 0; off < hi_size; off += ESP_HIMEM_BLKSZ)
            {
                void *ptr = NULL;
                if (esp_himem_map(himem_handle, himem_range, off, 0, ESP_HIMEM_BLKSZ, 0, &ptr) != ESP_OK || !ptr)
                {
                    esp_himem_free_map_range(himem_range);
                    esp_himem_free(himem_handle);
                    free(low_buf);
                    fclose(fp);
                    rg_gui_alert("ROM Load Error", "Failed mapping himem during load.\nReturning to Launcher.");
                    rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                    return;
                }
                unsigned char *dst = (unsigned char *)ptr;
                size_t to_read = remaining > ESP_HIMEM_BLKSZ ? ESP_HIMEM_BLKSZ : remaining;
                size_t n = to_read > 0 ? fread(dst, 1, to_read, fp) : 0;
                if (n < ESP_HIMEM_BLKSZ)
                    memset(dst + n, 0, ESP_HIMEM_BLKSZ - n);
                if (n != to_read)
                {
                    esp_himem_unmap(himem_range, ptr, ESP_HIMEM_BLKSZ);
                    esp_himem_free_map_range(himem_range);
                    esp_himem_free(himem_handle);
                    free(low_buf);
                    fclose(fp);
                    rg_gui_alert("ROM Load Error", "Short read loading ROM to himem.\nReturning to Launcher.");
                    rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
                    return;
                }
                for (size_t i = 0; i < ESP_HIMEM_BLKSZ; i += 2)
                {
                    unsigned char tmp = dst[i];
                    dst[i] = dst[i + 1];
                    dst[i + 1] = tmp;
                }
                esp_himem_unmap(himem_range, ptr, ESP_HIMEM_BLKSZ);
                remaining -= to_read;
            }
            fclose(fp);

            RG_LOGI("load_cartridge_himem(%p, %u, %u)\n", low_buf, (unsigned)low_size, (unsigned)rom_size);
            load_cartridge_himem(low_buf, low_size, rom_size, himem_handle, himem_range);
#else
            fclose(fp);
            char msg[96];
            snprintf(msg, sizeof(msg), "ROM is %.1f MB (exceeds 2.5 MB limit).\nReturning to Launcher.",
                     (double)rom_size / (1024.0 * 1024.0));
            rg_gui_alert("ROM Too Large", msg);
            rg_system_switch_app(RG_APP_LAUNCHER, NULL, NULL, 0);
            return;
#endif
        }
    }
    // free(rom_data); // load_cartridge takes ownership

    RG_LOGI("power_on()\n");
    power_on();

    RG_LOGI("reset_emulation()\n");
    reset_emulation();

    if (app->bootFlags & RG_BOOT_RESUME)
    {
        rg_emu_load_state(app->saveSlot);
    }

    rg_system_set_tick_rate(60);
    app->frameskip = 3;

    extern unsigned char gwenesis_vdp_regs[0x20];
    extern unsigned int gwenesis_vdp_status;
    extern unsigned short CRAM565[256];
    extern unsigned int screen_width, screen_height;
    extern int hint_pending;

    const uint32_t keymap[8] = {
        RG_KEY_UP, RG_KEY_DOWN, RG_KEY_LEFT, RG_KEY_RIGHT,
        RG_KEY_A, RG_KEY_B, RG_KEY_SELECT | RG_KEY_X | RG_KEY_Y, RG_KEY_START,
    };
    uint32_t p1 = 0, p1_old = 0;
    uint32_t p2 = 0, p2_old = 0;

    int skipFrames = 0;

    RG_LOGI("emulation loop\n");
    while (true)
    {
        uint32_t sys = rg_input_read_gamepad();

        if (sys & (RG_KEY_MENU | RG_KEY_OPTION))
        {
            if (sys & RG_KEY_MENU)
                rg_gui_game_menu();
            else
                rg_gui_options_menu();
            p1_old = ~0U;
            p2_old = ~0U;
        }

        p1 = rg_input_read_gamepad_player(0);
        p2 = rg_input_read_gamepad_player(1);

        if (p1 != p1_old)
        {
            for (int i = 0; i < 8; i++)
            {
                if (p1 & keymap[i])
                    gwenesis_io_pad_press_button(0, i);
                else
                    gwenesis_io_pad_release_button(0, i);
            }
            p1_old = p1;
        }
        if (p2 != p2_old)
        {
            for (int i = 0; i < 8; i++)
            {
                if (p2 & keymap[i])
                    gwenesis_io_pad_press_button(1, i);
                else
                    gwenesis_io_pad_release_button(1, i);
            }
            p2_old = p2;
        }

        int64_t startTime = rg_system_timer();
        bool drawFrame = skipFrames == 0;
        bool slowFrame = false;

        int lines_per_frame = REG1_PAL ? LINES_PER_FRAME_PAL : LINES_PER_FRAME_NTSC;
        int hint_counter = gwenesis_vdp_regs[10];

        screen_width = REG12_MODE_H40 ? 320 : 256;
        screen_height = REG1_PAL ? 240 : 224;

        gwenesis_vdp_set_buffer(currentUpdate->data);
        gwenesis_vdp_render_config();

        /* Reset the difference clocks and audio index */
        system_clock = 0;
        zclk = z80_enabled ? 0 : 0x1000000;

        ym2612_clock = yfm_enabled ? 0 : 0x1000000;
        ym2612_index = 0;

        sn76489_clock = sn76489_enabled ? 0 : 0x1000000;
        sn76489_index = 0;

        scan_line = 0;

        while (scan_line < lines_per_frame)
        {
            m68k_run(system_clock + VDP_CYCLES_PER_LINE);
            z80_run(system_clock + VDP_CYCLES_PER_LINE);

            /* Audio */
            /*  GWENESIS_AUDIO_ACCURATE:
            *    =1 : cycle accurate mode. audio is refreshed when CPUs are performing a R/W access
            *    =0 : line  accurate mode. audio is refreshed every lines.
            */
            if (GWENESIS_AUDIO_ACCURATE == 0) {
                gwenesis_SN76489_run(system_clock + VDP_CYCLES_PER_LINE);
                ym2612_run(system_clock + VDP_CYCLES_PER_LINE);
            }

            /* Video */
            if (drawFrame && scan_line < screen_height)
                gwenesis_vdp_render_line(scan_line); /* render scan_line */

            // On these lines, the line counter interrupt is reloaded
            if ((scan_line == 0) || (scan_line > screen_height)) {
                //  if (REG0_LINE_INTERRUPT != 0)
                //    printf("HINTERRUPT counter reloaded: (scan_line: %d, new
                //    counter: %d)\n", scan_line, REG10_LINE_COUNTER);
                hint_counter = REG10_LINE_COUNTER;
            }

            // interrupt line counter
            if (--hint_counter < 0) {
                if ((REG0_LINE_INTERRUPT != 0) && (scan_line <= screen_height)) {
                    hint_pending = 1;
                    // printf("Line int pending %d\n",scan_line);
                    if ((gwenesis_vdp_status & STATUS_VIRQPENDING) == 0)
                    m68k_update_irq(4);
                }
                hint_counter = REG10_LINE_COUNTER;
            }

            scan_line++;

            // vblank begin at the end of last rendered line
            if (scan_line == screen_height) {
                if (REG1_VBLANK_INTERRUPT != 0) {
                    gwenesis_vdp_status |= STATUS_VIRQPENDING;
                    m68k_set_irq(6);
                }
                z80_irq_line(1);
            }
            if (scan_line == (screen_height + 1)) {
                z80_irq_line(0);
            }

            system_clock += VDP_CYCLES_PER_LINE;
        }

        /* Audio
        * synchronize YM2612 and SN76489 to system_clock
        * it completes the missing audio sample for accurate audio mode
        */
        if (GWENESIS_AUDIO_ACCURATE == 1) {
            gwenesis_SN76489_run(system_clock);
            ym2612_run(system_clock);
        }

        // reset m68k cycles to the begin of next frame cycle
        m68k.cycles -= system_clock;

        if (drawFrame)
        {
            for (int i = 0; i < 256; ++i)
                currentUpdate->palette[i] = (CRAM565[i] << 8) | (CRAM565[i] >> 8);
            slowFrame = !rg_display_sync(false);
            currentUpdate->width = screen_width;
            currentUpdate->height = screen_height;
            rg_display_submit(currentUpdate, 0);
        }

        rg_system_tick(rg_system_timer() - startTime);

        if (yfm_enabled || z80_enabled) {
            // TODO: Mix in gwenesis_sn76489_buffer
            rg_audio_submit((void *)gwenesis_ym2612_buffer, AUDIO_BUFFER_LENGTH >> 1);
        }

        if (skipFrames == 0)
        {
            int elapsed = rg_system_timer() - startTime;
            if (app->frameskip > 0)
                skipFrames = app->frameskip;
            else if (elapsed > app->frameTime + 1500) // Allow some jitter
                skipFrames = 1; // (elapsed / frameTime)
            else if (drawFrame && slowFrame)
                skipFrames = 1;
        }
        else if (skipFrames > 0)
        {
            skipFrames--;
        }
    }
}
