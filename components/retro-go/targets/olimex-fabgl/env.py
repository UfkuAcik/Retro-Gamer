# This file is injected late into rg_tool.py, you can run arbitrary python code here

# Espressif chip in the device
IDF_TARGET = "esp32"
# Serial port & flashing speed for Olimex ESP32-SBC-FabGL (CH340X)
DEFAULT_PORT = os.getenv("RG_TOOL_PORT", "COM5")
DEFAULT_BAUD = os.getenv("RG_TOOL_BAUD", "460800")
# .fw file format, if supported by the device
FW_FORMAT = "none"
# Default apps to build when none is specified
DEFAULT_APPS = "launcher retro-core gwenesis prboom-go"

# Final 4 MB Flash partition layout (0x10000-aligned, ends at 0x3C0000 = 3.750 MB)
PROJECT_APPS["launcher"]   = [0, 16, 983040]   #  960 KB (ota_0: 0x010000..0x100000)
PROJECT_APPS["retro-core"] = [0, 16, 1048576]  # 1024 KB (ota_1: 0x100000..0x200000)
PROJECT_APPS["gwenesis"]   = [0, 16, 983040]   #  960 KB (ota_2: 0x200000..0x2F0000)
PROJECT_APPS["prboom-go"]  = [0, 16, 851968]   #  832 KB (ota_3: 0x2F0000..0x3C0000)
