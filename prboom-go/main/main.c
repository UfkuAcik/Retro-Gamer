/*
 * This file is part of doom-ng-odroid-go.
 * Copyright (c) 2019 ducalex.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

#include <sys/dirent.h>
#include <sys/unistd.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <string.h>
#include <errno.h>
#include <doomtype.h>
#include <doomstat.h>
#include <doomdef.h>
#include <d_main.h>
#include <g_game.h>
#include <i_system.h>
#include <i_video.h>
#include <i_sound.h>
#include <i_main.h>
#include <m_argv.h>
#include <m_fixed.h>
#include <m_menu.h>
#include <m_misc.h>
#include <r_draw.h>
#include <r_fps.h>
#include <s_sound.h>
#include <st_stuff.h>
#include <mus2mid.h>
#include <midifile.h>
#include <oplplayer.h>
#include <rg_system.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#define AUDIO_SAMPLE_RATE 22050

#define AUDIO_BUFFER_LENGTH (AUDIO_SAMPLE_RATE / TICRATE + 1)
#define NUM_MIX_CHANNELS 8
#define SFX_CACHE_SLOTS  16

static rg_surface_t *update;
static rg_app_t *app;

static const char *doom_argv[10];

// Expected variables by doom
int snd_card = 1, mus_card = 1;
int snd_samplerate = AUDIO_SAMPLE_RATE;
int current_palette = 0;

typedef struct {
    uint16_t unused1;
    uint16_t samplerate;
    uint16_t length;
    uint16_t unused2;
    byte samples[];
} doom_sfx_t;

typedef struct {
    int sfxid;
    int lumpnum;
    const doom_sfx_t *data;
    size_t sample_count;
    uint32_t last_use;
} sfx_cache_entry_t;

typedef struct {
    const doom_sfx_t *sfx;
    size_t length;
    size_t pos;
    float factor;
    int starttic;
} channel_t;

static channel_t channels[NUM_MIX_CHANNELS];
static sfx_cache_entry_t sfx_cache[SFX_CACHE_SLOTS];
static uint32_t sfx_cache_clock = 0;
static rg_mutex_t *sound_mutex = NULL;
static rg_audio_sample_t mixbuffer[AUDIO_BUFFER_LENGTH];
static const music_player_t *music_player = &opl_synth_player;
static bool musicPlaying = false;
static volatile bool soundTaskStop = false;
static volatile bool soundTaskRunning = false;
static volatile bool soundTaskPaused = false;
static volatile bool soundTaskInPause = false;
static int sound_pause_depth = 0;
static int doom_session_gamma = -1;
static bool resume_pending = false;

void doom_pause_sound(bool pause)
{
    if (pause)
    {
        if (sound_pause_depth++ == 0)
        {
            soundTaskPaused = true;
            for (int i = 0; i < 30 && soundTaskRunning && !soundTaskInPause; ++i)
                rg_task_delay(10);
        }
    }
    else
    {
        if (sound_pause_depth > 0 && --sound_pause_depth == 0)
            soundTaskPaused = false;
    }
}

static void stop_sound_task(void)
{
    sound_pause_depth = 0;
    soundTaskPaused = false;
    soundTaskStop = true;
    for (int i = 0; i < 50 && soundTaskRunning; ++i)
        rg_task_delay(10);
}

static bool sfx_ptr_in_use_locked(const doom_sfx_t *ptr)
{
    if (!ptr)
        return false;
    for (int i = 0; i < NUM_MIX_CHANNELS; i++)
    {
        if (channels[i].sfx == ptr)
            return true;
    }
    return false;
}

static const doom_sfx_t *sfx_cache_get(int sfxid, size_t *out_len)
{
    if (sfxid <= 0 || sfxid >= NUMSFX)
        return NULL;

    int lumpnum = S_sfx[sfxid].lumpnum;
    if (lumpnum < 0)
        return NULL;

    if (sound_mutex)
        rg_mutex_take(sound_mutex, 100);

    // Cache hit
    for (int i = 0; i < SFX_CACHE_SLOTS; i++)
    {
        if (sfx_cache[i].data && sfx_cache[i].sfxid == sfxid && sfx_cache[i].lumpnum == lumpnum)
        {
            sfx_cache[i].last_use = ++sfx_cache_clock;
            const doom_sfx_t *ret = sfx_cache[i].data;
            if (out_len)
                *out_len = sfx_cache[i].sample_count;
            if (sound_mutex)
                rg_mutex_give(sound_mutex);
            return ret;
        }
    }

    // Choose an empty slot or LRU entry not currently playing on any channel
    int victim = -1;
    uint32_t oldest_use = UINT32_MAX;
    for (int i = 0; i < SFX_CACHE_SLOTS; i++)
    {
        if (!sfx_cache[i].data)
        {
            victim = i;
            break;
        }
        if (!sfx_ptr_in_use_locked(sfx_cache[i].data) && sfx_cache[i].last_use < oldest_use)
        {
            oldest_use = sfx_cache[i].last_use;
            victim = i;
        }
    }

    if (victim < 0)
    {
        if (sound_mutex)
            rg_mutex_give(sound_mutex);
        return NULL;
    }

    int evict_lump = sfx_cache[victim].data ? sfx_cache[victim].lumpnum : -1;
    sfx_cache[victim].data = NULL;
    sfx_cache[victim].sfxid = 0;
    sfx_cache[victim].lumpnum = -1;
    sfx_cache[victim].sample_count = 0;

    if (sound_mutex)
        rg_mutex_give(sound_mutex);

    if (evict_lump >= 0)
        W_UnlockLumpNum(evict_lump);

    int lump_len = W_LumpLength(lumpnum);
    if (lump_len <= 8)
        return NULL;

    const doom_sfx_t *data = W_CacheLumpNum(lumpnum);
    if (!data || data->samplerate == 0)
    {
        if (data)
            W_UnlockLumpNum(lumpnum);
        return NULL;
    }

    uint32_t hdr_len = (uint32_t)data->length | ((uint32_t)data->unused2 << 16);
    size_t max_len = (size_t)(lump_len - 8);
    size_t sample_count = (hdr_len > 0 && hdr_len < max_len) ? (size_t)hdr_len : max_len;

    if (sound_mutex)
        rg_mutex_take(sound_mutex, 100);

    sfx_cache[victim].sfxid = sfxid;
    sfx_cache[victim].lumpnum = lumpnum;
    sfx_cache[victim].data = data;
    sfx_cache[victim].sample_count = sample_count;
    sfx_cache[victim].last_use = ++sfx_cache_clock;

    if (sound_mutex)
        rg_mutex_give(sound_mutex);

    if (out_len)
        *out_len = sample_count;
    return data;
}

// TO DO: Detect when menu is open so we can send better keys.

static const struct {int mask; int *key;} keymap[] = {
    {RG_KEY_UP, &key_up},
    {RG_KEY_DOWN, &key_down},
    {RG_KEY_LEFT, &key_left},
    {RG_KEY_RIGHT, &key_right},
    {RG_KEY_A, &key_fire},
    {RG_KEY_A, &key_enter},
    {RG_KEY_B, &key_speed},
    {RG_KEY_B, &key_strafe},
    {RG_KEY_B, &key_backspace},
#ifdef RG_TARGET_OLIMEX_FABGL
    {RG_KEY_X, &key_map},
    {RG_KEY_Y, &key_use},
    {RG_KEY_L, &key_strafeleft},
    {RG_KEY_R, &key_straferight},
#else
    {RG_KEY_MENU, &key_escape},
    {RG_KEY_OPTION, &key_map},
    {RG_KEY_START, &key_use},
#endif
    {RG_KEY_SELECT, &key_weapontoggle},
};

static const char *SETTING_GAMMA = "Gamma";
#ifdef RG_TARGET_OLIMEX_FABGL
static bool open_doom_menu_pending = false;

static rg_gui_event_t doom_menu_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    (void)option;
    if (event == RG_DIALOG_ENTER)
    {
        open_doom_menu_pending = true;
        return RG_DIALOG_SELECT;
    }
    return RG_DIALOG_VOID;
}
#endif


static rg_gui_event_t gamma_update_cb(rg_gui_option_t *option, rg_gui_event_t event)
{
    int gamma = usegamma;
    int max = 9;

    if (event == RG_DIALOG_PREV)
        gamma = gamma > 0 ? gamma - 1 : max;

    if (event == RG_DIALOG_NEXT)
        gamma = gamma < max ? gamma + 1 : 0;

    if (gamma != usegamma)
    {
        usegamma = gamma;
        rg_settings_set_number(NS_APP, SETTING_GAMMA, gamma);
        I_SetPalette(current_palette);
        return RG_DIALOG_REDRAW;
    }

    sprintf(option->value, "%d/%d", gamma, max);

    return RG_DIALOG_VOID;
}


void I_StartFrame(void)
{
    //
}

void I_UpdateNoBlit(void)
{
    //
}

void I_FinishUpdate(void)
{
    rg_display_submit(update, 0);
    rg_display_sync(true); // Wait for update->buffer to be released
}

bool I_StartDisplay(void)
{
    return true;
}

void I_EndDisplay(void)
{
    //
}

void I_SetPalette(int pal)
{
    uint16_t *palette = V_BuildPalette(pal, 16);
    for (int i = 0; i < 256; i++)
        update->palette[i] = palette[i] << 8 | palette[i] >> 8;
    Z_Free(palette);
    current_palette = pal;
}

void I_InitGraphics(void)
{
    // set first three to standard values
    for (int i = 0; i < 3; i++)
    {
        screens[i].width = SCREENWIDTH;
        screens[i].height = SCREENHEIGHT;
        screens[i].byte_pitch = SCREENWIDTH;
    }

    // Main screen uses internal ram for speed
    screens[0].data = update->data;
    screens[0].not_on_heap = true;

    // statusbar
    screens[4].width = SCREENWIDTH;
    screens[4].height = (ST_SCALED_HEIGHT + 1);
    screens[4].byte_pitch = SCREENWIDTH;
}

int I_GetTimeMS(void)
{
    return rg_system_timer() / 1000;
}

int I_GetTime(void)
{
    return I_GetTimeMS() * TICRATE * realtic_clock_rate / 100000;
}

void I_uSleep(unsigned long usecs)
{
    rg_usleep(usecs);
}

void I_SafeExit(int rc)
{
    rg_system_exit();
}

const char *I_DoomExeDir(void)
{
    return RG_BASE_PATH_ROMS "/doom";
}

void I_UpdateSoundParams(int handle, int volume, int seperation, int pitch)
{
}

int I_StartSound(int sfxid, int channel, int vol, int sep, int pitch, int priority)
{
    int oldest = gametic;
    int slot = 0;
    size_t sfx_len = 0;
    const doom_sfx_t *data = sfx_cache_get(sfxid, &sfx_len);

    // Unknown or unavailable sound
    if (!data || sfx_len == 0 || data->samplerate == 0)
        return -1;

    if (sound_mutex)
        rg_mutex_take(sound_mutex, 100);

    // These sounds are played only once at a time. Stop any running ones.
    if (sfxid == sfx_sawup || sfxid == sfx_sawidl || sfxid == sfx_sawful
        || sfxid == sfx_sawhit || sfxid == sfx_stnmov || sfxid == sfx_pistol)
    {
        for (int i = 0; i < NUM_MIX_CHANNELS; i++)
        {
            if (channels[i].sfx == data)
                channels[i].sfx = NULL;
        }
    }

    // Find available channel or steal the oldest
    for (int i = 0; i < NUM_MIX_CHANNELS; i++)
    {
        if (channels[i].sfx == NULL)
        {
            slot = i;
            break;
        }
        else if (channels[i].starttic < oldest)
        {
            slot = i;
            oldest = channels[i].starttic;
        }
    }

    channel_t *chan = &channels[slot];
    chan->sfx = data;
    chan->length = sfx_len;
    chan->factor = (float)data->samplerate / snd_samplerate;
    chan->pos = 0;
    chan->starttic = gametic;

    if (sound_mutex)
        rg_mutex_give(sound_mutex);

    return slot;
}

void I_StopSound(int handle)
{
    if (handle >= 0 && handle < NUM_MIX_CHANNELS)
    {
        if (sound_mutex)
            rg_mutex_take(sound_mutex, 100);
        channels[handle].sfx = NULL;
        if (sound_mutex)
            rg_mutex_give(sound_mutex);
    }
}

bool I_SoundIsPlaying(int handle)
{
    // return (handle < NUM_MIX_CHANNELS && channels[handle].sfx);
    return false;
}

bool I_AnySoundStillPlaying(void)
{
    for (int i = 0; i < NUM_MIX_CHANNELS; i++)
        if (channels[i].sfx)
            return true;
    return false;
}

static void soundTask(void *arg)
{
    soundTaskRunning = true;
    while (!soundTaskStop)
    {
        if (soundTaskPaused)
        {
            soundTaskInPause = true;
            rg_task_delay(10);
            continue;
        }
        soundTaskInPause = false;

        bool haveMusic = snd_MusicVolume > 0 && musicPlaying;
        bool haveSFX = snd_SfxVolume > 0 && I_AnySoundStillPlaying();

        if (haveMusic)
        {
            music_player->render(mixbuffer, AUDIO_BUFFER_LENGTH);
        }

        if (haveSFX)
        {
            if (sound_mutex)
                rg_mutex_take(sound_mutex, 100);

            int16_t *audioBuffer = (int16_t *)mixbuffer;
            int16_t *audioBufferEnd = audioBuffer + AUDIO_BUFFER_LENGTH * 2;
            while (audioBuffer < audioBufferEnd)
            {
                int totalSample = 0;
                int totalSources = 0;
                int sample;

                for (int i = 0; i < NUM_MIX_CHANNELS; i++)
                {
                    channel_t *chan = &channels[i];
                    if (!chan->sfx)
                        continue;

                    size_t pos = (size_t)(chan->pos++ * chan->factor);

                    if (pos >= chan->length)
                    {
                        chan->sfx = NULL;
                    }
                    else if ((sample = chan->sfx->samples[pos]))
                    {
                        totalSample += sample - 127;
                        totalSources++;
                    }
                }

                totalSample <<= 7;
                totalSample /= (16 - snd_SfxVolume);

                if (haveMusic)
                {
                    totalSample += *audioBuffer;
                    totalSources += (totalSources == 0);
                }

                if (totalSources > 0)
                    totalSample /= totalSources;

                if (totalSample > 32767)
                    totalSample = 32767;
                else if (totalSample < -32768)
                    totalSample = -32768;

                *audioBuffer++ = totalSample;
                *audioBuffer++ = totalSample;
            }

            if (sound_mutex)
                rg_mutex_give(sound_mutex);
        }

        if (!haveMusic && !haveSFX)
        {
            memset(mixbuffer, 0, sizeof(mixbuffer));
        }

        rg_audio_submit(mixbuffer, AUDIO_BUFFER_LENGTH);
    }
    soundTaskRunning = false;
}

void I_InitSound(void)
{
    if (!sound_mutex)
        sound_mutex = rg_mutex_create();

    memset(channels, 0, sizeof(channels));
    memset(sfx_cache, 0, sizeof(sfx_cache));
    sfx_cache_clock = 0;

    music_player->init(snd_samplerate);
    music_player->setvolume(snd_MusicVolume);

    soundTaskStop = false;
    rg_task_create("doom_sound", &soundTask, NULL, 4096, RG_TASK_PRIORITY_2, 1);
}

void I_ShutdownSound(void)
{
    stop_sound_task();
    memset(channels, 0, sizeof(channels));
    for (int i = 0; i < SFX_CACHE_SLOTS; i++)
    {
        if (sfx_cache[i].data && sfx_cache[i].lumpnum >= 0)
            W_UnlockLumpNum(sfx_cache[i].lumpnum);
        sfx_cache[i].data = NULL;
        sfx_cache[i].sfxid = 0;
        sfx_cache[i].lumpnum = -1;
        sfx_cache[i].sample_count = 0;
    }
    music_player->shutdown();
}

void I_PlaySong(int handle, int looping)
{
    music_player->play((void *)handle, looping);
    musicPlaying = true;
}

void I_PauseSong(int handle)
{
    music_player->pause();
    musicPlaying = false;
}

void I_ResumeSong(int handle)
{
    music_player->resume();
    musicPlaying = true;
}

void I_StopSong(int handle)
{
    music_player->stop();
    musicPlaying = false;
}

void I_UnRegisterSong(int handle)
{
    music_player->unregistersong((void *)handle);
}

int I_RegisterSong(const void *data, size_t len)
{
    uint8_t *mid = NULL;
    size_t midlen;
    int handle = 0;

    if (mus2mid(data, len, &mid, &midlen, 64) == 0)
        handle = (int)music_player->registersong(mid, midlen);
    else
        handle = (int)music_player->registersong(data, len);

    free(mid);

    return handle;
}

void I_SetMusicVolume(int volume)
{
    music_player->setvolume(volume);
}

void I_StartTic(void)
{
    static int64_t last_time = 0;
    static int32_t prev_joystick = 0x0000;
#ifdef RG_TARGET_OLIMEX_FABGL
    static bool start_combo_suppressed = false;
    if (resume_pending)
    {
        resume_pending = false;
        rg_emu_load_state(app->saveSlot);
        realtic_clock_rate = app->speed * 100;
        R_InitInterpolation();
        prev_joystick = rg_input_read_gamepad();
        last_time = rg_system_timer();
        return;
    }
#else
    static int32_t rg_menu_delay = 0;
#endif
    uint32_t joystick = rg_input_read_gamepad();
    uint32_t changed = prev_joystick ^ joystick;
    event_t event = {0};

#ifdef RG_TARGET_OLIMEX_FABGL
    if (joystick & (RG_KEY_MENU | RG_KEY_OPTION))
    {
        start_combo_suppressed = true;
        doom_pause_sound(true);
        Z_FreeTags(PU_CACHE, PU_CACHE); // Reclaim cached lumps before opening OSD
        if (joystick & RG_KEY_MENU)
            rg_gui_game_menu();
        else
            rg_gui_options_menu();
        if (open_doom_menu_pending)
        {
            open_doom_menu_pending = false;
            M_StartControlPanel();
        }
        doom_pause_sound(false);
        realtic_clock_rate = app->speed * 100;
        R_InitInterpolation();
        {
            rg_kbd_event_t drain;
            while (rg_input_pop_key_event(&drain)) {}
        }
        prev_joystick = rg_input_read_gamepad();
        if (!(prev_joystick & RG_KEY_START))
            start_combo_suppressed = false;
        rg_system_tick(0);
        last_time = rg_system_timer();
        return;
    }

    if ((joystick & RG_KEY_START) && (joystick & RG_KEY_SELECT))
        start_combo_suppressed = true;

    // Keyboard shortcuts: 'M' toggles DOOM's built-in menu anytime; 'Enter' confirms inside menu
    {
        rg_kbd_event_t kev;
        while (rg_input_pop_key_event(&kev))
        {
            if (!kev.pressed)
                continue;
            if (kev.scancode == 0x003A) // 'M' key -> toggle DOOM menu
            {
                event.type = ev_keydown;
                event.data1 = key_escape;
                D_PostEvent(&event);
                event.type = ev_keyup;
                event.data1 = key_escape;
                D_PostEvent(&event);
            }
            else if (menuactive && (kev.scancode == 0x005A || kev.scancode == 0x015A)) // Enter -> confirm in menu
            {
                start_combo_suppressed = true;
                event.type = ev_keydown;
                event.data1 = key_enter;
                D_PostEvent(&event);
                event.type = ev_keyup;
                event.data1 = key_enter;
                D_PostEvent(&event);
            }
        }
    }
#else
    // Long press on menu will open retro-go's menu if needed, instead of DOOM's.
    // This is still needed to quit (DOOM 2) and for the debug menu. We'll unify that mess soon...
    if (joystick & (RG_KEY_MENU|RG_KEY_OPTION))
    {
        if (joystick & RG_KEY_OPTION)
        {
            Z_FreeTags(PU_CACHE, PU_CACHE); // At this point the heap is usually full. Let's reclaim some!
            rg_gui_options_menu();
            changed = 0;
        }
        else if (rg_menu_delay++ == TICRATE / 2)
        {
            Z_FreeTags(PU_CACHE, PU_CACHE); // At this point the heap is usually full. Let's reclaim some!
            rg_gui_game_menu();
        }
        realtic_clock_rate = app->speed * 100;
        R_InitInterpolation();
    }
    else
    {
        rg_menu_delay = 0;
    }
#endif

    if (changed)
    {
        for (int i = 0; i < RG_COUNT(keymap); i++)
        {
            if (changed & keymap[i].mask)
            {
                event.type = (joystick & keymap[i].mask) ? ev_keydown : ev_keyup;
                event.data1 = *keymap[i].key;
                D_PostEvent(&event);
            }
        }
    }
#ifdef RG_TARGET_OLIMEX_FABGL
    // Single Start tap toggles DOOM's built-in menu; Select+Start opens Retro-Gamer OSD instead.
    if (!(joystick & RG_KEY_START) && (prev_joystick & RG_KEY_START))
    {
        if (!start_combo_suppressed)
        {
            event.type = ev_keydown;
            event.data1 = key_escape;
            D_PostEvent(&event);
            event.type = ev_keyup;
            event.data1 = key_escape;
            D_PostEvent(&event);
        }
        start_combo_suppressed = false;
    }
#endif

    rg_system_tick(rg_system_timer() - last_time);
    last_time = rg_system_timer();
    prev_joystick = joystick;
}

void I_Init(void)
{
    snd_channels = NUM_MIX_CHANNELS;
    snd_samplerate = AUDIO_SAMPLE_RATE;
    snd_MusicVolume = 15;
    snd_SfxVolume = 15;
    usegamma = (doom_session_gamma >= 0) ? doom_session_gamma : rg_settings_get_number(NS_APP, SETTING_GAMMA, 0);
}

static bool screenshot_handler(const char *filename, int width, int height)
{
    Z_FreeTags(PU_CACHE, PU_CACHE); // At this point the heap is usually full. Let's reclaim some!
	return rg_surface_save_image_file(update, filename, width, height);
}

static bool save_state_handler(const char *filename)
{
    if (gamestate != GS_LEVEL)
    {
        rg_gui_alert("Cannot Save", "Start a level before saving state.");
        return false;
    }
    char dir[RG_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", filename);
    char *slash = strrchr(dir, '/');
    if (slash)
    {
        *slash = '\0';
        rg_storage_mkdir(dir);
    }
    char desc[SAVEDESCLEN];
    snprintf(desc, sizeof(desc), "OSD E%d M%d", gameepisode, gamemap);
    return G_SaveStateToPath(filename, desc);
}

static bool load_state_handler(const char *filename)
{
    bool ok = G_LoadStateFromPath(filename);
    if (ok)
        R_InitInterpolation();
    return ok;
}

static bool reset_handler(bool hard)
{
    return false;
}

static void event_handler(int event, void *arg)
{
    if (event == RG_EVENT_SHUTDOWN)
    {
        // Stop the sound task before muting audio or freeing DOOM's Zone heap
        stop_sound_task();
        rg_audio_set_mute(true);
        Z_FreeTags(0, PU_MAX);
    }
    else if (event == RG_EVENT_REDRAW)
    {
        rg_display_submit(update, 0);
    }
}

bool is_iwad(const char *path)
{
    char header[16] = {0};
    void *data = &header;
    size_t data_len = 16;
    if (rg_extension_match(path, "zip"))
        rg_storage_unzip_file(path, NULL, &data, &data_len, RG_FILE_USER_BUFFER);
    else
        rg_storage_read_file(path, &data, &data_len, RG_FILE_USER_BUFFER);
    return header[0] == 'I' && header[1] == 'W';
}

static void options_handler(rg_gui_option_t *dest)
{
    *dest++ = (rg_gui_option_t){0, _("Gamma Boost"), "-", RG_DIALOG_FLAG_NORMAL, &gamma_update_cb};
#ifdef RG_TARGET_OLIMEX_FABGL
    *dest++ = (rg_gui_option_t){0x7D00, "DOOM Menu", NULL, RG_DIALOG_FLAG_NORMAL, &doom_menu_cb};
#endif
    *dest++ = (rg_gui_option_t)RG_DIALOG_END;
}

#ifdef RG_UNIFIED_APP
void prboom_app_main(void)
#else
void app_main()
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
    app = rg_system_reinit(AUDIO_SAMPLE_RATE, &handlers, NULL);
#else
    app = rg_system_init(AUDIO_SAMPLE_RATE, &handlers, NULL);
#endif
    rg_system_set_tick_rate(TICRATE);

    SCREENWIDTH = RG_MIN(rg_display_get_width(), MAX_SCREENWIDTH);
    SCREENHEIGHT = RG_MIN(rg_display_get_height(), MAX_SCREENHEIGHT);

    update = rg_surface_create(SCREENWIDTH, SCREENHEIGHT, RG_PIXEL_PAL565_BE, MEM_SLOW);

    const char *iwad = NULL;
    const char *pwad = NULL;

    if (is_iwad(app->romPath))
        iwad = app->romPath;
    else
        pwad = app->romPath;

    if (!iwad)
    {
        iwad = rg_gui_file_picker("Select IWAD file", I_DoomExeDir(), is_iwad, false, false) ?: "";
        rg_gui_draw_hourglass(); // Redraw hourglass to indicate loading...
    }

    myargv = doom_argv;
    myargc = pwad ? 7 : 5;
    doom_argv[0] = "doom";
    doom_argv[1] = "-save";
    doom_argv[2] = RG_BASE_PATH_SAVES "/doom";
    doom_argv[3] = "-iwad";
    doom_argv[4] = iwad;
    if (pwad)
    {
        doom_argv[5] = "-file";
        doom_argv[6] = pwad;
    }
    doom_argv[myargc] = 0;

#ifdef ESP_PLATFORM
    // Some things might be nice to place in internal RAM, but I do not have time to find such
    // structures. So for now, prefer external RAM for most things except the framebuffer which
    // is allocated above.
    heap_caps_malloc_extmem_enable(0);
#endif

#ifdef RG_TARGET_OLIMEX_FABGL
    doom_session_gamma = -1;
    resume_pending = (app->bootFlags & RG_BOOT_RESUME) != 0;
    rg_storage_mkdir(RG_BASE_PATH_SAVES "/doom");
    rg_display_clear(C_BLACK);
    rg_input_wait_for_key(RG_KEY_ALL, false, 500);
    if (rg_gui_confirm("DOOM Recommended Settings",
                       "Apply recommended DOOM settings?\n"
                       "(Session only - not permanent)\n"
                       "VGA Dithering: On\n"
                       "Gamma Boost: 3/9\n"
                       "CRT TV: Off", true))
    {
        rg_display_set_dithering_session(true);
        if (rg_display_get_crt_mode() != RG_CRT_OFF)
            rg_display_set_crt_mode_session(RG_CRT_OFF);
        doom_session_gamma = 3;
        usegamma = 3;
    }
    rg_display_sync(true);
    rg_display_clear(C_BLACK);
    rg_gui_draw_hourglass();
#endif

    Z_Init();
    D_DoomMain();
}
