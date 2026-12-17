idf_component_register(
    SRCS "main.c" "vga_test.c" "ps2_test.c" "audio_test.c"
    INCLUDE_DIRS "."
    REQUIRES driver fatfs sdmmc esp_psram esp_timer esp_rom soc esp_hw_support spi_flash
)
