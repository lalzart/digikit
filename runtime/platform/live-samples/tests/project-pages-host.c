/* Host-only experiment. Compare an address-ordered allocation index with
 * an independent page bitmap. The native boundary is synthetic. A caller
 * may remove an extent only after proving all readers are finished. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
enum { EX_BYTES = 0x18800000u, PAGE_PAIR = 8192u };
static uint32_t random_word(void)
{
    static uint32_t seed = 0xe3099a17u;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

enum { PAGES = EX_BYTES / PAGE_PAIR, FROZEN = 1024, COUNT = FROZEN + 32, NIL = UINT16_MAX };
_Static_assert(PAGES < UINT16_MAX, "a page index must fit");
struct entry {
    uint16_t begin, width, above, below;
};
struct index_table {
    struct entry a[COUNT];
    uint16_t top, bottom;
};
static struct index_table table;
static unsigned max_visited;

static void init_index(void)
{
    memset(&table, 0, sizeof table);
    table.top = table.bottom = NIL;
}
static uint32_t room(unsigned width, unsigned native_end, unsigned id)
{
    assert(id < COUNT && !table.a[id].width && width > 0 && width <= PAGES && native_end <= PAGES);
    unsigned ceiling = PAGES, prev = NIL, i = table.top, visited = 0;
    for (; i != NIL; i = table.a[i].below) {
        assert(++visited <= COUNT);
        const struct entry e = table.a[i];
        assert(e.width && e.begin >= native_end && e.begin + e.width <= ceiling && e.above == prev);
        if (width <= ceiling - e.begin - e.width)
            break;
        ceiling = e.begin;
        prev = i;
    }
    if (visited > max_visited)
        max_visited = visited;
    if (width > ceiling - native_end)
        return NIL;
    table.a[id] = (struct entry){ceiling - width, width, prev, i};
    if (prev != NIL)
        table.a[prev].below = id;
    else
        table.top = id;
    if (i != NIL)
        table.a[i].above = id;
    else
        table.bottom = id;
    return ceiling - width;
}
static unsigned boundary(void)
{
    return table.bottom == NIL ? PAGES : table.a[table.bottom].begin;
}
static void drop(unsigned i)
{
    struct entry e = table.a[i];
    assert(e.width);
    if (e.above != NIL)
        table.a[e.above].below = e.below;
    else
        table.top = e.below;
    if (e.below != NIL)
        table.a[e.below].above = e.above;
    else
        table.bottom = e.above;
    table.a[i] = (struct entry){0};
}
static uint32_t pages(unsigned frames)
{
    return (frames * 4u + 80u + 8207u) / PAGE_PAIR;
}
/* Independent page occupancy oracle for the 1,024-entry placement model. */
static uint8_t used[PAGES];
static unsigned oracle(unsigned width, unsigned native_end)
{
    unsigned free_pages = 0;
    for (unsigned i = PAGES; i > native_end;) {
        if (used[--i])
            free_pages = 0;
        else if (++free_pages == width)
            return i;
    }
    return NIL;
}
static void test_model(void)
{
    init_index();
    const unsigned width = pages(96000);
    for (unsigned i = 0; i < FROZEN; i++)
        assert(room(width, 2048, i) == PAGES - width * (i + 1));
    assert(boundary() == 2048);
    assert(room(width, 2048, FROZEN) == NIL);
    assert(room(width, 2048 - width, FROZEN) == 2048 - width);
    drop(FROZEN);
    printf("model 1024 x 2s, index bytes %zu, private %u, native %u, max entries visited %u.\n",
           sizeof table, (PAGES - boundary()) * PAGE_PAIR, boundary() * PAGE_PAIR, max_visited);
    for (unsigned n = 0; n < FROZEN; n++)
        drop(n);
    assert(boundary() == PAGES && table.top == NIL);
    unsigned placed = 0, removed = 0, rejected = 0, stock = 18000;
    for (unsigned round = 0; round < 20000; round++) {
        unsigned id = random_word() % COUNT;
        struct entry e = table.a[id];
        if (e.width) {
            memset(used + e.begin, 0, e.width);
            drop(id);
            removed++;
        } else {
            unsigned width = 1 + random_word() % 143;
            unsigned start = room(width, stock, id);
            assert(start == oracle(width, stock));
            if (start != NIL) {
                memset(used + start, 1, width);
                placed++;
            } else
                rejected++;
        }
        unsigned low = stock;
        while (low < PAGES && !used[low])
            low++;
        assert(boundary() == low);
        if (!(round % 127))
            stock = random_word() % (low + 1);
    }
    printf(
        "model 20,000 random operations with varying native end, %u placed, %u released, %u rejected safely.\n",
        placed, removed, rejected);
}

int main(void)
{
    test_model();
    return 0;
}
