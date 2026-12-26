# Retro-Gamer — Olimex ESP32-SBC-FabGL Edition

A high-performance **ESP-IDF** port of [ducalex/retro-go](https://github.com/ducalex/retro-go) tailored for the **Olimex ESP32-SBC-FabGL** (`ESP32-WROVER-E`, 4 MB Flash, 8 MB PSRAM), featuring a custom **3-pane modern VGA dashboard**, **Bluetooth Gamepads & 2-player local multiplayer** (powered by **Bluepad32 v4.1.0 + BTstack**), full **PS/2 Keyboard & Scroll-Wheel Mouse** navigation, **I2S1 6-bit RGB222 VGA output** (`320×240` double-scanned to `640×480@60Hz`), glitch-free **I2S0 DAC1 audio**, and **12 retro systems** packed into a unified 4 MB Flash firmware.

---

## Hardware Connections

![Olimex ESP32-SBC-FabGL Peripheral Connections](docs/hardware/olimex-fabgl-connections.png)

> Want to flash without building from source? Jump to [**Quick Install (Prebuilt Release)**](#quick-install-prebuilt-release) — or inspect the [**Official Olimex ESP32-SBC-FabGL Rev B Schematic (PDF)**](docs/hardware/ESP32-SBC-FabGL_Rev_B.pdf).

---

## Real Hardware Screenshots

> All images below are **genuine hardware framebuffer captures** (`320×240` RGB222 upscaled 2× nearest-neighbor to `640×480`, matching the board's `640×480@60Hz` DoubleScan VGA signal) streamed directly over USB serial from the running **Olimex ESP32-SBC-FabGL**.

### Dashboard, Bluetooth & 2P Menu, Search, Themes & Console Showcases

| Midnight Cyan Dashboard (`Contra (U)`) | BT & 2P Gamepads Menu (Live Auto-Refresh) |
| :---: | :---: |
| ![Midnight Cyan Dashboard](docs/screenshots/dashboard-main.png) | ![BT & 2P Gamepads Menu](docs/screenshots/dashboard-bt-menu.png) |
| **Nordic Indigo Live Keyboard Search** | **Obsidian Amber Theme & Mega Drive Showcase** |
| ![Live Keyboard Search](docs/screenshots/dashboard-search.png) | ![Obsidian Amber Mega Drive](docs/screenshots/dashboard-amber-md.png) |

### Live Gameplay & Modern In-Game OSD

| 60 FPS Gameplay (*Contra (U)* — Konami) | In-Game OSD (Slots, 2P Control, Dither, Scaling) |
| :---: | :---: |
| ![Live Gameplay](docs/screenshots/gameplay-live.png) | ![In-Game OSD](docs/screenshots/ingame-osd.png) |

---

## Quick Install (Prebuilt Release)

Every [**GitHub Release**](https://github.com/UfkuAcik/Retro-Gamer/releases/latest) ships a single prebuilt 4 MB unified firmware binary (`retro-gamer_v2.0.8_olimex-fabgl.img`) containing the bootloader, partition table, Retro-Gamer VGA launcher, Bluepad32/BTstack Bluetooth gamepad stack, and all 12 retro systems, along with `SHA256SUMS.txt`. **No ESP-IDF installation is required.**

### Option A — Flash from Your Browser (Easiest)

1. Download `retro-gamer_v2.0.8_olimex-fabgl.img` from the [**Latest Release**](https://github.com/UfkuAcik/Retro-Gamer/releases/latest).
2. Connect your **Olimex ESP32-SBC-FabGL** to your computer over **USB-C** (install the WCH CH340X USB-Serial driver if your OS does not assign a serial port automatically).
3. Open [**Espressif ESP Tool Web**](https://espressif.github.io/esptool-js/) in **Google Chrome** or **Microsoft Edge**.
4. Select baud rate **`460800`** (use `115200` if your USB cable drops packets), click **Connect**, and select the board's `COMx` / `/dev/ttyUSBx` serial port.
5. Under **Program**, set Flash Address to **`0x0`**, pick the downloaded `retro-gamer_v2.0.8_olimex-fabgl.img`, and click **Program**.
6. Once flashing completes, press **RST** (or power-cycle), insert a **FAT32 MicroSD card** prepared as shown in [MicroSD Card Setup](#microsd-card-setup), and connect VGA monitor, PS/2 keyboard/mouse, and speakers/headphones.

### Option B — Flash via Command Line (`esptool`)

```bash
# Install esptool once if you don't already have it
pip install esptool

# Windows (replace COM5 with your CH340X serial port)
esptool --chip esp32 --port COM5 --baud 460800 write_flash --flash_size detect 0x0 retro-gamer_v2.0.8_olimex-fabgl.img

# Linux / macOS
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write_flash --flash_size detect 0x0 retro-gamer_v2.0.8_olimex-fabgl.img
```

> **Tip:** Optionally verify download integrity against `SHA256SUMS.txt` (`Get-FileHash retro-gamer_v2.0.8_olimex-fabgl.img -Algorithm SHA256` on Windows or `sha256sum -c SHA256SUMS.txt` on Linux/macOS).

---

## Bluetooth Gamepad & 2-Player Multiplayer

Retro-Gamer integrates **Bluepad32 v4.1.0 + BTstack** directly inside the unified firmware, supporting up to **2 simultaneous Bluetooth gamepads** (BR/EDR & BLE) with **zero-reconfig compatibility** with custom mappings created by my companion tool:

> **[FabGL Gamepad Tester & Configuration Mapper](https://github.com/UfkuAcik/FabGL-Gamepad-Tester-Configuration-Mapper)**  
> Use that tool on your **Olimex ESP32-SBC-FabGL** to test raw Bluetooth controller buttons, map them to the 25-button virtual gamepad layout, and export `/sd/Button_Config/mappings.cfg` directly to the MicroSD card. Retro-Gamer automatically loads each connected controller's matching profile (`VID_xxxx_PID_xxxx`, `TYP_xxxx_MAC_xxxx`, or full `MAC_...`), and falls back cleanly to built-in Xbox/PS-style defaults if no custom profile exists.

### Automatic 2-Player Routing Rules (`MpMode`)

Toggle live via **`F7` / `A_RD` → `BT & 2P Gamepads`**, **`F2` / `L2` → `Options`**, or the **In-Game OSD (`ESC` / `HOME`)**:

| Mode | 0 BT Connected | 1 BT Connected | 2 BT Connected |
|---|---|---|---|
| **`Auto (2P)`** *(default)* | `P1: Kbd` \| `P2: Off` | **`P1: BT1`** \| `P2: Kbd` | **`P1: BT1`** \| `P2: BT2 + Kbd` |
| **`Swap BT`** | `P1: Kbd` \| `P2: Off` | **`P1: BT1`** \| `P2: Kbd` | **`P1: BT2`** \| `P2: BT1 + Kbd` |
| **`1P Solo`** | `P1: Kbd` \| `P2: Off` | `P1: BT1 + Kbd` \| `P2: Off` | `P1: BT1 + Kbd` \| `P2: BT2` |

- Whenever **any** Bluetooth gamepad is connected in `Auto (2P)` or `Swap BT`, a Bluetooth gamepad is **always Player 1**, and **Player 2** combines the second BT gamepad (if paired) with the PS/2 keyboard.
- **2-player-enabled cores:** **NES**, **SNES**, **Sega Master System**, **ColecoVision**, **PC Engine**, and **Sega Mega Drive / Genesis**. (Game Gear, GB/GBC, Game & Watch, Atari Lynx, and DOOM remain single-player.)
- **Smart Audio-Safe Scanning:** In the Launcher, active pairing scan stays open until both BT slots fill (`BT` → `BT1` → `BT2` in the top status bar). When launching a game, the board saves the connected slot count (`BtGameSlots`); active scanning is skipped when `0` BT controllers are connected and capped at a brief `10`-second reconnect window when controllers are paired, keeping I2S0 audio buzz-free while preserving passive BR/EDR reconnect.
- **Live Slot Updates:** The **`BT & 2P Gamepads`** dialog auto-refreshes `P1 BT Slot`, `P2 BT Slot`, `Active Route`, and `Pairing Scan` the instant a controller connects or disconnects.

---

## Key Features

- **Modern 3-Pane VGA Launcher (`RETRO-GAMER`):**
  - **Top Status Bar:** Mode pills (`All`, `Fav`, `Recent`) and contiguous `13 px`-tall color-coded status pills: `Wi-Fi` badge, Bluetooth slot pill (`BT` / `BT1` / `BT2`), `SD` mount indicator, free PSRAM readout (clickable to open the **Storage & Memory** modal), `HH:MM` clock & `DD/MM/YY` date (clickable to open the **Set Date & Time** modal), and quick Settings gear.
  - **System Sidebar:** Pixel console icons with cached `O(1)` ROM counts and smooth scrolling.
  - **Searchable Game List + Detail Card:** Instant type-to-filter search supporting 4,000+ ROMs smoothly (`12 B` per entry in PSRAM), `romart` box art, save-state thumbnail previews (click art box or press `R3` to swap), and **1:1 native RGB222 pixel-art console showcases** (`console_art.c`) over a pure-black animated multi-color dot matrix backdrop when cover art is absent.
  - **4 Zero-Dither RGB222 UI Themes:** `Midnight Cyan`, `Obsidian Amber`, `Carbon Emerald`, and `Nordic Indigo`, quantized to exact `RG_RGB222_565` hardware levels so chrome never exhibits Bayer dithering artifacts.
- **DMA VGA Video Driver (`components/retro-go/drivers/display/vga_fabgl.h`):**
  - Uses **`I2S1` Parallel DMA** (`12.5875 MHz` pixel clock from APLL `25.175 MHz`) for standard VESA `640×480@60Hz` DoubleScan output (`320×240` logical framebuffer, 64 colors).
  - Supports `Fit`, `Full`, and `Zoom` aspect scaling, fast `RGB565 → RGB222` LUT conversion with optional **2×2 Bayer ordered dithering**, and a **4-mode Hardware CRT TV Effect** (`Off`, `Scanlines`, `CRT Warm`, `CRT Grille`) with automatic gamma compensation to keep the image bright, configurable in both Launcher Settings and the In-Game OSD.
- **PS/2 Keyboard & Wheel Mouse (`components/retro-go/drivers/input/ps2_fabgl.c`):**
  - Core 1 interrupt-driven dual-port PS/2 driver with IntelliMouse 4-byte wheel negotiation, `<35 µs` EMI glitch filtering for adjacent `GPIO25` DAC1, per-byte ISR timestamp packet resync (`4.5 ms` gap), overflow & spike validation, and **click-edge latching** for reliable single-click button activation; paired with Bluetooth analog stick **Schmitt-trigger hysteresis** to prevent sticky list scrolling.
  - Switchable **US** and **Turkish-Q (`TR-Q`)** keyboard layouts for search and text entry (`F2` / `L2` → `Keyboard Layout`).
- **Glitch-Free Audio (`components/retro-go/drivers/audio/i2s.c`):**
  - Uses **`I2S0` Internal DAC1 on `GPIO25` only** (`RG_AUDIO_INT_DAC_CHANNEL_ONLY_1`, leaving `GPIO26/DAC2` free for PS/2 Mouse CLK) with a `12×180` sample DMA ring, `.tx_desc_auto_clear = false` (preventing `0x0000` / 0 V rail pops on brief underruns), validated sample-rate switching, idle `GPIO25` LOW clamping in the silent Launcher `Dummy` sink to eliminate headphone buzz, software **Volume Boost up to `300%`** with soft-knee saturation for louder onboard buzzer playback when headphones are unplugged, and `use_apll = false` to avoid interfering with `I2S1` VGA APLL timing.
- **CH32V003-Safe MicroSD Storage (`components/retro-go/rg_storage.c`):**
  - Handles the Olimex board's shared/inverted `GPIO13` CS line (`SN74LVC1G04` `U6` inverter driving the CH32V003 UEXT expander CS) with `RG_STORAGE_SDSPI_HOLD_CS 1`, 80-clock `GPIO13=1` cold-boot init, and `10 MHz` HSPI SPI clock.
- **In-Game OSD & Visual Slot Picker (`components/retro-go/rg_osd_fabgl.c`):**
  - Pause gameplay with **`ESC`** or virtual gamepad **`HOME`**: switch between 4 Save State slots with live thumbnail previews, Save/Load, toggle aspect scaling, VGA dithering, **`CRT TV`** effect, volume (up to **`300%` Boost**), turbo speed, **`2P Control`**, palette/emulator options (including **`DOOM Menu`** inside `Palette & Emu`), soft/hard reset, or return to the launcher — fully navigable by keyboard, mouse, or Bluetooth gamepad.
- **Lazy Wi-Fi File Manager & NTP Time Sync (`launcher/main/webui.c`):**
  - Built-in HTTP server initializes lazily only when Wi-Fi is enabled/connected (keeping Launcher internal DRAM plentiful alongside Bluetooth), letting you upload and manage ROMs, covers, and saves from any browser on your LAN with automatic SNTP clock sync (`pool.ntp.org`).
- **PSRAM-Optimized Cores (`extram_bss` & Flash `.rodata`):**
  - Emulator static RAM buffers (`nofrendo` with **140 NES mappers**, dirty iNES header cleanup, & **3.5 MB ROM support**, `gnuboy`, `smsplus` with Mode 4 224/240-line support, `pce-go`, `gw-emulator`, `snes9x`, `gwenesis`, `prboom`) and YM2612 lookup tables are placed in PSRAM, **`esp_himem` bank switching** enables up to **6.0 MB SNES** (`snes9x`) and **~6.25 MB Mega Drive / Sega SSF2** (`gwenesis`) ROMs, `snes9x` runs with **`-O3`**, separate 2/4/8-bit tile caches with `BLANK_TILE` caching, an 8-line internal DRAM strip renderer with a direct `-O3` VGA blitter, mono stereo-phase-cancellation fix for inverted-channel soundtracks, safe cross-build save-state loading (`IAPU_RAM` fix), CRT toggle redraw stability, DRAM-resident lookup tables, a `512 KB` PSRAM OSD reserve, chunked SD read retries, and a toggleable **`Color math` (`Fast` / `On`)** mode with per-scanline HDMA sky gradients and sub-screen layer preservation. PrBoom's `mobjinfo` lives in Flash `.rodata`, `Z_Malloc` targets PSRAM with a 16-slot mutex-protected LRU SFX cache, hardened Freedoom WAD patch/read validation, fixed in-game save stability with In-Game OSD **Save State / Resume** support, unified DOOM menu controls (`Start` / `M` / `Enter` opens DOOM's native menu; `ESC` / `HOME` / `Select+Start` opens the Retro-Gamer In-Game OSD), and an optional **session-only** recommended-settings prompt on launch (`VGA Dithering: On`, `Gamma Boost: 3/9`, `CRT TV: Off`, automatically reverted when leaving DOOM). `nes6502_execute` stays pinned in fast IRAM for locked 60 FPS gameplay, and cores return to the Launcher with graceful alerts instead of panicking on oversized or corrupt ROMs.

---

## Supported Systems & Unified 4 MB Flash Layout

Starting in **`v2.0.0`**, Retro-Gamer uses a **unified single-app 4 MB Flash layout** so the shared **Bluepad32 + BTstack** stack, **Wi-Fi**, **Launcher**, and **all 12 retro systems** fit cleanly in one partition with room to spare (`retro-gamer.bin` ≈ `2.94 MB`, **~84% used**):

| Partition | Type / SubType | Offset | Partition Size | Contents |
|---|---|---:|---:|---|
| `nvs` | `data/nvs` (`01/02`) | `0x009000` | `16 KB` | Persistent Wi-Fi, Bluetooth link keys & system NVS data |
| `otadata` | `data/ota` (`01/00`) | `0x00D000` | `8 KB` | OTA metadata |
| `phy_init` | `data/phy` (`01/01`) | `0x00F000` | `4 KB` | RF PHY calibration data |
| `retro-gamer` | `app/ota_0` (`00/10`) | `0x010000` | `3,584 KB` (`3,670,016 B`) | **Retro-Gamer VGA Dashboard** + **Wi-Fi Web File Manager** + **Bluepad32 v4.1.0 / BTstack** + **NES**, **SNES**, **GB**, **GBC**, **Game & Watch**, **SMS / SG-1000**, **Game Gear**, **ColecoVision**, **PC Engine**, **Atari Lynx**, **Sega Mega Drive / Genesis**, **DOOM** |

---

## Hardware Specification & Pinout (Olimex ESP32-SBC-FabGL)

Defined in [components/retro-go/targets/olimex-fabgl/config.h](components/retro-go/targets/olimex-fabgl/config.h) — see the bundled [**Olimex ESP32-SBC-FabGL Rev B Schematic (PDF)**](docs/hardware/ESP32-SBC-FabGL_Rev_B.pdf):

| Subsystem | Interface | Pin Mapping | Notes |
|---|---|---|---|
| **MCU & Memory** | ESP32-WROVER-E | Internal Flash + QSPI PSRAM | 240 MHz Dual-Core, 4 MB Flash, 8 MB PSRAM (`GPIO16` / `GPIO17` reserved for PSRAM) |
| **VGA Display** | `I2S1` Parallel DMA | `R0=21, R1=22, G0=18, G1=19, B0=4, B1=5, HSYNC=23, VSYNC=15` | 6-bit RGB222, `640×480@60Hz` DoubleScan (`320×240` logical) |
| **Audio** | `I2S0` Internal DAC1 | `DAC1=GPIO25` | Line-out / speaker; DAC2 (`GPIO26`) kept disabled |
| **MicroSD** | `HSPI` (`SPI2_HOST`) | `CS=13, CLK=14, MOSI=12, MISO=35` | `10 MHz` SPI with CS-hold (`U6` inverter shares `GPIO13` with CH32V003 UEXT CS) |
| **PS/2 Keyboard** | GPIO Interrupt | `CLK=GPIO33, DAT=GPIO32` | Set 2 scancodes, US & TR-Q layouts |
| **PS/2 Mouse** | GPIO Interrupt | `CLK=GPIO26, DAT=GPIO27` | 3-byte & 4-byte IntelliMouse scroll wheel, 60 Hz EMI-filtered |
| **Bluetooth** | Internal BR/EDR + BLE | Onboard ESP32 Radio | Bluepad32 v4.1.0 + BTstack, up to 2 simultaneous gamepads |
| **Expansion** | UEXT IRQ Hook | `GPIO36` | Input-only IRQ line exposed for future CH32V003 / I2C expansion |
| **USB-Serial** | CH340X | Onboard USB-C | Recommended flashing baud: `460800` |

---

## Controls (Strict 1-Key = 1-Menu Parity)

Every menu shortcut maps consistently across **PS/2 Keyboard** and the **Virtual Bluetooth Gamepad** (defined in [FabGL Gamepad Tester & Configuration Mapper](https://github.com/UfkuAcik/FabGL-Gamepad-Tester-Configuration-Mapper)) — the same key/button always opens the same menu both in the Launcher and in-game:

### Unified Global Menu Shortcuts (Launcher & In-Game)

| Menu / Action | PS/2 Keyboard | Virtual BT Gamepad |
|---|---|---|
| **In-Game OSD** *(in-game)* / **Clear Search or Back** *(Launcher)* | **`ESC`** | **`HOME`** *(center Xbox/PS button)* or **`SEL + STR`** simultaneously *(for controllers like GamePadPlus V3 in Android mode whose Home button does not emit a HID report)* |
| **Settings / Core Options** (`2P Control`, `BT`, `Dither`, `Keyboard`, etc.) | **`F2`** | **`L2`** |
| **About Retro-Gamer** | **`F1`** | **`A_RU`** *(Right Stick Up)* |
| **Cycle UI Theme** | **`F4`** | **`A_RL`** *(Right Stick Left)* |
| **BT & 2P Gamepads Menu** | **`F7`** | **`A_RD`** *(Right Stick Down)* |
| **Wi-Fi Settings Menu** | **`F8`** | **`A_RR`** *(Right Stick Right)* |

### Launcher Controls

| Action | PS/2 Keyboard / Mouse | Virtual BT Gamepad |
|---|---|---|
| Navigate list / sidebar | `Arrow Keys`, `PgUp/PgDn`, `Home/End`, `Scroll Wheel` | `D-Pad` / `Left Stick` |
| Previous / Next system | `Arrow Up/Down` (in sidebar) or `Click` sidebar | `L1` / `R1` |
| Toggle focus Sidebar ↔ List | `Tab` | `R2` |
| Switch top tab (`All` / `Fav` / `Recent`) | `F3` or `Click` top tabs | `SEL` |
| Launch game / open slot picker | `Enter`, `Double-Click`, or `▶ Play` | `A` or `STR` |
| Toggle Favorite | `F5` or `★` icon | `Y` |
| Context menu | `F6`, `Right-Click`, or `...` button | `X` |
| Search library | Type directly (`A–Z / 0–9`) | `L3` *(opens virtual keyboard)* |
| Swap Cover / Save preview | `Click` right art box | `R3` |

### In-Game Controls

| Emulated Action | PS/2 Keyboard | Virtual BT Gamepad |
|---|---|---|
| D-Pad | `Arrow Keys` or `W / A / S / D` | `U / D / L / R` or `A_LU / A_LD / A_LL / A_LR` |
| `A` / `B` | `Z` or `Space` / `X` or `Left Ctrl` | `A` / `B` |
| `X` / `Y` (SNES `X`/`Y`, MD `A`, Lynx `Opt1`/`Opt2`, DOOM `Map`/`Use`) | `C` / `V` | `X` / `Y` |
| `L` / `R` Shoulder (SNES `L`/`R`, Lynx `Opt1`/`Opt2`, DOOM `Strafe L`/`R`) | `Q` / `E` | `L1` / `R1` |
| `Start` / `Select` (Lynx `Pause`/`Opt1`; DOOM `Start`/`Enter`/`M` → native DOOM menu, `ESC`/`HOME`/`SEL+STR` → In-Game OSD) | `Enter` / `Right Shift` or `Backspace` | `STR` / `SEL` |
| **Turbo / Fast-Forward (hold)** | `Tab` | `R2` |
| **Quick Save / Quick Load** | `F5` / `F9` | `L3` / `R3` |

### Dialogs & On-Screen Virtual Keyboard

- **Dialogs & OSD:** `D-Pad` / `Arrow Keys` / `Scroll Wheel` to navigate, `A` / `STR` / `Enter` / `Left-Click` to select or cycle, `Left`/`Right` to adjust values, `B` / `HOME` / `L2` / `ESC` / `Right-Click` / **`Left-Click outside`** the popup window to cancel or close.
- **Virtual Keyboard (Wi-Fi SSID/Password & Gamepad Search):** Works simultaneously with PS/2 Keyboard, Mouse, and BT Gamepad (`D-Pad` moves cursor, `A` types, `B` deletes, `SEL`/`L1`/`R1` switches `abc / ABC / 123`, `STR` confirms, `HOME`/`L2` cancels).

---

## MicroSD Card Setup

Insert a **FAT32**-formatted MicroSD card into the board (or upload via the built-in Web File Manager once connected to Wi-Fi):

```text
/sd/
├── Button_Config/
│   └── mappings.cfg  (optional: generated by FabGL-Gamepad-Tester-Configuration-Mapper)
├── roms/
│   ├── nes/    (.nes .fc .fds .nsf .zip)
│   ├── snes/   (.smc .sfc .zip)
│   ├── gb/     (.gb .gbc .zip)
│   ├── gbc/    (.gbc .gb .zip)
│   ├── gw/     (.gw)
│   ├── sms/    (.sms .sg .zip)
│   ├── gg/     (.gg .zip)
│   ├── md/     (.md .gen .bin .zip)
│   ├── col/    (.col .rom .zip)
│   ├── pce/    (.pce .zip)
│   ├── lnx/    (.lnx .zip)
│   └── doom/   (.wad .zip)
├── romart/
│   └── <sys>/  (<rom_name>.png or CRC32 hierarchy /<sys>/<H>/<CRC32>.png)
└── retro-go/
    ├── bios/   (optional: gb_bios.bin, gbc_bios.bin, fds_bios.bin)
    ├── config/ (auto-generated global.json, launcher.json, wifi.json)
    └── saves/  (per-system save states, .png thumbnails & SRAM)
```

For Wi-Fi File Manager & NTP time sync, configure credentials via `F8` / `A_RR` (`Wi-Fi Settings...`) or place `/sd/retro-go/config/wifi.json`:

```json
{
  "ssid0": "your-wifi-ssid",
  "password0": "your-wifi-password"
}
```

---

## Building & Flashing from Source

**Requirements:** **ESP-IDF v5.1.x – v5.5** (`v5.1.6` verified) with Python 3.x and `esptool.py`.

### Windows (PowerShell)

```powershell
# 1. Load ESP-IDF environment (auto-detects C:\Espressif, D:\Espressif, or $env:IDF_PATH)
. .\tools\idf_env.ps1

# 2. Build unified firmware and pack the 4 MB Flash image
python rg_tool.py --target olimex-fabgl build-img

# 3. Flash the complete image at 0x0 (replace COM5 with your board's serial port)
python "$env:IDF_PATH\components\esptool_py\esptool\esptool.py" --chip esp32 --port COM5 --baud 460800 write_flash --flash_size detect 0x0 retro-go_*_olimex-fabgl.img
```

> **Note:** On the CH340X USB-serial bridge, `--baud 460800` provides reliable full-image writes (some cables drop frames at `921600`). You can also override the default port via `$env:RG_TOOL_PORT = "COMx"` or `--port COMx`.

### Linux / macOS

```bash
source ~/esp/esp-idf/export.sh
python3 rg_tool.py --target olimex-fabgl build-img
python3 rg_tool.py --target olimex-fabgl --port /dev/ttyUSB0 --baud 460800 install
```

### Standalone Hardware Bring-Up Tool

A minimal hardware self-test firmware lives in [`bringup/`](bringup/) to independently verify VGA 64-color bars (`I2S1`), `I2S0` DAC1 audio tone, MicroSD HSPI mount, and raw PS/2 keyboard & mouse packets:

```powershell
. .\tools\idf_env.ps1
idf.py -C bringup -p COM5 -b 460800 build flash monitor
```

---

## Support / Donate

Enjoying this project? Instead of buying me a coffee, please consider supporting LÖSEV (Foundation for Children with Leukemia) with a donation.

- [Donate to LÖSEV (English)](https://www.losev.org.tr/en)
- [Donate to LÖSEV (Direct Page — TR)](https://www.losev.org.tr/bagis)

---

## Acknowledgements & License

- Built on [ducalex/retro-go](https://github.com/ducalex/retro-go) and its emulator cores: **Nofrendo**, **GnuBoy**, **SMSPlus**, **HuExpress (`pce-go`)**, **Handy**, **Snes9x 2005**, **Gwenesis** (`bzhxx`), **PrBoom 2.5.0**, **lcd-game-emulator** (`bzhxx`), and **LodePNG**.
- Bluetooth controller support powered by [**Bluepad32 v4.1.0**](https://github.com/ricardoquesada/bluepad32) and [**BTstack**](https://github.com/bluekitchen/btstack).
- Custom Bluetooth button mapping profile format designed for full compatibility with [**UfkuAcik/FabGL-Gamepad-Tester-Configuration-Mapper**](https://github.com/UfkuAcik/FabGL-Gamepad-Tester-Configuration-Mapper).
- Hardware pinout and board architecture based on the official **Olimex ESP32-SBC-FabGL** documentation and schematics.
- Licensed under the **GNU General Public License v2.0** — see [COPYING](COPYING) for details (with third-party exceptions in `fmsx/`, Lynx core zlib license, Bluepad32 Apache-2.0, and BTstack license).
