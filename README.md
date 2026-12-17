# Retro-Gamer — Olimex ESP32-SBC-FabGL Edition

A high-performance **ESP-IDF** port of [ducalex/retro-go](https://github.com/ducalex/retro-go) tailored for the **Olimex ESP32-SBC-FabGL** (`ESP32-WROVER-E`, 4 MB Flash, 8 MB PSRAM), featuring a custom **3-pane modern VGA dashboard**, full **PS/2 Keyboard & Scroll-Wheel Mouse** navigation, **I2S1 6-bit RGB222 VGA output** (`320×240` double-scanned to `640×480@60Hz`), glitch-free **I2S0 DAC1 audio**, and **12 retro systems** packed into 4 MB Flash.

---

## Hardware Connections

![Olimex ESP32-SBC-FabGL Peripheral Connections](docs/hardware/olimex-fabgl-connections.png)

> Want to flash without building from source? Jump to [**Quick Install (Prebuilt Release)**](#quick-install-prebuilt-release) — or inspect the [**Official Olimex ESP32-SBC-FabGL Rev B Schematic (PDF)**](docs/hardware/ESP32-SBC-FabGL_Rev_B.pdf).

---

## Real Hardware Screenshots

> All images below are **genuine hardware framebuffer captures** (`320×240` RGB222 upscaled 2× nearest-neighbor to `640×480`, matching the board's `640×480@60Hz` DoubleScan VGA signal) streamed directly over USB serial from the running **Olimex ESP32-SBC-FabGL**.

### Dashboard, Live Search, Themes & 1:1 Pixel-Art Console Showcases

| Midnight Cyan Dashboard & Public Domain ROMs | Nordic Indigo Live Keyboard Search |
| :---: | :---: |
| ![Midnight Cyan Dashboard](docs/screenshots/dashboard-main.png) | ![Live Keyboard Search](docs/screenshots/dashboard-search.png) |
| **Obsidian Amber Theme & Mega Drive Showcase** | **Carbon Emerald Theme & DOOM CRT Showcase** |
| ![Obsidian Amber Mega Drive](docs/screenshots/dashboard-amber-md.png) | ![Carbon Emerald DOOM](docs/screenshots/dashboard-emerald-doom.png) |

### Live Gameplay & Modern In-Game OSD

| 60 FPS Gameplay (*Contra (U)* — Stage 1) | In-Game OSD (Slots, Dither, Scaling, Volume) |
| :---: | :---: |
| ![Live Gameplay](docs/screenshots/gameplay-live.png) | ![In-Game OSD](docs/screenshots/ingame-osd.png) |

---

## Quick Install (Prebuilt Release)

Every [**GitHub Release**](https://github.com/UfkuAcik/Retro-Gamer/releases/latest) ships a single prebuilt 4 MB combined firmware binary (`retro-gamer_v1.0.0_olimex-fabgl.img`) containing the bootloader, partition table, Retro-Gamer VGA launcher, and all 3 emulator applications (`retro-core`, `prboom-go`, `gwenesis`), along with `SHA256SUMS.txt`. **No ESP-IDF installation is required.**

### Option A — Flash from Your Browser (Easiest)

1. Download `retro-gamer_v1.0.0_olimex-fabgl.img` from the [**Latest Release**](https://github.com/UfkuAcik/Retro-Gamer/releases/latest).
2. Connect your **Olimex ESP32-SBC-FabGL** to your computer over **USB-C** (install the WCH CH340X USB-Serial driver if your OS does not assign a serial port automatically).
3. Open [**Espressif ESP Tool Web**](https://espressif.github.io/esptool-js/) in **Google Chrome** or **Microsoft Edge**.
4. Select baud rate **`460800`** (use `115200` if your USB cable drops packets), click **Connect**, and select the board's `COMx` / `/dev/ttyUSBx` serial port.
5. Under **Program**, set Flash Address to **`0x0`**, pick the downloaded `retro-gamer_v1.0.0_olimex-fabgl.img`, and click **Program**.
6. Once flashing completes, press **RST** (or power-cycle), insert a **FAT32 MicroSD card** prepared as shown in [MicroSD Card Setup](#microsd-card-setup), and connect VGA monitor, PS/2 keyboard/mouse, and speakers/headphones.

### Option B — Flash via Command Line (`esptool`)

```bash
# Install esptool once if you don't already have it
pip install esptool

# Windows (replace COM5 with your CH340X serial port)
esptool --chip esp32 --port COM5 --baud 460800 write_flash --flash_size detect 0x0 retro-gamer_v1.0.0_olimex-fabgl.img

# Linux / macOS
esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write_flash --flash_size detect 0x0 retro-gamer_v1.0.0_olimex-fabgl.img
```

> **Tip:** Optionally verify the download integrity against `SHA256SUMS.txt` (`Get-FileHash retro-gamer_v1.0.0_olimex-fabgl.img -Algorithm SHA256` on Windows or `sha256sum -c SHA256SUMS.txt` on Linux/macOS).

---

## Key Features

- **Modern 3-Pane VGA Launcher (`RETRO-GAMER`):**
  - **Top Status Bar:** Mode pills (`All`, `Fav`, `Recent`), live Wi-Fi / IP badge, SD mount indicator, free PSRAM readout, NTP clock, and quick Settings access.
  - **System Sidebar:** Pixel console icons with cached `O(1)` ROM counts and smooth scrolling.
  - **Searchable Game List + Detail Card:** Instant type-to-filter search supporting 4,000+ ROMs smoothly (`12 B` per entry in PSRAM), `romart` box art, save-state thumbnail previews (click art box to swap), and **1:1 native RGB222 pixel-art console showcases** (`console_art.c`) when cover art is absent.
  - **4 Zero-Dither RGB222 UI Themes:** `Midnight Cyan`, `Obsidian Amber`, `Carbon Emerald`, and `Nordic Indigo`, quantized to exact `RG_RGB222_565` hardware levels so chrome never exhibits Bayer dithering artifacts.
- **DMA VGA Video Driver (`components/retro-go/drivers/display/vga_fabgl.h`):**
  - Uses **`I2S1` Parallel DMA** (`12.5875 MHz` pixel clock from APLL `25.175 MHz`) for standard VESA `640×480@60Hz` DoubleScan output (`320×240` logical framebuffer, 64 colors).
  - Supports `Fit`, `Full`, and `Zoom` aspect scaling plus fast `RGB565 → RGB222` LUT conversion with optional **2×2 Bayer ordered dithering** (toggleable in Settings & In-Game OSD).
- **PS/2 Keyboard & Wheel Mouse (`components/retro-go/drivers/input/ps2_fabgl.c`):**
  - Interrupt-driven dual-port PS/2 driver with IntelliMouse 4-byte wheel negotiation, 40 ms packet resync, and **100 Hz Core 1 non-blocking hardware-framebuffer mouse cursor** (`rg_vga_move_cursor_if_visible`).
  - Switchable **US** and **Turkish-Q (`TR-Q`)** keyboard layouts for search and text entry (`F2 → Retro-Gamer Settings → Keyboard Layout`).
- **Glitch-Free Audio (`components/retro-go/drivers/audio/i2s.c`):**
  - Uses **`I2S0` Internal DAC1 on `GPIO25` only** (`RG_AUDIO_INT_DAC_CHANNEL_ONLY_1`, leaving `GPIO26/DAC2` free for PS/2 Mouse CLK) with software volume attenuation and `use_apll = false` to avoid interfering with `I2S1` VGA APLL timing.
- **CH32V003-Safe MicroSD Storage (`components/retro-go/rg_storage.c`):**
  - Handles the Olimex board's shared/inverted `GPIO13` CS line (`SN74LVC1G04` `U6` inverter driving the CH32V003 UEXT expander CS) with `RG_STORAGE_SDSPI_HOLD_CS 1`, 80-clock `GPIO13=1` cold-boot init, and `10 MHz` HSPI SPI clock.
- **In-Game OSD & Visual Slot Picker (`components/retro-go/rg_osd_fabgl.c`):**
  - Pause gameplay with `ESC` or `F1`: switch between 4 Save State slots with live thumbnail previews, Save/Load, toggle aspect scaling, VGA dithering, volume, turbo speed, palette/emulator options, soft/hard reset, or return to the launcher.
- **Wi-Fi File Manager & NTP Time Sync (`launcher/main/webui.c`):**
  - Built-in HTTP server lets you upload and manage ROMs, covers, and saves from any browser on your LAN, with automatic SNTP clock sync (`pool.ntp.org`).
- **PSRAM-Backed Mega Drive Tables (`gwenesis`):**
  - YM2612 lookup tables (`tl_tab`, `sin_tab`, `lfo_pm_table`, `47,104 B`) are allocated in PSRAM (`ym2612.c`), freeing 46 KB of internal DRAM alongside `M68K_RAM` and `ZRAM`.

---

## Supported Systems & 4 MB Flash Partition Layout

The firmware uses **93.75%** of the 4 MB Flash (`3.750 MB` / `3,932,160 B` partitioned, `256 KB` spare), packing **4 OTA apps** covering **12 retro systems**:

| Partition | Type / SubType | Offset | Partition Size | Binary Size | Systems Included |
|---|---|---:|---:|---:|---|
| `nvs` | `data/nvs` (`01/02`) | `0x009000` | `16 KB` | — | Persistent Wi-Fi & system NVS data |
| `otadata` | `data/ota` (`01/00`) | `0x00D000` | `8 KB` | — | Active boot slot selector |
| `phy_init` | `data/phy` (`01/01`) | `0x00F000` | `4 KB` | — | RF PHY calibration data |
| `launcher` | `app/ota_0` (`00/10`) | `0x010000` | `960 KB` (`983,040 B`) | `942,624 B` | Retro-Gamer VGA Dashboard + Wi-Fi Web File Manager |
| `retro-core` | `app/ota_1` (`00/11`) | `0x100000` | `1,024 KB` (`1,048,576 B`) | `990,960 B` | **NES**, **SNES**, **GB**, **GBC**, **Game & Watch**, **SMS / SG-1000**, **Game Gear**, **ColecoVision**, **PC Engine**, **Atari Lynx** |
| `prboom-go` | `app/ota_2` (`00/12`) | `0x200000` | `832 KB` (`851,968 B`) | `800,528 B` | **DOOM** (PrBoom engine + PWAD/mod support) |
| `gwenesis` | `app/ota_3` (`00/13`) | `0x2D0000` | `960 KB` (`983,040 B`) | `963,424 B` | **Sega Mega Drive / Genesis** |

> **Why is `fmsx` (MSX/MSX2) omitted by default?**  
> All five compiled applications (`launcher + retro-core + prboom-go + gwenesis + fmsx`) total `4,416 KB` when `0x10000`-aligned, which exceeds the 4 MB Flash budget (`3,968 KB` max app area). The `fmsx/` source remains in the tree if you wish to swap out `gwenesis` or `prboom-go` in [env.py](components/retro-go/targets/olimex-fabgl/env.py).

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
| **PS/2 Mouse** | GPIO Interrupt | `CLK=GPIO26, DAT=GPIO27` | 3-byte & 4-byte IntelliMouse scroll wheel |
| **Expansion** | UEXT IRQ Hook | `GPIO36` | Input-only IRQ line exposed for future CH32V003 / I2C expansion |
| **USB-Serial** | CH340X | Onboard USB-C | Recommended flashing baud: `460800` |

---

## Controls

### Launcher (PS/2 Keyboard & Mouse)

| Input | Action |
|---|---|
| `Arrow Up / Down`, `PgUp / PgDn`, `Home / End`, `Scroll Wheel` | Navigate game list or system sidebar |
| `Arrow Left / Right` | Switch focus between sidebar and list / page scroll |
| `Enter`, `Double-Click`, or `▶ Play / ▶ Resume` button | Launch game (or open 4-slot Save State picker if saves exist) |
| `Type A-Z / 0-9` | Instant real-time title search across library |
| `Backspace` / `ESC` (in search) | Delete character / Clear search query |
| `F1` | About Retro-Gamer |
| `F2` or `Gear Icon` | Settings (`Theme`, `Dither`, `Keyboard Layout`, `Volume`, `Timezone`, `Wi-Fi`) |
| `F3` or Top Tabs | Switch `All` / `Fav` / `Recent` |
| `F4` | Cycle UI theme (`Midnight Cyan`, `Obsidian Amber`, `Carbon Emerald`, `Nordic Indigo`) |
| `F5` or `★` icon | Toggle favorite |
| `Right-Click` (on game) or `...` button | Game context menu (Resume, New Game, Favorite, Properties, Delete Save/ROM) |
| `Click` right art box | Swap Cover Art / Save State preview |

### In-Game Controls

| Key | Emulated Control / Action |
|---|---|
| `Arrow Keys` or `W / A / S / D` | D-Pad |
| `Z` or `Space` | `A` |
| `X` or `Left Ctrl` | `B` |
| `C` / `V` | `X` / `Y` (SNES / 6-button) |
| `Q` / `E` | `L` / `R` Shoulder |
| `Enter` / `Keypad Enter` | `Start` |
| `Right Shift` or `Backspace` | `Select` |
| `ESC` or `F1` | Open / Close **Modern In-Game OSD** |
| `F2` | Open Core Options |
| `Tab` (hold) | **Turbo / Fast-Forward** |
| `F5` / `F9` | Quick Save / Quick Load (active slot) |

---

## MicroSD Card Setup

Insert a **FAT32**-formatted MicroSD card into the board (or upload via the built-in Web File Manager once connected to Wi-Fi):

```text
/sd/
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

For Wi-Fi File Manager & NTP time sync, configure credentials via `F2 → Wi-Fi Settings...` or place `/sd/retro-go/config/wifi.json`:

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

# 2. Build all 4 apps and pack the combined 4 MB Flash image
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

## Acknowledgements & License

- Built on [ducalex/retro-go](https://github.com/ducalex/retro-go) and its emulator cores: **Nofrendo**, **GnuBoy**, **SMSPlus**, **HuExpress (`pce-go`)**, **Handy**, **Snes9x 2005**, **Gwenesis** (`bzhxx`), **PrBoom 2.5.0**, **lcd-game-emulator** (`bzhxx`), and **LodePNG**.
- Hardware pinout and board architecture based on the official **Olimex ESP32-SBC-FabGL** documentation and schematics.
- Licensed under the **GNU General Public License v2.0** — see [COPYING](COPYING) for details (with third-party exceptions in `fmsx/` and Lynx core zlib license).
