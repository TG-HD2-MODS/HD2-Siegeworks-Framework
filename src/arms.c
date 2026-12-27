/* Swapped rounds and the shots that brace their carrier. */
#include "works.h"
#include <stdatomic.h>

#define TELL_AGAIN 10.0f /* seconds: for players who joined later */

static HfFn_WeaponProjectileType g_type;
static HfFn_ProjectileFire g_fire;

static uint32_t TypeHook(uint64_t unused, uint32_t weapon)
{
    const Track* t = TrackOf(weapon);
    if (t != NULL && t->item->dug_name[0] != 0)
    {
        const Track* v = TrackOf(t->carrier);
        uint32_t type = v != NULL && v->dug ? (uint32_t)RefId(t->item->dug_round) : 0;
        if (type != 0) return type;
    }
    if (t != NULL && t->item->heat.from > 0.0f && t->heat >= t->item->heat.from)
    {
        uint32_t type = (uint32_t)RefId(t->item->heat.hot);
        if (type != 0) return type;
    }
    if (t != NULL && t->item->swaps_n > 0)
    {
        uint32_t type = (uint32_t)RefId(t->item->swaps[t->picked].round);
        if (type != 0) return type;
    }
    return g_type(unused, weapon);
}

static void FireHook(void* projectiles, uint32_t weapon, uint8_t r8, uint64_t r9, uint32_t s5, uint32_t type, uint64_t s7, uint32_t s8, float s9, float s10, float s11)
{
    Track* t = TrackOf(weapon);
    Track* vehicle = t && t->item->arc_every ? TrackOf(t->carrier) : NULL;
    if ((vehicle && vehicle->dug) || (t && t->item->swaps[t->picked].range)) { t->suppressed++; return; }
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
    int swaps = 0, count = 0;
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->id != 0) { const Item* it = g_items[i]; swaps |= it->swaps_n > 0 || it->dug_name[0] != 0 || it->heat.from > 0.0f; count |= it->brace > 0.0f || it->motions_n > 0 || it->flames_n > 0 || it->heat.shots > 0.0f; }
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->id && g_items[i]->swaps_n)
        hf->log(mod, "%s: SDK has no writable live fire interval, using the game pace during swaps and firing", g_items[i]->key);
    if (swaps && hf_hook_WeaponProjectileType(mod, TypeHook, &g_type, 0) != 0) hf->log(mod, "arms: rounds can NOT be swapped: %s", hf->last_log(mod));
    if ((swaps || count) && hf_hook_ProjectileFire(mod, FireHook, &g_fire, 0) != 0) hf->log(mod, "arms: shots are NOT counted, so nothing is timed or braced: %s", hf->last_log(mod));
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
        if (picked < t->item->swaps_n) t->picked = picked;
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

/* Every shot heats it. At the top it bursts, and its rounds are out of reach until it has vented. */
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
        if (t->item->arc_every || t->item->has_spray) CustomTick(mod, t, dt);
        if (late && t->mine && t->digs && !t->item->worn_sprint && !t->item->hand_stance) ArmsTell(mod, t, 1);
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
            t->picked = (t->picked + 1) % t->item->swaps_n;
            t->changing = t->item->swap_time;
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
}
