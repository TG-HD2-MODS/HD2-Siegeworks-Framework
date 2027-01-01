/* Extra component records. Each map row keeps the game's component order. */
#include "works.h"
#include <stdatomic.h>
#ifdef _WIN32
#include <windows.h>
static SRWLOCK readers = SRWLOCK_INIT;
#define ReadLock() AcquireSRWLockShared(&readers)
#define ReadUnlock() ReleaseSRWLockShared(&readers)
#define WriteLock() AcquireSRWLockExclusive(&readers)
#define WriteUnlock() ReleaseSRWLockExclusive(&readers)
#else
#include <pthread.h>
static pthread_rwlock_t readers = PTHREAD_RWLOCK_INITIALIZER;
#define ReadLock() pthread_rwlock_rdlock(&readers)
#define ReadUnlock() pthread_rwlock_unlock(&readers)
#define WriteLock() pthread_rwlock_wrlock(&readers)
#define WriteUnlock() pthread_rwlock_unlock(&readers)
#endif

typedef struct Table {
    unsigned component, lookup, offset, slots, stride;
    const unsigned char *bytes;
    size_t length;
    void *(*replacement)(uint64_t);
    void *original;
} Table;

static void *TankRecord(uint64_t entity);
static const unsigned char tankCode[] = {
    0x48, 0x85, 0xc9, 0x74, 0x6c, 0x48, 0x8b, 0x05, 0x2c, 0x7b, 0xf5, 0x02, 0x44, 0x8b,
    0xc1, 0x4c, 0x8b, 0x90, 0x60, 0x2e, 0xf1, 0x00, 0x48, 0xb8, 0xab, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0x48, 0xf7, 0xe1, 0x48, 0xc1, 0xea, 0x02, 0x8d, 0x04, 0x52,
    0x03, 0xc0, 0x44, 0x2b, 0xc0, 0x45, 0x33, 0xc9, 0x0f, 0x1f, 0x40, 0x00, 0x66, 0x66,
    0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x41, 0x8b, 0xc0, 0x48, 0xc1, 0xe0,
    0x04, 0x49, 0x03, 0xc2, 0x48, 0x8b, 0x10, 0x48, 0x3b, 0xd1, 0x74, 0x22, 0x48, 0x85,
    0xd2, 0x74, 0x1a, 0x41, 0x8b, 0xc0, 0x41, 0x8d, 0x50, 0x01, 0x45, 0x33, 0xc0, 0x41,
    0xff, 0xc1, 0x83, 0xf8, 0x05, 0x44, 0x0f, 0x45, 0xc2, 0x41, 0x83, 0xf9, 0x06, 0x72,
    0xcf, 0x33, 0xc0, 0xc3, 0x48, 0x85, 0xc0, 0x74, 0xf8, 0x8b, 0x48, 0x08, 0x48, 0x69,
    0xc1, 0xf8, 0x04, 0x00, 0x00, 0x48, 0x83, 0xc0, 0x60, 0x49, 0x03, 0xc2, 0xc3,
};
static Table tables[] = {{317, 0x514460, 0xf12e60, 6, 0x4f8, tankCode, sizeof tankCode, TankRecord, NULL}};
#define TABLE_COUNT (sizeof tables / sizeof tables[0])
enum { STATE = 0x346bf98, MAP = 0xf12ea0, MAP_SLOTS = 4096, COMPONENTS = 324,
       LOADER = 0xfdb440, HELPER = 0xfd7be0, CALL = 0xfdb749 };

typedef struct List { uint16_t *ids; uint64_t count; } List;
typedef struct Base { uintptr_t row; List full, hidden; uint16_t ids[COMPONENTS]; int changed; } Base;
typedef struct Record { uint64_t entity; uintptr_t table; size_t base, kind; void *data; List full; } Record;
typedef struct Load {
    uintptr_t state, map;
    Base *bases;
    Record *records;
    size_t bases_n, records_n;
    int visited;
} Load;

static uintptr_t game;
static HfMod *owner;
static const HfApi *api;
static _Thread_local Load *loading;
static _Atomic(Load *) current;
static atomic_int enabled;
static void (*loadOriginal)(void *);
static void *helperOriginal __attribute__((used));

static uintptr_t Pointer(uintptr_t at)
{
    uintptr_t p = 0;
    return at && !api->read(at, &p, sizeof p) ? p : 0;
}

/* The lookup reads two aligned game pointers on each call, as the original does. */
static uintptr_t LivePointer(uintptr_t at)
{
    return at ? __atomic_load_n((uintptr_t *)at, __ATOMIC_ACQUIRE) : 0;
}

static uintptr_t Row(uintptr_t table, unsigned slots, unsigned stride, uint64_t entity)
{
    if (!table || !entity) return 0;
    unsigned at = (unsigned)(entity % slots);
    for (unsigned n = 0; n < slots; n++) {
        uintptr_t row = table + (size_t)at * stride;
        uint64_t key;
        memcpy(&key, (void *)row, 8);
        if (key == entity) return row;
        if (!key) break;
        if (++at == slots) at = 0;
    }
    return 0;
}

static void *Vanilla(const Table *t, uintptr_t table, uint64_t entity)
{
    uintptr_t row = Row(table, t->slots, 16, entity);
    uint32_t index;
    if (!row) return NULL;
    memcpy(&index, (void *)(row + 8), 4);
    return (void *)(table + t->slots * 16u + (uintptr_t)index * t->stride);
}

static int CompareRecords(const void *a, const void *b)
{
    const Record *x = a, *y = b;
    if (x->kind != y->kind) return x->kind < y->kind ? -1 : 1;
    return x->entity < y->entity ? -1 : x->entity > y->entity;
}

static Record *FindRecord(Load *load, size_t kind, uint64_t entity)
{
    Record key = {.entity = entity, .kind = kind};
    return load && load->records_n ? bsearch(&key, load->records, load->records_n, sizeof key, CompareRecords) : NULL;
}

static void *Lookup(size_t kind, uint64_t entity)
{
    if (!entity) return NULL;
    const Table *t = &tables[kind];
    ReadLock();
    uintptr_t state = LivePointer(game + STATE);
    uintptr_t table = state ? LivePointer(state + t->offset) : 0;
    Load *load = atomic_load_explicit(&current, memory_order_acquire);
    Record *r = load && load->state == state && table ? FindRecord(load, kind, entity) : NULL;
    void *result = r && r->table == table ? r->data : Vanilla(t, table, entity);
    ReadUnlock();
    return result;
}
static void *TankRecord(uint64_t entity) { return Lookup(0, entity); }

static void Dispose(Load *load)
{
    if (!load) return;
    for (size_t n = 0; n < load->records_n; n++) free(load->records[n].data);
    free(load->records);
    free(load->bases);
    free(load);
}

/* The game may still hold a record from the load before, so the last one is kept until the next load. */
static void Publish(Load *load)
{
    static Load *last;
    WriteLock();
    Load *old = atomic_exchange_explicit(&current, load, memory_order_acq_rel);
    WriteUnlock();
    Dispose(last);
    last = old;
}

/* Map and donor reads at the loader point may be too early. An unreadable row refuses the pass. */
static int ReadRow(uintptr_t table, unsigned slots, unsigned stride, uint64_t key, uintptr_t *result)
{
    *result = 0;
    if (!key || !table) return 0;
    unsigned slot = (unsigned)(key % slots);
    for (unsigned n = 0; n < slots; n++) {
        uint64_t found;
        uintptr_t row = table + (size_t)slot * stride;
        if (api->read(row, &found, sizeof found)) return 1;
        if (found == key) { *result = row; break; }
        if (!found) break;
        if (++slot == slots) slot = 0;
    }
    return 0;
}

static const char *Prepare(Load *load)
{
    load->map = Pointer(load->state + MAP);
    if (!load->map) return "the entity map is missing";
    load->bases = calloc((size_t)g_item_count, sizeof *load->bases);
    load->records = calloc((size_t)g_item_count * TABLE_COUNT, sizeof *load->records);
    if (!load->bases || !load->records) return "no room for the tank records";
    for (int i = 0; i < g_item_count; i++) {
        const Item *it = g_items[i];
        if (it->kind != K_PART || !it->entity) continue;
        uintptr_t row;
        if (ReadRow(load->map, MAP_SLOTS, 32, it->base.value, &row)) return "the base map row could not be read";
        if (!row) continue;
        List full;
        if (api->read(row + 8, &full, sizeof full) || full.count > COMPONENTS || (full.count && !full.ids))
            return "a base has an unreadable component list";
        uint16_t ids[COMPONENTS];
        if (full.count && api->read((uintptr_t)full.ids, ids, full.count * sizeof *ids))
            return "a base's component list could not be read";
        size_t b = 0;
        while (b < load->bases_n && load->bases[b].row != row) b++;
        Base *base = &load->bases[b];
        uint16_t kept[COMPONENTS];
        size_t kept_n = 0;
        for (size_t j = 0; j < full.count; j++) {
            size_t k = 0;
            while (k < TABLE_COUNT && tables[k].component != ids[j]) k++;
            if (k == TABLE_COUNT) { kept[kept_n++] = ids[j]; continue; }
            uintptr_t existing;
            if (ReadRow(load->map, MAP_SLOTS, 32, it->entity, &existing)) return "the tank map row could not be read";
            if (existing) {
                Load *old = atomic_load_explicit(&current, memory_order_acquire);
                if (!old || old->map != load->map || !FindRecord(old, k, it->entity))
                    return "a tank id is already in the map";
            }
            const Table *t = &tables[k];
            uintptr_t table = Pointer(load->state + t->offset);
            uintptr_t donor;
            uint32_t index;
            if (ReadRow(table, t->slots, 16, it->base.value, &donor) || !donor ||
                api->read(donor + 8, &index, sizeof index)) return "a tank base has no readable record";
            uintptr_t src = table + 16 * t->slots + (uintptr_t)index * t->stride;
            for (size_t n = 0; n < load->records_n; n++)
                if (load->records[n].kind == k && load->records[n].entity == it->entity) return "a tank id is repeated";
            void *data = malloc(t->stride);
            if (!data) return "no room for a tank record";
            load->records[load->records_n++] = (Record){it->entity, table, b, k, data, full};
            if (api->read((uintptr_t)src, data, t->stride)) return "a tank base's record could not be read";
        }
        if (kept_n < full.count && b == load->bases_n) {
            if (!kept_n) return "a base would have no components";
            base->row = row;
            base->full = full;
            memcpy(base->ids, kept, kept_n * sizeof *kept);
            base->hidden = (List){base->ids, kept_n};
            load->bases_n++;
        }
    }
    return NULL;
}

static int PutList(uintptr_t row, const List *list)
{
    return api->write(row + 8, list, sizeof *list);
}

static int PutBack(uintptr_t row, const List *full)
{
    return PutList(row, full) && PutList(row, full);
}

static int RestoreBases(Load *load)
{
    int failed = 0;
    for (size_t n = 0; n < load->bases_n; n++) {
        Base *b = &load->bases[n];
        if (b->changed && PutBack(b->row, &b->full)) failed = 1;
        else b->changed = 0;
    }
    return !failed;
}

/* Called by the helper entry with its caller's return address. */
static __attribute__((used,noinline)) void AtHelper(uintptr_t caller)
{
    Load *load = loading;
    if (!load || load->visited || caller != game + CALL + 5) return;
    load->visited = 1;
    const char *why = Prepare(load);
    for (size_t n = 0; !why && n < load->bases_n; n++) {
        Base *b = &load->bases[n];
        if (PutList(b->row, &b->hidden)) why = "a base's list could not be changed";
        else b->changed = 1;
    }
    if (why) {
        load->visited = -1;
        int restored = RestoreBases(load);
        if (!restored) load->visited = 2; /* registration can still inherit a short list */
        api->log(owner, "Extra tanks refused: %s%s", why, restored ? "" : "; a base list could not be restored");
    }
}

#ifdef _WIN32
/* Tail-call the game's helper with all four argument slots intact, including floating-point arguments. */
__attribute__((naked)) static void Helper(void)
{
    __asm__ volatile(
        "subq $136, %rsp\n"
        "movq %rcx, 32(%rsp)\n movq %rdx, 40(%rsp)\n movq %r8, 48(%rsp)\n movq %r9, 56(%rsp)\n"
        "movups %xmm0, 64(%rsp)\n movups %xmm1, 80(%rsp)\n movups %xmm2, 96(%rsp)\n movups %xmm3, 112(%rsp)\n"
        "movq 136(%rsp), %rcx\n call AtHelper\n"
        "movups 64(%rsp), %xmm0\n movups 80(%rsp), %xmm1\n movups 96(%rsp), %xmm2\n movups 112(%rsp), %xmm3\n"
        "movq 32(%rsp), %rcx\n movq 40(%rsp), %rdx\n movq 48(%rsp), %r8\n movq 56(%rsp), %r9\n"
        "addq $136, %rsp\n jmp *helperOriginal(%rip)\n");
}
#else
static void Helper(void) { ((void (*)(void))helperOriginal)(); }
#endif

static int SameList(List a, List b) { return a.ids == b.ids && a.count == b.count; }

static void Finish(Load *load)
{
    int ok = RestoreBases(load);
    size_t kept = 0;
    for (size_t n = 0; n < load->records_n; n++) {
        Record r = load->records[n];
        if (load->visited == 2 && Vanilla(&tables[r.kind], r.table, r.entity)) { free(r.data); continue; }
        uintptr_t row;
        if (ReadRow(load->map, MAP_SLOTS, 32, r.entity, &row)) ok = 0;
        Base *b = &load->bases[r.base];
        List list = {0};
        Load *old = atomic_load_explicit(&current, memory_order_acquire);
        Record *prior = old && old->map == load->map ? FindRecord(old, r.kind, r.entity) : NULL;
        if (row && !api->read(row + 8, &list, sizeof list) &&
            (SameList(list, b->full) || ((SameList(list, b->hidden) || (prior && SameList(list, prior->full))) &&
                                         !PutBack(row, &b->full)))) {
            load->records[kept++] = r;
        } else {
            if (row) ok = 0;
            api->log(owner, "Extra tank %016llx refused: %s", (unsigned long long)r.entity,
                     row ? "its full component list could not be restored" : "no registered entity row");
            free(r.data);
        }
    }
    load->records_n = kept;
    qsort(load->records, kept, sizeof *load->records, CompareRecords);
    if (ok) { free(load->bases); load->bases = NULL; }
    else atomic_store_explicit(&enabled, 0, memory_order_release);
    /* A permanent write failure can leave a row borrowing a short list. Keep its storage for the session. */
    api->log(owner, "Extra tanks: %zu records, %zu bases, lists restored %d", kept, load->bases_n, ok);
    Publish(load);
}

static void LoadEntities(void *state)
{
    if (!atomic_load_explicit(&enabled, memory_order_acquire) || loading) { loadOriginal(state); return; }
    Load *load = calloc(1, sizeof *load);
    if (!load) { api->log(owner, "Extra tanks refused: no room for the load"); loadOriginal(state); return; }
    load->state = (uintptr_t)state;
    loading = load;
    loadOriginal(state);
    loading = NULL;
    if (load->visited > 0) Finish(load);
    else {
        if (!load->visited) api->log(owner, "Extra tanks refused: the loader point was not reached");
        Dispose(load);
        Publish(NULL);
    }
}

void TablesAdd(const HfApi *hf, HfMod *mod)
{
    static const uint8_t loader[] = {0x48,0x89,0x5c,0x24,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
    static const uint8_t helper[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x51,0x18,0x48,0x8b,0xd9,0x48,0x8b,0x49,0x70,0xff,0x53,0x10,0x48,0x8b,0x53,0x18};
    static const uint8_t call[] = {0xe8,0x92,0xc4,0xff,0xff};
    uint8_t bytes[sizeof tankCode];
    size_t size = 0, hooked = 0;
    game = hf->module_base("game.dll", &size);
    api = hf;
    owner = mod;
    if (!game || size < STATE + sizeof(uintptr_t) || !hf->read_code || !hf->unhook) goto mismatch;
    for (size_t k = 0; k < TABLE_COUNT; k++) {
        const Table *t = &tables[k];
        if (t->length > sizeof bytes || hf->read_code(game + t->lookup, bytes, t->length) || memcmp(bytes,t->bytes,t->length)) goto mismatch;
    }
    if (hf->read_code(game + LOADER, bytes, sizeof loader) || memcmp(bytes, loader, sizeof loader) ||
        hf->read_code(game + HELPER, bytes, sizeof helper) || memcmp(bytes, helper, sizeof helper) ||
        hf->read_code(game + CALL, bytes, sizeof call) || memcmp(bytes, call, sizeof call)) goto mismatch;
    uintptr_t state = 0, map = 0;
    if (hf->read(game + STATE, &state, sizeof state) || (state && hf->read(state + MAP, &map, sizeof map))) goto mismatch;
    if (map) { hf->log(mod, "Extra tanks refused: entities already loaded"); return; }
    unsigned site;
    for (; hooked < TABLE_COUNT; hooked++) {
        Table *t = &tables[hooked];
        site = t->lookup;
        if (hf->hook_ex(mod, game + site, t->replacement, &t->original, 0)) goto refused;
    }
    site = HELPER;
    if (hf->hook_ex(mod, game + site, Helper, &helperOriginal, 0)) goto refused;
    site = LOADER;
    if (hf->hook_ex(mod, game + site, LoadEntities, (void **)&loadOriginal, 0)) {
        hf->unhook(mod, game + HELPER);
        goto refused;
    }
    atomic_store_explicit(&enabled, 1, memory_order_release);
    return;
refused:
    while (hooked) hf->unhook(mod, game + tables[--hooked].lookup);
    hf->log(mod, "Extra tanks refused: HellForge could not hook game.dll+%x", site);
    return;
mismatch:
    hf->log(mod, "Extra tanks refused: the tank lookup or loader did not match");
}
