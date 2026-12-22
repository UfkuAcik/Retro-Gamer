/*
** map069.c: Sunsoft FME-7 / 5B mapper interface
*/

#include "nes/nes.h"

static struct
{
    uint8 cmd;
    uint8 irq_enable;
    uint8 counter_enable;
    int32 counter;
} fme7;

static void map_write(uint32 address, uint8 value)
{
    switch (address & 0xE000)
    {
    case 0x8000:
        fme7.cmd = value & 0x0F;
        break;

    case 0xA000:
        if (fme7.cmd < 8)
        {
            mmc_bankvrom(1, fme7.cmd << 10, value);
        }
        else
        {
            switch (fme7.cmd)
            {
            case 8:
                if (value & 0x40)
                    mmc_bankprg(8, 0x6000, 0, PRG_RAM);
                else
                    mmc_bankprg(8, 0x6000, value & 0x3F, PRG_ROM);
                break;

            case 9:
                mmc_bankprg(8, 0x8000, value & 0x3F, PRG_ROM);
                break;

            case 10:
                mmc_bankprg(8, 0xA000, value & 0x3F, PRG_ROM);
                break;

            case 11:
                mmc_bankprg(8, 0xC000, value & 0x3F, PRG_ROM);
                break;

            case 12:
                switch (value & 3)
                {
                case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
                case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
                case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
                case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
                }
                break;

            case 13:
                fme7.irq_enable = value & 0x01;
                fme7.counter_enable = (value & 0x80) ? 1 : 0;
                break;

            case 14:
                fme7.counter = (fme7.counter & 0xFF00) | value;
                break;

            case 15:
                fme7.counter = (fme7.counter & 0x00FF) | ((int32)value << 8);
                break;
            }
        }
        break;
    }
}

static void map_hblank(nes_t *nes)
{
    (void)nes;
    if (!fme7.counter_enable)
        return;

    fme7.counter -= 114;
    if (fme7.counter < 0)
    {
        fme7.counter &= 0xFFFF;
        if (fme7.irq_enable)
            nes6502_irq();
    }
}

static void map_getstate(uint8 *state)
{
    state[0] = fme7.cmd;
    state[1] = fme7.irq_enable;
    state[2] = fme7.counter_enable;
    state[3] = fme7.counter & 0xFF;
    state[4] = (fme7.counter >> 8) & 0xFF;
}

static void map_setstate(uint8 *state)
{
    fme7.cmd = state[0];
    fme7.irq_enable = state[1];
    fme7.counter_enable = state[2];
    fme7.counter = state[3] | ((int32)state[4] << 8);
}

static void map_init(rom_t *cart)
{
    (void)cart;
    memset(&fme7, 0, sizeof(fme7));
    mmc_bankprg(8, 0x8000, 0, PRG_ROM);
    mmc_bankprg(8, 0xA000, 1, PRG_ROM);
    mmc_bankprg(8, 0xC000, -2, PRG_ROM);
    mmc_bankprg(8, 0xE000, -1, PRG_ROM);
}

mapintf_t map69_intf =
{
    .number     = 69,
    .name       = "Sunsoft FME-7",
    .init       = map_init,
    .vblank     = NULL,
    .hblank     = map_hblank,
    .get_state  = map_getstate,
    .set_state  = map_setstate,
    .mem_read   = {},
    .mem_write  = {
        { 0x8000, 0xFFFF, map_write },
    },
};
