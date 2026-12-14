#ifndef NANOKEY_SETTINGS_H
#define NANOKEY_SETTINGS_H
#include "protocol/nanokey_protocol.h"
#ifdef __cplusplus
extern "C"
{
#endif
    typedef bool (*nk_persist_config_t)(void *user, const nk_configuration_t *config);
    typedef struct
    {
        nk_configuration_t current, saved;
        const char *serial;
        nk_persist_config_t persist;
        void *user;
        bool cached, status_subscribed, dfu_requested;
        uint8_t keyboard_mode;
        uint32_t macro_revision;
        bool macro_upload;
        uint16_t macro_upload_size;
        uint8_t macro_staging[NK_MACROS_SIZE];
        bool keyboard_switching;
        uint8_t last_request[NK_REPORT_SIZE], last_response[NK_REPORT_SIZE];
    } nk_settings_t;
    void nk_settings_init(nk_settings_t *, const nk_configuration_t *, const char *, nk_persist_config_t,
                          void *);
    bool nk_settings_set_brightness(nk_settings_t *, uint32_t);
    bool nk_settings_dirty(const nk_settings_t *);
    bool nk_settings_save(nk_settings_t *);
    bool nk_settings_save_brightness(nk_settings_t *);
    void nk_settings_new_session(nk_settings_t *);
    bool nk_settings_handle(nk_settings_t *, const uint8_t request[NK_REPORT_SIZE],
                            uint8_t response[NK_REPORT_SIZE]);
#ifdef __cplusplus
}
#endif
#endif
