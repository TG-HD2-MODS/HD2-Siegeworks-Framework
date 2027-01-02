/* More seats on a vehicle. The game fixes how many a kind of vehicle has, but a manned gun is a thing of its own with a seat of
 * its own, and a vehicle carries whatever is on its mounts. So a seat is a manned gun on a slot the game leaves empty. The game's
 * mount names the joint; each machine keeps the gun at its local offset. */
#include "works.h"

#define NOBODY 0x7FFFu   /* a network id: none */

void SeatsAdd(const HfApi* hf, HfMod* mod, const Item* vehicle)
{
    static const HfField nodes[5] = {HF_FIELD(Mount, slot0_attach_node), HF_FIELD(Mount, slot1_attach_node), HF_FIELD(Mount, slot2_attach_node), HF_FIELD(Mount, slot3_attach_node), HF_FIELD(Mount, slot4_attach_node)};
    for (int i = 0; i < vehicle->mounts_n; i++)
    {
        const Mounted* m = &vehicle->mounts[i];
        if (!m->seat) continue;
        HfValue node = HF_U32(JointId(mod, m->node));
        int refused = hf->set_field(mod, vehicle->entity, &nodes[m->slot], &node) != 0;
        if (refused > 0) hf->log(mod, "%s: %d numbers of the seat %s were NOT set: %s", vehicle->key, refused, m->ref.item->key, hf->last_log(mod));
    }
}

static const Mounted* SeatOf(const Track* t)
{
    const Track* v = TrackOf(t->carrier);
    for (int i = 0; v != NULL && i < v->item->mounts_n; i++) if (v->item->mounts[i].seat && v->item->mounts[i].ref.item == t->item) return &v->item->mounts[i];
    return NULL;
}

/* A dead weapon can still have a descriptor and a mount. A detached one can still have health. */
const char* ArmLoss(HfMod* mod, const Track* t, uint32_t carrier)
{
    uint32_t unit = 0;
    if (!Carries(mod, carrier, t->entity)) return "mount empty";
    if (TypeOf(mod, t->entity, &unit) != t->item->entity) return "entity gone";
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    if (!unit || !find || !find(unit)) return "unit missing";
    HfFn_IsDead dead = hf_fn_IsDead(mod);
    HfHealthManager* health = hf_global_HealthManager(mod);
    if (!dead || !health) return "health lookup unavailable";
    return dead(health, t->entity) ? "destroyed" : NULL;
}

/* Mount.slotN_attach_node makes the vehicle joint the parent. Reapply the local offset after the game updates the mount. */
static void Seat(HfMod* mod, Track* t, const Mounted* m)
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    uint32_t parent = TrackOf(t->carrier)->unit;
    if (!alive || !has || !place || !parent || !t->unit || !alive(parent) || !alive(t->unit)) return;
    if (!has(parent, JointId(mod, m->node)))
    {
        if (t->seated != -1) HF_API(mod)->log(mod, "%s: vehicle does NOT have joint %s", t->item->key, m->node);
        t->seated = -1;
        return;
    }
    float a = m->turn * 0.017453293f, c = cosf(a), s = sinf(a);
    const float local[16] = {c, s, 0, -s, c, 0, 0, 0, 1, m->at[0], m->at[1], m->at[2], 1, 1, 1, 0};
    place(t->unit, 0, local);
    t->moved = 1;
    t->seated = 1;
}

void SeatsTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || t->carrier == 0 || !t->item->crewed) continue;
        const Mounted* m = SeatOf(t);
        if (m == NULL) t->seated = -1; /* an arm or cannon: the game knows where it goes */
        else Seat(mod, t, m);
    }
}

/* The vehicle a track belongs to: its carrier, or itself when it carries seats. 0: neither. */
static uint32_t VehicleOf(const Track* t)
{
    if (t->carrier != 0) return t->item->crewed ? t->carrier : 0;
    for (int i = 0; i < t->item->mounts_n; i++) if (t->item->mounts[i].seat) return t->entity;
    return 0;
}

int SeatsSameVehicle(uint32_t target, uint32_t network)
{
    const Track* t = network != NOBODY ? TrackOf(target) : NULL;
    const uint32_t vehicle = t != NULL ? VehicleOf(t) : 0;
    for (int i = 0; vehicle != 0 && i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].network == network && VehicleOf(&g_tracks[i]) == vehicle) return 1;
    return 0;
}
