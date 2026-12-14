#include "settings_store.h"

#include <string.h>

static const uint8_t commit[8] = {'C', 'O', 'M', 'M', 'I', 'T', 1, 0};
typedef struct
{
    bool found, io_error;
    unsigned bank, slot, schema;
    uint32_t generation;
} latest_t;
static uint32_t crc_update(uint32_t crc, const uint8_t *p, size_t n)
{
    while (n--)
    {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((0U - (crc & 1U)) & 0xedb88320U);
    }
    return crc;
}
static unsigned payload_size(unsigned schema)
{
    return schema == 1 ? NK_LIGHTING_CONFIGURATION_SIZE : NK_CONFIGURATION_SIZE;
}
static unsigned data_size(unsigned schema) { return (16U + payload_size(schema) + 7U) & ~7U; }
static uint32_t record_crc(const uint8_t *b)
{
    return ~crc_update(crc_update(UINT32_MAX, b, 12), b + 16, nk_read_u16(b + 6));
}
static bool record_valid(const uint8_t *b, unsigned schema)
{
    return !memcmp(b, "NKCF", 4) && nk_read_u16(b + 4) == schema &&
           nk_read_u16(b + 6) == payload_size(schema) && !memcmp(b + data_size(schema), commit, 8) &&
           nk_read_u32(b + 12) == record_crc(b);
}
static bool decode_record(nk_configuration_t *out, const uint8_t *b, unsigned schema)
{
    if (schema == 2) return nk_configuration_decode(out, b + 16);
    uint8_t extended[NK_CONFIGURATION_SIZE] = {0};
    memcpy(extended, b + 16, NK_LIGHTING_CONFIGURATION_SIZE);
    return nk_configuration_decode(out, extended);
}
static latest_t scan(const nk_store_io_t *io, nk_configuration_t *out)
{
    latest_t last = {0};
    uint8_t b[NK_STORE_RECORD_SIZE];
    nk_configuration_t config;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned schema = 1; schema <= 2; ++schema)
        {
            unsigned size = data_size(schema) + 8;
            for (unsigned slot = 0; slot < NK_STORE_BANK_SIZE / size; ++slot)
            {
                if (!io->read(io->user, bank * NK_STORE_BANK_SIZE + slot * size, b, size))
                {
                    last.io_error = true;
                    return last;
                }
                if (!record_valid(b, schema) || !decode_record(&config, b, schema)) continue;
                uint32_t generation = nk_read_u32(b + 8);
                if (!last.found || (int32_t)(generation - last.generation) > 0)
                {
                    last.found      = true;
                    last.bank       = bank;
                    last.slot       = slot;
                    last.schema     = schema;
                    last.generation = generation;
                    if (out) *out = config;
                }
            }
        }
    return last;
}
/* Legacy nvWrite stores data first, then marker/invalid/id (swapped doublewords).
 * Choose the other bank for the first new record. */
static bool legacy(const nk_store_io_t *io, uint8_t *brightness, unsigned *bank)
{
    bool found           = false;
    uint8_t value        = 0;
    unsigned source_bank = 0;
    uint8_t b[16];
    for (uint32_t offset = 0; offset + 16 <= 16000; offset += 16)
    {
        if (!io->read(io->user, offset, b, sizeof b)) return false;
        if (nk_read_u16(b + 8) != 0xeeee || nk_read_u32(b + 12) != 0) continue;
        if (nk_read_u16(b + 10))
        {
            found = false;
            continue;
        }
        if (nk_read_u32(b + 4) == 0 && nk_read_u32(b) >= NK_BRIGHTNESS_MIN &&
            nk_read_u32(b) <= NK_BRIGHTNESS_MAX)
        {
            value       = (uint8_t)nk_read_u32(b);
            source_bank = offset / NK_STORE_BANK_SIZE;
            found       = true;
        }
    }
    if (found)
    {
        *brightness = value;
        *bank       = source_bank;
    }
    return found;
}
bool nk_store_load(const nk_store_io_t *io, nk_configuration_t *out)
{
    nk_configuration_defaults(out);
    latest_t last = scan(io, out);
    if (last.io_error) return false;
    if (last.found) return true;
    unsigned bank = 0;
    return legacy(io, &out->brightness, &bank);
}
bool nk_store_save(const nk_store_io_t *io, const nk_configuration_t *config)
{
    if (!nk_configuration_valid(config)) return false;
    nk_configuration_t previous;
    latest_t last = scan(io, &previous);
    if (last.io_error) return false;
    uint8_t b[NK_STORE_RECORD_SIZE], encoded[NK_CONFIGURATION_SIZE];
    nk_configuration_encode(encoded, config);
    if (last.found)
    {
        nk_configuration_encode(b + 16, &previous);
        if (last.schema == 2 && !memcmp(b + 16, encoded, sizeof encoded)) return true;
    }
    unsigned bank = last.bank, slot = NK_STORE_SLOTS;
    if (last.found && last.schema == 2)
    {
        for (unsigned i = last.slot + 1; i < NK_STORE_SLOTS; ++i)
        {
            if (!io->read(io->user, bank * NK_STORE_BANK_SIZE + i * NK_STORE_RECORD_SIZE, b, sizeof b))
                return false;
            bool blank = true;
            for (unsigned j = 0; j < sizeof b; ++j)
                if (b[j] != 0xff) blank = false;
            if (blank)
            {
                slot = i;
                break;
            }
        }
    }
    if (!last.found || slot == NK_STORE_SLOTS)
    {
        if (last.found)
            bank = 1U - last.bank;
        else
        {
            uint8_t value     = 2;
            unsigned old_bank = 1;
            bank              = legacy(io, &value, &old_bank) ? 1U - old_bank : 0;
        }
        if (!io->erase_bank(io->user, bank)) return false;
        slot = 0;
    }
    memset(b, 0xff, sizeof b);
    memcpy(b, "NKCF", 4);
    nk_write_u16(b + 4, 2);
    nk_write_u16(b + 6, NK_CONFIGURATION_SIZE);
    nk_write_u32(b + 8, last.found ? last.generation + 1U : 1U);
    memcpy(b + 16, encoded, sizeof encoded);
    nk_write_u32(b + 12, record_crc(b));
    uint32_t base = bank * NK_STORE_BANK_SIZE + slot * NK_STORE_RECORD_SIZE;
    for (unsigned i = 0; i < NK_STORE_DATA_SIZE; i += 8)
        if (!io->program(io->user, base + i, b + i)) return false;
    if (!io->program(io->user, base + NK_STORE_DATA_SIZE, commit)) return false;
    return io->read(io->user, base, b, sizeof b) && record_valid(b, 2) &&
           nk_read_u32(b + 8) == (last.found ? last.generation + 1U : 1U) &&
           !memcmp(b + 16, encoded, sizeof encoded);
}
