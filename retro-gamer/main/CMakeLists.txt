set(srcs
    "main.c"
    "../../launcher/main/applications.c"
    "../../launcher/main/bookmarks.c"
    "../../launcher/main/browser.c"
    "../../launcher/main/console_art.c"
    "../../launcher/main/dashboard.c"
    "../../launcher/main/gui.c"
    "../../launcher/main/images.c"
    "../../launcher/main/main.c"
    "../../launcher/main/updater.c"
    "../../launcher/main/webui.c"
    "../../retro-core/main/main_gbc.c"
    "../../retro-core/main/main_gw.c"
    "../../retro-core/main/main_lynx.cpp"
    "../../retro-core/main/main_nes.c"
    "../../retro-core/main/main_pce.c"
    "../../retro-core/main/main_sms.c"
    "../../retro-core/main/main_snes.c"
    "../../gwenesis/main/main.c"
    "../../prboom-go/main/main.c"
)

idf_component_register(
    SRCS "${srcs}"
    INCLUDE_DIRS "." "../../launcher/main" "../../retro-core/main"
    REQUIRES "retro-go" "esp_http_server" "btstack" "bluepad32" "nofrendo" "gnuboy" "pce-go" "gw-emulator" "handy" "smsplus" "snes9x" "gwenesis" "prboom"
    LDFRAGMENTS "linker.lf"
)

rg_setup_compile_options(
    -O2
    -DRG_UNIFIED_APP=1
    -Wno-error=format
    -Wno-error=char-subscripts
    -Wno-error=address
    -Wno-misleading-indentation
    -Wno-error=unused-function
)
