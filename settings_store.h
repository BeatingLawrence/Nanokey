#ifndef NANOKEY_SETTINGS_STORE_H
#define NANOKEY_SETTINGS_STORE_H
#include "protocol/nanokey_protocol.h"
#ifdef __cplusplus
extern "C"
{
#endif
#define NK_STORE_SIZE 16384U
#define NK_STORE_BANK_SIZE 8192U
#define NK_STORE_DATA_SIZE ((16U + NK_CONFIGURATION_SIZE + 7U) & ~7U)
#define NK_STORE_RECORD_SIZE (NK_STORE_DATA_SIZE + 8U)
#define NK_STORE_SLOTS (NK_STORE_BANK_SIZE / NK_STORE_RECORD_SIZE)
    typedef struct
    {
        bool (*read)(void *, uint32_t offset, uint8_t *, size_t);
        bool (*erase_bank)(void *, unsigned bank);
        bool (*program)(void *, uint32_t offset, const uint8_t bytes[8]);
        void *user;
    } nk_store_io_t;
    bool nk_store_load(const nk_store_io_t *, nk_configuration_t *);
    bool nk_store_save(const nk_store_io_t *, const nk_configuration_t *);
#ifdef __cplusplus
}
#endif
#endif
