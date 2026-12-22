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
