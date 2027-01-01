/* The hook chain and map are local to this process. The Windows check also calls the reviewed machine code. */
#include "../src/tables.c"
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include "table_image.h"
Item *g_items[MAX_ITEMS];
int g_item_count;
static uint8_t *image, *stateMem, *mapMem, *tableMem;
static Item items[20];
static uint16_t lists[3][4] = {{317,1,9,2},{5,317,2,11},{2,8,4,317}};
static uint64_t bases[] = {UINT64_C(0xff00000000000011), 23, 35};
static int registrations, refuseLast, listWrites, failWrite, hookCount, refuseLookup, logs, reRegister = 1;
static const size_t imageSize = STATE + 8;
#ifdef _WIN32
static void *Reference(uint64_t key);
static atomic_int stopReader;
static atomic_uint samples;
static DWORD WINAPI ReadDuringLoad(void *arg)
{
    (void)arg;
    while (!atomic_load_explicit(&stopReader, memory_order_acquire)) {
        /* The pointer is borrowed for this load. Only compare it across a publication. */
        (void)TankRecord(items[0].entity);
        assert(TankRecord(bases[0]) == Reference(bases[0]));
        atomic_fetch_add_explicit(&samples, 1, memory_order_release);
    }
    return 0;
}
#endif

static int Read(uintptr_t at, void *out, size_t n) { memcpy(out, (void *)at, n); return 0; }
static int Write(uintptr_t at, const void *data, size_t n)
{
    assert(at >= (uintptr_t)mapMem && at < (uintptr_t)mapMem + MAP_SLOTS * 32);
    assert((at - (uintptr_t)mapMem) % 32 == 8 && n == sizeof(List));
    if (++listWrites == failWrite) return 1;
    memcpy((void *)at, data, n);
    return 0;
}
static uintptr_t Module(const char *name, size_t *size) { assert(!strcmp(name,"game.dll")); *size = imageSize; return (uintptr_t)image; }
static void Log(HfMod *m, const char *format, ...) { (void)m; (void)format; logs++; }
static void Link(uint8_t *p, void *to) { memcpy(p, &to, 8); }

static uint8_t *Insert(uint8_t *table, unsigned slots, unsigned stride, uint64_t id)
{
    unsigned slot = (unsigned)(id % slots);
    for (unsigned i = 0; i < slots; i++, slot = (slot + 1) % slots) {
        uint8_t *row = table + slot * stride;
        uint64_t key;
        memcpy(&key, row, 8);
        if (!key) { memcpy(row, &id, 8); return row; }
    }
    abort();
}

static void SetVanilla(uint8_t *table, int full)
{
    memset(table, 0, 96 + 6 * 1272);
    for (int i = 0; i < (full ? 6 : 3); i++) {
        uint64_t id = i < 3 ? bases[i] : (uint64_t)(41 + 6 * i);
        uint32_t index = 5 - i;
        memcpy(Insert(table, 6, 16, id) + 8, &index, 4);
        memset(table + 96 + 1272 * index, i + 1, 1272);
    }
}

/* Independent translation of the bounded probe, including the zero slot terminator. */
static void *Reference(uint64_t key)
{
    if (key) {
        unsigned slot = (unsigned)(key % 6);
        for (int left = 6; left; left--) {
            uint8_t *row = tableMem + 16 * slot;
            uint64_t found;
            memcpy(&found, row, 8);
            if (!found) break;
            if (found == key) {
                uint32_t i;
                memcpy(&i, row + 8, 4);
                return tableMem + 96 + (uintptr_t)i * 1272;
            }
            slot = slot == 5 ? 0 : slot + 1;
        }
    }
    return NULL;
}

#ifdef _WIN32
static double Forwarded(uint64_t a, double b, uint64_t c, float d, uint64_t e)
{
    assert(a == bases[0] && b == 4.5 && c == 77 && d == 6.25f && e == bases[2]);
    return 123.75;
}
static DWORD WINAPI Foreign(void *p) { (void)p; AtHelper(game + CALL + 5); return 0; }
#endif
static void Register(void *state)
{
    assert(state == stateMem);
    AtHelper(game + CALL + 4);
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, Foreign, NULL, 0, NULL);
    assert(h && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0);
    CloseHandle(h);
#endif
    assert(loading && !loading->visited);
    AtHelper(game + CALL + 5);
    int written = listWrites;
    AtHelper(game + CALL + 5);
    assert(listWrites == written);
    if (loading->visited < 0 || !reRegister) return;
    for (int i = 0; i < g_item_count; i++) {
        uint8_t *base = (uint8_t *)Row((uintptr_t)mapMem, MAP_SLOTS, 32, items[i].base.value);
        List seen;
        memcpy(&seen, base + 8, sizeof seen);
        assert(seen.count == 3);
        for (unsigned k = 0; k < seen.count; k++) assert(seen.ids[k] != 317);
        if (refuseLast && i == g_item_count - 1) continue;
        uint8_t *row = Insert(mapMem, MAP_SLOTS, 32, items[i].entity);
        memcpy(row + 8, &seen, sizeof seen);
        registrations++;
    }
}

static int Hook(HfMod *m, uintptr_t at, void *fn, void **orig, int32_t priority)
{
    (void)m; (void)fn; (void)priority;
    if (at == game + tables[0].lookup && refuseLookup) return 1;
    *orig = at == game + LOADER ? (void *)Register : NULL;
    hookCount++;
    return 0;
}
static int Unhook(HfMod *m, uintptr_t at) { (void)m; (void)at; hookCount--; return 0; }

static void Fresh(void)
{
    memset(mapMem, 0, MAP_SLOTS * 32);
    for (unsigned b = 0; b < 3; b++) {
        List list = {lists[b],4};
        memcpy(Insert(mapMem, MAP_SLOTS, 32, bases[b]) + 8, &list, sizeof list);
    }
}
static void Check(int n, int refused, int present)
{
    for (int i = 0; i < n + 3; i++) {
        unsigned b = (unsigned)(i < n ? i : i - n) % 3;
        uint64_t id = i < n ? items[i].entity : bases[b];
        uint8_t *row = (uint8_t *)Row((uintptr_t)mapMem, MAP_SLOTS, 32, id);
        if (i < n && (!present || (refused && i == n-1))) { assert(!row && !TankRecord(id)); continue; }
        List full;
        assert(row);
        memcpy(&full, row + 8, sizeof full);
        assert(full.count == 4 && full.ids == lists[b]);
        void *record = TankRecord(id), *base = Reference(bases[b]);
        assert(record && !memcmp(record, base, 1272));
        if (i < n) {
            assert(record != base);
            for (int j = 0; j < i; j++) assert(record != TankRecord(items[j].entity));
        } else assert(record == base);
    }
}

int main(void)
{
#ifdef _WIN32
    image = VirtualAlloc(NULL, imageSize, MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE);
#else
    image = calloc(1, imageSize);
#endif
    stateMem = calloc(1, MAP + 8);
    mapMem = calloc(MAP_SLOTS, 32);
    tableMem = calloc(1, 96 + 6 * 1272);
    assert(image && stateMem && mapMem && tableMem);
    FillTableImage(image);
    HfApi hf = {.module_base=Module,.read=Read,.write=Write,.read_code=Read,.hook_ex=Hook,.unhook=Unhook,.log=Log};
    for (size_t i = 0; i < sizeof tankCode; i++) {
        image[tables[0].lookup+i] ^= 1;
        int before = logs;
        TablesAdd(&hf,NULL);
        assert(!hookCount && !listWrites && logs == before+1);
        image[tables[0].lookup+i] ^= 1;
    }
    const unsigned otherSites[] = {LOADER+15, HELPER+23, CALL+4};
    for (size_t i = 0; i < 3; i++) {
        image[otherSites[i]] ^= 1;
        int before = logs;
        TablesAdd(&hf,NULL);
        assert(!hookCount && !listWrites && logs == before+1);
        image[otherSites[i]] ^= 1;
    }
    refuseLookup = 1; TablesAdd(&hf,NULL); assert(!hookCount && !listWrites);
    refuseLookup = 0; TablesAdd(&hf,NULL); assert(hookCount == 3);
#ifdef _WIN32
    helperOriginal = (void *)Forwarded;
    double (*forward)(uint64_t,double,uint64_t,float,uint64_t) = (void *)Helper;
    assert(forward(bases[0],4.5,77,6.25f,bases[2]) == 123.75);
#endif
    assert(!TankRecord(1) && !TankRecord(0));
    Link(image+STATE,stateMem); assert(!TankRecord(1));
    Link(stateMem+MAP,mapMem);
    for (int i = 0; i < 20; i++) {
        items[i].kind = K_PART;
        items[i].entity = UINT64_C(0xeb12345600000000) + i;
        items[i].base.value = bases[i%3];
        g_items[i] = &items[i];
    }
    for (int pass = 0; pass < 4; pass++) {
        g_item_count = (int[]){4,10,20,20}[pass];
        refuseLast = pass == 3;
        uint8_t *old = tableMem;
        tableMem = malloc(96 + 6 * 1272);
        assert(tableMem);
        SetVanilla(tableMem,0); Link(stateMem+tables[0].offset,tableMem);
        assert(!TankRecord(items[0].entity));
        free(old);
        Fresh();
        registrations = 0;
        LoadEntities(stateMem);
        assert(registrations == g_item_count-refuseLast);
        Check(g_item_count,refuseLast,1);
        memset(TankRecord(items[0].entity), 0x79, 1272);
        assert(*(uint8_t *)Reference(bases[0]) == 1);
    }
    /* HellForge skips already registered ids. Retained map rows take a freshly loaded table's records. */
    uint8_t *priorState = stateMem, *priorTable = tableMem;
    stateMem = calloc(1, MAP + 8);
    tableMem = malloc(96 + 6 * 1272);
    assert(stateMem && tableMem);
    SetVanilla(tableMem,0);
    Link(stateMem + MAP,mapMem); Link(stateMem + tables[0].offset,tableMem);
    Link(image + STATE,stateMem);
    assert(!TankRecord(items[0].entity));
    reRegister = 0; LoadEntities(stateMem); Check(20,1,1);
    free(priorState); free(priorTable);
#ifdef _WIN32
    HANDLE reader = CreateThread(NULL,0,ReadDuringLoad,NULL,0,NULL);
    assert(reader);
    for (unsigned n = 0; n < 5000 && !atomic_load(&samples); n++) Sleep(1);
    assert(atomic_load(&samples));
    for (unsigned n = 0; n < 25; n++) { LoadEntities(stateMem); Check(20,1,1); }
    atomic_store_explicit(&stopReader,1,memory_order_release);
    assert(WaitForSingleObject(reader,5000) == WAIT_OBJECT_0);
    CloseHandle(reader);
#endif
    /* A fresh map without re-registration has no copies to publish. */
    Fresh(); LoadEntities(stateMem); Check(20,0,0); reRegister = 1;
    failWrite = listWrites + 2; Fresh(); LoadEntities(stateMem); Check(20,0,0);
    assert(!atomic_load(&current));
#ifdef _WIN32
    DWORD oldProtect;
    uint8_t *code = image + tables[0].lookup;
    assert(VirtualProtect(code,sizeof tankCode,PAGE_EXECUTE_READWRITE,&oldProtect));
    void *(*machine)(uint64_t) = (void *(*)(uint64_t))code;
#endif
    uint64_t seed = 532112;
    for (int full = 0; full <= 1; full++) {
        SetVanilla(tableMem,full);
        for (int n = 0; n < 100000; n++) {
            seed = seed * UINT64_C(6364136223846793005) + 1;
            uint64_t id = n % 3 == 0 ? seed : n % 3 == 1 ? seed % 100 : bases[n%3];
            void *expected = Reference(id);
            assert(TankRecord(id) == expected);
#ifdef _WIN32
            assert(machine(id) == expected);
#endif
        }
    }
#ifdef _WIN32
    uint8_t jump[14] = {0xff,0x25};
    Link(jump+6,TankRecord);
    memcpy(code,jump,sizeof jump);
    FlushInstructionCache(GetCurrentProcess(),code,sizeof jump);
    assert(machine(bases[0]) == Reference(bases[0]));
    Link(image+STATE,NULL);
    assert(!machine(bases[0]));
    VirtualFree(image,0,MEM_RELEASE);
#else
    free(image);
#endif
    free(stateMem); free(tableMem); free(mapMem);
    puts("Tables passed: 4, 10 and 20 tanks, refusals and reloads, 139 byte guards, 200000 lookup comparisons");
    return 0;
}
