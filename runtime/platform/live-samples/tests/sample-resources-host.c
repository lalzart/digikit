/* Stub the two external owners. The actual seven hook bodies decide
 * whether to delegate, answer from a live take or reject the request. */
#include <assert.h>
#include <string.h>
#include "../src/cf/preview.h"
#include "../src/cf/sample-resources.inc"

struct lv_state live_state;
static uint32_t key[4], handle[3], output[4];
static uint8_t data[32];
static unsigned stock, preview;
enum { PREVIEW_ID = 0x7ffc0001u };

int32_t original_resource_resolve(const uint32_t *k, uint32_t *out)
{
    assert(k == key && out == output);
    ++stock;
    return 11;
}
int32_t original_resource_key(uint32_t id, uint32_t *out)
{
    assert(id == key[0] && out == output);
    ++stock;
    return 12;
}
int32_t original_resource_open(const uint32_t *k, uint32_t *h)
{
    assert(k == key && h == handle);
    ++stock;
    return 13;
}
int32_t original_resource_size(uint32_t id)
{
    assert(id == key[0]);
    ++stock;
    return 14;
}
int32_t original_resource_read(uint8_t *to, uint32_t n, uint32_t *h)
{
    assert(to == data && n == sizeof data && h == handle);
    ++stock;
    return 15;
}
int32_t original_resource_name(uint32_t id, uint32_t arg, uint8_t *out)
{
    assert(id == key[0] && arg == 37 && out == data);
    ++stock;
    return 16;
}
int32_t original_resource_close(uint32_t *h)
{
    assert(h == handle);
    ++stock;
    return 17;
}

int lv_preview_id(uint32_t id) { return id == PREVIEW_ID; }
int32_t lv_preview_open(const uint32_t *k, uint32_t *h, uintptr_t caller)
{
    assert(k == key && h == handle && caller);
    ++preview;
    return 21;
}
int32_t lv_preview_size(uint32_t id)
{
    assert(id == PREVIEW_ID);
    ++preview;
    return 22;
}
int32_t lv_preview_read(uint8_t *to, uint32_t n, uint32_t *h, uintptr_t caller)
{
    assert(to == data && n == sizeof data && h == handle && caller);
    ++preview;
    return 23;
}
int32_t lv_preview_close(uint32_t *h)
{
    assert(h == handle);
    ++preview;
    return 24;
}

static void delegate(uint32_t id)
{
    key[0] = handle[0] = id;
    stock = 0;
    assert(live_resource_resolve(key, output) == 11 && stock == 1);
    assert(live_resource_key(id, output) == 12 && stock == 2);
    assert(live_resource_open(key, handle) == 13 && stock == 3);
    assert(live_resource_size(id) == 14 && stock == 4);
    assert(live_resource_read(data, sizeof data, handle) == 15 && stock == 5);
    assert(live_resource_name(id, 37, data) == 16 && stock == 6);
    assert(live_resource_close(handle) == 17 && stock == 7);
    assert(!preview);
}

static void private_take(void)
{
    uint8_t pcm[] = { 10, 20, 30, 40 };
    struct lv_take *t = &live_state.takes[LV_GENERATIONS - 1];
    *t = (struct lv_take){ .state = LV_READY, .source = pcm, .bytes = sizeof pcm,
                           .key = { LV_FIRST_ID, 2, sizeof pcm, 9 } };
    delegate(99); // The stock path still works with an occupied private row.
    stock = 0;
    assert(!live_resource_key(LV_FIRST_ID, key));
    assert(!memcmp(key, t->key, sizeof key));
    assert(live_resource_resolve(key, output) == 1 && output[0] == LV_FIRST_ID);
    ++key[3];
    assert(live_resource_resolve(key, output) == -1);
    assert(live_resource_open(key, handle) == -1);
    --key[3];
    assert(!live_resource_open(key, handle));
    assert(live_resource_size(handle[0]) == 4);
    assert(live_resource_read(data, 1, handle) == 1 && data[0] == 10);
    assert(live_resource_read(data + 1, 31, handle) == 3);
    assert(!memcmp(data, pcm, sizeof pcm) && handle[1] == 4);
    assert(!live_resource_read(data, 1, handle));
    assert(live_resource_name(handle[0], 37, data) == (int32_t)(uintptr_t)data);
    assert(!strcmp((const char *)data, "/Live/Take"));
    t->state = LV_UNUSED;
    assert(live_resource_size(handle[0]) == -1);
    assert(live_resource_read(data, 1, handle) == -1);
    assert(!live_resource_close(handle));
    assert(!stock && !preview);
}

static void preview_take(void)
{
    key[0] = handle[0] = PREVIEW_ID;
    assert(live_resource_resolve(key, output) == -1);
    assert(live_resource_key(PREVIEW_ID, output) == -1);
    assert(!live_resource_name(PREVIEW_ID, 37, data));
    assert(live_resource_open(key, handle) == 21 && preview == 1);
    assert(live_resource_size(PREVIEW_ID) == 22 && preview == 2);
    assert(live_resource_read(data, sizeof data, handle) == 23 && preview == 3);
    assert(live_resource_close(handle) == 24 && preview == 4);
    assert(!stock);
}

int main(void)
{
    delegate(1);
    delegate(LV_FIRST_ID - 1);
    delegate(LV_FIRST_ID + 0xffffu);
    private_take();
    preview_take();
    return 0;
}
