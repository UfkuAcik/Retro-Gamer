/*
** map_extra.c: Additional common NES mapper interfaces
** Mappers: 48, 67, 68, 80, 88, 89, 99, 112, 113, 140, 148, 152, 154,
**          180, 184, 200, 201, 202, 203, 210, 225, 226, 232, 240, 241, 255
*/

#include "nes/nes.h"

/* ---------------- Mapper 48: Taito TC0690 ---------------- */
static struct { uint8 counter, latch, enabled; } m48_irq;

static void m48_write(uint32 address, uint8 value)
{
    switch (address & 0xE003)
    {
    case 0x8000: mmc_bankrom(8, 0x8000, value & 0x3F); break;
    case 0x8001: mmc_bankrom(8, 0xA000, value & 0x3F); break;
    case 0x8002: mmc_bankvrom(2, 0x0000, value); break;
    case 0x8003: mmc_bankvrom(2, 0x0800, value); break;
    case 0xA000: mmc_bankvrom(1, 0x1000, value); break;
    case 0xA001: mmc_bankvrom(1, 0x1400, value); break;
    case 0xA002: mmc_bankvrom(1, 0x1800, value); break;
    case 0xA003: mmc_bankvrom(1, 0x1C00, value); break;
    case 0xC000: m48_irq.latch = (uint8)(value ^ 0xFF); break;
    case 0xC001: m48_irq.counter = 0; break;
    case 0xC002: m48_irq.enabled = 1; break;
    case 0xC003: m48_irq.enabled = 0; break;
    case 0xE000:
        ppu_setmirroring((value & 0x40) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
        break;
    }
}

static void m48_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled())
        return;
    if (m48_irq.counter == 0)
        m48_irq.counter = m48_irq.latch;
    else
        m48_irq.counter--;
    if (m48_irq.enabled && m48_irq.counter == 0)
        nes6502_irq();
}

static void m48_init(rom_t *cart)
{
    (void)cart;
    memset(&m48_irq, 0, sizeof(m48_irq));
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}

static void m48_getstate(uint8 *s) { s[0] = m48_irq.counter; s[1] = m48_irq.latch; s[2] = m48_irq.enabled; }
static void m48_setstate(uint8 *s) { m48_irq.counter = s[0]; m48_irq.latch = s[1]; m48_irq.enabled = s[2]; }

mapintf_t map48_intf = {
    .number = 48, .name = "Taito TC0690", .init = m48_init,
    .hblank = m48_hblank, .get_state = m48_getstate, .set_state = m48_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m48_write }},
};

/* ---------------- Mapper 67: Sunsoft-3 ---------------- */
static struct { int32 counter; uint8 enabled; uint8 toggle; } m67_irq;

static void m67_write(uint32 address, uint8 value)
{
    switch (address & 0xF800)
    {
    case 0x8800: mmc_bankvrom(2, 0x0000, value); break;
    case 0x9800: mmc_bankvrom(2, 0x0800, value); break;
    case 0xA800: mmc_bankvrom(2, 0x1000, value); break;
    case 0xB800: mmc_bankvrom(2, 0x1800, value); break;
    case 0xC800:
        if (!m67_irq.toggle)
            m67_irq.counter = (m67_irq.counter & 0x00FF) | ((int32)value << 8);
        else
            m67_irq.counter = (m67_irq.counter & 0xFF00) | value;
        m67_irq.toggle ^= 1;
        break;
    case 0xD800:
        m67_irq.enabled = (value & 0x10) ? 1 : 0;
        m67_irq.toggle = 0;
        break;
    case 0xE800:
        switch (value & 3)
        {
        case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
        case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
        case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
        case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
        }
        break;
    case 0xF800:
        mmc_bankrom(16, 0x8000, value);
        break;
    }
}

static void m67_hblank(nes_t *nes)
{
    (void)nes;
    if (!m67_irq.enabled)
        return;
    m67_irq.counter -= 114;
    if (m67_irq.counter < 0)
    {
        m67_irq.counter &= 0xFFFF;
        m67_irq.enabled = 0;
        nes6502_irq();
    }
}

static void m67_init(rom_t *cart)
{
    (void)cart;
    memset(&m67_irq, 0, sizeof(m67_irq));
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
}

static void m67_getstate(uint8 *s) { s[0] = m67_irq.counter & 0xFF; s[1] = (m67_irq.counter >> 8) & 0xFF; s[2] = m67_irq.enabled; s[3] = m67_irq.toggle; }
static void m67_setstate(uint8 *s) { m67_irq.counter = s[0] | ((int32)s[1] << 8); m67_irq.enabled = s[2]; m67_irq.toggle = s[3]; }

mapintf_t map67_intf = {
    .number = 67, .name = "Sunsoft-3", .init = m67_init,
    .hblank = m67_hblank, .get_state = m67_getstate, .set_state = m67_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m67_write }},
};

/* ---------------- Mapper 68: Sunsoft-4 ---------------- */
static void m68_write(uint32 address, uint8 value)
{
    switch (address & 0xF000)
    {
    case 0x8000: mmc_bankvrom(2, 0x0000, value); break;
    case 0x9000: mmc_bankvrom(2, 0x0800, value); break;
    case 0xA000: mmc_bankvrom(2, 0x1000, value); break;
    case 0xB000: mmc_bankvrom(2, 0x1800, value); break;
    case 0xE000:
        switch (value & 3)
        {
        case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
        case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
        case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
        case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
        }
        break;
    case 0xF000:
        mmc_bankrom(16, 0x8000, value);
        break;
    }
}

static void m68_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
}

mapintf_t map68_intf = {
    .number = 68, .name = "Sunsoft-4", .init = m68_init,
    .mem_write = {{ 0x8000, 0xFFFF, m68_write }},
};

/* ---------------- Mapper 80: Taito X1-005 ---------------- */
static void m80_write(uint32 address, uint8 value)
{
    switch (address)
    {
    case 0x7EF0: mmc_bankvrom(2, 0x0000, value >> 1); break;
    case 0x7EF1: mmc_bankvrom(2, 0x0800, value >> 1); break;
    case 0x7EF2: mmc_bankvrom(1, 0x1000, value); break;
    case 0x7EF3: mmc_bankvrom(1, 0x1400, value); break;
    case 0x7EF4: mmc_bankvrom(1, 0x1800, value); break;
    case 0x7EF5: mmc_bankvrom(1, 0x1C00, value); break;
    case 0x7EF6:
    case 0x7EF7:
        ppu_setmirroring((value & 1) ? PPU_MIRROR_VERT : PPU_MIRROR_HORI);
        break;
    case 0x7EFA:
    case 0x7EFB: mmc_bankrom(8, 0x8000, value); break;
    case 0x7EFC:
    case 0x7EFD: mmc_bankrom(8, 0xA000, value); break;
    case 0x7EFE:
    case 0x7EFF: mmc_bankrom(8, 0xC000, value); break;
    }
}

static void m80_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}

mapintf_t map80_intf = {
    .number = 80, .name = "Taito X1-005", .init = m80_init,
    .mem_write = {{ 0x7EF0, 0x7EFF, m80_write }},
};

/* ---------------- Mapper 88 & 154: Namco 34xx ---------------- */
static uint8 m88_reg8000;

static void m88_write(uint32 address, uint8 value)
{
    switch (address & 0xE001)
    {
    case 0x8000: m88_reg8000 = value; break;
    case 0x8001:
        switch (m88_reg8000 & 7)
        {
        case 0: mmc_bankchr(2, 0x0000, (value & 0x3E) >> 1, CHR_ROM); break;
        case 1: mmc_bankchr(2, 0x0800, (value & 0x3E) >> 1, CHR_ROM); break;
        case 2: mmc_bankchr(1, 0x1000, (value & 0x3F) | 0x40, CHR_ROM); break;
        case 3: mmc_bankchr(1, 0x1400, (value & 0x3F) | 0x40, CHR_ROM); break;
        case 4: mmc_bankchr(1, 0x1800, (value & 0x3F) | 0x40, CHR_ROM); break;
        case 5: mmc_bankchr(1, 0x1C00, (value & 0x3F) | 0x40, CHR_ROM); break;
        case 6: mmc_bankprg(8, 0x8000, value & 0x0F, PRG_ROM); break;
        case 7: mmc_bankprg(8, 0xA000, value & 0x0F, PRG_ROM); break;
        }
        break;
    }
}

static void m154_write(uint32 address, uint8 value)
{
    ppu_setmirroring((value & 0x40) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
    m88_write(address, value);
}

static void m88_init(rom_t *cart) { (void)cart; m88_reg8000 = 0; }
static void m88_getstate(uint8 *s) { s[0] = m88_reg8000; }
static void m88_setstate(uint8 *s) { m88_reg8000 = s[0]; }

mapintf_t map88_intf = {
    .number = 88, .name = "Namco 3433", .init = m88_init,
    .get_state = m88_getstate, .set_state = m88_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m88_write }},
};

mapintf_t map154_intf = {
    .number = 154, .name = "Namco 3453", .init = m88_init,
    .get_state = m88_getstate, .set_state = m88_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m154_write }},
};

/* ---------------- Mapper 89: Sunsoft-2 ---------------- */
static void m89_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0x8000, (value >> 4) & 7);
    mmc_bankvrom(8, 0x0000, ((value >> 4) & 8) | (value & 7));
    ppu_setmirroring((value & 8) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
}

static void m89_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map89_intf = {
    .number = 89, .name = "Sunsoft-2", .init = m89_init,
    .mem_write = {{ 0x8000, 0xFFFF, m89_write }},
};

/* ---------------- Mapper 99: Vs. System ---------------- */
static rom_t *m99_cart;

static void m99_write(uint32 address, uint8 value)
{
    (void)address;
    int bank = (value & 0x04) ? 1 : 0;
    mmc_bankvrom(8, 0x0000, bank);
    if (m99_cart && m99_cart->prg_rom_banks >= 5)
        mmc_bankrom(8, 0x8000, bank << 2);
}

static void m99_init(rom_t *cart)
{
    m99_cart = cart;
    mmc_bankvrom(8, 0x0000, 0);
    if (cart->prg_rom_banks >= 4)
        mmc_bankrom(32, 0x8000, 0);
    else if (cart->prg_rom_banks == 2)
    {
        mmc_bankrom(16, 0x8000, 0);
        mmc_bankrom(16, 0xC000, 0);
    }
}

mapintf_t map99_intf = {
    .number = 99, .name = "Vs. System", .init = m99_init,
    .mem_write = {{ 0x4016, 0x4016, m99_write }},
};

/* ---------------- Mapper 112: Ntdec / Asder ---------------- */
static uint8 m112_cmd;

static void m112_write(uint32 address, uint8 value)
{
    switch (address & 0xE000)
    {
    case 0x8000: m112_cmd = value & 7; break;
    case 0xA000:
        switch (m112_cmd)
        {
        case 0: mmc_bankrom(8, 0x8000, value); break;
        case 1: mmc_bankrom(8, 0xA000, value); break;
        case 2: mmc_bankvrom(2, 0x0000, value >> 1); break;
        case 3: mmc_bankvrom(2, 0x0800, value >> 1); break;
        case 4: mmc_bankvrom(1, 0x1000, value); break;
        case 5: mmc_bankvrom(1, 0x1400, value); break;
        case 6: mmc_bankvrom(1, 0x1800, value); break;
        case 7: mmc_bankvrom(1, 0x1C00, value); break;
        }
        break;
    case 0xE000:
        ppu_setmirroring((value & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
        break;
    }
}

static void m112_init(rom_t *cart)
{
    (void)cart;
    m112_cmd = 0;
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}

static void m112_getstate(uint8 *s) { s[0] = m112_cmd; }
static void m112_setstate(uint8 *s) { m112_cmd = s[0]; }

mapintf_t map112_intf = {
    .number = 112, .name = "Ntdec/Asder", .init = m112_init,
    .get_state = m112_getstate, .set_state = m112_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m112_write }},
};

/* ---------------- Mapper 113: NINA-03/06 (HES) ---------------- */
static void m113_write(uint32 address, uint8 value)
{
    if ((address & 0x4100) == 0x4100)
    {
        mmc_bankrom(32, 0x8000, (value >> 3) & 7);
        mmc_bankvrom(8, 0x0000, ((value >> 3) & 8) | (value & 7));
        ppu_setmirroring((value & 0x80) ? PPU_MIRROR_VERT : PPU_MIRROR_HORI);
    }
}

static void m113_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map113_intf = {
    .number = 113, .name = "NINA-03/06 (HES)", .init = m113_init,
    .mem_write = {{ 0x4100, 0x5FFF, m113_write }},
};

/* ---------------- Mapper 140: Jaleco JF-11/14 ---------------- */
static void m140_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(32, 0x8000, (value >> 4) & 3);
    mmc_bankvrom(8, 0x0000, value & 0x0F);
}

static void m140_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map140_intf = {
    .number = 140, .name = "Jaleco JF-11/14", .init = m140_init,
    .mem_write = {{ 0x6000, 0x7FFF, m140_write }},
};

/* ---------------- Mapper 148: Sachen SA-008-A / Tengen 800008 ---------------- */
static void m148_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(32, 0x8000, (value >> 3) & 1);
    mmc_bankvrom(8, 0x0000, value & 7);
}

static void m148_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map148_intf = {
    .number = 148, .name = "Tengen 800008", .init = m148_init,
    .mem_write = {{ 0x8000, 0xFFFF, m148_write }},
};

/* ---------------- Mapper 152: Bandai 74161/32 ---------------- */
static void m152_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0x8000, (value >> 4) & 7);
    mmc_bankvrom(8, 0x0000, value & 0x0F);
    ppu_setmirroring((value & 0x80) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
}

static void m152_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map152_intf = {
    .number = 152, .name = "Bandai 74161/32", .init = m152_init,
    .mem_write = {{ 0x8000, 0xFFFF, m152_write }},
};

/* ---------------- Mapper 180: Crazy Climber (UNROM inverted) ---------------- */
static void m180_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0xC000, value & 7);
}

static void m180_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, 0);
}

mapintf_t map180_intf = {
    .number = 180, .name = "UNROM (180)", .init = m180_init,
    .mem_write = {{ 0x8000, 0xFFFF, m180_write }},
};

/* ---------------- Mapper 184: Sunsoft-1 ---------------- */
static void m184_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankvrom(4, 0x0000, value & 7);
    mmc_bankvrom(4, 0x1000, 4 | ((value >> 4) & 7));
}

static void m184_init(rom_t *cart)
{
    (void)cart;
    mmc_bankvrom(4, 0x0000, 0);
    mmc_bankvrom(4, 0x1000, 4);
}

mapintf_t map184_intf = {
    .number = 184, .name = "Sunsoft-1", .init = m184_init,
    .mem_write = {{ 0x6000, 0x7FFF, m184_write }},
};

/* ---------------- Mapper 200: 1200-in-1 ---------------- */
static void m200_write(uint32 address, uint8 value)
{
    (void)value;
    int bank = address & 7;
    mmc_bankrom(16, 0x8000, bank);
    mmc_bankrom(16, 0xC000, bank);
    mmc_bankvrom(8, 0x0000, bank);
    ppu_setmirroring((address & 8) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m200_init(rom_t *cart) { (void)cart; m200_write(0x8000, 0); }

mapintf_t map200_intf = {
    .number = 200, .name = "1200-in-1", .init = m200_init,
    .mem_write = {{ 0x8000, 0xFFFF, m200_write }},
};

/* ---------------- Mapper 201: 21-in-1 ---------------- */
static void m201_write(uint32 address, uint8 value)
{
    (void)value;
    int bank = (address & 8) ? (address & 3) : 0;
    mmc_bankrom(32, 0x8000, bank);
    mmc_bankvrom(8, 0x0000, bank);
}

static void m201_init(rom_t *cart) { (void)cart; m201_write(0x8000, 0); }

mapintf_t map201_intf = {
    .number = 201, .name = "NROM-256 Multicart", .init = m201_init,
    .mem_write = {{ 0x8000, 0xFFFF, m201_write }},
};

/* ---------------- Mapper 202: 150-in-1 ---------------- */
static void m202_write(uint32 address, uint8 value)
{
    (void)value;
    int bank = (address >> 1) & 7;
    mmc_bankvrom(8, 0x0000, bank);
    ppu_setmirroring((address & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
    if ((address & 0x0C) == 0x0C)
    {
        mmc_bankrom(32, 0x8000, bank >> 1);
    }
    else
    {
        mmc_bankrom(16, 0x8000, bank);
        mmc_bankrom(16, 0xC000, bank);
    }
}

static void m202_init(rom_t *cart) { (void)cart; m202_write(0x8000, 0); }

mapintf_t map202_intf = {
    .number = 202, .name = "150-in-1", .init = m202_init,
    .mem_write = {{ 0x8000, 0xFFFF, m202_write }},
};

/* ---------------- Mapper 203: 35-in-1 ---------------- */
static void m203_write(uint32 address, uint8 value)
{
    (void)address;
    int prg = (value >> 2) & 0x3F;
    mmc_bankrom(16, 0x8000, prg);
    mmc_bankrom(16, 0xC000, prg);
    mmc_bankvrom(8, 0x0000, value & 3);
}

static void m203_init(rom_t *cart) { (void)cart; m203_write(0x8000, 0); }

mapintf_t map203_intf = {
    .number = 203, .name = "35-in-1", .init = m203_init,
    .mem_write = {{ 0x8000, 0xFFFF, m203_write }},
};

/* ---------------- Mapper 210: Namco 175/340 ---------------- */
static void m210_write(uint32 address, uint8 value)
{
    switch (address & 0xF800)
    {
    case 0x8000: mmc_bankvrom(1, 0x0000, value); break;
    case 0x8800: mmc_bankvrom(1, 0x0400, value); break;
    case 0x9000: mmc_bankvrom(1, 0x0800, value); break;
    case 0x9800: mmc_bankvrom(1, 0x0C00, value); break;
    case 0xA000: mmc_bankvrom(1, 0x1000, value); break;
    case 0xA800: mmc_bankvrom(1, 0x1400, value); break;
    case 0xB000: mmc_bankvrom(1, 0x1800, value); break;
    case 0xB800: mmc_bankvrom(1, 0x1C00, value); break;
    case 0xE000:
        mmc_bankrom(8, 0x8000, value & 0x3F);
        switch ((value >> 6) & 3)
        {
        case 0: ppu_setmirroring(PPU_MIRROR_SCR0); break;
        case 1: ppu_setmirroring(PPU_MIRROR_VERT); break;
        case 2: ppu_setmirroring(PPU_MIRROR_SCR1); break;
        case 3: ppu_setmirroring(PPU_MIRROR_HORI); break;
        }
        break;
    case 0xE800: mmc_bankrom(8, 0xA000, value & 0x3F); break;
    case 0xF000: mmc_bankrom(8, 0xC000, value & 0x3F); break;
    }
}

static void m210_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}

mapintf_t map210_intf = {
    .number = 210, .name = "Namco 175/340", .init = m210_init,
    .mem_write = {{ 0x8000, 0xFFFF, m210_write }},
};

/* ---------------- Mapper 225 & 255: 58-in-1 / 110-in-1 ---------------- */
static void m225_write(uint32 address, uint8 value)
{
    (void)value;
    int high = (address & 0x4000) ? 0x40 : 0;
    int prg = ((address >> 6) & 0x3F) | high;
    int chr = (address & 0x3F) | high;

    ppu_setmirroring((address & 0x2000) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
    mmc_bankvrom(8, 0x0000, chr);

    if (address & 0x1000)
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    else
    {
        mmc_bankrom(32, 0x8000, prg >> 1);
    }
}

static void m225_init(rom_t *cart) { (void)cart; m225_write(0x8000, 0); }

mapintf_t map225_intf = {
    .number = 225, .name = "58-in-1 Multicart", .init = m225_init,
    .mem_write = {{ 0x8000, 0xFFFF, m225_write }},
};

mapintf_t map255_intf = {
    .number = 255, .name = "110-in-1 Multicart", .init = m225_init,
    .mem_write = {{ 0x8000, 0xFFFF, m225_write }},
};

/* ---------------- Mapper 226: 76-in-1 Multicart ---------------- */
static uint8 m226_regs[2];

static void m226_apply(void)
{
    int prg = (m226_regs[0] & 0x1F) | ((m226_regs[0] & 0x80) >> 2) | ((m226_regs[1] & 0x01) << 6);
    ppu_setmirroring((m226_regs[0] & 0x40) ? PPU_MIRROR_VERT : PPU_MIRROR_HORI);
    if (m226_regs[0] & 0x20)
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    else
    {
        mmc_bankrom(32, 0x8000, prg >> 1);
    }
}

static void m226_write(uint32 address, uint8 value)
{
    m226_regs[address & 1] = value;
    m226_apply();
}

static void m226_init(rom_t *cart)
{
    (void)cart;
    m226_regs[0] = 0;
    m226_regs[1] = 0;
    m226_apply();
}

static void m226_getstate(uint8 *s) { s[0] = m226_regs[0]; s[1] = m226_regs[1]; }
static void m226_setstate(uint8 *s) { m226_regs[0] = s[0]; m226_regs[1] = s[1]; m226_apply(); }

mapintf_t map226_intf = {
    .number = 226, .name = "76-in-1 Multicart", .init = m226_init,
    .get_state = m226_getstate, .set_state = m226_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m226_write }},
};

/* ---------------- Mapper 232: Camerica Quattro ---------------- */
static uint8 m232_outer, m232_inner;

static void m232_apply(void)
{
    int block = (m232_outer & 3) << 2;
    mmc_bankrom(16, 0x8000, block | (m232_inner & 3));
    mmc_bankrom(16, 0xC000, block | 3);
}

static void m232_write(uint32 address, uint8 value)
{
    if (address < 0xC000)
        m232_outer = (value >> 3) & 3;
    else
        m232_inner = value & 3;
    m232_apply();
}

static void m232_init(rom_t *cart)
{
    (void)cart;
    m232_outer = 0;
    m232_inner = 0;
    m232_apply();
}

static void m232_getstate(uint8 *s) { s[0] = m232_outer; s[1] = m232_inner; }
static void m232_setstate(uint8 *s) { m232_outer = s[0]; m232_inner = s[1]; m232_apply(); }

mapintf_t map232_intf = {
    .number = 232, .name = "Camerica Quattro", .init = m232_init,
    .get_state = m232_getstate, .set_state = m232_setstate,
    .mem_write = {{ 0x8000, 0xFFFF, m232_write }},
};

/* ---------------- Mapper 240: C&E / Jing Ke ---------------- */
static void m240_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(32, 0x8000, (value >> 4) & 0x0F);
    mmc_bankvrom(8, 0x0000, value & 0x0F);
}

static void m240_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}

mapintf_t map240_intf = {
    .number = 240, .name = "Mapper 240", .init = m240_init,
    .mem_write = {{ 0x4020, 0x5FFF, m240_write }},
};

/* ---------------- Mapper 241: TxROM-like 32K PRG ---------------- */
static void m241_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(32, 0x8000, value & 0x0F);
}

static void m241_init(rom_t *cart)
{
    (void)cart;
    mmc_bankrom(32, 0x8000, 0);
}

mapintf_t map241_intf = {
    .number = 241, .name = "Mapper 241", .init = m241_init,
    .mem_write = {{ 0x8000, 0xFFFF, m241_write }},
};
