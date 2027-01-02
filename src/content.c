/* What the gear files describe, given to HellForge. An item HellForge refuses is left out, with what needs it, and the rest goes on. */
#include <ctype.h>
#include "works.h"

int RefGood(Ref ref) { return ref.item == NULL || ref.item->id != 0; }
uint64_t RefId(Ref ref)
{
    if (ref.item == NULL) return ref.value;
    return ref.item->kind == K_GUN || ref.item->kind == K_PART ? ref.item->entity : ref.item->id;
}
uint32_t RoundId(Ref ref) { return ref.item != NULL && !ref.item->has_row ? 0 : (uint32_t)RefId(ref); }
/* An item of the armory by its type, also when it is a gun of the file. */
static uint32_t ItemId(Ref ref) { return (uint32_t)(ref.item != NULL ? ref.item->id : ref.value); }
static const char* Said(const char* text) { return text[0] != 0 ? text : NULL; }

/* The first thing it is made of that was not added, or NULL. */
static const char* Missing(const Item* it)
{
    const Ref* const refs[] = {&it->hurt, &it->hits, &it->ends, &it->looks_like, &it->fires, &it->flies, &it->runs, &it->after, &it->beams, &it->aims_as, &it->model, &it->sounds, &it->needs, &it->look, &it->slam, &it->barrage.round, &it->heat.strike, &it->heat.hot, &it->build.strike, &it->build.burn, &it->dug_round, &it->arc_blank, &it->sear_round, &it->scorch};
    for (size_t i = 0; i < sizeof refs / sizeof refs[0]; i++) if (!RefGood(*refs[i])) return refs[i]->item->key;
    if (!RefGood(it->watch.round)) return it->watch.round.item->key;
    for (int i = 0; i < it->mounts_n; i++) if (!RefGood(it->mounts[i].ref)) return it->mounts[i].ref.item->key;
    for (int i = 0; i < it->drops_n; i++) if (!RefGood(it->drops[i])) return it->drops[i].item->key;
    for (int i = 0; i < it->swaps_n; i++) if (!RefGood(it->swaps[i].sound_from)) return it->swaps[i].sound_from.item->key;
    for (int i = 0; i < it->swaps_n; i++) if (!RefGood(it->swaps[i].round)) return it->swaps[i].round.item->key;
    for (int i = 0; i < it->stages_n; i++) if (!RefGood(it->stages[i].ref)) return it->stages[i].ref.item->key;
    for (int i = 0; i < it->edits_n; i++) if (!RefGood(it->edits[i].ref)) return it->edits[i].ref.item->key;
    return NULL;
}

static HfValue ValueOf(HfMod* mod, const Edit* e)
{
    if (e->joint[0]) return (HfValue)HF_U32(JointId(mod, e->joint));
    uint64_t id = RefId(e->ref);
    int named = e->ref.item != NULL || e->ref.value != 0;
    HfValue v = {.type = e->field.type, .number = named ? (double)id : e->number, .u64 = named ? id : (uint64_t)e->number};
    return v;
}

/* The numbers set and taken, for HellForge to write whenever the game loads its entity data. One it refuses is left out and named, and the rest stays. */
static void Change(const HfApi* hf, HfMod* mod, Item* it)
{
    for (int i = 0; i < it->edits_n; i++)
    {
        const Edit* e = &it->edits[i];
        HfValue v = ValueOf(mod, e);
        int refused = e->op == EDIT_SET ? hf->set_field(mod, it->entity, &e->field, &v) : e->op == EDIT_TAKE ? hf->copy_field(mod, it->entity, RefId(e->ref), &e->field) : 0;
        if (refused != 0)
        {
            it->edits[i].refused = 1;
            hf->log(mod, "%s line %u: %s was NOT changed: %s", it->name, e->field.line, e->name, hf->last_log(mod));
        }
    }
}

static void Untag(const HfApi* hf, HfMod* mod, const Item* it)
{
    for (int bit = 0; bit < 64; bit++)
        if ((it->untag >> bit & 1) && hf->set_tag(mod, it->entity, 1ull << bit, 0) != 0) hf->log(mod, "%s: tag %d was NOT taken off: %s", it->key, bit, hf->last_log(mod));
}

static const char* const* Owned(Item* it)
{
    int n = 0;
    if (it->bare_slots) it->owned[n++] = ((HfField)HF_FIELD(WeaponCustomization, optics_unit)).component;
    if (it->mounts_n) it->owned[n++] = ((HfField)HF_FIELD(Mount, slot0_entity)).component;
    for (int i = 0; i < it->edits_n; i++)
    {
        const char* name = it->edits[i].field.component;
        int k = 0;
        while (k < n && strcmp(name, it->owned[k])) k++;
        if (k == n) it->owned[n++] = name;
    }
    it->owned[n] = NULL;
    return it->owned;
}

static void AddPart(const HfApi* hf, HfMod* mod, Item* it)
{
    HfEntity part = {.size = sizeof part, .name = it->name, .base = it->base.value, .own_all = 1, .own_components = Owned(it),
                     .behaviour = (uint32_t)RefId(it->flies), .model_from = RefId(it->model), .unit = it->look.item != NULL ? it->look.item->name : it->own_look ? it->name : NULL,
                     .title = Said(it->title), .designation = Said(it->named), .description = Said(it->about)};
    __typeof__(*part.parts) parts[] = {{"BehaviorComponentData", RefId(it->aims_as)}, {0}};
    if (RefId(it->aims_as)) part.parts = parts;
    it->entity = it->id = hf->add_entity(mod, &part);
    if (!it->entity) return;
    for (int i = 0; i < it->mounts_n; i++)
    {
        Mounted* m = &it->mounts[i];
        if (hf->mount(mod, it->entity, m->slot, RefId(m->ref))) hf->log(mod, "%s: slot %u: %s", it->key, m->slot, hf->last_log(mod));
    }
    Change(hf, mod, it); Untag(hf, mod, it); SeatsAdd(hf, mod, it);
}

static void AddGun(const HfApi* hf, HfMod* mod, Item* it)
{
    HfWeapon w = {.size = sizeof w, .base = (uint32_t)it->base.value, .unit = it->name, .own_components = Owned(it), .designation = Said(it->named), .name = it->title, .description = Said(it->about), .own_all = 1,
                  .projectile = (uint32_t)RefId(it->fires), .sound_from = ItemId(it->sounds), .beam = (uint32_t)RefId(it->beams)};
    it->id = hf->add_weapon(mod, &w);
    it->entity = it->id != 0 ? hf->weapon_entity((uint32_t)it->id) : 0;
    if (it->entity == 0) it->id = 0;
    else { Change(hf, mod, it); Untag(hf, mod, it); }
}

static void AddCall(const HfApi* hf, HfMod* mod, Item* it, uint32_t under, int place)
{
    static const uint64_t quiet[1] = {0x09F0FA5A99510465ull}; /* what the smoke strike sends, without what it would drop */
    HfStratagem s = {.size = sizeof s, .base = (uint32_t)it->base.value, .name = it->name, .title = it->title, .description = Said(it->about), .code = it->code, .cooldown = it->cooldown, .uses = it->uses,
                     .payload = quiet, .payload_count = 1, .loads_item = ItemId(it->needs), .category = it->category, .beam = it->beacon, .flags = it->traits, .selection_category = under, .selection_order = place};
    if (it->drops_n > 0)
    {
        for (int i = 0; i < it->drops_n; i++) it->payload[i] = RefId(it->drops[i]);
        s.payload = it->payload;
        s.payload_count = (uint32_t)it->drops_n;
    }
    it->id = hf->add_stratagem(mod, &s);
}

static void AddItem(const HfApi* hf, HfMod* mod, Item* it, uint32_t under, int place)
{
    switch (it->kind)
    {
    case K_HURT:
    {
        HfDamage d = {sizeof d, .base = (uint32_t)it->base.value, .name = it->name, .scale = it->scale};
        it->id = hf->add_damage(mod, &d);
        break;
    }
    case K_BLAST:
    {
        HfExplosion e = {sizeof e, .base = (uint32_t)it->base.value, .name = it->name, .damage = (uint32_t)RefId(it->hurt), .inner_radius = it->radius[0], .outer_radius = it->radius[1], .shockwave_radius = it->radius[2]};
        it->id = hf->add_explosion(mod, &e);
        break;
    }
    case K_ROUND:
    {
        HfProjectile p = {sizeof p, .base = (uint32_t)it->base.value, .name = it->name, .damage = (uint32_t)RefId(it->hurt), .visual_from = (uint32_t)RefId(it->looks_like), .impact_explosion = (uint32_t)RefId(it->hits),
                          .expiry_explosion = (uint32_t)RefId(it->ends), .title = Said(it->title)};
        it->id = hf->add_projectile(mod, &p);
        break;
    }
    case K_BEAM:
    {
        HfBeam b = {sizeof b, .base = (uint32_t)it->base.value, .name = it->name, .damage = (uint32_t)RefId(it->hurt), .radius = it->radius[0], .length = it->radius[1]};
        it->id = hf->add_beam(mod, &b);
        break;
    }
    case K_FLIGHT:
    {
        const float* f = it->flight;
        HfBehaviour b = {sizeof b, .base = (uint32_t)it->base.value, .hold_seconds = f[0], .orbit_radius = f[1], .orbit_height = f[2], .face_target = f[3] > 0.0f, .burst_seconds = f[4], .reserve_rounds = it->reserve, .aim_height = f[5]};
        it->id = hf->add_behaviour(mod, &b);
        break;
    }
    case K_PART: AddPart(hf, mod, it); break;
    case K_GUN: AddGun(hf, mod, it); break;
    case K_CALL: AddCall(hf, mod, it, under, place); break;
    case K_BOOSTER:
    {
        HfBooster b = {sizeof b, .base = (uint32_t)it->base.value, .name = it->name, .title = Said(it->title), .description = Said(it->about), .icon = it->icon};
        it->id = hf->add_booster(mod, &b);
        break;
    }
    case K_STRIKE: it->id = 1; break; /* ours: nothing of it is HellForge's */
    default: break;
    }
}

/* The player's own list: a key a line. */
static int LeftOut(const char* list, const char* key)
{
    size_t n = strlen(key);
    for (const char* s = list; s != NULL && (s = strstr(s, key)) != NULL; s += n)
        if ((s == list || strchr(" \t\r\n", s[-1]) != NULL) && (s[n] == 0 || strchr(" \t\r\n", s[n]) != NULL)) return 1;
    return 0;
}

/* off.txt can also name a word, as word:watch, which then does nothing on any of the gear. */
static void WordsOff(const HfApi* hf, HfMod* mod, const char* list)
{
    static const char* const words[] = {"word:view", "word:watch", "word:stance", "word:barrage", "word:heat", "word:slam", "word:burns", "word:suit"};
    for (int w = 0; w < 8; w++)
    {
        if (!LeftOut(list, words[w])) continue;
        hf->log(mod, "%s: off, it is in off.txt", words[w]);
        for (int i = 0; i < g_item_count; i++)
        {
            Item* it = g_items[i];
            switch (w)
            {
            case 0: it->view[2] = it->view_dug[2] = 0.0f; break;
            case 1: it->watch.rate = 0.0f; break;
            case 2: it->stance_key = 0; break;
            case 3: it->barrage.key = 0; break;
            case 4: it->heat = (Heat){0}; break;
            case 5: it->slam = (Ref){0}; break;
            case 6: it->flames_n = 0; break;
            default: it->pieces_n = 0; it->watch.rate *= !it->watch.worn; break;
            }
        }
    }
}

/* And another key for one of ours, as key:T=Y. */
static void KeysChange(const HfApi* hf, HfMod* mod, const char* list)
{
    int to[256] = {0};
    for (const char* p = list; p != NULL && (p = strstr(p, "key:")) != NULL; p += 4)
    {
        const int a = toupper((unsigned char)p[4]), b = a != 0 && p[5] == '=' ? toupper((unsigned char)p[6]) : 0;
        if (!isalnum(a) || !isalnum(b)) continue;
        to[a] = b;
        hf->log(mod, "key %c: %c now", a, b);
    }
    for (int i = 0; i < g_item_count; i++)
    {
        int* const keys[] = {&g_items[i]->swap_key, &g_items[i]->stance_key, &g_items[i]->barrage.key};
        for (int k = 0; k < 3; k++) if (*keys[k] > 0 && *keys[k] < 256 && to[*keys[k]] != 0) *keys[k] = to[*keys[k]];
    }
}

void ContentAdd(const HfApi* hf, HfMod* mod)
{
    char* off = ReadOff();
    WordsOff(hf, mod, off);
    KeysChange(hf, mod, off);
    uint32_t headings[MAX_GEAR];
    int places[MAX_GEAR];
    for (int g = 0; g < g_gear_count; g++)
    {
        const Gear* gear = &g_gear[g];
        char name[128];
        int added = 0, place = 0;
        uint32_t under = 0;
        snprintf(name, sizeof name, "%s/heading", gear->mod);
        HfStratagemCategory c = {sizeof c, .name = name, .title = gear->heading, .sort_order = gear->order};
        for (int k = g - 1; k >= 0 && under == 0; k--) if (!strcmp(g_gear[k].heading, gear->heading)) { under = headings[k]; place = places[k]; } /* gear of one heading stands together */
        if (under == 0) under = hf->add_stratagem_category(mod, &c);
        for (int i = gear->first; i < gear->first + gear->count; i++)
        {
            Item* it = g_items[i];
            const char* missing = Missing(it);
            if (LeftOut(off, it->key)) { hf->log(mod, "%s: left out, it is in off.txt", it->key); continue; }
            if (missing != NULL) { hf->log(mod, "%s: NOT ADDED, it needs %s", it->key, missing); continue; }
            AddItem(hf, mod, it, under, it->kind == K_CALL ? place++ : 0);
            if (it->id == 0) hf->log(mod, "%s: NOT ADDED: %s", it->key, hf->last_log(mod));
            else added++;
            if (it->id != 0 && it->kind >= K_PART && it->kind != K_STRIKE) hf->log(mod, "%s: %s, id %llx", it->key, it->title[0] ? it->title : "part", (unsigned long long)it->id);
        }
        headings[g] = under;
        places[g] = place;
        hf->log(mod, "%s: %d of %d things added", gear->heading, added, gear->count);
    }
    free(off);
}

static double Get(const uint8_t* at, const HfField* f)
{
    union { uint8_t b; uint16_t s; uint32_t u; int32_t i; float f; } v = {0};
    memcpy(&v, at, f->size < sizeof v ? f->size : sizeof v);
    return f->type == HF_TYPE_F32 ? (double)v.f : f->type == HF_TYPE_I32 ? (double)v.i : f->type == HF_TYPE_U8 ? (double)v.b : f->type == HF_TYPE_U16 ? (double)v.s : (double)v.u;
}
static void Put(uint8_t* at, const HfField* f, double value)
{
    union { uint8_t b; uint16_t s; uint32_t u; int32_t i; float f; } v = {0};
    double most = f->type == HF_TYPE_U8 ? 255.0 : f->type == HF_TYPE_U16 ? 65535.0 : f->type == HF_TYPE_I32 ? 2147483647.0 : 4294967295.0;
    if (f->type == HF_TYPE_F32) v.f = (float)value;
    else
    {
        value = floor(value + 0.5);
        value = value > most ? most : value;
        if (f->type == HF_TYPE_I32) v.i = (int32_t)value;
        else if (value < 0.0) v.u = 0;
        else if (f->type == HF_TYPE_U8) v.b = (uint8_t)value;
        else if (f->type == HF_TYPE_U16) v.s = (uint16_t)value;
        else v.u = (uint32_t)value;
    }
    memcpy(at, &v, f->size < sizeof v ? f->size : sizeof v);
}

/* A value times the file's number. The game may load its data again: then the value is the game's once more, and only then is it scaled again. */
static void Scale(HfMod* mod, Item* it, Edit* e, uint8_t* record)
{
    uint8_t* at = record + e->field.offset;
    double was = Get(at, &e->field);
    if (e->written && was == e->last) return;
    double now = was * e->number;
    if (e->field.type != HF_TYPE_F32 && was >= 1.0 && now < 1.0) now = 1.0; /* a third of 2 magazines is still one */
    Put(at, &e->field, now);
    e->last = Get(at, &e->field);
    e->written = 1;
    HF_API(mod)->log(mod, "%s: %s.%u %g -> %g", it->key, e->name, e->field.offset, was, e->last);
}

/* A strike is added on the smoke strike, the only base known to bring nothing of its own down, so it gets its icon from here. */
#define VANILLA_ROWS 0x37CB600u /* game.dll: a pointer to each stratagem's row, by type */
#define ROW_ICON 0xB0
void ContentIcons(HfMod* mod)
{
    static int done;
    static float waited;
    const HfApi* hf = HF_API(mod);
    if (done) return;
    uintptr_t game = hf->module_base("game.dll", NULL);
    int left = 0;
    for (int i = 0; i < g_item_count; i++)
    {
        const Item* it = g_items[i];
        uint64_t from = 0, icon = 0;
        uint32_t type = 0;
        if (it->kind != K_CALL || it->id == 0 || it->icon == 0) continue;
        uint8_t* row = (uint8_t*)hf->stratagem_row((uint32_t)it->id);
        if (row == NULL) { left++; continue; }
        if (game == 0 || it->icon > 149 || hf->read(game + VANILLA_ROWS + (uintptr_t)it->icon * 8u, &from, sizeof from) != 0 || hf->read((uintptr_t)from, &type, sizeof type) != 0 || type != it->icon
            || hf->read((uintptr_t)from + ROW_ICON, &icon, sizeof icon) != 0 || icon == 0) hf->log(mod, "%s: keeps its base's icon", it->key);
        else memcpy(row + ROW_ICON, &icon, sizeof icon);
    }
    waited += 1.0f / 60.0f;
    done = left == 0 || waited > 600.0f;
}

static int g_rows, g_entities; /* what is loaded */

/* The numbers set and scaled in a row of the game's tables. */
static void RowEdits(HfMod* mod, Item* it, uint8_t* row)
{
    for (int k = 0; k < it->edits_n; k++)
    {
        Edit* e = &it->edits[k];
        if (e->op == EDIT_SCALE) { Scale(mod, it, e, row); continue; }
        HfValue v = ValueOf(mod, e);
        HF_API(mod)->log(mod, "%s: %s.%u %g -> %g", it->key, e->name, e->field.offset, Get(row + e->field.offset, &e->field), v.number);
        if (e->field.type == HF_TYPE_U64) memcpy(row + e->field.offset, &v.u64, sizeof v.u64); /* an id, which a double cannot hold */
        else Put(row + e->field.offset, &e->field, v.number);
    }
}

/* A beam whose effect dies before the beam does: its own row draws our longer copy of that effect instead. The copy is in the
 * gear's data, and only a row that holds the effect it was made from is changed. */
static void Lasting(HfMod* mod)
{
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        if (it->kind != K_BEAM || it->id == 0 || it->effect_from == 0 || it->lengthened) continue;
        uint8_t* row = (uint8_t*)hf->beam_row((uint32_t)it->id);
        if (row == NULL) continue;
        const uint64_t to = hf->resource_hash(it->effect_to);
        it->lengthened = -1;
        for (size_t at = 0x10; at + sizeof to <= sizeof(HfBeamSettings); at += 4)
            if (memcmp(row + at, &it->effect_from, sizeof to) == 0) { memcpy(row + at, &to, sizeof to); it->lengthened = 1; }
        hf->log(mod, it->lengthened > 0 ? "%s: its effect lasts the whole burn" : "%s: its row does NOT draw the expected effect, so it stays", it->key);
    }
}

/* A part that fires a beam of the file's: which type its base fires is only in its record, so the rest of that beam's row is copied now. */
static void Beams(HfMod* mod)
{
    const HfApi* hf = HF_API(mod);
    HfFn_BeamInfoOf row_of = hf_fn_BeamInfoOf(mod);
    if (!g_rows || !g_entities) return;
    Lasting(mod);
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        Item* beam = it->beams.item;
        if (it->kind != K_PART || it->id == 0 || beam == NULL) continue;
        if (beam->lengthened > 0) it->beam_lasts = 0.0f; /* no restart needed */
        uint32_t* type = hf->record(mod, it->entity, HfBeamWeapon_INFO, sizeof(HfBeamWeapon)); /* the record starts with the type */
        HfBeamSettings* to = (HfBeamSettings*)hf->beam_row((uint32_t)beam->id);
        if (type != NULL && *type == beam->id) continue;
        if (beam->own_row)
        {
            if (!type || !to) { hf->log(mod, "%s: own_row refused, missing %s", it->key, !type ? "BeamWeapon" : "beam row"); continue; }
            *type = (uint32_t)beam->id;
            hf->log(mod, "%s: using beam %u from %s", it->key, *type, beam->key);
            continue;
        }
        const HfBeamSettings* from = type != NULL && *type > 0 && *type < 31 && row_of != NULL ? row_of(*type) : NULL;
        if (to == NULL || from == NULL) { hf->log(mod, "%s: its base's beam is NOT known, so it stays", it->key); continue; }
        memcpy((uint8_t*)to + 4, (const uint8_t*)from + 4, sizeof *to - 4);
        if (beam->radius[0] > 0.0f) to->radius = beam->radius[0];
        if (beam->radius[1] > 0.0f) to->length = beam->radius[1];
        if (RefId(beam->hurt) != 0) to->damage = (uint32_t)RefId(beam->hurt);
        for (int k = 0; k < beam->edits_n; k++) beam->edits[k].written = 0;
        RowEdits(mod, beam, (uint8_t*)to); /* the copy above went over them */
        hf->log(mod, "%s: its beam is like %u, %.0f m long, damage %u", it->key, *type, (double)to->length, to->damage);
        *type = (uint32_t)beam->id;
    }
}

/* HellForge refuses a round whose base its catalogue doesn't hold (the FLAM-40's fire is one), and says so only in its own log: the weapon
 * then went on firing its base's round. Once the round's row and the weapon's own record are both there, the number is put in here. */
static void Rounds(HfMod* mod)
{
    if (!g_rows || !g_entities) return;
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        for (int k = 0; it->entity != 0 && k < it->edits_n; k++)
        {
            Edit* e = &it->edits[k];
            if (e->op != EDIT_SET || e->ref.item == NULL || e->ref.item->kind != K_ROUND || strcmp(e->name, "ProjectileWeapon.projectile")) continue;
            uint32_t round = (uint32_t)e->ref.item->id;
            HfProjectileWeapon* r = round != 0 && hf->projectile_row(round) != 0 ? hf_record(mod, it->entity, HfProjectileWeapon) : NULL;
            if (r == NULL) { hf->log(mod, "%s: it does NOT fire %s, its round or its record is missing", it->key, e->ref.item->key); continue; }
            if (r->projectile == round) continue;
            hf->log(mod, "%s: fires %s (%u, it was %u)", it->key, e->ref.item->key, round, r->projectile);
            r->projectile = round;
        }
    }
}

void ContentRows(HfMod* mod)
{
    g_rows = 1;
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        if (it->kind == K_ROUND && it->id != 0)
        {
            it->has_row = hf->projectile_row((uint32_t)it->id) != 0;
            if (!it->has_row) hf->log(mod, "%s: its row is NOT there, so nothing fires it", it->key);
        }
        if (it->id == 0 || it->edits_n == 0 || it->kind < K_HURT || it->kind > K_BEAM) continue;
        uint32_t id = (uint32_t)it->id;
        uint8_t* row = (uint8_t*)(it->kind == K_HURT ? hf->damage_row(id) : it->kind == K_BLAST ? hf->explosion_row(id) : it->kind == K_ROUND ? hf->projectile_row(id) : hf->beam_row(id));
        if (row == NULL) { hf->log(mod, "%s: its row is NOT there, so its numbers are the base's", it->key); continue; }
        RowEdits(mod, it, row);
    }
    Beams(mod);
    Rounds(mod);
}

/* The SDK gives record() the gun's own copy after ENTITIES_READY, including after a data reload. */
static void Bare(HfMod* mod, Item* it)
{
    HfWeaponCustomization* r = hf_record(mod, it->entity, HfWeaponCustomization);
    int mask = it->bare_slots;
    if (r)
    {
        int to = 0;
        for (int k = 0; k < 10; k++)
        {
            uint32_t slot = r->defaults[k*2];
            if (slot && (slot > 5 || !(mask & (1u << slot))))
            {
                r->defaults[to++] = slot;
                r->defaults[to++] = r->defaults[k*2+1];
            }
            if (r->slots[k] <= 5 && (mask & (1u << r->slots[k]))) r->slots[k] = 0;
        }
        memset(r->defaults+to, 0, (20-to)*sizeof *r->defaults);
        if (mask & 2) r->underbarrel_entity = 0;
        if (mask & 4) r->optics_unit = 0;
        if (mask & 16) r->muzzle_unit = 0;
        if (mask & 32) r->magazine_unit = r->magazine_secondary_unit = 0;
    }
    if (!it->bare_logged)
    {
        if (r) HF_API(mod)->log(mod, "%s: took off%s%s%s%s", it->key, mask&2 ? " underbarrel" : "", mask&4 ? " optic" : "", mask&16 ? " muzzle" : "", mask&32 ? " magazine" : "");
        else HF_API(mod)->log(mod, "%s: no WeaponCustomization record of its own", it->key);
        it->bare_logged = 1;
    }
}

/* A weapon with more than one barrel fires from a list of joints, and ProjectileWeapon.fire_node is only for the rest. So when a file
 * names a joint of its own there, the joints of the list become that one too. */
#define FIRE_NODES 0xCC /* WeaponData: twelve joints, 0 where there is none */
static void BeamFrom(HfMod* mod, const Item* it)
{
    uint8_t* weapon = (uint8_t*)hf_record(mod, it->entity, HfWeaponData);
    uint8_t* beam = (uint8_t*)hf_record(mod, it->entity, HfBeamWeapon);
    if (!weapon || !beam)
    {
        HF_API(mod)->log(mod, "%s: beam_from refused, missing own %s record", it->key, !weapon ? "WeaponData" : "BeamWeapon");
        return;
    }
    const uint32_t joint = JointId(mod, it->beam_from);
    const float zero = 0.0f;
    memcpy(weapon + FIRE_NODES, &joint, sizeof joint);
    memcpy(beam + 0x0C, &zero, sizeof zero);
    HF_API(mod)->log(mod, "%s: beam from %s (%08x)", it->key, it->beam_from, joint);
}

static void Muzzles(HfMod* mod, Item* it, const Edit* e)
{
    uint8_t* r = (uint8_t*)hf_record(mod, it->entity, HfWeaponData);
    const uint32_t joint = JointId(mod, e->joint);
    int n = 0;
    for (int i = 0; r != NULL && i < 12; i++)
    {
        uint32_t was;
        memcpy(&was, r + FIRE_NODES + 4 * i, 4);
        if (was == 0) continue;
        memcpy(r + FIRE_NODES + 4 * i, &joint, 4);
        n++;
    }
    if (!it->nodes_logged) HF_API(mod)->log(mod, r != NULL ? "%s: fires from its joint %s, also for %d barrels of its base" : "%s: fires from its joint %s, it has no WeaponData record", it->key, e->joint, n);
    it->nodes_logged = 1;
}

/* A flamethrower's stream is a particle effect on a joint its SprayWeapon record names, 12 bytes in. */
#define SPRAY_NODE 0x0C
static int Sprays(HfMod* mod, Item* it)
{
    const char* joint = FireJoint(it);
    if (joint == NULL && it->heat.shots == 0.0f) return 0;
    uint8_t* r = (uint8_t*)hf_record(mod, it->entity, HfSprayWeapon);
    if (r == NULL) return 0;
    if (joint != NULL) { const uint32_t node = JointId(mod, joint); memcpy(r + SPRAY_NODE, &node, 4); }
    if (!it->sprays) HF_API(mod)->log(mod, "%s: sprays from %s", it->key, joint != NULL ? joint : "its base's joint");
    return 1;
}

/* While any of them is hot, the damage row of a spray counts for more. The row is its own, so no other weapon changes. */
void ContentHot(HfMod* mod, Item* it, int hot)
{
    const Item* hurt = NULL;
    for (int i = 0; i < it->edits_n; i++) if (!strcmp(it->edits[i].name, "SprayWeapon.damage")) hurt = it->edits[i].ref.item;
    HfDamageInfo* row = hurt != NULL ? (HfDamageInfo*)HF_API(mod)->damage_row((uint32_t)hurt->id) : NULL;
    if (row == NULL) { if (hot) HF_API(mod)->log(mod, "%s: hot, but it has no damage of its own to raise", it->key); return; }
    if (hot) { it->cool[0] = row->standard_damage; it->cool[1] = row->durable_damage; }
    const float times = hot ? it->heat.harder : 1.0f;
    row->standard_damage = (int32_t)lroundf((float)it->cool[0] * times);
    row->durable_damage = (int32_t)lroundf((float)it->cool[1] * times);
    HF_API(mod)->log(mod, "%s: %s, its flames now do %d", it->key, hot ? "hot" : "cooled", row->standard_damage);
}

void ContentEntities(HfMod* mod)
{
    g_entities = 1;
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        if (it->entity == 0) continue;
        if (it->bare_slots) Bare(mod, it);
        if (it->beam_from[0]) BeamFrom(mod, it);
        else it->sprays = Sprays(mod, it);
        for (int k = 0; k < it->edits_n; k++)
        {
            Edit* e = &it->edits[k];
            if (e->joint[0] && e->joint == FireJoint(it)) { Muzzles(mod, it, e); if (it->sprays) continue; } /* a sprayer's pilot light and flash hang on its WeaponData joints too */
            if (e->refused && e->op != EDIT_SCALE) continue;
            uint8_t* record = hf->record(mod, it->entity, e->field.component, e->field.layout, (uint32_t)e->record);
            if (record == NULL) { if (!e->refused) hf->log(mod, "%s line %u: no own record for %s: %s", it->name, e->field.line, e->name, hf->last_log(mod)); e->refused = 1; }
            else if (e->op == EDIT_SCALE) Scale(mod, it, e, record);
        }
    }
    Beams(mod);
    Rounds(mod);
    for (int g = 0; g < g_gear_count; g++)
        for (int k = 0; k < g_gear[g].holds_n; k++)
            if (hf->load_package(mod, g_gear[g].holds[k]) == 0) hf->log(mod, "package %016llx is NOT held: %s", (unsigned long long)g_gear[g].holds[k], hf->last_log(mod));
}
