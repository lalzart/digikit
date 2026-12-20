/* The seven native resource hooks share the private key lookup with
 * slot admission. Keep open and read at the actual hook boundary because
 * preview checks their native return addresses. */
static int same_key(const uint32_t *a, const uint32_t *b)
{
    for (uint32_t i = 0; i < 4; ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}
static void bytes_copy(uint8_t *to, const uint8_t *from, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i)
        to[i] = from[i];
}
static struct lv_take *find(uint32_t id)
{
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i) {
        struct lv_take *take = &live_state.takes[i];
        if (take->state != LV_UNUSED && take->key[0] == id)
            return take;
    }
    return 0;
}
static int owned_id(uint32_t id)
{
    return id >= LV_FIRST_ID && id < LV_FIRST_ID + 0xffffu;
}

/* Trampolines contain exact displaced instructions from the frozen port. */
extern int32_t original_resource_resolve(const uint32_t *, uint32_t *);
extern int32_t original_resource_key(uint32_t, uint32_t *);
extern int32_t original_resource_open(const uint32_t *, uint32_t *);
extern int32_t original_resource_size(uint32_t);
extern int32_t original_resource_read(uint8_t *, uint32_t, uint32_t *);
extern int32_t original_resource_name(uint32_t, uint32_t, uint8_t *);
extern int32_t original_resource_close(uint32_t *);

int32_t live_resource_resolve(const uint32_t *key, uint32_t *out)
{
    if (key && lv_preview_id(key[0]))
        return -1;
    if (!key || !owned_id(key[0]))
        return original_resource_resolve(key, out);
    struct lv_take *t = find(key[0]);
    if (!t || !same_key(key, t->key))
        return -1;
    *out = key[0];
    return 1;
}
int32_t live_resource_key(uint32_t id, uint32_t *out)
{
    if (lv_preview_id(id))
        return -1;
    if (!owned_id(id))
        return original_resource_key(id, out);
    struct lv_take *t = find(id);
    if (!t)
        return -1;
    for (uint32_t i = 0; i < 4; ++i)
        out[i] = t->key[i];
    return 0;
}
int32_t live_resource_open(const uint32_t *key, uint32_t *handle)
{
    if (key && lv_preview_id(key[0]))
        return lv_preview_open(key, handle, (uintptr_t)__builtin_return_address(0));
    if (!key || !owned_id(key[0]))
        return original_resource_open(key, handle);
    struct lv_take *t = find(key[0]);
    if (!t || !t->source || !same_key(key, t->key))
        return -1;
    handle[0] = key[0];
    handle[1] = handle[2] = 0;
    return 0;
}
int32_t live_resource_size(uint32_t id)
{
    if (lv_preview_id(id))
        return lv_preview_size(id);
    if (!owned_id(id))
        return original_resource_size(id);
    struct lv_take *t = find(id);
    return t && t->source ? (int32_t)t->bytes : -1;
}
int32_t live_resource_read(uint8_t *to, uint32_t n, uint32_t *handle)
{
    if (handle && lv_preview_id(handle[0]))
        return lv_preview_read(to, n, handle, (uintptr_t)__builtin_return_address(0));
    if (!handle || !owned_id(handle[0]))
        return original_resource_read(to, n, handle);
    struct lv_take *t = find(handle[0]);
    if (!t || !t->source || handle[1] > t->bytes)
        return -1;
    if (n > t->bytes - handle[1])
        n = t->bytes - handle[1];
    bytes_copy(to, t->source + handle[1], n);
    handle[1] += n;
    return (int32_t)n;
}
int32_t live_resource_name(uint32_t id, uint32_t unknown, uint8_t *out)
{
    if (lv_preview_id(id))
        return 0;
    if (!owned_id(id))
        return original_resource_name(id, unknown, out);
    if (!find(id))
        return 0;
    const char *name = "/Live/Take";
    for (uint32_t i = 0; i < 32; ++i)
        out[i] = i < 10 ? (uint8_t)name[i] : 0;
    return (int32_t)(uintptr_t)out;
}
int32_t live_resource_close(uint32_t *handle)
{
    if (handle && lv_preview_id(handle[0]))
        return lv_preview_close(handle);
    if (!handle || !owned_id(handle[0]))
        return original_resource_close(handle);
    return 0;
}
