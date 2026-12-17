#pragma once

#include <stdint.h>
#include "esp_err.h"

esp_err_t audio_init(void);
void audio_play_tone(uint32_t freq_hz, uint32_t duration_ms, uint8_t volume_pct);
void audio_play_chime(void);
