/* Swapped rounds and the shots that brace their carrier. */
#include "works.h"
#include <stdatomic.h>

#define TELL_AGAIN 10.0f /* seconds: for players who joined later */

static HfFn_WeaponProjectileType g_type;
static HfFn_ProjectileFire g_fire;
static HfFn_ProjectileWeaponRecord g_proj_rec;

#define MAX_PROJ_SLOTS 64
#define MAX_DONORS 32
typedef struct ProjSlot { _Atomic(void*) desc; _Atomic unsigned idx; HfProjectileWeapon rows[2]; } ProjSlot;
typedef struct DonorRec { uint64_t entity; HfProjectileWeapon row; int ready, warned; } DonorRec;
static ProjSlot g_proj[MAX_PROJ_SLOTS];
static DonorRec g_donors[MAX_DONORS];
static int g_donors_n;

static void* ProjRecHook(void* desc)
{
    if (desc != NULL)
    {
        for (int i = 0; i < MAX_PROJ_SLOTS; i++)
        {
            if (atomic_load_explicit(&g_proj[i].desc, memory_order_acquire) != desc) continue;
            unsigned idx = atomic_load_explicit(&g_proj[i].idx, memory_order_acquire);
            if (idx == 1 || idx == 2) return &g_proj[i].rows[idx - 1];
            break;
        }
    }
    return g_proj_rec(desc);
}

void ArmsClear(void)
{
    for (int i = 0; i < MAX_PROJ_SLOTS; i++)
    {
        atomic_store_explicit(&g_proj[i].idx, 0, memory_order_release);
        atomic_store_explicit(&g_proj[i].desc, NULL, memory_order_release);
    }
}

void ArmsEntities(HfMod* mod)
{
    (void)mod;
    for (int i = 0; i < g_donors_n; i++) g_donors[i].ready = 0;
}

static const HfProjectileWeapon* DonorOf(HfMod* mod, const Item* it, uint64_t entity)
{
    const HfApi* hf = HF_API(mod);
    DonorRec* d = NULL;
    for (int i = 0; i < g_donors_n; i++) if (g_donors[i].entity == entity) { d = &g_donors[i]; break; }
    if (d == NULL && g_donors_n < MAX_DONORS) { d = &g_donors[g_donors_n++]; memset(d, 0, sizeof *d); d->entity = entity; }
    if (d == NULL) return NULL;
    if (!d->ready)
    {
        void* r = hf_record(mod, entity, HfProjectileWeapon);
        if (r != NULL && hf->read((uintptr_t)r, &d->row, sizeof d->row) == 0) d->ready = 1;
        else if (!d->warned) { d->warned = 1; hf->log(mod, "%s: no ProjectileWeapon record for %016llx", it->key, (unsigned long long)entity); }
    }
    return d->ready ? &d->row : NULL;
}

static void ProjSet(void* desc, const HfProjectileWeapon* row)
{
    ProjSlot* slot = NULL;
    for (int i = 0; i < MAX_PROJ_SLOTS; i++) if (atomic_load_explicit(&g_proj[i].desc, memory_order_relaxed) == desc) { slot = &g_proj[i]; break; }
    if (row == NULL)
    {
        if (slot != NULL) atomic_store_explicit(&slot->idx, 0, memory_order_release);
        return;
    }
    if (slot == NULL) for (int i = 0; i < MAX_PROJ_SLOTS; i++) if (atomic_load_explicit(&g_proj[i].desc, memory_order_relaxed) == NULL) { slot = &g_proj[i]; break; }
    if (slot == NULL) for (int i = 0; i < MAX_PROJ_SLOTS; i++) if (atomic_load_explicit(&g_proj[i].idx, memory_order_relaxed) == 0) { slot = &g_proj[i]; break; }
    if (slot == NULL) return;
    unsigned cur = atomic_load_explicit(&slot->idx, memory_order_relaxed);
    if ((cur == 1 || cur == 2) && memcmp(&slot->rows[cur - 1], row, sizeof *row) == 0) return;
    unsigned next = cur == 1 ? 2u : 1u;
    slot->rows[next - 1] = *row;
    atomic_store_explicit(&slot->desc, desc, memory_order_release);
    atomic_store_explicit(&slot->idx, next, memory_order_release);
}

static void ProjSync(HfMod* mod)
{
    if (g_proj_rec == NULL) return;
    const HfApi* hf = HF_API(mod);
    HfFn_EntityDescriptor lookup = hf_fn_EntityDescriptor(mod);
    for (int s = 0; s < MAX_PROJ_SLOTS; s++)
    {
        void* d = atomic_load_explicit(&g_proj[s].desc, memory_order_relaxed);
        if (d == NULL) continue;
        int alive = 0;
        if (lookup != NULL)
            for (int i = 0; i < MAX_TRACKS && !alive; i++)
                if (g_tracks[i].entity != 0 && g_tracks[i].item->swaps_n > 0 && lookup(g_tracks[i].entity) == d) alive = 1;
        if (!alive) { atomic_store_explicit(&g_proj[s].idx, 0, memory_order_release); atomic_store_explicit(&g_proj[s].desc, NULL, memory_order_release); }
    }
    if (lookup == NULL) return;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        const Track* t = &g_tracks[i];
        if (t->entity == 0 || t->item->swaps_n == 0) continue;
        void* desc = lookup(t->entity);
        if (desc == NULL) continue;
        const Swap* s = &t->item->swaps[t->picked];
        const uint64_t donor_id = RefId(s->sound_from);
        if (donor_id == 0 && !s->has_sounds) { ProjSet(desc, NULL); continue; }
        void* base = g_proj_rec(desc);
        HfProjectileWeapon tmp;
        if (s->has_sounds)
        {
            if (base == NULL || hf->read((uintptr_t)base, &tmp, sizeof tmp) != 0) { ProjSet(desc, NULL); continue; }
            tmp.fire_loop_start_audio_event = s->sound[0];
            tmp.fire_loop_stop_audio_event = s->sound[1];
            tmp.fire_single_audio_event = 0;
            tmp.muzzle_flash = 0;
            tmp.casing_effect = 0;
            tmp.casing_audio_event = 0;
            tmp.casing_impact_type = 0;
            tmp.shockwave_type = 0;
            tmp.use_faint_shockwave = 0;
        }
        else
        {
            const HfProjectileWeapon* donor = DonorOf(mod, t->item, donor_id);
            if (donor == NULL || base == NULL || hf->read((uintptr_t)base, &tmp, sizeof tmp) != 0) { ProjSet(desc, NULL); continue; }
            tmp.fire_loop_start_audio_event = donor->fire_loop_start_audio_event;
            tmp.fire_loop_stop_audio_event = donor->fire_loop_stop_audio_event;
            tmp.fire_single_audio_event = donor->fire_single_audio_event;
            tmp.muzzle_flash = donor->muzzle_flash;
            tmp.casing_effect = donor->casing_effect;
            tmp.casing_audio_event = donor->casing_audio_event;
            tmp.casing_impact_type = donor->casing_impact_type;
            tmp.shockwave_type = donor->shockwave_type;
            tmp.use_faint_shockwave = donor->use_faint_shockwave;
        }
        ProjSet(desc, &tmp);
    }
}

static uint32_t TypeHook(uint64_t unused, uint32_t weapon)
{
    const Track* t = TrackOf(weapon);
    if (t != NULL && t->item->dug_name[0] != 0)
    {
        const Track* v = TrackOf(t->carrier);
        uint32_t type = v != NULL && v->dug ? RoundId(t->item->dug_round) : 0;
        if (type != 0) return type;
    }
    if (t != NULL && t->item->heat.from > 0.0f && t->heat >= t->item->heat.from)
    {
        uint32_t type = RoundId(t->item->heat.hot);
        if (type != 0) return type;
    }
    if (t != NULL && t->item->swaps_n > 0)
    {
        uint32_t type = RoundId(t->item->swaps[t->picked].round);
        if (type != 0) return type;
    }
    return g_type(unused, weapon);
}

uint32_t ShotType(uint32_t weapon) { return g_type != NULL ? TypeHook(0, weapon) : 0; }

static void FireHook(void* projectiles, uint32_t weapon, uint8_t r8, uint64_t r9, uint32_t s5, uint32_t type, uint64_t s7, uint32_t s8, float s9, float s10, float s11)
{
    Track* t = TrackOf(weapon);
    Track* vehicle = t && t->item->arc_every ? TrackOf(t->carrier) : NULL;
    /* The game's own shot must leave: its update goes on with a shot until it is fired, so one that is swallowed here hangs the game
     * (2027-01-01). Dug in it fires a round that does nothing, and the shell that counts is thrown by custom.c. */
    const uint32_t blank = t && t->mine && vehicle && vehicle->dug && !t->arc_no_host ? RoundId(t->item->arc_blank) : 0;
    if (blank != 0) { t->suppressed++; g_fire(projectiles, weapon, r8, r9, s5, blank, s7, s8, s9, s10, s11); return; }
    /* A charged gun: every shot is the round that does nothing until the trigger was held long enough. The game's own shot leaves either way. */
    if (t != NULL && t->mine && t->item->charge > 0.0f)
    {
        const uint32_t tick = RoundId(t->item->charge_tick);
        if (atomic_exchange(&t->charge_full, 0)) t->charge_loosed++;
        else if (tick != 0) { t->charge_ticks++; type = tick; }
    }
    if (t != NULL && (t->item->swaps_n > 0 || t->item->brace > 0.0f))
    {
        t->shots++;
        if (t->item->brace > 0.0f) t->brace = t->item->brace;
    }
    if (t != NULL && (t->item->motions_n > 0 || t->item->flames_n > 0)) t->motion_shots++;
    if (t != NULL && t->item->heat.shots > 0.0f) t->heat_shots++;
    if (t != NULL && t->item->twin > 0.0f)
    {
        t->twin_type = type != 0 ? type : TypeHook(0, weapon);
        t->side_shots++;
    }
    g_fire(projectiles, weapon, r8, r9, s5, type, s7, s8, s9, s10, s11);
}

void ArmsHook(const HfApi* hf, HfMod* mod)
{
    HandHook(mod);
    int swaps = 0, count = 0, sounds = 0;
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->id != 0)
    {
        const Item* it = g_items[i];
        swaps |= it->swaps_n > 0 || it->dug_name[0] != 0 || it->heat.from > 0.0f;
        count |= it->charge > 0.0f || it->brace > 0.0f || it->motions_n > 0 || it->flames_n > 0 || it->heat.shots > 0.0f;
        swaps |= it->barrage.shots > 0;
        for (int k = 0; k < it->swaps_n; k++) sounds |= it->swaps[k].sound_from.value != 0 || it->swaps[k].sound_from.item != NULL || it->swaps[k].has_sounds;
    }
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->id && g_items[i]->swaps_n)
        hf->log(mod, "%s: SDK has no writable live fire interval, using the game pace during swaps and firing", g_items[i]->key);
    if (swaps && hf_hook_WeaponProjectileType(mod, TypeHook, &g_type, 0) != 0) hf->log(mod, "arms: rounds can NOT be swapped: %s", hf->last_log(mod));
    if ((swaps || count) && hf_hook_ProjectileFire(mod, FireHook, &g_fire, 0) != 0) hf->log(mod, "arms: shots are NOT counted, so nothing is timed or braced: %s", hf->last_log(mod));
    if (sounds && hf_hook_ProjectileWeaponRecord(mod, ProjRecHook, &g_proj_rec, 0) != 0) hf->log(mod, "arms: swap sounds and flashes are NOT active: %s", hf->last_log(mod));
}

void ChargeOff(HfMod* mod, Track* t)
{
    if (t->charge_fx != 0) HF_API(mod)->stop_effect(mod, t->charge_fx, HF_EFFECT_STOP);
    t->charge_fx = 0;
}

/* Counts how long the trigger is held, shows the round gathering at the muzzle, and gives the rounds that did nothing back. */
void ChargeTick(HfMod* mod, Track* t, float dt)
{
    const HfApi* hf = HF_API(mod);
    const int ticks = atomic_exchange(&t->charge_ticks, 0), loosed = atomic_exchange(&t->charge_loosed, 0);
    int32_t* mag = ticks > 0 ? Magazine(mod, t->entity) : NULL;
    if (mag != NULL) mag[1] += ticks;
    t->charge_gap = ticks > 0 || loosed > 0 ? 0.0f : t->charge_gap + dt;
    if (loosed > 0)
    {
        t->charge_time = 0.0f;
        ChargeOff(mod, t);
        FlameCue(mod, t, WHEN_VOLLEY);
        return;
    }
    if (t->charge_gap >= 0.25f || (ticks == 0 && t->charge_time <= 0.0f)) /* let go */
    {
        t->charge_time = 0.0f;
        t->charge_full = 0;
        ChargeOff(mod, t);
        return;
    }
    t->charge_time += dt;
    if (t->charge_time >= t->item->charge) t->charge_full = 1;
    if ((t->charge_glow -= dt) > 0.0f && t->charge_fx != 0) return;
    const uint32_t type = ShotType(t->entity);
    const HfProjectileSettings* row = type != 0 ? (const HfProjectileSettings*)hf->projectile_row(type) : NULL;
    const char* joint = FireJoint(t->item);
    ChargeOff(mod, t);
    if (row == NULL || row->flight_effect == 0) return;
    HfEffect fx = {.size = sizeof fx, .particles = row->flight_effect, .entity = t->entity, .node = joint != NULL ? joint : "muzzle"};
    t->charge_fx = hf->play_effect(mod, &fx);
    t->charge_glow = 0.3f; /* it keeps the place it started at, so a new one takes over */
}

/* Spare magazines, then the rounds in the magazine, where the game keeps them. NULL: it has none, or they are not there. */
int32_t* Magazine(HfMod* mod, uint32_t weapon)
{
    HfWeaponMagazines* m = hf_global_WeaponMagazines(mod);
    uint32_t at;
    if (m == NULL || m->live == NULL || !MapFind(mod, (uintptr_t)m + 0x20, weapon, &at)) return NULL;
    return (int32_t*)((uint8_t*)m->live + (size_t)at * 12u);
}

/* What a supply pack still holds, where the game keeps it. -1: it is none, or it is not there. */
int Supplies(HfMod* mod, uint32_t pack)
{
    HfDepositManager* m = hf_global_DepositManager(mod);
    uint32_t at, left;
    if (m == NULL || m->amounts == NULL || !MapFind(mod, (uintptr_t)m + 0x20, pack, &at)) return -1;
    memcpy(&left, (uint8_t*)m->amounts + (size_t)at * 8u, 4);
    return left <= 1000 ? (int)left : -1;
}

/* Charge the selected round for every shot the engine fired. */
static void Count(HfMod* mod, Track* t)
{
    int shots = atomic_exchange(&t->shots, 0);
    int32_t* magazine = t->mine ? Magazine(mod, t->entity) : NULL;
    if (magazine == NULL) { t->rounds = -1; return; }
    int32_t* rounds = magazine + 1;
    if (t->rounds >= 0 && shots > 0 && *rounds <= t->rounds) /* more: it was just reloaded */
    {
        int left = t->rounds - shots * t->item->swaps[t->picked].cost;
        *rounds = left > 0 ? left : 0;
    }
    t->rounds = *rounds;
    if (shots > 0 && t->item->paced && t->item->swaps[t->picked].every > 0.15f) t->pace = t->item->swaps[t->picked].every;
}

/* Some guns take their magazine from the part the player put on them, so no field of theirs says how big it is: what is too much is taken out. */
static void Cap(HfMod* mod, const Track* t)
{
    int32_t* magazine = t->mine && (t->item->clip >= 0 || t->item->spare >= 0) ? Magazine(mod, t->entity) : NULL;
    if (magazine == NULL) return;
    if (t->item->spare >= 0 && magazine[0] > t->item->spare) magazine[0] = t->item->spare;
    if (t->item->clip >= 0 && magazine[1] > t->item->clip) magazine[1] = t->item->clip;
}

void ArmsTell(HfMod* mod, const Track* t, int picked)
{
    PickMsg m = {MSG_PICK, t->network, picked};
    HfSession s = {0};
    HF_API(mod)->session(mod, &s);
    if (s.role != HF_SESSION_SOLO && HF_API(mod)->send(mod, HF_TO_ALL, &m, sizeof m) != 0) HF_API(mod)->log(mod, "%s: the others were not told: %s", t->item->key, HF_API(mod)->last_log(mod));
}

static int Emplacement(const Track* t)
{
    return t->carrier == 0 && t->item->kind == K_PART &&
        (t->item->base.value == 0x0E977C49DB7604F9ull || t->item->base.value == 0xA970CBA66FBEAA11ull);
}

void ArmsPicked(HfMod* mod, uint32_t network, int picked)
{
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || t->network != network || picked < 0) continue;
        if (Emplacement(t) ? Aboard(mod, t->entity) : t->mine) continue;
        if (picked < t->item->swaps_n && picked != t->picked)
        {
            t->picked = picked;
            t->firing_window = 0.0f; t->motion_age = 0.0f; atomic_store(&t->motion_shots, 0);
        }
        if (t->item->stance_key != 0 && picked < 2) t->digs = picked;
    }
}

static int Operating(HfMod* mod, const Track* t)
{
    if (t->carrier != 0) return Aboard(mod, t->carrier);
    return t->entity == g_held || (Emplacement(t) && Aboard(mod, t->entity));
}

static int Side(const Track* t);

/* A gun can't be told to wait, so while it should its rounds are put aside, as Cerberus of the Cookie's J.A.R. does. A gun that was
 * reloaded meanwhile keeps the fuller of the two. */
static void Park(HfMod* mod, Track* t, float dt)
{
    int32_t* magazine = t->mine ? Magazine(mod, t->entity) : NULL;
    const int wait = t->heat_lock > 0.0f || t->pace > 0.0f;
    t->pace = fmaxf(0.0f, t->pace - dt);
    if (magazine == NULL || (!wait && t->parked == 0)) return;
    if (magazine[1] > t->parked) t->parked = magazine[1];
    magazine[1] = wait ? 0 : t->parked;
    if (!wait) t->parked = 0;
    t->rounds = wait ? -1 : magazine[1];
}

/* Every shot heats it. At the top its rounds are out of reach until it has vented. */
static void Warm(HfMod* mod, Track* t, float dt)
{
    const Heat* h = &t->item->heat;
    int shots = atomic_exchange(&t->heat_shots, 0);
    if (t->item->sprays) /* its stream is no projectile, so what left the tank is counted. `spray_was` is one more than what was left */
    {
        const int32_t* tank = t->mine ? Magazine(mod, t->entity) : NULL;
        const int left = tank != NULL && t->heat_lock <= 0.0f && t->parked == 0 ? tank[1] + 1 : 0;
        shots = left > 0 && t->spray_was > left ? t->spray_was - left : 0;
        t->spray_was = left;
    }
    if (t->heat_lock > 0.0f)
    {
        t->heat_lock -= dt;
        t->heat = fmaxf(0.0f, t->heat_lock / h->lock);
    }
    else if (shots > 0) { t->heat += (float)shots / h->shots; t->heat_rest = 0.6f; }
    else if ((t->heat_rest -= dt) <= 0.0f) t->heat = fmaxf(0.0f, t->heat - dt / h->cool);
    if (t->heat >= 1.0f && t->heat_lock <= 0.0f)
    {
        float at[3];
        t->heat = 1.0f; t->heat_lock = h->lock;
        HF_API(mod)->log(mod, "%s: too hot, for %.1f s", t->item->key, (double)h->lock);
        if (t->mine)
        {
            FlameCue(mod, t, WHEN_VENT);
            if (h->strike.item == NULL) return; /* it only locks and lets off steam */
            if (Facing(mod, t->unit, at, NULL)) StrikeStart(mod, h->strike.item, at, 0.0f, 1.0f);
            else HF_API(mod)->log(mod, "%s: vent strike refused, no gun position", t->item->key);
        }
    }
    if ((t->mine || Emplacement(t)) && Operating(mod, t)) HudHeat(Side(t), h->name, t->heat, t->heat_lock > 0.0f);
}

static int Side(const Track* t) /* 0 left, 1 right */
{
    const Track* v = TrackOf(t->carrier);
    for (int i = 0; v != NULL && i < v->item->mounts_n; i++) if (RefId(v->item->mounts[i].ref) == t->item->entity) return v->item->mounts[i].slot == 0 ? 0 : 1;
    return 1;
}

void ArmsTick(HfMod* mod, float dt)
{
    static float again;
    int late = (again += dt) >= TELL_AGAIN, menu = -1;
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        if (it->heat.harder == 0.0f || !it->sprays) continue;
        int hot = 0;
        for (int k = 0; k < MAX_TRACKS; k++) hot |= g_tracks[k].entity != 0 && g_tracks[k].item == it && g_tracks[k].mine && g_tracks[k].heat >= it->heat.from;
        if (hot != it->is_hot) { ContentHot(mod, it, hot); it->is_hot = hot; }
    }
    if (late) again = 0.0f;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0) continue;
        if (t->item->brace > 0.0f && t->brace > 0.0f) /* handed to what carries it, which keeps it in moves.c */
        {
            Track* v = TrackOf(t->carrier);
            if (v != NULL) v->brace = fmaxf(v->brace, t->brace);
            t->brace = 0.0f;
        }
        Cap(mod, t);
        if (t->item->build_time) BeamTick(mod,t,dt);
        if (t->item->arc_every) CustomTick(mod, t, dt);
        if (late && t->mine && t->digs && !t->item->worn_sprint && !t->item->hand_stance) ArmsTell(mod, t, 1);
        if (t->item->charge > 0.0f && t->mine) ChargeTick(mod, t, dt);
        if (t->item->heat.shots > 0.0f) Warm(mod, t, dt);
        if (t->item->swaps_n > 0) Count(mod, t);
        if (t->item->paced || t->item->heat.shots > 0.0f) Park(mod, t, dt);
        if (t->item->swaps_n == 0)
        {
            const Track* v = t->item->dug_name[0] != 0 && t->mine ? TrackOf(t->carrier) : NULL;
            if (v != NULL && v->dug && Aboard(mod, t->carrier)) HudArm(Side(t), t->item->dug_name, 0.0f);
            t->shots = 0;
            continue;
        }
        if (t->changing > 0.0f) t->changing -= dt;
        if (late && (Emplacement(t) ? Aboard(mod, t->entity) : t->mine) && t->picked != 0) ArmsTell(mod, t, t->picked);
        if ((!t->mine && !Emplacement(t)) || !Operating(mod, t)) { t->held_key = 1; continue; }
        if (menu < 0) menu = MenuOpen(mod);
        int down = KeyDown(t->item->swap_key);
        if (down && !t->held_key && !menu && t->changing <= 0.0f)
        {
            int was = t->picked;
            t->picked = (t->picked + 1) % t->item->swaps_n;
            t->changing = t->item->swap_time;
            if (t->picked != was) { t->firing_window = 0.0f; t->motion_age = 0.0f; atomic_store(&t->motion_shots, 0); }
            HF_API(mod)->log(mod, "%s: %s", t->item->key, t->item->swaps[t->picked].name);
            ArmsTell(mod, t, t->picked);
        }
        t->held_key = down;
        char label[80];
        const Track* v = t->item->dug_name[0] != 0 ? TrackOf(t->carrier) : NULL;
        if (v != NULL && v->dug) snprintf(label, sizeof label, "%s", t->item->dug_name);
        else snprintf(label, sizeof label, "[%c] %s", t->item->swap_key, t->item->swaps[t->picked].name);
        HudArm(Side(t), label, t->item->swap_time > 0.0f && t->changing > 0.0f ? t->changing / t->item->swap_time : t->pace > 0.0f ? t->pace / t->item->swaps[t->picked].every : 0.0f);
    }
    ProjSync(mod);
}
