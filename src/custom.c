/* Shots made by the framework use the visible muzzle and the loaded round's settings. */
#include "works.h"
#include <stdatomic.h>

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

int GunPitch(HfMod* mod, Track* t, const float* launch)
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

int ArcClear(HfMod* mod, const float from[3], const float dir[3], float v, double g, double flight)
{
    float prev[3] = {from[0], from[1], from[2]};
    for (int i = 1; i <= 10; i++)
    {
        double s = 0.92 * flight * (double)i / 10.0;
        float next[3] = {
            (float)(from[0] + dir[0] * (double)v * s),
            (float)(from[1] + dir[1] * (double)v * s),
            (float)(from[2] + dir[2] * (double)v * s - 0.5 * g * s * s)
        };
        float seg[3] = {next[0] - prev[0], next[1] - prev[1], next[2] - prev[2]};
        float len = sqrtf(seg[0] * seg[0] + seg[1] * seg[1] + seg[2] * seg[2]);
        if (len > 0.01f)
        {
            float unit[3] = {seg[0] / len, seg[1] / len, seg[2] / len};
            if (SightRay(mod, prev, unit, len, NULL) >= 0.0f) return 0;
        }
        memcpy(prev, next, sizeof prev);
    }
    return 1;
}

/* The way to throw a round that nothing slows so that it comes down at a point. 0: it does not get there in its lifetime. */
int ArcSolve(const HfProjectileSettings* row, const float from[3], const float at[3], int high, float dir[3], float* flight)
{
    const double dx = at[0]-from[0], dy = at[1]-from[1], dz = at[2]-from[2], r = hypot(dx,dy), g = 9.81 * row->gravity;
    const double v2 = (double)row->velocity * row->velocity, disc = v2*v2 - g*(g*r*r + 2*dz*v2);
    if (!(disc >= 0 && r > .01) || (high && !(g > 0))) return 0;
    const double slope = high ? (v2 + sqrt(disc))/(g*r) : (g*r*r+2*dz*v2)/(r*(v2+sqrt(disc))), flat = 1/hypot(1,slope);
    dir[0] = (float)(dx/r*flat); dir[1] = (float)(dy/r*flat); dir[2] = (float)(slope*flat);
    *flight = (float)(r/(row->velocity*flat));
    return *flight <= row->lifetime*(1-row->lifetime_variance);
}

static int Arc(HfMod* mod, Track* t, float from[3], float dir[3])
{
    const HfApi* hf = HF_API(mod);
    uint32_t type = (uint32_t)RefId(t->item->dug_round);
    const HfProjectileSettings* row = (const HfProjectileSettings*)hf->projectile_row(type);
    if (!row || row->velocity != t->item->arc_speed || !(row->gravity > 0) || row->drag != 0) { State(mod,t,2,"arc refused: check speed, gravity and drag"); return 0; }
    float eye[3], look[3], at[3];
    if (!ViewLook(mod, eye, look)) { memcpy(eye,from,12); memcpy(look,dir,12); }
    if (SightRay(mod,eye,look,1000,at) < 0) for (int k = 0; k < 3; k++) at[k] = eye[k]+look[k]*200; /* the sky */
    const double g = 9.81 * row->gravity;
    int reached = 0;
    for (int high = hypotf(at[0]-from[0], at[1]-from[1]) >= 4; high >= 0; high--)
    {
        float flight;
        if (!ArcSolve(row,from,at,high,dir,&flight)) continue;
        reached = 1;
        if (!ArcClear(mod,from,dir,row->velocity,g,flight)) continue;
        if (GunPitch(mod,t,dir))
        {
            if (!GunMuzzle(mod,t,from,dir)) { State(mod,t,13,"arc refused: muzzle missing after pitch"); return 0; }
            if (!ArcSolve(row,from,at,high,dir,&flight) || !ArcClear(mod,from,dir,row->velocity,g,flight)) continue;
        }
        else if (!t->pitch_warn) { hf->log(mod,"%s: no usable barrel pitch joint",t->item->key); t->pitch_warn=1; }
        t->arc_high = high;
        if (IsJoiner(mod))
        {
            ArcMsg m = {MSG_ARC, t->network, type, ++t->arc_seq, {from[0], from[1], from[2]}, {dir[0], dir[1], dir[2]}, high};
            if (hf->send(mod, HF_TO_HOST, &m, sizeof m) != 0)
            {
                t->arc_no_host = 1; t->arc_key = 0; GunPitch(mod, t, NULL);
                State(mod, t, 10, "arc refused: could not reach host, letting own gun fire");
                return 0;
            }
            t->arc_pending = 1; t->arc_wait = 0.75f;
            return 2;
        }
        int sent = hf->spawn_projectile(mod,type,from,dir);
        if (sent == HF_ACT_WAITING) { t->loading++; State(mod,t,5,"arc waiting for shell, answer 3"); return 0; }
        if (sent != HF_ACT_DONE && sent != HF_ACT_REQUESTED) { State(mod,t,6,"arc refused by game"); return 0; }
        State(mod,t,high ? 1 : 7,high ? "high arc firing" : "low arc firing: too near, overhead blocked or high flight too long");
        t->motion_shots++; t->brace = t->item->brace;
        return 1;
    }
    GunPitch(mod,t,NULL); /* a try that failed may have raised the barrel */
    State(mod,t,reached ? 8 : 4,reached ? "arc refused: path blocked" : "arc refused: no flight to aim point"); return 0;
}

void ArcReply(HfMod* mod, const ArcMsg* m)
{
    if (m->seq & ARC_BARRAGE)
    {
        if (m->status != HF_ACT_DONE && m->status != HF_ACT_REQUESTED) HF_API(mod)->log(mod, "barrage: the host's game refused a shot, answer %d", m->status);
        return;
    }
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || !t->mine || t->network != m->weapon || !t->arc_pending || m->seq != t->arc_seq) continue;
        t->arc_pending = 0; t->arc_wait = 0.0f; t->arc_no_host = 0;
        if (m->status == HF_ACT_DONE || m->status == HF_ACT_REQUESTED)
        {
            int32_t* mag = Magazine(mod, t->entity);
            if (mag && mag[1] > 0) mag[1]--;
            if (mag) t->rounds = mag[1];
            t->loading = 0; t->custom_wait = t->item->arc_every;
            t->motion_shots++; t->brace = t->item->brace;
            State(mod, t, t->arc_high ? 1 : 7, t->arc_high ? "high arc firing" : "low arc firing: too near, overhead blocked or high flight too long");
        }
        else if (m->status == HF_ACT_WAITING)
        {
            t->loading++; t->custom_wait = 0.15f;
            State(mod, t, 5, "arc waiting for shell, answer 3");
        }
        else
        {
            t->custom_wait = 0.15f;
            State(mod, t, 6, "arc refused by game");
        }
        return;
    }
}

void ArcReceive(HfMod* mod, const HfMessageEvent* e)
{
    const HfApi* hf = HF_API(mod);
    if (IsJoiner(mod) || e->bytes != sizeof(ArcMsg)) return;
    ArcMsg m;
    memcpy(&m, e->data, sizeof m);
    for (int k = 0; k < 3; k++) if (!isfinite(m.start[k]) || !isfinite(m.dir[k]) || fabsf(m.start[k]) >= 100000.0f) return;
    float d2 = m.dir[0] * m.dir[0] + m.dir[1] * m.dir[1] + m.dir[2] * m.dir[2];
    if (!(d2 > 0.98f && d2 < 1.02f) || m.type == 0) return;
    Track* t = NULL;
    for (int i = 0; i < MAX_TRACKS; i++)
        if (g_tracks[i].entity != 0 && g_tracks[i].network == m.weapon && g_tracks[i].item->id != 0 &&
            (m.seq & ARC_BARRAGE ? BarrageFires(mod, &g_tracks[i], m.type) : g_tracks[i].item->arc_every > 0.0f && RefId(g_tracks[i].item->dug_round) == m.type)) { t = &g_tracks[i]; break; }
    if (t == NULL) { hf->log(mod, "arc: unknown weapon or round %u ignored", m.type); return; }
    Track* v = TrackOf(t->carrier);
    if (v == NULL)
        for (int i = 0; i < MAX_TRACKS; i++)
            if (g_tracks[i].entity != 0 && g_tracks[i].item->mounts_n > 0 && Carries(mod, g_tracks[i].entity, t->entity)) { v = &g_tracks[i]; break; }
    if (v != NULL)
    {
        const char* loss = ArmLoss(mod, t, v->entity);
        if (loss) { hf->log(mod, "arc: %s weapon %u ignored, %s", t->item->key, t->entity, loss); return; }
    }
    float vpos[3];
    Body vb;
    int have = v != NULL && BodyOf(mod, v->entity, &vb);
    if (have) memcpy(vpos, vb.at, 12);
    else have = v != NULL && v->unit != 0 && Facing(mod, v->unit, vpos, NULL);
    if (!have) { hf->log(mod, "arc: sender vehicle missing for %s", t->item->key); return; }
    float dx = m.start[0] - vpos[0], dy = m.start[1] - vpos[1], dz = m.start[2] - vpos[2];
    if (dx * dx + dy * dy + dz * dz > 3600.0f) { hf->log(mod, "arc: %s start too far from vehicle", t->item->key); return; }
    float inv = 1.0f / sqrtf(d2), dir[3] = {m.dir[0] * inv, m.dir[1] * inv, m.dir[2] * inv};
    int sent = hf->spawn_projectile(mod, m.type, m.start, dir);
    ArcMsg ack = {MSG_ARC_ACK, m.weapon, m.type, m.seq, {0}, {0}, sent};
    hf->send(mod, e->from, &ack, sizeof ack);
}

void CustomTick(HfMod* mod, Track* t, float dt)
{
    Track* v = TrackOf(t->carrier);
    int32_t* mag = t->mine ? Magazine(mod,t->entity) : NULL;
    int sup = atomic_exchange(&t->suppressed, 0);
    if (sup && mag && t->rounds >= 0 && mag[1] < t->rounds)
        mag[1] += (int)fmin(sup,t->rounds-mag[1]);
    if (mag && t->rounds < 0) t->rounds = mag[1];
    t->custom_wait = fmaxf(0,t->custom_wait-dt);
    if (!v || !v->dug) { t->arc_no_host = 0; t->arc_pending = 0; t->arc_wait = 0.0f; }
    if (t->arc_pending)
    {
        t->arc_wait -= dt;
        if (t->arc_wait <= 0.0f)
        {
            t->arc_pending = 0; t->arc_no_host = 1; t->arc_key = 0;
            if (t->pitch_unit) GunPitch(mod, t, NULL);
            State(mod, t, 10, "arc refused: host did not answer, letting own gun fire");
            return;
        }
    }
    const int on = v && v->dug && Aboard(mod,v->entity) && !t->arc_no_host && t->mine;
    if (sup > 0 && on && t->arc_key == 0)
    {
        int k1 = KeyDown(1), k2 = KeyDown(2);
        if (k1 && k2)
        {
            int left = 0;
            for (int i = 0; i < v->item->mounts_n; i++) if (RefId(v->item->mounts[i].ref) == t->item->entity) left = v->item->mounts[i].slot == 0;
            t->arc_key = left ? 2 : 1;
        }
        else if (k1 || k2) t->arc_key = k1 ? 1 : 2;
    }
    if (!on || !t->arc_key || !KeyDown(t->arc_key))
    {
        if (t->pitch_unit && t->barrage_left == 0) GunPitch(mod,t,NULL);
        t->arc_key = 0; t->loading = 0;
        if (!t->arc_no_host) State(mod,t,0,"fire ended");
        return;
    }
    if (t->barrage_left > 0) return; /* the barrage has the gun */
    if (MenuOpen(mod)) { State(mod,t,9,"fire refused: menu open"); return; }
    if (t->arc_pending) return;
    if (!mag || mag[1] <= 0) { State(mod,t,11,"fire refused: no rounds"); return; }
    if (t->loading >= 30) { State(mod,t,12,"fire refused: shell still loading after 30 tries"); return; }
    if (t->custom_wait > 0) return;
    float from[3], dir[3];
    if (!GunMuzzle(mod,t,from,dir)) { State(mod,t,13,"fire refused: muzzle missing"); return; }
    int sent = Arc(mod,t,from,dir);
    if (sent == 1) { mag[1]--; t->rounds = mag[1]; t->loading = 0; t->custom_wait = t->item->arc_every; }
    else if (sent == 0) t->custom_wait = .15f;
}
