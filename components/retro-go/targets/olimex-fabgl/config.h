// Target architecture & features
#define RG_TARGET_NAME             "OLIMEX-FABGL"
#define RG_UNIFIED_APP             1
#define RG_PROJECT_NAME            "Retro-Gamer"
#define RG_PROJECT_CREDITS \
    "Retro-Gamer (Olimex ESP32-SBC-FabGL Port)\n" \
    "Based on Retro-Go by ducalex (GPLv2)\n" \
    "Emulators: Nofrendo, GnuBoy, SMSPlus, HuExpress, Handy, Snes9x, Gwenesis, PrBoom"

// Storage (MicroSD on HSPI / SPI2_HOST via GPIO Matrix)
// Note: GPIO13 is shared via SN74LVC1G04 inverter (U6) with CH32V003 UEXT expander CS (PC0 NSS active LOW when GPIO13=HIGH).
// Holding GPIO13 LOW keeps CH32V003 unselected (MISO Hi-Z) across release_bus/poll_busy and avoids ESP-IDF #10493 slowdowns.
// 10 MHz gives safe setup/hold margin over GPIO Matrix routes (MOSI=12, MISO=35).
#define RG_STORAGE_ROOT             "/sd"
#define RG_STORAGE_SDSPI_HOST       SPI2_HOST
#define RG_STORAGE_SDSPI_SPEED      10000
#define RG_GPIO_SDSPI_MISO          GPIO_NUM_35
#define RG_GPIO_SDSPI_MOSI          GPIO_NUM_12
#define RG_GPIO_SDSPI_CLK           GPIO_NUM_14
#define RG_GPIO_SDSPI_CS            GPIO_NUM_13
#define RG_STORAGE_SDSPI_HOLD_CS    1

// Audio (Internal DAC1 on GPIO25 ONLY; GPIO26/DAC2 is PS/2 Mouse CLK)
#define RG_AUDIO_USE_INT_DAC        1   // 0 = Disable, 1 = GPIO25, 2 = GPIO26, 3 = Both
#define RG_AUDIO_USE_EXT_DAC        0   // 0 = Disable, 1 = Enable
#define RG_AUDIO_INT_DAC_CHANNEL_ONLY_1 1
#define RG_GPIO_AUDIO_DAC           GPIO_NUM_25

// Video (6-bit RGB222 VGA via I2S1 Parallel DMA - integrated in Phase 2)
#define RG_SCREEN_DRIVER            2   // 2 = VGA_FABGL
#define RG_SCREEN_BACKLIGHT         0
#define RG_SCREEN_WIDTH             320
#define RG_SCREEN_HEIGHT            240
#define RG_SCREEN_ROTATE            0
#define RG_SCREEN_VISIBLE_AREA      {0, 0, 0, 0}
#define RG_SCREEN_SAFE_AREA         {0, 0, 0, 0}
#define RG_SCREEN_PARTIAL_UPDATES   1

#define RG_GPIO_VGA_R0              GPIO_NUM_21
#define RG_GPIO_VGA_R1              GPIO_NUM_22
#define RG_GPIO_VGA_G0              GPIO_NUM_18
#define RG_GPIO_VGA_G1              GPIO_NUM_19
#define RG_GPIO_VGA_B0              GPIO_NUM_4
#define RG_GPIO_VGA_B1              GPIO_NUM_5
#define RG_GPIO_VGA_HSYNC           GPIO_NUM_23
#define RG_GPIO_VGA_VSYNC           GPIO_NUM_15

// Input (PS/2 Keyboard & Mouse + Bluetooth Gamepad via Bluepad32)
#define RG_INPUT_PS2_ENABLE         1
#define RG_INPUT_BT_GAMEPAD_ENABLE  1
#define RG_GAMEPAD_DEBOUNCE_PRESS   1
#define RG_GAMEPAD_DEBOUNCE_RELEASE 1
#define RG_GPIO_PS2_KBD_CLK         GPIO_NUM_33
#define RG_GPIO_PS2_KBD_DAT         GPIO_NUM_32
#define RG_GPIO_PS2_MOUSE_CLK       GPIO_NUM_26
#define RG_GPIO_PS2_MOUSE_DAT       GPIO_NUM_27

// Expansion Hook (CH32V003 RISC-V UEXT I/O Expander)
#define RG_GPIO_IO_EXP_IRQ          GPIO_NUM_36

// Battery (can hook to CH32V003 battery sense in future phase)
#define RG_BATTERY_DRIVER           0

// Updater (disabled on 4 MB flash target)
#define RG_UPDATER_ENABLE           0

// Miscellaneous
#define RG_RECOVERY_BTN             RG_KEY_MENU
