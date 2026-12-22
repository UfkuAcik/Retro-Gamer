# This file is injected late into rg_tool.py, you can run arbitrary python code here

# Espressif chip in the device
IDF_TARGET = "esp32"
# Serial port & flashing speed for Olimex ESP32-SBC-FabGL (CH340X)
DEFAULT_PORT = os.getenv("RG_TOOL_PORT", "COM5")
DEFAULT_BAUD = os.getenv("RG_TOOL_BAUD", "460800")
# .fw file format, if supported by the device
FW_FORMAT = "none"
# Single unified app packs launcher + all 12 emulator systems + Bluepad32 BT Gamepad
DEFAULT_APPS = "retro-gamer"

# Unified 4 MB Flash partition layout (0x10000..0x390000 = 3,584 KB = 0x380000)
PROJECT_APPS["retro-gamer"] = [0, 16, 3670016]
