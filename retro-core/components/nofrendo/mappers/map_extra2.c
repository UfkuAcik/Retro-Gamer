/*
** map_extra2.c: Additional discrete/ASIC/multicart NES mappers
** Mappers: 13, 57, 58, 60, 61, 62, 72, 83, 90, 91, 95,
**          133, 142, 227, 230, 233, 234, 243, 246
*/

#include "nes/nes.h"

/* ---------------- Mapper 13: CPROM (Videomation) ---------------- */
static void m13_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankchr(4, 0x1000, value & 3, CHR_RAM);
}

static void m13_init(rom_t *cart)
{
    if (cart->chr_ram_banks < 2)
    {
        uint8 *nr = realloc(cart->chr_ram, 2 * ROM_CHR_BANK_SIZE);
        if (nr)
        {
            cart->chr_ram = nr;
            memset(cart->chr_ram, 0, 2 * ROM_CHR_BANK_SIZE);
            cart->chr_ram_banks = 2;
        }
    }
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankchr(4, 0x0000, 0, CHR_RAM);
    mmc_bankchr(4, 0x1000, 0, CHR_RAM);
}

mapintf_t map13_intf = {
    .number = 13, .name = "CPROM", .init = m13_init,
    .mem_write = {{ 0x8000, 0xFFFF, m13_write }},
};

/* ---------------- Mapper 57: GK 54-in-1 ---------------- */
static uint8 m57_reg[2];

static void m57_apply(void)
{
    int prg = (m57_reg[1] >> 5) & 7;
    if (m57_reg[1] & 0x10)
        mmc_bankrom(32, 0x8000, prg >> 1);
    else
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    int chr = (m57_reg[1] & 7) | ((m57_reg[0] & 0x40) >> 3) | (m57_reg[0] & 7);
    mmc_bankvrom(8, 0x0000, chr);
    ppu_setmirroring((m57_reg[1] & 8) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m57_write(uint32 address, uint8 value)
{
    if ((address & 0x8800) == 0x8000) m57_reg[0] = value;
    else if ((address & 0x8800) == 0x8800) m57_reg[1] = value;
    m57_apply();
}

static void m57_init(rom_t *c) { (void)c; m57_reg[0] = m57_reg[1] = 0; m57_apply(); }
mapintf_t map57_intf = { .number = 57, .name = "GK 54-in-1", .init = m57_init, .mem_write = {{ 0x8000, 0xFFFF, m57_write }} };

/* ---------------- Mapper 58: GK 68-in-1 ---------------- */
static void m58_write(uint32 address, uint8 value)
{
    (void)value;
    int prg = address & 7;
    if (address & 0x40)
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    else
        mmc_bankrom(32, 0x8000, prg >> 1);
    mmc_bankvrom(8, 0x0000, (address >> 3) & 7);
    ppu_setmirroring((address & 0x80) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m58_init(rom_t *c) { (void)c; m58_write(0x8000, 0); }
mapintf_t map58_intf = { .number = 58, .name = "GK 68-in-1", .init = m58_init, .mem_write = {{ 0x8000, 0xFFFF, m58_write }} };

/* ---------------- Mapper 60: Reset-based 4-in-1 ---------------- */
static uint8 m60_bank = 0;
static void m60_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(16, 0x8000, m60_bank);
    mmc_bankrom(16, 0xC000, m60_bank);
    mmc_bankvrom(8, 0x0000, m60_bank);
    m60_bank = (m60_bank + 1) & 3;
}
mapintf_t map60_intf = { .number = 60, .name = "Reset 4-in-1", .init = m60_init };

/* ---------------- Mapper 61: 20-in-1 ---------------- */
static void m61_write(uint32 address, uint8 value)
{
    (void)value;
    int prg = ((address & 0x0F) << 1) | ((address & 0x20) ? 1 : 0);
    if (address & 0x10)
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    else
        mmc_bankrom(32, 0x8000, address & 0x0F);
    ppu_setmirroring((address & 0x80) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m61_init(rom_t *c) { (void)c; m61_write(0x8000, 0); }
mapintf_t map61_intf = { .number = 61, .name = "20-in-1 (61)", .init = m61_init, .mem_write = {{ 0x8000, 0xFFFF, m61_write }} };

/* ---------------- Mapper 62: Super 700-in-1 ---------------- */
static void m62_write(uint32 address, uint8 value)
{
    int prg = ((address & 0x3F00) >> 8) | ((address & 0x0040) >> 0);
    if (address & 0x20)
    {
        mmc_bankrom(16, 0x8000, prg);
        mmc_bankrom(16, 0xC000, prg);
    }
    else
        mmc_bankrom(32, 0x8000, prg >> 1);
    mmc_bankvrom(8, 0x0000, ((address & 0x1F) << 2) | (value & 3));
    ppu_setmirroring((address & 0x80) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m62_init(rom_t *c) { (void)c; m62_write(0x8000, 0); }
mapintf_t map62_intf = { .number = 62, .name = "Super 700-in-1", .init = m62_init, .mem_write = {{ 0x8000, 0xFFFF, m62_write }} };

/* ---------------- Mapper 72: Jaleco JF-17 ---------------- */
static void m72_write(uint32 address, uint8 value)
{
    (void)address;
    if (value & 0x80) mmc_bankrom(16, 0x8000, value & 0x0F);
    if (value & 0x40) mmc_bankvrom(8, 0x0000, value & 0x0F);
}

static void m72_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
    mmc_bankvrom(8, 0x0000, 0);
}
mapintf_t map72_intf = { .number = 72, .name = "Jaleco JF-17", .init = m72_init, .mem_write = {{ 0x8000, 0xFFFF, m72_write }} };

/* ---------------- Mapper 83: Cony / Yoko (DBZ 4-in-1) ---------------- */
static struct { int32 irq_counter; uint8 irq_enabled; uint8 mode; uint8 outer; } m83;

static void m83_write(uint32 address, uint8 value)
{
    switch (address & 0x8300)
    {
    case 0x8000:
        m83.outer = value;
        mmc_bankrom(16, 0x8000, value & 0x3F);
        mmc_bankrom(16, 0xC000, (value & 0x30) | 0x0F);
        break;
    case 0x8100:
        m83.mode = value;
        switch (value & 3)
        {
        case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
        case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
        case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
        case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
        }
        break;
    case 0x8200:
        if ((address & 1) == 0)
            m83.irq_counter = (m83.irq_counter & 0xFF00) | value;
        else
        {
            m83.irq_counter = (m83.irq_counter & 0x00FF) | ((int32)value << 8);
            m83.irq_enabled = (m83.mode & 0x80) ? 1 : 0;
        }
        break;
    case 0x8300:
        if (address < 0x8310)
        {
            int r = address & 3;
            if (r < 3) mmc_bankrom(8, 0x8000 + (r << 13), value & 0x3F);
        }
        else if (address < 0x8318)
        {
            mmc_bankvrom(1, (address & 7) << 10, value);
        }
        break;
    }
}

static void m83_hblank(nes_t *nes)
{
    (void)nes;
    if (!m83.irq_enabled) return;
    m83.irq_counter -= 114;
    if (m83.irq_counter <= 0)
    {
        m83.irq_counter = 0;
        m83.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m83_init(rom_t *c)
{
    (void)c;
    memset(&m83, 0, sizeof(m83));
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, -1);
}
mapintf_t map83_intf = { .number = 83, .name = "Cony (83)", .init = m83_init, .hblank = m83_hblank, .mem_write = {{ 0x8000, 0x83FF, m83_write }} };

/* ---------------- Mapper 90: J.Y. Company (MK3) ---------------- */
static struct {
    uint8 prg[4];
    uint8 chr_lo[8];
    uint8 chr_hi[8];
    uint8 mode;
    uint8 irq_enabled;
    uint8 irq_latch;
    uint8 irq_counter;
} m90;

static void m90_sync_prg(void)
{
    switch (m90.mode & 3)
    {
    case 0:
        mmc_bankrom(32, 0x8000, (m90.mode & 4) ? m90.prg[3] : 0x3F);
        break;
    case 1:
        mmc_bankrom(16, 0x8000, m90.prg[1]);
        mmc_bankrom(16, 0xC000, (m90.mode & 4) ? m90.prg[3] : 0x3F);
        break;
    case 2:
    default:
        mmc_bankrom(8, 0x8000, m90.prg[0]);
        mmc_bankrom(8, 0xA000, m90.prg[1]);
        mmc_bankrom(8, 0xC000, m90.prg[2]);
        mmc_bankrom(8, 0xE000, (m90.mode & 4) ? m90.prg[3] : 0x3F);
        break;
    }
}

static void m90_sync_chr(void)
{
    int cm = (m90.mode >> 3) & 3;
    if (cm == 0)
        mmc_bankvrom(8, 0x0000, m90.chr_lo[0] | (m90.chr_hi[0] << 8));
    else if (cm == 1)
    {
        mmc_bankvrom(4, 0x0000, m90.chr_lo[0] | (m90.chr_hi[0] << 8));
        mmc_bankvrom(4, 0x1000, m90.chr_lo[4] | (m90.chr_hi[4] << 8));
    }
    else if (cm == 2)
    {
        for (int i = 0; i < 4; ++i)
            mmc_bankvrom(2, i << 11, m90.chr_lo[i * 2] | (m90.chr_hi[i * 2] << 8));
    }
    else
    {
        for (int i = 0; i < 8; ++i)
            mmc_bankvrom(1, i << 10, m90.chr_lo[i] | (m90.chr_hi[i] << 8));
    }
}

static void m90_write(uint32 address, uint8 value)
{
    switch (address & 0xF000)
    {
    case 0x8000:
        m90.prg[address & 3] = value & 0x3F;
        m90_sync_prg();
        break;
    case 0x9000:
        m90.chr_lo[address & 7] = value;
        m90_sync_chr();
        break;
    case 0xA000:
        m90.chr_hi[address & 7] = value;
        m90_sync_chr();
        break;
    case 0xC000:
        switch (address & 7)
        {
        case 0: m90.irq_enabled = value & 1; break;
        case 2: m90.irq_enabled = 0; break;
        case 3: m90.irq_enabled = 1; break;
        case 5: m90.irq_counter = value; m90.irq_latch = value; break;
        }
        break;
    case 0xD000:
        if ((address & 3) == 0)
        {
            m90.mode = value;
            m90_sync_prg();
            m90_sync_chr();
        }
        else if ((address & 3) == 1)
        {
            switch (value & 3)
            {
            case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
            case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
            case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
            case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
            }
        }
        break;
    }
}

static void m90_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled() || !m90.irq_enabled)
        return;
    if (m90.irq_counter == 0)
    {
        m90.irq_counter = m90.irq_latch;
        nes6502_irq();
    }
    else
        m90.irq_counter--;
}

static void m90_init(rom_t *c)
{
    (void)c;
    memset(&m90, 0, sizeof(m90));
    m90.mode = 0x1A; // 8K PRG, 1K CHR default
    m90.prg[0] = 0; m90.prg[1] = 1; m90.prg[2] = 0x3E; m90.prg[3] = 0x3F;
    m90_sync_prg();
    m90_sync_chr();
}
mapintf_t map90_intf = { .number = 90, .name = "J.Y. Company (90)", .init = m90_init, .hblank = m90_hblank, .mem_write = {{ 0x8000, 0xDFFF, m90_write }} };

/* ---------------- Mapper 91: J.Y. (SF3 Turbo) ---------------- */
static struct { uint8 irq_counter, irq_enabled; } m91;

static void m91_write(uint32 address, uint8 value)
{
    switch (address & 0x7003)
    {
    case 0x6000: mmc_bankvrom(2, 0x0000, value); break;
    case 0x6001: mmc_bankvrom(2, 0x0800, value); break;
    case 0x6002: mmc_bankvrom(2, 0x1000, value); break;
    case 0x6003: mmc_bankvrom(2, 0x1800, value); break;
    case 0x7000: mmc_bankrom(8, 0x8000, value & 0x0F); break;
    case 0x7001: mmc_bankrom(8, 0xA000, value & 0x0F); break;
    case 0x7002: m91.irq_enabled = 0; break;
    case 0x7003: m91.irq_enabled = 1; m91.irq_counter = 8; break;
    }
}

static void m91_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled() || !m91.irq_enabled)
        return;
    if (--m91.irq_counter == 0)
    {
        m91.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m91_init(rom_t *c)
{
    (void)c;
    m91.irq_counter = m91.irq_enabled = 0;
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map91_intf = { .number = 91, .name = "J.Y. (91)", .init = m91_init, .hblank = m91_hblank, .mem_write = {{ 0x6000, 0x7FFF, m91_write }} };

/* ---------------- Mapper 95: Namco 3425 (Dragon Buster) ---------------- */
static uint8 m95_reg8000;

static void m95_write(uint32 address, uint8 value)
{
    switch (address & 0xE001)
    {
    case 0x8000: m95_reg8000 = value; break;
    case 0x8001:
        switch (m95_reg8000 & 7)
        {
        case 0:
            ppu_setmirroring((value & 0x20) ? PPU_MIRROR_SCR1 : PPU_MIRROR_SCR0);
            mmc_bankchr(2, 0x0000, (value & 0x1E) >> 1, CHR_ROM);
            break;
        case 1:
            mmc_bankchr(2, 0x0800, (value & 0x1E) >> 1, CHR_ROM);
            break;
        case 2: mmc_bankchr(1, 0x1000, value & 0x1F, CHR_ROM); break;
        case 3: mmc_bankchr(1, 0x1400, value & 0x1F, CHR_ROM); break;
        case 4: mmc_bankchr(1, 0x1800, value & 0x1F, CHR_ROM); break;
        case 5: mmc_bankchr(1, 0x1C00, value & 0x1F, CHR_ROM); break;
        case 6: mmc_bankprg(8, 0x8000, value & 0x0F, PRG_ROM); break;
        case 7: mmc_bankprg(8, 0xA000, value & 0x0F, PRG_ROM); break;
        }
        break;
    }
}

static void m95_init(rom_t *c) { (void)c; m95_reg8000 = 0; }
mapintf_t map95_intf = { .number = 95, .name = "Namco 3425", .init = m95_init, .mem_write = {{ 0x8000, 0xFFFF, m95_write }} };

/* ---------------- Mapper 133: Sachen (Jovial Race) ---------------- */
static void m133_write(uint32 address, uint8 value)
{
    if ((address & 0x4100) == 0x4100)
    {
        mmc_bankrom(32, 0x8000, (value >> 2) & 1);
        mmc_bankvrom(8, 0x0000, value & 3);
    }
}

static void m133_init(rom_t *c) { (void)c; mmc_bankrom(32, 0x8000, 0); mmc_bankvrom(8, 0x0000, 0); }
mapintf_t map133_intf = { .number = 133, .name = "Sachen (133)", .init = m133_init, .mem_write = {{ 0x4100, 0x5FFF, m133_write }} };

/* ---------------- Mapper 142: Kaiser KS-7032 (SMB2J) ---------------- */
static struct { int32 irq_counter, irq_latch; uint8 irq_enabled, reg_sel; } m142;

static void m142_write(uint32 address, uint8 value)
{
    switch (address & 0xF000)
    {
    case 0x8000: m142.irq_latch = (m142.irq_latch & 0xFFF0) | (value & 0x0F); break;
    case 0x9000: m142.irq_latch = (m142.irq_latch & 0xFF0F) | ((value & 0x0F) << 4); break;
    case 0xA000: m142.irq_latch = (m142.irq_latch & 0xF0FF) | ((value & 0x0F) << 8); break;
    case 0xB000: m142.irq_latch = (m142.irq_latch & 0x0FFF) | ((value & 0x0F) << 12); break;
    case 0xC000:
        m142.irq_enabled = (value & 0x0F) ? 1 : 0;
        if (m142.irq_enabled) m142.irq_counter = m142.irq_latch;
        break;
    case 0xE000: m142.reg_sel = value & 7; break;
    case 0xF000:
        switch (m142.reg_sel)
        {
        case 1: mmc_bankrom(8, 0x8000, value & 0x0F); break;
        case 2: mmc_bankrom(8, 0xA000, value & 0x0F); break;
        case 3: mmc_bankrom(8, 0xC000, value & 0x0F); break;
        case 4: mmc_bankrom(8, 0x6000, value & 0x0F); break;
        }
        break;
    }
}

static void m142_hblank(nes_t *nes)
{
    (void)nes;
    if (!m142.irq_enabled) return;
    m142.irq_counter += 114;
    if (m142.irq_counter >= 0x10000)
    {
        m142.irq_counter = m142.irq_latch;
        m142.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m142_init(rom_t *c)
{
    (void)c;
    memset(&m142, 0, sizeof(m142));
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, 2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map142_intf = { .number = 142, .name = "Kaiser KS-7032", .init = m142_init, .hblank = m142_hblank, .mem_write = {{ 0x8000, 0xFFFF, m142_write }} };

/* ---------------- Mapper 227: 1200-in-1 ---------------- */
static void m227_write(uint32 address, uint8 value)
{
    (void)value;
    int p = ((address >> 2) & 0x1F) | ((address & 0x100) ? 0x20 : 0);
    int s = address & 1;
    int l = (address >> 9) & 1;
    int o = (address >> 7) & 1;

    ppu_setmirroring((address & 2) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
    if (o)
    {
        if (s)
            mmc_bankrom(32, 0x8000, p >> 1);
        else
        {
            mmc_bankrom(16, 0x8000, p);
            mmc_bankrom(16, 0xC000, p);
        }
    }
    else
    {
        mmc_bankrom(16, 0x8000, p);
        mmc_bankrom(16, 0xC000, l ? (p | 7) : (p & ~7));
    }
}

static void m227_init(rom_t *c) { (void)c; m227_write(0x8000, 0); }
mapintf_t map227_intf = { .number = 227, .name = "1200-in-1 (227)", .init = m227_init, .mem_write = {{ 0x8000, 0xFFFF, m227_write }} };

/* ---------------- Mapper 230: 22-in-1 ---------------- */
static uint8 m230_mode = 0;

static void m230_write(uint32 address, uint8 value)
{
    (void)address;
    if (m230_mode == 0)
    {
        mmc_bankrom(16, 0x8000, value & 7);
        mmc_bankrom(16, 0xC000, 7);
        ppu_setmirroring(PPU_MIRROR_VERT);
    }
    else
    {
        int bank = (value & 0x1F) + 8;
        if (value & 0x20)
        {
            mmc_bankrom(16, 0x8000, bank);
            mmc_bankrom(16, 0xC000, bank);
        }
        else
            mmc_bankrom(32, 0x8000, bank >> 1);
        ppu_setmirroring((value & 0x40) ? PPU_MIRROR_VERT : PPU_MIRROR_HORI);
    }
}

static void m230_init(rom_t *c) { (void)c; m230_mode ^= 1; m230_write(0x8000, 0); }
mapintf_t map230_intf = { .number = 230, .name = "22-in-1 (230)", .init = m230_init, .mem_write = {{ 0x8000, 0xFFFF, m230_write }} };

/* ---------------- Mapper 233: Super 42-in-1 ---------------- */
static void m233_write(uint32 address, uint8 value)
{
    (void)address;
    int bank = value & 0x1F;
    if (value & 0x20)
    {
        mmc_bankrom(16, 0x8000, bank);
        mmc_bankrom(16, 0xC000, bank);
    }
    else
        mmc_bankrom(32, 0x8000, bank >> 1);
    switch ((value >> 6) & 3)
    {
    case 0: ppu_setmirroring(PPU_MIRROR_SCR0); break;
    case 1: ppu_setmirroring(PPU_MIRROR_VERT); break;
    case 2: ppu_setmirroring(PPU_MIRROR_HORI); break;
    case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
    }
}

static void m233_init(rom_t *c) { (void)c; m233_write(0x8000, 0); }
mapintf_t map233_intf = { .number = 233, .name = "Super 42-in-1", .init = m233_init, .mem_write = {{ 0x8000, 0xFFFF, m233_write }} };

/* ---------------- Mapper 234: AVE Maxi 15 ---------------- */
static uint8 m234_r0, m234_r1;

static void m234_apply(void)
{
    if (m234_r0 & 0x40)
    {
        mmc_bankrom(32, 0x8000, (m234_r0 & 0x0E) | (m234_r1 & 1));
        mmc_bankvrom(8, 0x0000, ((m234_r0 & 0x0E) << 2) | ((m234_r1 >> 4) & 7));
    }
    else
    {
        mmc_bankrom(32, 0x8000, m234_r0 & 0x0F);
        mmc_bankvrom(8, 0x0000, ((m234_r0 & 0x0F) << 2) | ((m234_r1 >> 4) & 3));
    }
    ppu_setmirroring((m234_r0 & 0x80) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m234_write(uint32 address, uint8 value)
{
    if (address >= 0xFF80 && address <= 0xFF9F && (m234_r0 & 0x3F) == 0)
        m234_r0 = value;
    else if (address >= 0xFFE8 && address <= 0xFFF7)
        m234_r1 = value;
    m234_apply();
}

static void m234_init(rom_t *c) { (void)c; m234_r0 = m234_r1 = 0; m234_apply(); }
mapintf_t map234_intf = { .number = 234, .name = "AVE Maxi 15", .init = m234_init, .mem_write = {{ 0xFF80, 0xFFF7, m234_write }} };

/* ---------------- Mapper 243: Sachen 74LS374N (Honey Peach) ---------------- */
static uint8 m243_cmd, m243_regs[8];

static void m243_apply(void)
{
    mmc_bankrom(32, 0x8000, m243_regs[5] & 3);
    int chr = ((m243_regs[2] & 1) << 3) | ((m243_regs[6] & 3) << 1) | (m243_regs[4] & 1);
    mmc_bankvrom(8, 0x0000, chr);
    switch ((m243_regs[7] >> 1) & 3)
    {
    case 0: ppu_setmirroring(PPU_MIRROR_HORI); break;
    case 1: ppu_setmirroring(PPU_MIRROR_VERT); break;
    case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
    case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
    }
}

static void m243_write(uint32 address, uint8 value)
{
    if ((address & 0x4101) == 0x4100)
        m243_cmd = value & 7;
    else if ((address & 0x4101) == 0x4101)
    {
        m243_regs[m243_cmd] = value;
        m243_apply();
    }
}

static void m243_init(rom_t *c) { (void)c; m243_cmd = 0; memset(m243_regs, 0, sizeof(m243_regs)); m243_apply(); }
mapintf_t map243_intf = { .number = 243, .name = "Sachen 74LS374N", .init = m243_init, .mem_write = {{ 0x4100, 0x5FFF, m243_write }} };

/* ---------------- Mapper 246: Fong Shen Bang ---------------- */
static void m246_write(uint32 address, uint8 value)
{
    switch (address & 7)
    {
    case 0: mmc_bankrom(8, 0x8000, value); break;
    case 1: mmc_bankrom(8, 0xA000, value); break;
    case 2: mmc_bankrom(8, 0xC000, value); break;
    case 3: mmc_bankrom(8, 0xE000, value); break;
    case 4: mmc_bankvrom(2, 0x0000, value); break;
    case 5: mmc_bankvrom(2, 0x0800, value); break;
    case 6: mmc_bankvrom(2, 0x1000, value); break;
    case 7: mmc_bankvrom(2, 0x1800, value); break;
    }
}

static void m246_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map246_intf = { .number = 246, .name = "Fong Shen Bang", .init = m246_init, .mem_write = {{ 0x6000, 0x6007, m246_write }} };

/* ---------------- Mapper 149: SA-0036 (16 Mahjang) ---------------- */
static void m149_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankvrom(8, 0x0000, (value >> 7) & 1);
}

static void m149_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}
mapintf_t map149_intf = { .number = 149, .name = "SA-0036 (149)", .init = m149_init, .mem_write = {{ 0x8000, 0xFFFF, m149_write }} };

/* ---------------- Mapper 43: Mr. Mary / SMB2J Pirate (FDS-like) ---------------- */
static struct { int32 irq_counter; uint8 irq_enabled; uint8 swap; } m43;

static void m43_write(uint32 address, uint8 value)
{
    switch (address & 0xF1FF)
    {
    case 0x4022:
        {
            static const uint8 bank_lut[8] = {4, 3, 4, 4, 4, 7, 5, 6};
            mmc_bankrom(8, 0xC000, bank_lut[value & 7]);
        }
        break;
    case 0x4120:
        m43.swap = value & 1;
        mmc_bankrom(8, 0x6000, m43.swap ? 0 : 2);
        break;
    case 0x4122:
    case 0x8122:
        m43.irq_enabled = value & 3;
        if (!m43.irq_enabled)
            m43.irq_counter = 0;
        break;
    }
}

static void m43_hblank(nes_t *nes)
{
    (void)nes;
    if (!m43.irq_enabled)
        return;
    m43.irq_counter += 114;
    if (m43.irq_counter >= 0x1000)
    {
        m43.irq_counter = 0;
        m43.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m43_init(rom_t *c)
{
    (void)c;
    memset(&m43, 0, sizeof(m43));
    mmc_bankrom(8, 0x6000, 2);
    mmc_bankrom(8, 0x8000, 1);
    mmc_bankrom(8, 0xA000, 0);
    mmc_bankrom(8, 0xC000, 4);
    mmc_bankrom(8, 0xE000, 9);
    mmc_bankvrom(8, 0x0000, 0);
}
mapintf_t map43_intf = {
    .number = 43, .name = "SMB2J Pirate (43)", .init = m43_init, .hblank = m43_hblank,
    .mem_write = {{ 0x4020, 0x4FFF, m43_write }, { 0x8000, 0xFFFF, m43_write }},
};

/* ---------------- Mapper 51: 11-in-1 Ball Games ---------------- */
static uint8 m51_bank, m51_mode;

static void m51_apply(void)
{
    if (m51_mode & 0x02)
    {
        mmc_bankrom(8, 0x6000, (m51_bank << 2) | 0x23);
        mmc_bankrom(32, 0x8000, m51_bank);
    }
    else
    {
        mmc_bankrom(8, 0x6000, (m51_bank << 2) | 0x2F);
        mmc_bankrom(16, 0x8000, (m51_bank << 1) | ((m51_mode >> 2) & 1));
        mmc_bankrom(16, 0xC000, (m51_bank << 1) | 0x07);
    }
    ppu_setmirroring((m51_mode == 0x03) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m51_write(uint32 address, uint8 value)
{
    if (address < 0x8000)
        m51_mode = ((value & 0x10) >> 3) | ((value & 0x02) >> 1);
    else
    {
        m51_bank = value & 0x0F;
        if (address & 0x4000)
            m51_mode = (m51_mode & 0x01) | ((value & 0x10) >> 3);
    }
    m51_apply();
}

static void m51_init(rom_t *c) { (void)c; m51_bank = 0; m51_mode = 1; m51_apply(); }
mapintf_t map51_intf = {
    .number = 51, .name = "11-in-1 Ball (51)", .init = m51_init,
    .mem_write = {{ 0x6000, 0xFFFF, m51_write }},
};

/* ---------------- Mapper 53: Supervision 16-in-1 ---------------- */
static uint8 m53_reg[2];

static void m53_apply(void)
{
    int outer = m53_reg[0] & 0x0F;
    if (m53_reg[0] & 0x10)
    {
        mmc_bankrom(8, 0x6000, ((outer << 4) | 0x0F) + 4);
        mmc_bankrom(16, 0x8000, ((outer << 3) | (m53_reg[1] & 7)) + 2);
        mmc_bankrom(16, 0xC000, ((outer << 3) | 7) + 2);
    }
    else
    {
        mmc_bankrom(8, 0x6000, 0);
        mmc_bankrom(32, 0x8000, 0);
    }
    ppu_setmirroring((m53_reg[0] & 0x20) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m53_write(uint32 address, uint8 value)
{
    if (address < 0x8000)
    {
        if (!(m53_reg[0] & 0x10))
            m53_reg[0] = value;
    }
    else
        m53_reg[1] = value;
    m53_apply();
}

static void m53_init(rom_t *c) { (void)c; m53_reg[0] = m53_reg[1] = 0; m53_apply(); }
mapintf_t map53_intf = {
    .number = 53, .name = "Supervision 16-in-1", .init = m53_init,
    .mem_write = {{ 0x6000, 0xFFFF, m53_write }},
};

/* ---------------- Mapper 56: KS202 (SMB3 Pirate) ---------------- */
static struct { int32 irq_counter, irq_latch; uint8 irq_enabled, reg_sel, prg[4]; } m56;

static void m56_write(uint32 address, uint8 value)
{
    switch (address & 0xF000)
    {
    case 0x8000: m56.irq_latch = (m56.irq_latch & 0xFFF0) | (value & 0x0F); break;
    case 0x9000: m56.irq_latch = (m56.irq_latch & 0xFF0F) | ((value & 0x0F) << 4); break;
    case 0xA000: m56.irq_latch = (m56.irq_latch & 0xF0FF) | ((value & 0x0F) << 8); break;
    case 0xB000: m56.irq_latch = (m56.irq_latch & 0x0FFF) | ((value & 0x0F) << 12); break;
    case 0xC000:
        m56.irq_enabled = (value & 2) ? 1 : 0;
        if (m56.irq_enabled)
            m56.irq_counter = m56.irq_latch;
        break;
    case 0xE000: m56.reg_sel = value & 7; break;
    case 0xF000:
        switch (m56.reg_sel)
        {
        case 1: m56.prg[0] = (m56.prg[0] & 0x10) | (value & 0x0F); mmc_bankrom(8, 0x8000, m56.prg[0]); break;
        case 2: m56.prg[1] = (m56.prg[1] & 0x10) | (value & 0x0F); mmc_bankrom(8, 0xA000, m56.prg[1]); break;
        case 3: m56.prg[2] = (m56.prg[2] & 0x10) | (value & 0x0F); mmc_bankrom(8, 0xC000, m56.prg[2]); break;
        case 4: m56.prg[3] = (m56.prg[3] & 0x10) | (value & 0x0F); mmc_bankrom(8, 0x6000, m56.prg[3]); break;
        }
        switch (address & 0x0C00)
        {
        case 0x0000:
            if ((address & 3) < 3)
            {
                int r = address & 3;
                m56.prg[r] = (m56.prg[r] & 0x0F) | (value & 0x10);
                mmc_bankrom(8, 0x8000 + (r << 13), m56.prg[r]);
            }
            break;
        case 0x0800:
            ppu_setmirroring((value & 1) ? PPU_MIRROR_VERT : PPU_MIRROR_HORI);
            break;
        case 0x0C00:
            mmc_bankvrom(1, (address & 7) << 10, value);
            break;
        }
        break;
    }
}

static void m56_hblank(nes_t *nes)
{
    (void)nes;
    if (!m56.irq_enabled)
        return;
    m56.irq_counter += 114;
    if (m56.irq_counter >= 0x10000)
    {
        m56.irq_counter = m56.irq_latch;
        nes6502_irq();
    }
}

static void m56_init(rom_t *c)
{
    (void)c;
    memset(&m56, 0, sizeof(m56));
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map56_intf = {
    .number = 56, .name = "KS202 (56)", .init = m56_init, .hblank = m56_hblank,
    .mem_write = {{ 0x8000, 0xFFFF, m56_write }},
};

/* ---------------- Mapper 96: Oeka Kids ---------------- */
static void m96_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(32, 0x8000, value & 3);
    mmc_bankchr(4, 0x0000, (value >> 2) & 1, CHR_RAM);
}

static void m96_init(rom_t *c)
{
    if (c->chr_ram_banks < 4)
    {
        uint8 *nr = realloc(c->chr_ram, 4 * ROM_CHR_BANK_SIZE);
        if (nr)
        {
            c->chr_ram = nr;
            memset(c->chr_ram, 0, 4 * ROM_CHR_BANK_SIZE);
            c->chr_ram_banks = 4;
        }
    }
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankchr(4, 0x0000, 0, CHR_RAM);
    mmc_bankchr(4, 0x1000, 3, CHR_RAM);
}
mapintf_t map96_intf = {
    .number = 96, .name = "Oeka Kids (96)", .init = m96_init,
    .mem_write = {{ 0x8000, 0xFFFF, m96_write }},
};

/* ---------------- Mapper 105: NES-EVENT (NWC 1990) ---------------- */
static struct {
    uint8 shift, count;
    uint8 regs[4];
    uint32 irq_counter;
    uint8 irq_enabled;
} m105;

static void m105_sync(void)
{
    switch (m105.regs[0] & 3)
    {
    case 0: ppu_setmirroring(PPU_MIRROR_SCR0); break;
    case 1: ppu_setmirroring(PPU_MIRROR_SCR1); break;
    case 2: ppu_setmirroring(PPU_MIRROR_VERT); break;
    case 3: ppu_setmirroring(PPU_MIRROR_HORI); break;
    }

    if (m105.regs[1] & 0x08)
    {
        int bank = (m105.regs[3] & 0x07) | 0x08;
        switch ((m105.regs[0] >> 2) & 3)
        {
        case 0:
        case 1:
            mmc_bankrom(32, 0x8000, bank >> 1);
            break;
        case 2:
            mmc_bankrom(16, 0x8000, 0x08);
            mmc_bankrom(16, 0xC000, bank);
            break;
        case 3:
            mmc_bankrom(16, 0x8000, bank);
            mmc_bankrom(16, 0xC000, 0x0F);
            break;
        }
    }
    else
    {
        mmc_bankrom(32, 0x8000, (m105.regs[1] >> 1) & 3);
    }

    if (m105.regs[1] & 0x10)
    {
        m105.irq_enabled = 0;
        m105.irq_counter = 0;
    }
    else
    {
        m105.irq_enabled = 1;
    }
}

static void m105_write(uint32 address, uint8 value)
{
    if (value & 0x80)
    {
        m105.shift = m105.count = 0;
        m105.regs[0] |= 0x0C;
        m105_sync();
        return;
    }
    m105.shift |= (value & 1) << m105.count;
    if (++m105.count == 5)
    {
        m105.regs[(address >> 13) & 3] = m105.shift & 0x1F;
        m105.shift = m105.count = 0;
        m105_sync();
    }
}

static void m105_hblank(nes_t *nes)
{
    (void)nes;
    if (!m105.irq_enabled)
        return;
    m105.irq_counter += 114;
    // DIP default ~6m15s; clamp safely to 30-bit timer compare
    if (m105.irq_counter >= 0x28000000U)
    {
        m105.irq_counter = 0;
        m105.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m105_init(rom_t *c)
{
    (void)c;
    memset(&m105, 0, sizeof(m105));
    m105.regs[0] = 0x0C;
    m105.regs[1] = 0x10;
    m105_sync();
}
mapintf_t map105_intf = {
    .number = 105, .name = "NES-EVENT (105)", .init = m105_init, .hblank = m105_hblank,
    .mem_write = {{ 0x8000, 0xFFFF, m105_write }},
};

/* ---------------- Mapper 117: Future Media (San Guo Zhi 4) ---------------- */
static struct { uint8 irq_counter, irq_latch, irq_enabled; } m117;

static void m117_write(uint32 address, uint8 value)
{
    switch (address & 0xF00F)
    {
    case 0x8000: mmc_bankrom(8, 0x8000, value); break;
    case 0x8001: mmc_bankrom(8, 0xA000, value); break;
    case 0x8002: mmc_bankrom(8, 0xC000, value); break;
    case 0x8003: mmc_bankrom(8, 0xE000, value); break;
    case 0xA000: case 0xA001: case 0xA002: case 0xA003:
    case 0xA004: case 0xA005: case 0xA006: case 0xA007:
        mmc_bankvrom(1, (address & 7) << 10, value);
        break;
    case 0xC001: m117.irq_latch = value; break;
    case 0xC002: m117.irq_enabled = 0; break;
    case 0xC003: m117.irq_counter = m117.irq_latch; m117.irq_enabled = 1; break;
    case 0xD000: ppu_setmirroring((value & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT); break;
    case 0xE000: m117.irq_enabled = value & 1; break;
    }
}

static void m117_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled() || !m117.irq_enabled)
        return;
    if (m117.irq_counter == 0)
    {
        m117.irq_enabled = 0;
        nes6502_irq();
    }
    else
        m117.irq_counter--;
}

static void m117_init(rom_t *c)
{
    (void)c;
    memset(&m117, 0, sizeof(m117));
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map117_intf = {
    .number = 117, .name = "Future Media (117)", .init = m117_init, .hblank = m117_hblank,
    .mem_write = {{ 0x8000, 0xFFFF, m117_write }},
};

/* ---------------- Mapper 120: Tobidase Daisakusen Pirate ---------------- */
static void m120_write(uint32 address, uint8 value)
{
    if ((address & 0x41FF) == 0x41FF)
        mmc_bankrom(8, 0x6000, value & 7);
}

static void m120_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(8, 0x6000, 0);
    mmc_bankrom(32, 0x8000, 2);
    mmc_bankvrom(8, 0x0000, 0);
}
mapintf_t map120_intf = {
    .number = 120, .name = "Tobidase (120)", .init = m120_init,
    .mem_write = {{ 0x4100, 0x4FFF, m120_write }},
};

/* ---------------- Mapper 188: Bandai Karaoke Studio ---------------- */
static uint8 m188_read(uint32 address)
{
    (void)address;
    return 0x03; // mic buttons idle
}

static void m188_write(uint32 address, uint8 value)
{
    (void)address;
    mmc_bankrom(16, 0x8000, (value ^ 0x10) & 0x1F);
}

static void m188_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(16, 0x8000, 0);
    mmc_bankrom(16, 0xC000, 7);
    mmc_bankchr(8, 0x0000, 0, CHR_ANY);
}
mapintf_t map188_intf = {
    .number = 188, .name = "Karaoke Studio", .init = m188_init,
    .mem_read = {{ 0x6000, 0x7FFF, m188_read }},
    .mem_write = {{ 0x8000, 0xFFFF, m188_write }},
};

/* ---------------- Mapper 222: Dragon Ninja Pirate ---------------- */
static struct { uint8 chr[8], irq_counter, irq_enabled; } m222;

static void m222_write(uint32 address, uint8 value)
{
    switch (address & 0xF003)
    {
    case 0x8000: mmc_bankrom(8, 0x8000, value); break;
    case 0x9000: ppu_setmirroring((value & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT); break;
    case 0xA000: mmc_bankrom(8, 0xA000, value); break;
    case 0xB000: mmc_bankvrom(1, 0x0000, value); break;
    case 0xB002: mmc_bankvrom(1, 0x0400, value); break;
    case 0xC000: mmc_bankvrom(1, 0x0800, value); break;
    case 0xC002: mmc_bankvrom(1, 0x0C00, value); break;
    case 0xD000: mmc_bankvrom(1, 0x1000, value); break;
    case 0xD002: mmc_bankvrom(1, 0x1400, value); break;
    case 0xE000: mmc_bankvrom(1, 0x1800, value); break;
    case 0xE002: mmc_bankvrom(1, 0x1C00, value); break;
    case 0xF000:
        m222.irq_counter = value;
        m222.irq_enabled = (value != 0);
        break;
    }
}

static void m222_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled() || !m222.irq_enabled)
        return;
    if (++m222.irq_counter == 0)
    {
        m222.irq_enabled = 0;
        nes6502_irq();
    }
}

static void m222_init(rom_t *c)
{
    (void)c;
    memset(&m222, 0, sizeof(m222));
    mmc_bankrom(8, 0x8000, 0);
    mmc_bankrom(8, 0xA000, 1);
    mmc_bankrom(8, 0xC000, -2);
    mmc_bankrom(8, 0xE000, -1);
}
mapintf_t map222_intf = {
    .number = 222, .name = "Dragon Ninja (222)", .init = m222_init, .hblank = m222_hblank,
    .mem_write = {{ 0x8000, 0xFFFF, m222_write }},
};

/* ---------------- Mapper 244: C&E Decathlon ---------------- */
static const uint8 m244_prg_lut[4][4] = {
    {0, 1, 2, 3}, {3, 2, 1, 0}, {0, 2, 1, 3}, {3, 1, 2, 0},
};
static const uint8 m244_chr_lut[8][8] = {
    {0, 1, 2, 3, 4, 5, 6, 7}, {0, 2, 1, 3, 4, 6, 5, 7},
    {0, 1, 4, 5, 2, 3, 6, 7}, {0, 4, 1, 5, 2, 6, 3, 7},
    {0, 4, 2, 6, 1, 5, 3, 7}, {0, 2, 4, 6, 1, 3, 5, 7},
    {7, 6, 5, 4, 3, 2, 1, 0}, {7, 6, 5, 4, 3, 2, 1, 0},
};

static void m244_write(uint32 address, uint8 value)
{
    (void)address;
    if (value & 0x08)
        mmc_bankvrom(8, 0x0000, m244_chr_lut[(value >> 4) & 7][value & 7]);
    else
        mmc_bankrom(32, 0x8000, m244_prg_lut[(value >> 4) & 3][value & 3]);
}

static void m244_init(rom_t *c)
{
    (void)c;
    mmc_bankrom(32, 0x8000, 0);
    mmc_bankvrom(8, 0x0000, 0);
}
mapintf_t map244_intf = {
    .number = 244, .name = "C&E (244)", .init = m244_init,
    .mem_write = {{ 0x8000, 0xFFFF, m244_write }},
};

/* ---------------- Mapper 251: Super 8-in-1 Fighting (MMC3 Multicart) ---------------- */
static struct {
    uint8 reg8000, prg[2], chr[6], outer[4], outer_idx;
    uint8 irq_counter, irq_latch, irq_enabled, irq_reload;
} m251;

static void m251_sync(void)
{
    int pbase = (m251.outer[1] | ((m251.outer[2] & 0x0F) << 4)) & 0xFF;
    int pmask = 0x3F ^ ((m251.outer[3] & 0x3F));
    int cbase = (m251.outer[0] | ((m251.outer[2] & 0xF0) << 4));
    int cmask = 0xFF >> ((m251.outer[2] >> 4) & 0x0F);
    int pmode = (m251.reg8000 & 0x40) ? 1 : 0;
    int caddr = (m251.reg8000 & 0x80) ? 0x1000 : 0x0000;

    mmc_bankrom(8, pmode ? 0xC000 : 0x8000, pbase | (m251.prg[0] & pmask));
    mmc_bankrom(8, 0xA000, pbase | (m251.prg[1] & pmask));
    mmc_bankrom(8, pmode ? 0x8000 : 0xC000, pbase | ((-2) & pmask));
    mmc_bankrom(8, 0xE000, pbase | ((-1) & pmask));

    int c0 = cbase | ((m251.chr[0] & 0xFE) & cmask);
    int c1 = cbase | ((m251.chr[1] & 0xFE) & cmask);
    mmc_bankvrom(1, caddr ^ 0x0000, c0);
    mmc_bankvrom(1, caddr ^ 0x0400, c0 + 1);
    mmc_bankvrom(1, caddr ^ 0x0800, c1);
    mmc_bankvrom(1, caddr ^ 0x0C00, c1 + 1);
    for (int i = 2; i < 6; ++i)
        mmc_bankvrom(1, caddr ^ (0x1000 + ((i - 2) << 10)), cbase | (m251.chr[i] & cmask));
}

static void m251_write(uint32 address, uint8 value)
{
    if (address < 0x8000)
    {
        if (m251.outer[3] & 0x80)
            return;
        m251.outer[m251.outer_idx] = value;
        m251.outer_idx = (m251.outer_idx + 1) & 3;
        m251_sync();
        return;
    }
    switch (address & 0xE001)
    {
    case 0x8000: m251.reg8000 = value; m251_sync(); break;
    case 0x8001:
        {
            int r = m251.reg8000 & 7;
            if (r < 6) m251.chr[r] = value;
            else m251.prg[r - 6] = value;
            m251_sync();
        }
        break;
    case 0xA000: ppu_setmirroring((value & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT); break;
    case 0xA001: m251.outer_idx = 0; break;
    case 0xC000: m251.irq_latch = value; break;
    case 0xC001: m251.irq_reload = 1; break;
    case 0xE000: m251.irq_enabled = 0; break;
    case 0xE001: m251.irq_enabled = 1; break;
    }
}

static void m251_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled())
        return;
    if (m251.irq_counter == 0 || m251.irq_reload)
    {
        m251.irq_counter = m251.irq_latch;
        m251.irq_reload = 0;
    }
    else
        m251.irq_counter--;
    if (m251.irq_counter == 0 && m251.irq_enabled)
        nes6502_irq();
}

static void m251_init(rom_t *c)
{
    (void)c;
    memset(&m251, 0, sizeof(m251));
    m251.prg[0] = 0;
    m251.prg[1] = 1;
    m251.outer[3] = 0x00;
    m251_sync();
}
mapintf_t map251_intf = {
    .number = 251, .name = "Shen Zhen (251)", .init = m251_init, .hblank = m251_hblank,
    .mem_write = {{ 0x6000, 0xFFFF, m251_write }},
};

/* ---------------- Mapper 235: Golden Game 150-in-1 / 260-in-1 ---------------- */
static uint16 m235_prg_banks = 0;

static void m235_write(uint32 address, uint8 value)
{
    (void)value;
    int slot = (address >> 8) & 3;
    int chip;
    // Note: Nofrendo ROM_PRG_BANK_SIZE is 8 KB (128 banks = 1 MB, 256 banks = 2 MB)
    if (m235_prg_banks <= 128)
        chip = 0;
    else if (m235_prg_banks <= 256)
        chip = (slot == 2) ? 1 : 0;
    else
        chip = slot;

    int bank32 = (chip << 5) | (address & 0x1F);
    if (address & 0x0800)
    {
        int b16 = (bank32 << 1) | ((address >> 12) & 1);
        mmc_bankrom(16, 0x8000, b16);
        mmc_bankrom(16, 0xC000, b16);
    }
    else
    {
        mmc_bankrom(32, 0x8000, bank32);
    }

    if (address & 0x0400)
        ppu_setmirroring(PPU_MIRROR_SCR0);
    else
        ppu_setmirroring((address & 0x2000) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
}

static void m235_init(rom_t *cart)
{
    m235_prg_banks = (uint16)cart->prg_rom_banks;
    m235_write(0x8000, 0);
}
mapintf_t map235_intf = {
    .number = 235, .name = "Golden Game (235)", .init = m235_init,
    .mem_write = {{ 0x8000, 0xFFFF, m235_write }},
};
