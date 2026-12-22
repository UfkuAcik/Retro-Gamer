cmake_minimum_required(VERSION 3.5)

set(COMPONENTS
    "main"
    "retro-go"
    "esp_http_server"
    "btstack"
    "bluepad32"
    "cmd_nvs"
    "cmd_system"
    "nofrendo"
    "gnuboy"
    "pce-go"
    "gw-emulator"
    "handy"
    "smsplus"
    "snes9x"
    "gwenesis"
    "prboom"
)

include(../base.cmake)
list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../retro-core/components"
    "${CMAKE_CURRENT_LIST_DIR}/../gwenesis/components"
    "${CMAKE_CURRENT_LIST_DIR}/../prboom-go/components"
)

project(retro-gamer)
