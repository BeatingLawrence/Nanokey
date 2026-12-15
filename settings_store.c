#include "settings_store.h"

#include <string.h>

#ifdef NK_STORE_RAM2
#define STORE_SCRATCH __attribute__((section(".ram2"), aligned(8)))
#else
#define STORE_SCRATCH
#endif
/* Single foreground journal operation at a time; no interrupt may call this API. */
static uint8_t record_buffer[NK_STORE_RECORD_SIZE] STORE_SCRATCH;
static uint8_t encoded_buffer[NK_CONFIGURATION_SIZE] STORE_SCRATCH;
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
    return schema == 1   ? NK_LIGHTING_CONFIGURATION_SIZE
           : schema < 4  ? NK_CONFIGURATION_V3_SIZE
           : schema == 4 ? NK_CONFIGURATION_V4_SIZE
           : schema == 5 ? NK_CONFIGURATION_V5_SIZE
           : schema == 6 ? NK_CONFIGURATION_V6_SIZE
                         : NK_CONFIGURATION_SIZE;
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
    if (schema < 3)
        for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
            if ((b[17 + i * 8] | b[21 + i * 8]) & (uint8_t)~NK_COLOR_RANDOM) return false;
    if (schema >= 7) return nk_configuration_decode(out, b + 16);
    uint8_t *extended = encoded_buffer;
    memset(extended, 0, NK_CONFIGURATION_SIZE);
    /* The old lighting + three-slot prefix remains byte-for-byte unchanged. */
    unsigned prefix = schema == 1 ? NK_LIGHTING_CONFIGURATION_SIZE : NK_CONFIGURATION_V3_SIZE;
    memcpy(extended, b + 16, prefix);
    if (schema >= 4)
        memcpy(extended + NK_CONFIGURATION_MACROS_END, b + 16 + NK_CONFIGURATION_V3_SIZE, NK_SPEED_COUNT);
    else
        memset(extended + NK_CONFIGURATION_MACROS_END, NK_SPEED_DEFAULT, NK_SPEED_COUNT);
    extended[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT] =
        schema >= 5 ? b[16 + NK_CONFIGURATION_V4_SIZE] : NK_STATIC_INTERVAL_DEFAULT;
    extended[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT + 1] =
        schema >= 6 ? b[16 + NK_CONFIGURATION_V5_SIZE] : 0;
    return nk_configuration_decode(out, extended);
}
static latest_t scan(const nk_store_io_t *io, nk_configuration_t *out)
{
    latest_t last = {0};
    uint8_t *b    = record_buffer;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned schema = 1; schema <= 7; ++schema)
        {
            unsigned size = data_size(schema) + 8;
            for (unsigned slot = 0; slot < NK_STORE_BANK_SIZE / size; ++slot)
            {
                if (!io->read(io->user, bank * NK_STORE_BANK_SIZE + slot * size, b, size))
                {
                    last.io_error = true;
                    return last;
                }
                if (!record_valid(b, schema)) continue;
                uint32_t generation = nk_read_u32(b + 8);
                if ((!last.found || (int32_t)(generation - last.generation) > 0) &&
                    decode_record(out, b, schema))
                {
                    last.found      = true;
                    last.bank       = bank;
                    last.slot       = slot;
                    last.schema     = schema;
                    last.generation = generation;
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
    uint8_t *b = record_buffer, *encoded = encoded_buffer;
    nk_configuration_encode(encoded, config);
    if (last.found)
    {
        nk_configuration_encode(b + 16, &previous);
        if (last.schema == 7 && !memcmp(b + 16, encoded, NK_CONFIGURATION_SIZE)) return true;
    }
    unsigned bank = last.bank, slot = NK_STORE_SLOTS;
    if (last.found && last.schema == 7)
    {
        for (unsigned i = last.slot + 1; i < NK_STORE_SLOTS; ++i)
        {
            if (!io->read(io->user, bank * NK_STORE_BANK_SIZE + i * NK_STORE_RECORD_SIZE, b,
                          NK_STORE_RECORD_SIZE))
                return false;
            bool blank = true;
            for (unsigned j = 0; j < NK_STORE_RECORD_SIZE; ++j)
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
    memset(b, 0xff, NK_STORE_RECORD_SIZE);
    memcpy(b, "NKCF", 4);
    nk_write_u16(b + 4, 7);
    nk_write_u16(b + 6, NK_CONFIGURATION_SIZE);
    nk_write_u32(b + 8, last.found ? last.generation + 1U : 1U);
    memcpy(b + 16, encoded, NK_CONFIGURATION_SIZE);
    nk_write_u32(b + 12, record_crc(b));
    uint32_t base = bank * NK_STORE_BANK_SIZE + slot * NK_STORE_RECORD_SIZE;
    for (unsigned i = 0; i < NK_STORE_DATA_SIZE; i += 8)
        if (!io->program(io->user, base + i, b + i)) return false;
    if (!io->program(io->user, base + NK_STORE_DATA_SIZE, commit)) return false;
    return io->read(io->user, base, b, NK_STORE_RECORD_SIZE) && record_valid(b, 7) &&
           nk_read_u32(b + 8) == (last.found ? last.generation + 1U : 1U) &&
           !memcmp(b + 16, encoded, NK_CONFIGURATION_SIZE);
}
