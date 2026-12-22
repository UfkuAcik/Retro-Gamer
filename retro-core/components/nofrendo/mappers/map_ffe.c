/*
** map_ffe.c: Front Fareast (FFE) copier mappers 6, 8, and 17
*/

#include "nes/nes.h"

static struct
{
    int32 irq_counter;
    uint8 irq_enabled;
    uint8 chr_ram_mode;
} ffe;

static void ffe_common_write(uint32 address, uint8 value)
{
    switch (address)
    {
    case 0x42FE:
        ppu_setmirroring((value & 0x10) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
        break;
    case 0x42FF:
        ppu_setmirroring((value & 0x10) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
        break;
    case 0x4501:
        ffe.irq_enabled = 0;
        break;
    case 0x4502:
        ffe.irq_counter = (ffe.irq_counter & 0xFF00) | value;
        break;
    case 0x4503:
        ffe.irq_counter = (ffe.irq_counter & 0x00FF) | ((int32)value << 8);
        ffe.irq_enabled = 1;
        break;
    case 0x4504: mmc_bankrom(8, 0x8000, value); break;
    case 0x4505: mmc_bankrom(8, 0xA000, value); break;
    case 0x4506: mmc_bankrom(8, 0xC000, value); break;
    case 0x4507: mmc_bankrom(8, 0xE000, value); break;
    case 0x4510: case 0x4511: case 0x4512: case 0x4513:
    case 0x4514: case 0x4515: case 0x4516: case 0x4517:
        mmc_bankchr(1, (address - 0x4510) << 10, value, ffe.chr_ram_mode ? CHR_RAM : CHR_ANY);
        break;
    }
}

static void ffe_hblank(nes_t *nes)
{
    (void)nes;
    if (!ffe.irq_enabled)
        return;
    ffe.irq_counter += 114;
    if (ffe.irq_counter >= 0x10000)
    {
        ffe.irq_counter = 0;
        ffe.irq_enabled = 0;
        nes6502_irq();
    }
}

static void ffe_getstate(uint8 *s)
{
    s[0] = ffe.irq_counter & 0xFF;
    s[1] = (ffe.irq_counter >> 8) & 0xFF;
    s[2] = ffe.irq_enabled;
}

static void ffe_setstate(uint8 *s)
{
    ffe.irq_counter = s[0] | ((int32)s[1] << 8);
    ffe.irq_enabled = s[2];
}

static void m6_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0x8000, (value >> 2) & 0x3F);
    mmc_bankchr(8, 0x0000, value & 3, ffe.chr_ram_mode ? CHR_RAM : CHR_ROM);
}

static void m8_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0x8000, (value >> 3) & 0x1F);
    mmc_bankchr(8, 0x0000, value & 7, ffe.chr_ram_mode ? CHR_RAM : CHR_ROM);
}

static void m6_init(rom_t *cart)
{
    memset(&ffe, 0, sizeof(ffe));
    if (cart->chr_rom_banks == 0)
    {
        if (cart->chr_ram_banks < 4)
        {
            uint8 *nr = realloc(cart->chr_ram, 4 * ROM_CHR_BANK_SIZE);
            if (nr)
            {
                cart->chr_ram = nr;
                memset(cart->chr_ram, 0, 4 * ROM_CHR_BANK_SIZE);
                cart->chr_ram_banks = 4;
            }
        }
        ffe.chr_ram_mode = 1;
        mmc_bankchr(8, 0x0000, 0, CHR_RAM);
    }
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, 7);
}

static void m8_init(rom_t *cart)
{
    memset(&ffe, 0, sizeof(ffe));
    ffe.chr_ram_mode = (cart->chr_rom_banks == 0);
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, 1);
}

static void m17_init(rom_t *cart)
{
    memset(&ffe, 0, sizeof(ffe));
    ffe.chr_ram_mode = (cart->chr_rom_banks == 0);
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}

mapintf_t map6_intf = {
    .number = 6, .name = "FFE F4xxx", .init = m6_init,
    .hblank = ffe_hblank, .get_state = ffe_getstate, .set_state = ffe_setstate,
    .mem_write = {
        { 0x42FE, 0x4517, ffe_common_write },
        { 0x8000, 0xFFFF, m6_write },
    },
};

mapintf_t map8_intf = {
    .number = 8, .name = "FFE F3xxx", .init = m8_init,
    .hblank = ffe_hblank, .get_state = ffe_getstate, .set_state = ffe_setstate,
    .mem_write = {
        { 0x42FE, 0x4517, ffe_common_write },
        { 0x8000, 0xFFFF, m8_write },
    },
};

mapintf_t map17_intf = {
    .number = 17, .name = "FFE F8xxx", .init = m17_init,
    .hblank = ffe_hblank, .get_state = ffe_getstate, .set_state = ffe_setstate,
    .mem_write = {
        { 0x42FE, 0x4517, ffe_common_write },
    },
};
