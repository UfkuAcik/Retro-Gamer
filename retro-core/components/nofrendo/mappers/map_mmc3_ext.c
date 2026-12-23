/*
** map_mmc3_ext.c: Extended MMC3-based mappers
** Mappers: 44, 45, 47, 49, 52, 114, 182, 187, 189, 245, 254
*/

#include "nes/nes.h"

static struct
{
    uint8 reg8000;
    uint8 prg_regs[2];
    uint8 chr_regs[6];
    uint8 irq_counter;
    uint8 irq_latch;
    uint8 irq_enabled;
    uint8 irq_reload;
    uint8 outer[4];
    uint8 outer_idx;
    uint8 nrom_reg;
    uint8 variant;
    uint8 fourscreen;
} m3;

static void m3_sync_prg(void)
{
    int pmode = (m3.reg8000 & 0x40) ? 1 : 0;
    int pbase = 0;
    int pmask = 0xFF;

    switch (m3.variant)
    {
    case 44:
    {
        int blk = m3.outer[0] & 7;
        if (blk == 7) blk = 6;
        pbase = blk << 4;
        pmask = (blk == 6) ? 0x1F : 0x0F;
        break;
    }
    case 45:
        pbase = m3.outer[1];
        pmask = 0x3F ^ (m3.outer[3] & 0x3F);
        break;
    case 47:
        pbase = (m3.outer[0] & 1) << 4;
        pmask = 0x0F;
        break;
    case 49:
        if ((m3.outer[0] & 1) == 0)
        {
            mmc_bankrom(32, 0x8000, ((m3.outer[0] >> 4) & 3) | ((m3.outer[0] >> 6) & 3));
            return;
        }
        pbase = ((m3.outer[0] >> 6) & 3) << 4;
        pmask = 0x0F;
        break;
    case 52:
        pbase = ((m3.outer[0] & 0x07) << 4);
        pmask = (m3.outer[0] & 0x08) ? 0x0F : 0x1F;
        if (pmask == 0x1F) pbase &= ~0x10;
        break;
    case 114:
        if (m3.nrom_reg & 0x80)
        {
            int b = m3.nrom_reg & 0x1F;
            mmc_bankrom(16, 0x8000, b);
            mmc_bankrom(16, 0xC000, b);
            return;
        }
        break;
    case 187:
        if (m3.nrom_reg & 0x80)
        {
            int b = m3.nrom_reg & 0x1F;
            if (m3.nrom_reg & 0x20)
                mmc_bankrom(32, 0x8000, b >> 1);
            else
            {
                mmc_bankrom(16, 0x8000, b);
                mmc_bankrom(16, 0xC000, b);
            }
            return;
        }
        break;
    case 189:
        mmc_bankrom(32, 0x8000, m3.outer[0] & 0x0F);
        return;
    case 199:
        pbase = 0;
        pmask = 0x3F;
        break;
    case 224:
        pbase = ((m3.outer[0] >> 2) & 1) << 6;
        pmask = 0x3F;
        break;
    case 245:
        pbase = (m3.chr_regs[0] & 2) ? 0x20 : 0x00;
        pmask = 0x3F;
        break;
    default:
        break;
    }

    int r6 = pbase | (m3.prg_regs[0] & pmask);
    int r7 = pbase | (m3.prg_regs[1] & pmask);
    int rm2 = pbase | ((-2) & pmask);
    int rm1 = pbase | ((-1) & pmask);

    mmc_bankrom(8, pmode ? 0xC000 : 0x8000, r6);
    mmc_bankrom(8, 0xA000, r7);
    mmc_bankrom(8, pmode ? 0x8000 : 0xC000, rm2);
    mmc_bankrom(8, 0xE000, rm1);
}

static void m3_sync_chr(void)
{
    if (m3.variant == 245)
        return;

    int cbase_addr = (m3.reg8000 & 0x80) ? 0x1000 : 0x0000;
    int cbase = 0;
    int cmask = 0xFF;

    switch (m3.variant)
    {
    case 44:
    {
        int blk = m3.outer[0] & 7;
        if (blk == 7) blk = 6;
        cbase = blk << 7;
        cmask = (blk == 6) ? 0xFF : 0x7F;
        break;
    }
    case 45:
        cbase = m3.outer[0] | ((m3.outer[2] & 0xF0) << 4);
        cmask = (0xFF >> (~m3.outer[2] & 0x0F));
        break;
    case 47:
        cbase = (m3.outer[0] & 1) << 7;
        cmask = 0x7F;
        break;
    case 49:
        cbase = ((m3.outer[0] >> 6) & 3) << 7;
        cmask = 0x7F;
        break;
    case 52:
        cbase = (((m3.outer[0] >> 4) & 3) | ((m3.outer[0] & 0x04) ? 4 : 0)) << 7;
        cmask = (m3.outer[0] & 0x40) ? 0x7F : 0xFF;
        if (cmask == 0xFF) cbase &= ~0x80;
        break;
    default:
        break;
    }

    int c0 = cbase | ((m3.chr_regs[0] & 0xFE) & cmask);
    int c1 = cbase | ((m3.chr_regs[1] & 0xFE) & cmask);
    if (m3.variant == 199)
    {
        int r2 = m3.chr_regs[2];
        int r3 = m3.chr_regs[3];
        int r4 = m3.chr_regs[4];
        int r5 = m3.chr_regs[5];
        mmc_bankchr(1, cbase_addr ^ 0x0000, c0,     (c0 < 8)     ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x0400, c0 + 1, (c0 + 1 < 8) ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x0800, c1,     (c1 < 8)     ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x0C00, c1 + 1, (c1 + 1 < 8) ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x1000, r2,     (r2 < 8)     ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x1400, r3,     (r3 < 8)     ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x1800, r4,     (r4 < 8)     ? CHR_RAM : CHR_ANY);
        mmc_bankchr(1, cbase_addr ^ 0x1C00, r5,     (r5 < 8)     ? CHR_RAM : CHR_ANY);
        return;
    }
    mmc_bankchr(1, cbase_addr ^ 0x0000, c0, CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x0400, c0 + 1, CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x0800, c1, CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x0C00, c1 + 1, CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x1000, cbase | (m3.chr_regs[2] & cmask), CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x1400, cbase | (m3.chr_regs[3] & cmask), CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x1800, cbase | (m3.chr_regs[4] & cmask), CHR_ANY);
    mmc_bankchr(1, cbase_addr ^ 0x1C00, cbase | (m3.chr_regs[5] & cmask), CHR_ANY);
}

static void m3_core_write(uint32 reg_addr, uint8 value)
{
    switch (reg_addr & 0xE001)
    {
    case 0x8000:
        m3.reg8000 = value;
        m3_sync_prg();
        m3_sync_chr();
        break;
    case 0x8001:
    {
        int sel = m3.reg8000 & 7;
        if (sel < 6)
        {
            m3.chr_regs[sel] = value;
            if (m3.variant == 245 && sel == 0)
                m3_sync_prg();
            else
                m3_sync_chr();
        }
        else
        {
            m3.prg_regs[sel - 6] = value & 0x3F;
            m3_sync_prg();
        }
        break;
    }
    case 0xA000:
        if (m3.fourscreen)
            ppu_setmirroring(PPU_MIRROR_FOUR);
        else if (m3.variant == 199)
        {
            switch (value & 3)
            {
            case 0: ppu_setmirroring(PPU_MIRROR_VERT); break;
            case 1: ppu_setmirroring(PPU_MIRROR_HORI); break;
            case 2: ppu_setmirroring(PPU_MIRROR_SCR0); break;
            case 3: ppu_setmirroring(PPU_MIRROR_SCR1); break;
            }
        }
        else
            ppu_setmirroring((value & 1) ? PPU_MIRROR_HORI : PPU_MIRROR_VERT);
        break;
    case 0xA001:
        if (m3.variant == 44)
        {
            m3.outer[0] = value & 7;
            m3_sync_prg();
            m3_sync_chr();
        }
        break;
    case 0xC000: m3.irq_latch = value; break;
    case 0xC001: m3.irq_counter = 0; m3.irq_reload = 1; break;
    case 0xE000: m3.irq_enabled = 0; break;
    case 0xE001: m3.irq_enabled = 1; break;
    }
}

static void m3_std_write(uint32 address, uint8 value)
{
    m3_core_write(address, value);
}

static void m45_outer_write(uint32 address, uint8 value)
{
    (void)address;
    if (m3.outer[3] & 0x40)
        return;
    m3.outer[m3.outer_idx & 3] = value;
    m3.outer_idx = (m3.outer_idx + 1) & 3;
    m3_sync_prg();
    m3_sync_chr();
}

static void m47_outer_write(uint32 address, uint8 value)
{
    (void)address;
    m3.outer[0] = value & 1;
    m3_sync_prg();
    m3_sync_chr();
}

static void m49_outer_write(uint32 address, uint8 value)
{
    (void)address;
    m3.outer[0] = value;
    m3_sync_prg();
    m3_sync_chr();
}

static void m52_outer_write(uint32 address, uint8 value)
{
    (void)address;
    if (m3.outer[1])
        return;
    m3.outer[0] = value;
    if (value & 0x80)
        m3.outer[1] = 1;
    m3_sync_prg();
    m3_sync_chr();
}

static void m114_low_write(uint32 address, uint8 value)
{
    (void)address;
    m3.nrom_reg = value;
    m3_sync_prg();
}

static void m114_hi_write(uint32 address, uint8 value)
{
    static const uint8 reg_map[8] = { 0, 3, 1, 5, 6, 7, 2, 4 };
    switch (address & 0xE001)
    {
    case 0x8000:
    case 0x8001:
        m3_core_write(0xA000, value);
        break;
    case 0xA000:
    case 0xA001:
        m3_core_write(0x8000, (value & 0xC0) | reg_map[value & 7]);
        break;
    case 0xC000:
    case 0xC001:
        m3_core_write(0x8001, value);
        break;
    case 0xE000:
        m3_core_write(0xC000, value);
        m3_core_write(0xC001, value);
        break;
    case 0xE001:
        m3_core_write(value ? 0xE001 : 0xE000, value);
        break;
    }
}

static void m182_write(uint32 address, uint8 value)
{
    static const uint8 map182[8] = { 0, 3, 1, 5, 6, 7, 2, 4 };
    switch (address & 0xE001)
    {
    case 0x8001: m3_core_write(0xA000, value); break;
    case 0xA000: m3_core_write(0x8000, (value & 0xC0) | map182[value & 7]); break;
    case 0xC000: m3_core_write(0x8001, value); break;
    case 0xE000: m3_core_write(0xC000, value); break;
    case 0xE001: m3_core_write(0xC001, value); break;
    case 0xE003: m3_core_write(0xE001, value); break;
    }
}

static uint8 m187_read5000(uint32 address)
{
    (void)address;
    return 0x83;
}

static void m187_low_write(uint32 address, uint8 value)
{
    if ((address & 0xF000) == 0x5000 && (address & 1) == 0)
    {
        m3.nrom_reg = value;
        m3_sync_prg();
    }
}

static void m189_low_write(uint32 address, uint8 value)
{
    (void)address;
    m3.outer[0] = ((value & 0xF0) >> 4) | (value & 0x0F);
    m3_sync_prg();
}

static void m224_low_write(uint32 address, uint8 value)
{
    if ((address & 0xF003) == 0x5000)
    {
        m3.outer[0] = value;
        m3_sync_prg();
    }
}

static void m3_hblank(nes_t *nes)
{
    if (nes->scanline > 240 || !ppu_enabled())
        return;
    if (m3.irq_counter == 0 || m3.irq_reload)
    {
        m3.irq_counter = m3.irq_latch;
        m3.irq_reload = 0;
    }
    else
        m3.irq_counter--;

    if (m3.irq_enabled && m3.irq_counter == 0)
        nes6502_irq();
}

static void m3_getstate(uint8 *s) { memcpy(s, &m3, sizeof(m3)); }
static void m3_setstate(uint8 *s) { memcpy(&m3, s, sizeof(m3)); m3_sync_prg(); m3_sync_chr(); }

static void m3_init(rom_t *cart, uint8 variant)
{
    memset(&m3, 0, sizeof(m3));
    m3.variant = variant;
    m3.fourscreen = cart->fourscreen;
    m3.prg_regs[0] = 0;
    m3.prg_regs[1] = 1;
    m3.chr_regs[0] = 0;
    m3.chr_regs[1] = 2;
    m3.chr_regs[2] = 4;
    m3.chr_regs[3] = 5;
    m3.chr_regs[4] = 6;
    m3.chr_regs[5] = 7;
    m3_sync_prg();
    m3_sync_chr();
}

static void m44_init(rom_t *c)  { m3_init(c, 44); }
static void m45_init(rom_t *c)  { m3_init(c, 45); }
static void m47_init(rom_t *c)  { m3_init(c, 47); }
static void m49_init(rom_t *c)  { m3_init(c, 49); }
static void m52_init(rom_t *c)  { m3_init(c, 52); }
static void m114_init(rom_t *c) { m3_init(c, 114); }
static void m182_init(rom_t *c) { m3_init(c, 182); }
static void m187_init(rom_t *c) { m3_init(c, 187); }
static void m189_init(rom_t *c) { m3_init(c, 189); }
static void m199_init(rom_t *c) { m3_init(c, 199); }
static void m224_init(rom_t *c) { m3_init(c, 224); }
static void m245_init(rom_t *c) { m3_init(c, 245); mmc_bankchr(8, 0x0000, 0, CHR_RAM); }
static void m254_init(rom_t *c) { m3_init(c, 254); }

mapintf_t map44_intf  = { .number = 44,  .name = "Super Big 7-in-1", .init = m44_init,  .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map45_intf  = { .number = 45,  .name = "GA23C Multicart",  .init = m45_init,  .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x6000, 0x7FFF, m45_outer_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map47_intf  = { .number = 47,  .name = "MMC3 (47)",        .init = m47_init,  .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x6000, 0x7FFF, m47_outer_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map49_intf  = { .number = 49,  .name = "Super HIK 4-in-1", .init = m49_init,  .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x6000, 0x7FFF, m49_outer_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map52_intf  = { .number = 52,  .name = "Mario 7-in-1",     .init = m52_init,  .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x6000, 0x7FFF, m52_outer_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map114_intf = { .number = 114, .name = "The Lion King",    .init = m114_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x6000, 0x7FFF, m114_low_write },  { 0x8000, 0xFFFF, m114_hi_write }} };
mapintf_t map182_intf = { .number = 182, .name = "MMC3 (182)",       .init = m182_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x8000, 0xFFFF, m182_write }} };
mapintf_t map187_intf = { .number = 187, .name = "Kashing (187)",    .init = m187_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_read = {{ 0x5000, 0x5FFF, m187_read5000 }}, .mem_write = {{ 0x5000, 0x5FFF, m187_low_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map189_intf = { .number = 189, .name = "TXC (189)",        .init = m189_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x4120, 0x7FFF, m189_low_write },  { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map199_intf = { .number = 199, .name = "Waixing (199)",    .init = m199_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map224_intf = { .number = 224, .name = "Jncota KT-008",    .init = m224_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x5000, 0x5FFF, m224_low_write }, { 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map245_intf = { .number = 245, .name = "Waixing (245)",    .init = m245_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x8000, 0xFFFF, m3_std_write }} };
mapintf_t map254_intf = { .number = 254, .name = "MMC3 (254)",       .init = m254_init, .hblank = m3_hblank, .get_state = m3_getstate, .set_state = m3_setstate, .mem_write = {{ 0x8000, 0xFFFF, m3_std_write }} };
