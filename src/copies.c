/* Joints of our own that do what a joint of the game's does. A model may have a wheel, leg or barrel where the base has none, or a
 * bigger or mirrored one. The base's clips know nothing of the new joint, so each frame it is given the turn of the joint it copies,
 * and that joint's place times SCALE, from X Y Z on. pack.py writes X Y Z, so the clip's rest pose is also the new joint's. */
#include "works.h"

uint32_t JointId(HfMod* mod, const char* name)
{
    char* end;
    if (!strncmp(name, "0x", 2)) { unsigned long id = strtoul(name, &end, 16); if (*end == 0) return (uint32_t)id; } /* one nobody knows the name of */
    return (uint32_t)(HF_API(mod)->resource_hash(name) >> 32);
}

static void Bind(HfMod* mod, Track* t, HfFn_UnitHasNode has, HfFn_UnitNode node)
{
    Item* it = t->item;
    t->copy_retry = 0.0f;
    for (int i = 0; i < it->copies_n; i++)
    {
        Copy* c = &it->copies[i];
        const uint32_t to = JointId(mod, c->to), from = JointId(mod, c->from);
        const char* missing = !has(t->unit, to) ? c->to : !has(t->unit, from) ? c->from : NULL;
        t->copy_from[i] = missing ? -1 : (int16_t)node(t->unit, from);
        if (missing && t->age < 10.0f) t->copy_retry = t->age + 1.0f; /* its joints may not be there yet */
        t->copy_to[i] = missing ? -1 : (int16_t)node(t->unit, to);
        if (missing && !c->warned) { c->warned = 1; HF_API(mod)->log(mod, "%s: has NO joint %s, so %s stays still", it->key, missing, c->to); }
    }
    int bound = 0;
    for (int i = 0; i < it->copies_n; i++) bound += t->copy_to[i] >= 0;
    if (t->copy_unit != t->unit) HF_API(mod)->log(mod, "%s: %d of its %d joints follow the game's", it->key, bound, it->copies_n);
    t->copy_unit = t->unit;
}

void CopiesTick(HfMod* mod)
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    if (!alive || !has || !node || !pose || !place) return;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (!t->entity || !t->item->copies_n) continue;
        if (!t->unit || !alive(t->unit)) { t->copy_unit = 0; continue; }
        if (t->copy_unit != t->unit || (t->copy_retry > 0.0f && t->age >= t->copy_retry)) Bind(mod, t, has, node);
        for (int k = 0; k < t->item->copies_n; k++)
        {
            const Copy* c = &t->item->copies[k];
            const float* p = t->copy_from[k] < 0 ? NULL : pose(t->unit, t->copy_from[k]);
            if (p == NULL) continue;
            const float side[3] = {c->mirror == 0 ? -1.0f : 1.0f, c->mirror == 1 ? -1.0f : 1.0f, c->mirror == 2 ? -1.0f : 1.0f};
            float to[16] = {0};
            for (int a = 0; a < 3; a++)
            {
                for (int b = 0; b < 3; b++) to[3 * a + b] = side[a] * side[b] * p[3 * a + b];
                to[9 + a] = c->at[a] + c->scale * side[a] * p[9 + a];
                to[12 + a] = p[12 + a];
            }
            place(t->unit, t->copy_to[k], to);
            t->moved = 1;
        }
    }
}
