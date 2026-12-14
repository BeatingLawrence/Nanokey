#ifndef NANOKEY_SETTINGS_STORE_STM32_H
#define NANOKEY_SETTINGS_STORE_STM32_H
#include "protocol/nanokey_protocol.h"
void settings_storage_load(nk_configuration_t *);
bool settings_storage_save(void *user, const nk_configuration_t *);
#endif
