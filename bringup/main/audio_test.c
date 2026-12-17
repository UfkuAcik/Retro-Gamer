#include "audio_test.h"

#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/i2s.h"
#include "esp_log.h"

static const char *TAG = "AUDIO";

#define AUDIO_SAMPLE_RATE 22050
#define AUDIO_CHUNK_FRAMES 256

typedef enum {
    CMD_TONE = 0,
    CMD_CHIME = 1,
} audio_cmd_type_t;

typedef struct {
    audio_cmd_type_t type;
    uint32_t freq_hz;
    uint32_t duration_ms;
    uint8_t volume_pct;
} audio_cmd_t;

static QueueHandle_t s_audio_queue = NULL;
static bool s_audio_ready = false;

static void write_silence(uint32_t frames)
{
    uint16_t buf[AUDIO_CHUNK_FRAMES * 2];
    for (int i = 0; i < AUDIO_CHUNK_FRAMES * 2; i++) {
        buf[i] = 0x8000; // Mid-scale DAC bias (1.65V)
    }
    while (frames > 0) {
        uint32_t n = frames > AUDIO_CHUNK_FRAMES ? AUDIO_CHUNK_FRAMES : frames;
        size_t written = 0;
        i2s_write(I2S_NUM_0, buf, n * 4, &written, portMAX_DELAY);
        frames -= n;
    }
}

static void render_tone(uint32_t freq_hz, uint32_t duration_ms, uint8_t volume_pct)
{
    if (!s_audio_ready || freq_hz == 0 || duration_ms == 0)
        return;

    if (volume_pct > 100)
        volume_pct = 100;

    uint32_t total_frames = (AUDIO_SAMPLE_RATE * duration_ms) / 1000;
    if (total_frames == 0)
        total_frames = 1;

    uint32_t env_frames = (AUDIO_SAMPLE_RATE * 5) / 1000; // 5 ms fade in/out
    if (env_frames * 2 > total_frames)
        env_frames = total_frames / 2;

    float amp = (110.0f * (float)volume_pct) / 100.0f;
    float phase = 0.0f;
    float phase_inc = (2.0f * 3.14159265f * (float)freq_hz) / (float)AUDIO_SAMPLE_RATE;

    uint16_t buf[AUDIO_CHUNK_FRAMES * 2];
    uint32_t done = 0;

    while (done < total_frames) {
        uint32_t n = total_frames - done;
        if (n > AUDIO_CHUNK_FRAMES)
            n = AUDIO_CHUNK_FRAMES;

        for (uint32_t i = 0; i < n; i++) {
            uint32_t idx = done + i;
            float env = 1.0f;
            if (env_frames > 0) {
                if (idx < env_frames)
                    env = (float)idx / (float)env_frames;
                else if (idx > total_frames - env_frames)
                    env = (float)(total_frames - idx) / (float)env_frames;
            }

            float s = sinf(phase) * amp * env;
            int val = 128 + (int)s;
            if (val < 0) val = 0;
            if (val > 255) val = 255;

            uint16_t word = (uint16_t)(val << 8);
            buf[i * 2]     = word;
            buf[i * 2 + 1] = word;

            phase += phase_inc;
            if (phase >= 2.0f * 3.14159265f)
                phase -= 2.0f * 3.14159265f;
        }

        size_t written = 0;
        i2s_write(I2S_NUM_0, buf, n * 4, &written, portMAX_DELAY);
        done += n;
    }

    write_silence(512);
}

static void audio_task(void *arg)
{
    audio_cmd_t cmd;
    while (1) {
        if (xQueueReceive(s_audio_queue, &cmd, portMAX_DELAY) == pdTRUE) {
            if (cmd.type == CMD_CHIME) {
                render_tone(523, 85, 70);  // C5
                render_tone(659, 85, 70);  // E5
                render_tone(784, 85, 70);  // G5
                render_tone(1047, 160, 75); // C6
            } else {
                render_tone(cmd.freq_hz, cmd.duration_ms, cmd.volume_pct);
            }
        }
    }
}

esp_err_t audio_init(void)
{
    i2s_config_t cfg = {
        .mode = I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN,
        .sample_rate = AUDIO_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_MSB,
        .intr_alloc_flags = 0,
        .dma_buf_count = 4,
        .dma_buf_len = 256,
        .use_apll = false, // CRITICAL: keep APLL dedicated to I2S1 VGA pixel clock
        .tx_desc_auto_clear = true,
    };

    esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }

    // CRITICAL: Enable ONLY DAC1 (GPIO25). NEVER enable DAC2 (GPIO26 = PS/2 Mouse CLK)!
    err = i2s_set_dac_mode(I2S_DAC_CHANNEL_RIGHT_EN);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_set_dac_mode failed: %s", esp_err_to_name(err));
        return err;
    }

    s_audio_ready = true;
    write_silence(512);

    s_audio_queue = xQueueCreate(8, sizeof(audio_cmd_t));
    xTaskCreate(audio_task, "audio_test", 3072, NULL, 2, NULL);

    ESP_LOGI(TAG, "Audio initialized: I2S0 DAC1 (GPIO25 only), %d Hz, APLL=off", AUDIO_SAMPLE_RATE);
    return ESP_OK;
}

void audio_play_tone(uint32_t freq_hz, uint32_t duration_ms, uint8_t volume_pct)
{
    if (!s_audio_queue)
        return;
    audio_cmd_t cmd = {
        .type = CMD_TONE,
        .freq_hz = freq_hz,
        .duration_ms = duration_ms,
        .volume_pct = volume_pct,
    };
    xQueueSend(s_audio_queue, &cmd, 0);
}

void audio_play_chime(void)
{
    if (!s_audio_queue)
        return;
    audio_cmd_t cmd = { .type = CMD_CHIME };
    xQueueSend(s_audio_queue, &cmd, 0);
}
