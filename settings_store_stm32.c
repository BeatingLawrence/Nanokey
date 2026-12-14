#include "settings_store_stm32.h"

#include <string.h>

#include "settings_store.h"
#include "stm32l4xx_hal.h"
#define SETTINGS_BASE 0x08030000U
_Static_assert(FLASH_PAGE_SIZE == 2048U, "Settings journal requires 2 KiB flash pages");
static bool read_bytes(void *user, uint32_t offset, uint8_t *out, size_t size)
{
    (void)user;
    if (offset > NK_STORE_SIZE || size > NK_STORE_SIZE - offset) return false;
    memcpy(out, (const void *)(uintptr_t)(SETTINGS_BASE + offset), size);
    return true;
}
static bool erase(void *user, unsigned bank)
{
    (void)user;
    if (bank > 1) return false;
    FLASH_EraseInitTypeDef e = {0};
    uint32_t error           = 0;
    e.TypeErase              = FLASH_TYPEERASE_PAGES;
    e.Banks                  = FLASH_BANK_1;
    e.Page                   = (SETTINGS_BASE - FLASH_BASE + bank * NK_STORE_BANK_SIZE) / FLASH_PAGE_SIZE;
    e.NbPages                = NK_STORE_BANK_SIZE / FLASH_PAGE_SIZE;
    return HAL_FLASHEx_Erase(&e, &error) == HAL_OK;
}
static bool program(void *user, uint32_t offset, const uint8_t bytes[8])
{
    (void)user;
    if (offset % 8 || offset > NK_STORE_SIZE - 8) return false;
    uint64_t value;
    memcpy(&value, bytes, 8);
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, SETTINGS_BASE + offset, value) == HAL_OK;
}
static const nk_store_io_t io = {read_bytes, erase, program, NULL};
void settings_storage_load(nk_configuration_t *out) { (void)nk_store_load(&io, out); }
bool settings_storage_save(void *user, const nk_configuration_t *config)
{
    (void)user;
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    bool ok = nk_store_save(&io, config);
    if (HAL_FLASH_Lock() != HAL_OK) ok = false;
    return ok;
}
