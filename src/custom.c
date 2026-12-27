/* Shots made by the framework use the visible muzzle and the loaded round's settings. */
#include "works.h"

static const char* MuzzleName(HfMod* mod, const Track* t)
{
    const char* joint = FireJoint(t->item);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    if (!alive || !has || !t->unit || !alive(t->unit)) return NULL;
    if (joint) return has(t->unit,JointId(mod,joint)) ? joint : NULL;
    static const char* const ends[] = {"barrel_01_muzzle","muzzle","attach_muzzle"};
    for (unsigned i=0;i<sizeof ends/sizeof ends[0];i++) if (has(t->unit,JointId(mod,ends[i]))) return ends[i];
    return NULL;
}

int GunMuzzle(HfMod* mod, const Track* t, float from[3], float dir[3])
{
    const char* joint = MuzzleName(mod,t);
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    if (!joint) return 0;
    uint32_t name = JointId(mod,joint);
    if (!t->unit || !alive || !has || !node || !world || !alive(t->unit) || !has(t->unit, name)) return 0;
    const float* p = world(t->unit, node(t->unit, name));
    if (!p) return 0;
    float length = hypotf(hypotf(p[4], p[5]), p[6]);
    if (!(length > .01f) || !isfinite(length)) return 0;
    for (int k = 0; k < 3; k++) { from[k] = p[12+k]; dir[k] = p[4+k] / length; if (!isfinite(from[k])) return 0; }
    return 1;
}

static void State(HfMod* mod, Track* t, int state, const char* reason)
{
    if (state != t->custom_state) HF_API(mod)->log(mod, "%s: %s", t->item->key, reason);
    t->custom_state = state;
}

static int Pitch(HfMod* mod, Track* t, const float* launch)
{
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    if (!place || !alive || !t->unit || !alive(t->unit)) return 0;
    if (!launch)
    {
        if (t->pitch_unit == t->unit) { place(t->unit,t->pitch_node,t->pitch_rest); t->moved = 1; }
        t->pitch_unit = 0;
        return 0;
    }
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    uint32_t name = JointId(mod,"traverse");
    if (!has || !node || !local || !world || !has(t->unit,name)) return 0;
    int n = (int)node(t->unit,name);
    const float* p = world(t->unit,n);
    if (!p) return 0;
    float before[16], goal[16], out[16], from[16] = {0};
    memcpy(before,p,sizeof before); memcpy(goal,p,sizeof goal);
    if (!(p = local(t->unit,n))) return 0;
    memcpy(from,p,15*sizeof(float));
    if (t->pitch_unit != t->unit) { memcpy(t->pitch_rest,from,sizeof from); t->pitch_unit=t->unit; t->pitch_node=n; }
    /* Match elevation about a horizontal axis through the barrel mount. */
    float flat=hypotf(before[4],before[5]);
    if (!(flat > .001f)) return 0;
    float ax=before[5]/flat, ay=-before[4]/flat;
    float angle=atan2f(launch[2],hypotf(launch[0],launch[1]))-atan2f(before[6],flat);
    float c=cosf(angle), s=sinf(angle);
    for (int k=0;k<12;k+=4)
    {
        float x=before[k], y=before[k+1], z=before[k+2], dot=ax*x+ay*y;
        goal[k]=x*c+ay*z*s+ax*dot*(1-c);
        goal[k+1]=y*c-ax*z*s+ay*dot*(1-c);
        goal[k+2]=z*c+(ax*y-ay*x)*s;
    }
    if (!MuzzlePose(goal,before,from,out)) return 0;
    place(t->unit,n,out); t->moved=1; UnitsApply(mod);
    return 1;
}

static int Arc(HfMod* mod, Track* t, float from[3], float dir[3])
{
    const HfApi* hf = HF_API(mod);
    uint32_t type = (uint32_t)RefId(t->item->dug_round);
    const HfProjectileSettings* row = (const HfProjectileSettings*)hf->projectile_row(type);
    if (!row || row->velocity != t->item->arc_speed || !(row->gravity > 0) || row->drag != 0) { State(mod,t,2,"arc refused: check speed, gravity and drag"); return 0; }
    float eye[3], look[3], at[3];
    if (!ViewLook(mod, eye, look)) { memcpy(eye,from,12); memcpy(look,dir,12); }
    if (SightRay(mod,eye,look,1000,at) < 0) { State(mod,t,3,"arc refused: no aim point"); return 0; }
    double dx = at[0]-from[0], dy = at[1]-from[1], dz = at[2]-from[2], r = hypot(dx,dy);
    double g = 9.81 * row->gravity, v2 = row->velocity * row->velocity, disc = v2*v2 - g*(g*r*r + 2*dz*v2);
    if (!(disc >= 0 && r > .01)) { State(mod,t,4,"arc refused: no flight to aim point"); return 0; }
    for (int high = r >= 4; high >= 0; high--)
    {
        double slope = high ? (v2 + sqrt(disc))/(g*r) : (g*r*r+2*dz*v2)/(r*(v2+sqrt(disc)));
        double flat = 1/hypot(1,slope), flight = r/(row->velocity*flat);
        dir[0] = (float)(dx/r*flat); dir[1] = (float)(dy/r*flat); dir[2] = (float)(slope*flat);
        if (flight > row->lifetime*(1-row->lifetime_variance) || SightRay(mod,from,dir,(float)fmin(12,r),NULL) >= 0) continue;
        if (Pitch(mod,t,dir))
        {
            if (!GunMuzzle(mod,t,from,dir)) { State(mod,t,13,"arc refused: muzzle missing after pitch"); return 0; }
            dx=at[0]-from[0]; dy=at[1]-from[1]; dz=at[2]-from[2]; r=hypot(dx,dy);
            disc=v2*v2-g*(g*r*r+2*dz*v2);
            if (!(disc>=0 && r>.01)) { State(mod,t,4,"arc refused: no flight from raised muzzle"); return 0; }
            slope=high ? (v2+sqrt(disc))/(g*r) : (g*r*r+2*dz*v2)/(r*(v2+sqrt(disc)));
            flat=1/hypot(1,slope);
            dir[0]=(float)(dx/r*flat); dir[1]=(float)(dy/r*flat); dir[2]=(float)(slope*flat);
            if (SightRay(mod,from,dir,(float)fmin(12,r),NULL)>=0) continue;
        }
        else if (!t->pitch_warn) { hf->log(mod,"%s: no usable barrel pitch joint",t->item->key); t->pitch_warn=1; }
        int sent = hf->spawn_projectile(mod,type,from,dir);
        if (sent == HF_ACT_WAITING) { t->loading++; State(mod,t,5,"arc waiting for shell, answer 3"); return 0; }
        if (sent != HF_ACT_DONE && sent != HF_ACT_REQUESTED) { State(mod,t,6,"arc refused by game"); return 0; }
        State(mod,t,high ? 1 : 7,high ? "high arc firing" : "low arc firing: too near, overhead blocked or high flight too long");
        t->motion_shots++; t->brace = t->item->brace;
        return 1;
    }
    State(mod,t,8,"arc refused: path blocked or shell expires early"); return 0;
}

/* Wwise event ids use its lowercase FNV-1 short id. */
static uint32_t LoopEvent(int start)
{
    const char* p = start ? "wep_combat_walker_flamethrower_fire_loop_play" : "wep_combat_walker_flamethrower_fire_loop_stop";
    uint32_t id = 2166136261u;
    while (*p) id = id*16777619u ^ (unsigned char)*p++;
    return id;
}

void SprayOff(HfMod* mod, Track* t)
{
    const HfApi* hf = HF_API(mod);
    if (t->spray_effect && !hf->stop_effect(mod,t->spray_effect,HF_EFFECT_STOP)) hf->log(mod,"%s: flame stop refused",t->item->key);
    if (t->spray_sound && !UnitSound(mod,t->unit,LoopEvent(0))) hf->log(mod,"%s: sound stop refused",t->item->key);
    t->spray_effect = t->spray_sound = 0;
    t->spray_tick = 0;
}

static int BurnCone(HfMod* mod, Track* t, const Swap* s, const float from[3], const float dir[3])
{
    const HfApi* hf = HF_API(mod);
    HfFn_QueueDamage hit = hf_fn_QueueDamage(mod);
    HfFn_DamageInfoOf vanilla = hf_fn_DamageInfoOf(mod);
    uint32_t id = (uint32_t)RefId(s->spray_damage);
    const HfDamageInfo* damage = s->spray_damage.item ? (const HfDamageInfo*)hf->damage_row(id) : vanilla ? vanilla(id) : NULL;
    const HfCombatQueues* queues = hf_global_CombatQueues(mod);
    if (!hit || !damage || damage->id != id || damage->standard_damage <= 0 || !queues) return -1;
    HfFoundEntity found[32];
    int count = 0;
    for (unsigned side = HF_FIND_HOSTILE; side <= HF_FIND_FRIENDLY; side <<= 1)
    {
        HfEntityQuery q = {.size=sizeof q,.sides=side,.radius=s->range,.centre={from[0],from[1],from[2]}};
        uint32_t n = hf->find_entities(mod,&q,found,32);
        for (uint32_t i = 0; i < n && i < 32; i++)
        {
            const HfFoundEntity* f = found+i;
            if (!f->unit || f->health <= 0 || f->entity == g_body || f->entity == t->entity || f->entity == t->carrier) continue;
            float ray[3], along = 0, pos[3];
            for (int k = 0; k < 3; k++) ray[k] = f->position[k]-from[k];
            ray[2] += .7f;
            float length = hypotf(hypotf(ray[0],ray[1]),ray[2]);
            if (!(length > .05f && length <= s->range)) continue;
            for (int k = 0; k < 3; k++) { ray[k] /= length; along += dir[k]*ray[k]; }
            if (along < .94f) continue;
            uint32_t unit = 0, actor = UINT32_MAX;
            if (GunCast(mod,from,ray,length+1,pos,&unit,&actor) < 0 || unit != f->unit || actor == UINT32_MAX) continue;
            if (queues->damage_count >= 4096 || !hf->apply_status(mod,f->entity,HF_STATUS_BURNING_HEAVY,100)) return -1;
            hit(NULL,2,0,f->entity,(uint32_t)damage->standard_damage,1,t->network,t->network,0,0,0,0,0,ray,pos,actor,9,0,1);
            count++;
        }
    }
    return count;
}

static void Spray(HfMod* mod, Track* t, int32_t* mag, float dt)
{
    const Swap* s = &t->item->swaps[t->picked];
    float from[3], dir[3];
    if (!GunMuzzle(mod,t,from,dir)) { SprayOff(mod,t); State(mod,t,13,"stream refused: muzzle missing"); return; }
    if (t->spray_paid <= 0 && mag[1] < s->cost) { SprayOff(mod,t); State(mod,t,11,"stream ended: not enough rounds"); return; }
    if (!t->spray_effect)
    {
        HfEffect fx = {.size=sizeof fx,.particles=HF_API(mod)->resource_hash("content/effects/fac_helldivers/weapon/support_weapons/flamethrower_fire_35_thick"),.entity=t->entity,.node=MuzzleName(mod,t)};
        if (!(t->spray_effect = HF_API(mod)->play_effect(mod,&fx))) { State(mod,t,14,"stream refused: flame effect unavailable"); return; }
        t->spray_sound = UnitSound(mod,t->unit,LoopEvent(1)) != 0;
        HF_API(mod)->log(mod,"%s: stream started, effect %u, sound %s",t->item->key,t->spray_effect,t->spray_sound ? "playing" : "refused");
        t->custom_state = 15;
    }
    if (t->spray_paid <= 0) { mag[1] -= s->cost; t->spray_paid += s->every; }
    t->spray_paid -= dt;
    if ((t->spray_tick -= dt) <= 0)
    {
        int n = BurnCone(mod,t,s,from,dir);
        if (n < 0 && !t->spray_bad) HF_API(mod)->log(mod,"%s: stream hit refused, check damage row, queue and status",t->item->key);
        t->spray_bad = n < 0;
        t->spray_tick += .1f;
    }
}

void CustomTick(HfMod* mod, Track* t, float dt)
{
    Track* v = TrackOf(t->carrier);
    int32_t* mag = t->mine ? Magazine(mod,t->entity) : NULL;
    if (t->suppressed && mag && t->rounds >= 0 && mag[1] < t->rounds)
        mag[1] += (int)fmin(t->suppressed,t->rounds-mag[1]);
    t->suppressed = 0;
    t->custom_wait = fmaxf(0,t->custom_wait-dt);
    if (t->pitch_unit && (!v || !v->dug || !KeyDown(1))) Pitch(mod,t,NULL);
    const int spray = t->item->swaps[t->picked].range > 0;
    const int on = spray ? (v ? Aboard(mod,v->entity) : g_held == t->entity) : v && v->dug && Aboard(mod,v->entity);
    if ((!spray || !on || !KeyDown(1) || MenuOpen(mod) || !mag || !t->mine || IsJoiner(mod)) && t->spray_effect) SprayOff(mod,t);
    if ((!spray && !t->item->arc_every) || !on || !KeyDown(1))
    { State(mod,t,0,"fire ended"); t->loading = 0; return; }
    if (MenuOpen(mod)) { State(mod,t,9,"fire refused: menu open"); return; }
    if (IsJoiner(mod) || !t->mine) { State(mod,t,10,"fire refused: host driver required"); return; }
    if (spray && mag) { Spray(mod,t,mag,dt); return; }
    if (!mag || mag[1] <= 0) { State(mod,t,11,"fire refused: no rounds"); return; }
    if (t->loading >= 30) { State(mod,t,12,"fire refused: shell still loading after 30 tries"); return; }
    if (t->custom_wait > 0) return;
    float from[3], dir[3];
    if (!GunMuzzle(mod,t,from,dir)) { State(mod,t,13,"fire refused: muzzle missing"); return; }
    if (Arc(mod,t,from,dir)) { mag[1]--; t->loading = 0; t->custom_wait = t->item->arc_every; }
    else t->custom_wait = .15f;
}
