#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "key_lighting.h"
#include "settings_store.h"

typedef struct
{
    uint8_t bytes[NK_STORE_SIZE];
    int budget;
    bool fail_erase;
    unsigned writes, erases;
} flash_t;
static bool read_flash(void *u, uint32_t offset, uint8_t *out, size_t size)
{
    flash_t *f = u;
    if (offset + size > sizeof f->bytes) return false;
    memcpy(out, f->bytes + offset, size);
    return true;
}
static bool erase_flash(void *u, unsigned bank)
{
    flash_t *f = u;
    if (bank > 1 || f->fail_erase) return false;
    memset(f->bytes + bank * NK_STORE_BANK_SIZE, 0xff, NK_STORE_BANK_SIZE);
    ++f->erases;
    return true;
}
static bool program_flash(void *u, uint32_t offset, const uint8_t bytes[8])
{
    flash_t *f = u;
    if (offset % 8 || offset + 8 > sizeof f->bytes || f->budget == 0) return false;
    if (f->budget > 0) --f->budget;
    for (unsigned i = 0; i < 8; ++i)
        if ((f->bytes[offset + i] & bytes[i]) != bytes[i]) return false;
    for (unsigned i = 0; i < 8; ++i) f->bytes[offset + i] &= bytes[i];
    ++f->writes;
    return true;
}
static nk_store_io_t port(flash_t *f) { return (nk_store_io_t){read_flash, erase_flash, program_flash, f}; }
static void reset(flash_t *f)
{
    memset(f, 0, sizeof *f);
    memset(f->bytes, 0xff, sizeof f->bytes);
    f->budget = -1;
}
static bool equal(const nk_configuration_t *a, const nk_configuration_t *b)
{
    uint8_t x[NK_CONFIGURATION_SIZE], y[NK_CONFIGURATION_SIZE];
    nk_configuration_encode(x, a);
    nk_configuration_encode(y, b);
    return !memcmp(x, y, sizeof x);
}
static void legacy_record(flash_t *f, unsigned bank, uint8_t value)
{
    uint8_t *p = f->bytes + bank * NK_STORE_BANK_SIZE;
    memset(p, 0, 16);
    /* Exact on-flash layout written by nvmem.c::_set, not the C struct order. */
    nk_write_u32(p, value);
    nk_write_u16(p + 8, 0xeeee);
}
static void legacy_validation(void)
{
    flash_t f;
    reset(&f);
    /* Raw bytes observed in the pre-update device flash: data, then header. */
    const uint8_t records[32] = {1, 0, 0, 0, 0, 0, 0, 0, 0xee, 0xee, 0, 0, 0, 0, 0, 0,
                                 6, 0, 0, 0, 0, 0, 0, 0, 0xee, 0xee, 0, 0, 0, 0, 0, 0};
    memcpy(f.bytes, records, sizeof records);
    nk_store_io_t io = port(&f);
    nk_configuration_t loaded;
    assert(nk_store_load(&io, &loaded) && loaded.brightness == 6);
    /* A later invalidation removes the legacy value. */
    memcpy(f.bytes + 32, records + 16, 16);
    f.bytes[32 + 10] = 1;
    nk_configuration_t defaults;
    nk_configuration_defaults(&defaults);
    assert(!nk_store_load(&io, &loaded) && equal(&loaded, &defaults));
}
static uint32_t fixture_crc(uint32_t crc, const uint8_t *bytes, unsigned n)
{
    while (n--)
    {
        crc ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((0U - (crc & 1U)) & 0xedb88320U);
    }
    return crc;
}
static void color_schema_migration(void)
{
    flash_t base, trial;
    reset(&base);
    nk_configuration_t original, wanted, loaded;
    nk_configuration_defaults(&original);
    original.brightness         = 7;
    original.keys[0].background = (nk_color_t){0, 12, 34, 56};
    uint8_t encoded[NK_CONFIGURATION_SIZE];
    nk_configuration_encode(encoded, &original);
    /* Schema 1 fixture: 817-byte payload and the previous 848-byte record. */
    uint8_t *b = base.bytes + NK_STORE_BANK_SIZE;
    memset(b, 0xff, 848);
    memcpy(b, "NKCF", 4);
    nk_write_u16(b + 4, 1);
    nk_write_u16(b + 6, NK_LIGHTING_CONFIGURATION_SIZE);
    nk_write_u32(b + 8, 17);
    memcpy(b + 16, encoded, NK_LIGHTING_CONFIGURATION_SIZE);
    nk_write_u32(b + 12,
                 ~fixture_crc(fixture_crc(UINT32_MAX, b, 12), b + 16, NK_LIGHTING_CONFIGURATION_SIZE));
    memcpy(b + 840, "COMMIT\1\0", 8);
    nk_store_io_t io = port(&base);
    assert(nk_store_load(&io, &loaded) && equal(&loaded, &original));
    wanted                    = original;
    wanted.macros[0].id       = 123;
    wanted.macros[0].trigger  = 1;
    wanted.macros[0].mode     = NK_MACRO_ONCE;
    wanted.macros[0].count    = 1;
    wanted.macros[0].steps[0] = (nk_macro_step_t){NK_MACRO_PRESS, 4, 0};
    for (unsigned cut = 0; cut <= NK_STORE_RECORD_SIZE / 8; ++cut)
    {
        trial           = base;
        trial.budget    = cut;
        nk_store_io_t t = port(&trial);
        bool done       = nk_store_save(&t, &wanted);
        assert(nk_store_load(&t, &loaded) && equal(&loaded, done ? &wanted : &original));
    }
}
static void journal(void)
{
    flash_t base, trial;
    nk_configuration_t initial, next, loaded;
    reset(&base);
    legacy_record(&base, 0, 6);
    nk_store_io_t io = port(&base);
    assert(nk_store_load(&io, &initial) && initial.brightness == 6);
    next                    = initial;
    next.keys[0].background = (nk_color_t){0, 12, 34, 56};
    /* Every possible interrupted doubleword write during initial migration. */
    for (unsigned cut = 0; cut <= NK_STORE_RECORD_SIZE / 8; ++cut)
    {
        trial           = base;
        trial.budget    = (int)cut;
        nk_store_io_t t = port(&trial);
        bool complete   = nk_store_save(&t, &next);
        assert(nk_store_load(&t, &loaded));
        assert(equal(&loaded, complete ? &next : &initial));
    }
    assert(nk_store_save(&io, &next));
    assert(nk_store_load(&io, &loaded) && equal(&next, &loaded));
    unsigned writes = base.writes;
    assert(nk_store_save(&io, &next) && writes == base.writes);
    initial             = next;
    next.keys[0].accent = (nk_color_t){NK_COLOR_RANDOM, 0, 0, 0};
    for (unsigned cut = 0; cut <= NK_STORE_RECORD_SIZE / 8; ++cut)
    {
        trial           = base;
        trial.budget    = (int)cut;
        nk_store_io_t t = port(&trial);
        bool complete   = nk_store_save(&t, &next);
        assert(nk_store_load(&t, &loaded));
        assert(equal(&loaded, complete ? &next : &initial));
    }
    /* Fill the bank, then interrupt each write of the rollover record. */
    for (unsigned i = 1; i < NK_STORE_SLOTS; ++i)
    {
        initial.keys[0].background.r = (uint8_t)(20 + i);
        assert(nk_store_save(&io, &initial));
    }
    next                 = initial;
    next.keys[1].accent  = (nk_color_t){0, 1, 2, 3};
    trial                = base;
    trial.fail_erase     = true;
    nk_store_io_t failed = port(&trial);
    assert(!nk_store_save(&failed, &next));
    assert(nk_store_load(&failed, &loaded) && equal(&loaded, &initial));
    for (unsigned cut = 0; cut <= NK_STORE_RECORD_SIZE / 8; ++cut)
    {
        trial           = base;
        trial.budget    = (int)cut;
        nk_store_io_t t = port(&trial);
        bool complete   = nk_store_save(&t, &next);
        assert(nk_store_load(&t, &loaded));
        assert(equal(&loaded, complete ? &next : &initial));
    }
    assert(nk_store_save(&io, &next));
    assert(nk_store_load(&io, &loaded) && equal(&next, &loaded));
    /* CRC corruption of the newest record falls back to the previous bank. */
    base.bytes[16 + 7] ^= 1;
    assert(nk_store_load(&io, &loaded) && equal(&loaded, &initial));
    reset(&base);
    legacy_record(&base, 1, 9);
    io = port(&base);
    assert(nk_store_load(&io, &initial) && initial.brightness == 9);
    next                    = initial;
    next.keys[0].background = (nk_color_t){0, 11, 22, 33};
    base.budget             = 0;
    assert(!nk_store_save(&io, &next));
    assert(nk_store_load(&io, &loaded) &&
           loaded.brightness == 9);  // Other-bank legacy migration is also protected.
}
static unsigned random_calls;
static uint32_t random_value(void *u)
{
    (void)u;
    return 100U * ++random_calls;
}
static void lighting(void)
{
    nk_lighting_t light;
    nk_lighting_init(&light, random_value, NULL);
    nk_key_colors_t key = {{0, 255, 255, 255}, {0, 255, 0, 0}};
    nk_rgb_t c          = nk_lighting_render(&light, 0, &key, 0, false, 255);
    assert(c.r == 255 && c.g == 255 && c.b == 255);
    c = nk_lighting_render(&light, 0, &key, 255, true, 255);
    assert(c.r == 255 && !c.g && !c.b);
    c = nk_lighting_render(&light, 0, &key, 128, false, 128);
    assert(c.r == 128 && c.g == 64 && c.b == 64);
    key.background = (nk_color_t){NK_COLOR_RANDOM, 0, 0, 0};
    key.accent     = key.background;
    nk_lighting_render(&light, 1, &key, 0, false, 255);
    assert(random_calls == 2);
    for (unsigned i = 0; i < 40; ++i) nk_lighting_render(&light, 1, &key, 0, false, 255);
    assert(random_calls == 2);
    nk_lighting_render(&light, 1, &key, 255, true, 255);
    assert(random_calls == 3);
    for (unsigned i = 0; i < 40; ++i) nk_lighting_render(&light, 1, &key, 255, true, 255);
    assert(random_calls == 3);
    nk_lighting_render(&light, 1, &key, 100, false, 255);
    assert(random_calls == 3);
    nk_lighting_render(&light, 1, &key, 255, true, 255);
    assert(random_calls == 4);
    c = nk_lighting_render(&light, 1, &key, 255, true, 0);
    assert(!c.r && !c.g && !c.b);
}
int main(void)
{
    legacy_validation();
    color_schema_migration();
    journal();
    lighting();
    puts(
        "Flash journal migration, interrupted writes, rollover, CRC recovery and two-color/random lighting "
        "passed");
    return 0;
}
