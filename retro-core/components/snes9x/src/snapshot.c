/* This file is part of Snes9x. See LICENSE file. */

#include "snes9x.h"
#include "memmap.h"
#include "ppu.h"
#include "cpuexec.h"
#include "apu.h"
#include "dma.h"
#include "display.h"
#include "srtc.h"
#include "soundux.h"

static const char header[16] = "SNES9X_000000002";


bool S9xSaveState(const char *filename)
{
   int chunks = 0;
   FILE *fp = NULL;

   if (!(fp = fopen(filename, "wb")))
      return false;

   S9xPackStatus();
   S9xAPUPackStatus();
   if (CPU.PCBase && CPU.PC >= CPU.PCBase)
      ICPU.Registers.PC = (uint16_t)(CPU.PC - CPU.PCBase);

   chunks += fwrite(&header, sizeof(header), 1, fp);
   chunks += fwrite(&CPU, sizeof(CPU), 1, fp);
   chunks += fwrite(&ICPU, sizeof(ICPU), 1, fp);
   chunks += fwrite(&PPU, sizeof(PPU), 1, fp);
   chunks += fwrite(&DMA, sizeof(DMA), 1, fp);
   chunks += fwrite(Memory.VRAM, VRAM_SIZE, 1, fp);
   chunks += fwrite(Memory.RAM, RAM_SIZE, 1, fp);
   chunks += fwrite(Memory.SRAM, SRAM_SIZE, 1, fp);
   chunks += fwrite(Memory.FillRAM, FILLRAM_SIZE, 1, fp);
   chunks += fwrite(&APU, sizeof(APU), 1, fp);
   chunks += fwrite(&IAPU, sizeof(IAPU), 1, fp);
   chunks += fwrite(IAPU.RAM, 0x10000, 1, fp);
   chunks += fwrite(&SoundData, sizeof(SoundData), 1, fp);

   printf("Saved chunks = %d\n", chunks);

   fclose(fp);

   return chunks == 13;
}

bool S9xLoadState(const char *filename)
{
   uint8_t buffer[512];
   int chunks = 0;
   FILE *fp = NULL;

   if (!(fp = fopen(filename, "rb")))
      return false;

   if (!fread(buffer, 16, 1, fp) || memcmp(header, buffer, sizeof(header)) != 0)
   {
      printf("Wrong header found\n");
      goto fail;
   }

   // At this point we can't go back and a failure will corrupt the state anyway
   S9xReset();

   uint8_t *IAPU_RAM = IAPU.RAM;

   chunks += fread(&CPU, sizeof(CPU), 1, fp);
   chunks += fread(&ICPU, sizeof(ICPU), 1, fp);
   chunks += fread(&PPU, sizeof(PPU), 1, fp);
   chunks += fread(&DMA, sizeof(DMA), 1, fp);
   chunks += fread(Memory.VRAM, VRAM_SIZE, 1, fp);
   chunks += fread(Memory.RAM, RAM_SIZE, 1, fp);
   chunks += fread(Memory.SRAM, SRAM_SIZE, 1, fp);
   chunks += fread(Memory.FillRAM, FILLRAM_SIZE, 1, fp);
   chunks += fread(&APU, sizeof(APU), 1, fp);
   chunks += fread(&IAPU, sizeof(IAPU), 1, fp);
   chunks += fread(IAPU_RAM, 0x10000, 1, fp);
   chunks += fread(&SoundData, sizeof(SoundData), 1, fp);

   printf("Loaded chunks = %d\n", chunks);
   if (chunks != 12)
   {
      S9xReset();
      goto fail;
   }

   // Fixing up registers and pointers safely (never turn NULL into a garbage pointer across builds):
   uint8_t *old_ram = IAPU.RAM;
   uintptr_t pc_off = (old_ram && IAPU.PC >= old_ram && IAPU.PC < old_ram + 0x10000)
                          ? (uintptr_t)(IAPU.PC - old_ram)
                          : (uintptr_t)IAPU.Registers.PC;
   uintptr_t dp_off = (old_ram && IAPU.DirectPage >= old_ram && IAPU.DirectPage < old_ram + 0x10000)
                          ? (uintptr_t)(IAPU.DirectPage - old_ram)
                          : ((IAPU.Registers.P & DirectPageFlag) ? 0x100u : 0u);
   IAPU.PC = IAPU_RAM + (pc_off & 0xFFFF);
   IAPU.DirectPage = IAPU_RAM + (dp_off & 0xFF00);
   IAPU.WaitAddress1 = (old_ram && IAPU.WaitAddress1 && IAPU.WaitAddress1 >= old_ram && IAPU.WaitAddress1 < old_ram + 0x10000)
                           ? (IAPU_RAM + (IAPU.WaitAddress1 - old_ram)) : NULL;
   IAPU.WaitAddress2 = (old_ram && IAPU.WaitAddress2 && IAPU.WaitAddress2 >= old_ram && IAPU.WaitAddress2 < old_ram + 0x10000)
                           ? (IAPU_RAM + (IAPU.WaitAddress2 - old_ram)) : NULL;
   IAPU.RAM = IAPU_RAM;

   FixROMSpeed();
   IPPU.ColorsChanged = true;
   IPPU.OBJChanged = true;
   if (IPPU.TileCached[TILE_2BIT])
      memset(IPPU.TileCached[TILE_2BIT], 0, MAX_2BIT_TILES + MAX_4BIT_TILES + MAX_8BIT_TILES);
   CPU.InDMA = false;
   CPU.WaitAddress = NULL;
   CPU.PCAtOpcodeStart = NULL;
   S9xFixColourBrightness();
   S9xAPUUnpackStatus();
   S9xFixSoundAfterSnapshotLoad();
   ICPU.ShiftedPB = ICPU.Registers.PB << 16;
   ICPU.ShiftedDB = ICPU.Registers.DB << 16;
   S9xSetPCBase(ICPU.ShiftedPB + ICPU.Registers.PC);
   CPU.PCAtOpcodeStart = CPU.PC;
   S9xUnpackStatus();
   S9xFixCycles();
   S9xReschedule();

   fclose(fp);
   return true;

fail:
   fclose(fp);
   return false;
}
