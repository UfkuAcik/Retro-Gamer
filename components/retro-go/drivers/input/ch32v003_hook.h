#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * Expansion hook for the onboard Olimex ESP32-SBC-FabGL CH32V003 RISC-V I/O expander.
 * Hardware mapping (Rev A / Rev B):
 *   - Shared HSPI (SPI2_HOST): CLK=GPIO14, MOSI=GPIO12, MISO=GPIO35
 *   - Inverted Chip Select: GPIO13 -> SN74LVC1G04 (U6) -> CH32V003 NSS (active HIGH on GPIO13)
 *   - Expander Interrupt: GPI36 (IO_EXP_IRQ)
 *   - UEXT I2C (via CH32V003): PC2=SCL (UEXT pin 5), PC1=SDA (UEXT pin 6), 2K pull-ups
 *
 * Future phases can enable RG_UEXT_GAMEPAD_ENABLE to poll Wii Nunchuk / I2C gamepads
 * over SPI2_HOST with spi_device_acquire_bus() cooperation alongside MicroSD.
 */
typedef struct {
    bool connected;
    int8_t joy_x;
    int8_t joy_y;
    bool btn_c;
    bool btn_z;
} rg_uext_gamepad_t;

#ifdef RG_UEXT_GAMEPAD_ENABLE
bool rg_uext_ch32v003_init(void);
bool rg_uext_gamepad_poll(rg_uext_gamepad_t *out);
#else
static inline bool rg_uext_ch32v003_init(void) { return false; }
static inline bool rg_uext_gamepad_poll(rg_uext_gamepad_t *out)
{
    if (out)
        *out = (rg_uext_gamepad_t){0};
    return false;
}
#endif
