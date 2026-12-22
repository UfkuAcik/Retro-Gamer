/*
** map118.c: TxSROM (MMC3 with 1-screen mirroring from CHR bit 7)
*/

#include "nes/nes.h"

static struct
{
    uint8 counter;
    uint8 latch;
    uint8 enabled;
} irq;

static uint32 reg8000;
static uint16 vrombase;

static void map_write(uint32 address, uint8 value)
{
    switch (address & 0xE001)
    {
    case 0x8000:
        reg8000 = value;
        vrombase = (value & 0x80) ? 0x1000 : 0x0000;
        mmc_bankrom(8, (value & 0x40) ? 0x8000 : 0xC000, -2);
        break;

    case 0x8001:
        switch (reg8000 & 0x07)
        {
        case 0:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            value &= 0x7E;
            mmc_bankvrom(1, vrombase ^ 0x0000, value);
            mmc_bankvrom(1, vrombase ^ 0x0400, value + 1);
            break;

        case 1:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            value &= 0x7E;
            mmc_bankvrom(1, vrombase ^ 0x0800, value);
            mmc_bankvrom(1, vrombase ^ 0x0C00, value + 1);
            break;

        case 2:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            mmc_bankvrom(1, vrombase ^ 0x1000, value & 0x7F);
            break;

        case 3:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            mmc_bankvrom(1, vrombase ^ 0x1400, value & 0x7F);
            break;

        case 4:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            mmc_bankvrom(1, vrombase ^ 0x1800, value & 0x7F);
            break;

        case 5:
            ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            mmc_bankvrom(1, vrombase ^ 0x1C00, value & 0x7F);
            break;

        case 6:
            mmc_bankrom(8, (reg8000 & 0x40) ? 0xC000 : 0x8000, value);
            break;

        case 7:
            mmc_bankrom(8, 0xA000, value);
            break;
        }
        break;

    case 0xA000:
    case 0xA001:
        // Mirroring controlled by CHR A17 (bit 7), not $A000.
        break;

    case 0xC000:
        irq.latch = value;
        break;

    case 0xC001:
        irq.counter = 0;
        break;

    case 0xE000:
        irq.enabled = 0;
        break;

    case 0xE001:
        irq.enabled = 1;
        break;
    }
}

static void map_hblank(nes_t *nes)
{
    if (nes->scanline > 240)
        return;
    if (!ppu_enabled())
        return;

    if (irq.counter == 0)
        irq.counter = irq.latch;
    else
        irq.counter--;

    if (irq.enabled && irq.counter == 0)
        nes6502_irq();
}

static void map_getstate(uint8 *state)
{
    state[0] = irq.counter;
    state[1] = irq.latch;
    state[2] = irq.enabled;
    state[3] = (uint8)reg8000;
}

static void map_setstate(uint8 *state)
{
    irq.counter = state[0];
    irq.latch = state[1];
    irq.enabled = state[2];
    map_write(0x8000, state[3]);
}

static void map_init(rom_t *cart)
{
    (void)cart;
    irq.enabled = irq.counter = irq.latch = 0;
    reg8000 = 0;
    vrombase = 0;
    ppu_setmirroring(PPU_MIRROR_SCR0);
}

mapintf_t map118_intf =
{
    .number     = 118,
    .name       = "TxSROM (MMC3)",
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
