#ifndef IVALICE_DEV_MODS_H
#define IVALICE_DEV_MODS_H
/* Mod loader, runtime part (docs/DESIGN_MOD_LOADER_01.md,
 * docs/DECISIONS_MOD_LOADER_01.md). Original code.
 *
 * tools/ivalice_mods.py (the planner) turns a mods folder into a plan file of
 * byte patches over the original cartridge image, including the rewritten
 * FAT and pc.idx entries for files that moved. This module loads that plan,
 * checks that it was made for this cartridge and that it touches no code,
 * header or name table, and wraps the cartridge source so that every read
 * returns the patched bytes. All card readers (guest polling loop, DMA and
 * the native page copy) go through that source.
 *
 * Plan file (little-endian):
 *   "IVMODPL1", u32 version (1), u32 patch_count,
 *   u64 base_size, u64 virtual_size, u64 header_fnv, u64 fat_fnv, u64 modset_id,
 *   patch_count x { u64 offset, u32 length, u32 kind },
 *   the patch bytes in table order,
 *   u64 FNV-1a 64 of everything before it.
 * header_fnv / fat_fnv are FNV-1a 64 of the original image's first 0x200
 * bytes and of its FAT, read through the source being wrapped. */
#include "dev_card.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DEV_MODS_PLAN_NAME "ivalice-mods.plan"
typedef struct DevMods DevMods;
/* Load and check a plan against `base`. On failure returns NULL and writes a
 * reason into err (if given). */
DevMods* dev_mods_load_memory(const uint8_t* plan,size_t size,DevCardSource base,char* err,size_t err_size);
DevMods* dev_mods_load_file(const char* path,DevCardSource base,char* err,size_t err_size);
/* The wrapped source (read/context/size/capacity). Valid while `mods` lives. */
DevCardSource dev_mods_source(DevMods* mods);
unsigned dev_mods_patch_count(const DevMods* mods);
uint64_t dev_mods_modset_id(const DevMods* mods);
uint64_t dev_mods_plan_hash(const DevMods* mods);
int dev_mods_read(void* context,uint64_t offset,uint8_t* output,size_t size);
void dev_mods_free(DevMods* mods);
uint64_t dev_mods_fnv64(uint64_t hash,const uint8_t* data,size_t size);
#define DEV_MODS_FNV_SEED 0xcbf29ce484222325ull
#ifdef __cplusplus
}
#endif
#endif
