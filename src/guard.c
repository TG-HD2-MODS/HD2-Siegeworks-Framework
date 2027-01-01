/* What is worn on the back and what a booster does, for this machine's own Helldiver: less damage at the price of a slower sprint,
 * and blasts and recoil that shake it less. A vehicle with seats of ours does not hurt itself. */
#include "works.h"

#define CHECK_EVERY 0.25f
#define MAX_CALMED 32

static float g_share = 1.0f, g_slow = 1.0f, g_blast = 1.0f, g_recoil = 1.0f;
static uint64_t g_calmed[MAX_CALMED]; /* guns whose recoil was changed */
static int g_calmed_n;
#define SPARE_WITHIN 6.0f /* metres from where the blast is */
static struct { float at[3], left; } g_spare[8];

void GuardSpare(const float at[3], float seconds)
{
    int k = 0;
    for (int i = 1; i < 8; i++) if (g_spare[i].left < g_spare[k].left) k = i;
    memcpy(g_spare[k].at, at, 12);
    g_spare[k].left = seconds;
}

/* A Helldiver or a vehicle of ours that stands where such a blast goes off. */
static int Spared(HfMod* mod, uint32_t target)
{
    Body b;
    float at[3];
    int any = 0;
    for (int i = 0; i < 8; i++) any |= g_spare[i].left > 0.0f;
    if (!any) return 0;
    const Track* t = TrackOf(target);
    if (t != NULL) { if (t->unit == 0 || !Facing(mod, t->unit, at, NULL)) return 0; }
    else if (TypeOf(mod, target, NULL) == HELLDIVER && BodyOf(mod, target, &b)) memcpy(at, b.at, 12);
    else return 0;
    for (int i = 0; i < 8; i++)
        if (g_spare[i].left > 0.0f && hypotf(hypotf(at[0] - g_spare[i].at[0], at[1] - g_spare[i].at[1]), at[2] - g_spare[i].at[2]) < SPARE_WITHIN) return 1;
    return 0;
}

/* A field of an entity made `share` of what it is without us; 1 puts it back. */
static void Live(HfMod* mod, uint64_t entity, HfField field, float share, const char* what)
{
    const HfApi* hf = HF_API(mod);
    HfLiveValue v;
    int ok = hf->set_live(mod, entity, &field, NULL, 0);
    if (share == 1.0f) return;
    ok = hf->get_live(mod, entity, &field, &v);
    if (ok != 0) { HfValue to = HF_F32(v.now.number * (double)share); ok = hf->set_live(mod, entity, &field, &to, 0); }
    if (ok == 0) hf->log(mod, "%s: could NOT be changed: %s", what, hf->last_log(mod));
}

static void Calm(HfMod* mod)
{
    if (g_recoil == 1.0f || g_held_type == 0 || g_calmed_n == MAX_CALMED) return;
    for (int i = 0; i < g_calmed_n; i++) if (g_calmed[i] == g_held_type) return;
    g_calmed[g_calmed_n++] = g_held_type;
    Live(mod, g_held_type, (HfField)HF_FIELD(WeaponData, recoil_multiplier_horizontal), g_recoil, "recoil");
    Live(mod, g_held_type, (HfField)HF_FIELD(WeaponData, recoil_multiplier_vertical), g_recoil, "recoil");
}

void GuardClear(HfMod* mod)
{
    HandClear();
    if (g_slow != 1.0f) Live(mod, HELLDIVER, (HfField)HF_FIELD(Avatar, sprint), 1.0f, "sprint");
    for (int i = 0; i < g_calmed_n; i++)
    {
        Live(mod, g_calmed[i], (HfField)HF_FIELD(WeaponData, recoil_multiplier_horizontal), 1.0f, "recoil");
        Live(mod, g_calmed[i], (HfField)HF_FIELD(WeaponData, recoil_multiplier_vertical), 1.0f, "recoil");
    }
    g_calmed_n = 0;
    memset(g_spare, 0, sizeof g_spare);
    g_share = g_slow = g_blast = g_recoil = 1.0f;
}

void GuardTick(HfMod* mod, float dt)
{
    static float clock;
    for (int i = 0; i < 8; i++) if (g_spare[i].left > 0.0f) g_spare[i].left -= dt;
    if ((clock += dt) < CHECK_EVERY) return;
    clock = 0.0f;
    uint32_t worn = Worn(mod);
    uint64_t pack = TypeOf(mod, worn, NULL);
    float share = 1.0f, slow = 1.0f, blast = 1.0f, recoil = 1.0f;
    for (int i = 0; i < g_item_count; i++)
    {
        const Item* it = g_items[i];
        if (it->id == 0) continue;
        if (it->kind == K_PART && pack != 0 && it->entity == pack) {
            const Track* t = TrackOf(worn);
            const int braced = it->stance_key && t && t->dug;
            share = !it->worn_sprint || braced ? it->armor : 1.0f;
            if (it->pieces_n > 0) share = 1.0f - (1.0f - it->armor) * SuitClosed(worn); /* as far as it covers */
            slow = it->worn_sprint && braced ? it->worn_sprint : it->slow;
        }
        if (it->kind == K_BOOSTER && it->steady[0] > 0.0f && HF_API(mod)->booster_active(mod, (uint32_t)it->id)) { blast = it->steady[0]; recoil = it->steady[1]; }
    }
    const Track* held = TrackOf(g_held);
    if (held && held->item->hand_stance && held->dug) slow = 0;
    static float told = 1.0f;
    if (slow != g_slow) Live(mod, HELLDIVER, (HfField)HF_FIELD(Avatar, sprint), slow, "sprint");
    if (slow != g_slow || (share != told && share == g_share)) /* a suit's share moves while it closes: told once it rests */
    {
        told = share;
        HF_API(mod)->log(mod, "worn: %.0f%% of the damage gets through, %.0f%% of the sprint is left", (double)share * 100.0, (double)slow * 100.0);
    }
    g_share = share;
    g_slow = slow;
    g_blast = blast;
    g_recoil = recoil;
    Calm(mod);
}

void GuardDamage(HfMod* mod, HfDamagePreEvent* e)
{
    if (e->damage.kind == 4 && e->damage.amount > 0 && Spared(mod, e->damage.target)) { e->cancel = 1; return; }
    if (e->damage.amount > 0 && (SeatsSameVehicle(e->damage.target, e->damage.dealer) || SeatsSameVehicle(e->damage.target, e->damage.owner))) { e->cancel = 1; return; }
    if (e->damage.kind == 3 && e->damage.amount > 0 && e->damage.dealer != 0x7FFF)
    {
        for (int i = 0; i < MAX_TRACKS; i++)
        {
            const Track* gun = &g_tracks[i];
            if (gun->entity == 0 || gun->item->build_time <= 0.0f || !gun->beam_firing) continue;
            if (gun->network != e->damage.dealer) continue;
            if (!gun->beam_synced && !(g_body && gun->entity == g_held && g_held_type == gun->item->entity)) continue;
            e->damage.amount = (int32_t)fmin(INT32_MAX, ceil(e->damage.amount * (1.0 + gun->heat * (gun->item->build_most - 1.0f))));
            break;
        }
    }
    if (g_body == 0 || e->damage.target != g_body || e->damage.amount <= 0) return; /* -1 kills, and still does */
    float share = g_share * (e->damage.kind == 4 ? g_blast : 1.0f);
    if (share >= 1.0f) return;
    static int told;
    const int32_t was = e->damage.amount;
    e->damage.amount = (int32_t)ceilf((float)was * share);
    if (told < 12 && was >= 10) { told++; HF_API(mod)->log(mod, "worn: took %d of %d", (int)e->damage.amount, (int)was); }
}
