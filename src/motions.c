/* Joint angles are kept in turns; slides are a share of the distance from rest. */
#include "works.h"
#include <stdatomic.h>

/* The first nine floats are the directions of the three local axes. Start with the
 * largest quaternion component so half turns work as well as small rotations. */
static void RestRotation(const float* pose, Joint* joint)
{
    float p[9], *q = joint->rest;
    for (int i = 0; i < 3; i++)
    {
        const float* axis = pose + i*3;
        float length = sqrtf(axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2]);
        if (fabsf(length-1) > .00001f) joint->scaled_axes = 1;
        joint->scale[i] = pose[12+i]*length;
        for (int k = 0; k < 3; k++) p[3*i+k] = length > 0 ? axis[k]/length : (float)(i == k);
    }
    float trace = p[0] + p[4] + p[8];
    if (trace > 0)
    {
        float s = 2 * sqrtf(1 + trace);
        q[0] = (p[5]-p[7])/s; q[1] = (p[6]-p[2])/s; q[2] = (p[1]-p[3])/s; q[3] = s/4;
    }
    else
    {
        int i = p[0] > p[4] ? 0 : 1;
        if (p[8] > p[4*i]) i = 2;
        int j = (i+1)%3, k = (i+2)%3;
        float s = 2 * sqrtf(1 + p[4*i] - p[4*j] - p[4*k]);
        q[i] = s/4; q[j] = (p[3*i+j]+p[3*j+i])/s; q[k] = (p[3*i+k]+p[3*k+i])/s; q[3] = (p[3*j+k]-p[3*k+j])/s;
    }
}

static void Bind(HfMod* mod, Track* t)
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(mod);
    t->retry = 0;
    for (int i = 0; i < t->item->motions_n; i++)
    {
        Motion* m = &t->item->motions[i];
        Joint* j = &t->joints[i];
        if (t->motion_unit == t->unit && j->node != -2) continue;
        *j = (Joint){.node = -1, .written = NAN};
        int k = 0;
        while (k < i && strcmp(t->item->motions[k].joint, m->joint)) k++;
        if (k < i) { *j = t->joints[k]; continue; } /* read a shared joint just once */
        const float* p = NULL;
        if (has && node && pose)
        {
            uint32_t name = JointId(mod, m->joint);
            if (!has(t->unit, name))
            {
                if (!m->warned) HF_API(mod)->log(mod, "%s: has NO joint %s", t->item->key, m->joint);
                m->warned = 1;
                continue;
            }
            j->node = (int)node(t->unit, name);
            p = pose(t->unit, j->node);
        }
        if (!p)
        {
            if (!m->unavailable) HF_API(mod)->log(mod, "%s: cannot read joint %s yet, retrying", t->item->key, m->joint);
            m->unavailable = t->retry = 1;
            j->node = -2;
            continue;
        }
        memcpy(j->at, p+9, sizeof j->at);
        RestRotation(p, j);
    }
    /* A visibility motion writes the full scale for its joint, whichever line came first. */
    for (int i = 0; i < t->item->motions_n; i++) if (t->item->motions[i].kind >= COUNTS)
        for (int k = 0; k < t->item->motions_n; k++)
            if (t->joints[k].node == t->joints[i].node) t->joints[k].scaled_axes = 0;
    t->motion_unit = t->unit;
}

static void Ramp(Joint* j, float rate, float goal, float seconds, float dt)
{
    if (dt <= 0) return;
    float before = j->speed;
    float time = fabsf(goal-before) * seconds;
    j->speed = dt >= time ? goal : before + copysignf(dt/seconds, goal-before);
    float ramp = fminf(time, dt);
    j->value = fmodf(j->value + rate*((before+j->speed)*0.5f*ramp + goal*(dt-ramp)), 1);
}

static void Advance(const Motion* m, Joint* j, int shots, float firing, float dt)
{
    if (m->kind == SPINS)
    {
        Ramp(j, m->amount, 1, m->out, firing);
        Ramp(j, m->amount, 0, m->back, dt-firing);
    }
    else if (m->kind == SWAYS) /* side to side about its rest: `amount` degrees each way, `out` times a second. `speed` is how far it is under way */
    {
        const float goal = firing > 0.0f ? 1.0f : 0.0f;
        j->speed += fmaxf(-dt * 5.0f, fminf(dt * 5.0f, goal - j->speed));
        j->elapsed = j->speed > 0.0f ? fmodf(j->elapsed + dt * m->out, 1.0f) : 0.0f;
        j->value = m->amount / 360.0f * j->speed * sinf(6.2831853f * j->elapsed);
    }
    else if (m->kind == STEPS)
    {
        if (shots)
        {
            j->travel += j->start - j->value + shots*m->amount/360;
            j->start = j->value; j->elapsed = 0;
        }
        if (j->travel == 0) return;
        j->elapsed += dt;
        float x = fminf(1, j->elapsed/m->out);
        j->value = j->start + j->travel*x*x*(3-2*x);
        if (x == 1) { j->start = j->value = fmodf(j->value, 1); j->travel = 0; }
    }
    else
    {
        if (shots) { j->start = j->value; j->elapsed = 0; j->travel = 1; }
        if (j->travel == 0) return;
        j->elapsed += dt;
        if (j->elapsed < m->out) j->value = j->start + (1-j->start)*j->elapsed/m->out;
        else if (j->elapsed < m->out+m->back) j->value = 1-(j->elapsed-m->out)/m->back;
        else { j->value = 0; j->travel = 0; }
    }
}

/* The joint shows which round is picked: always onward to the next one, also from the last back to the first. */
static void Pick(const Motion* m, Joint* j, int picked, float seconds, float dt)
{
    float to = fmodf(picked*m->amount/360, 1);
    if (isnan(j->written)) { j->value = j->start = to; j->speed = (float)picked; j->travel = 0; return; }
    if (j->speed != (float)picked)
    {
        j->speed = (float)picked;
        j->start = fmodf(j->value, 1); j->elapsed = 0;
        j->travel = to - j->start;
        if (j->travel*m->amount < 0) j->travel += copysignf(1, m->amount);
    }
    if (j->travel == 0) return;
    j->elapsed += dt;
    float x = seconds > 0 ? fminf(1, j->elapsed/seconds) : 1;
    j->value = j->start + j->travel*x*x*(3-2*x);
    if (x == 1) { j->start = j->value = to; j->travel = 0; }
}

static void Write(HfMod* mod, uint32_t unit, const Motion* m, Joint* j)
{
    if (m->kind <= OPENS)
    {
        float half = j->value*3.14159265f, s = sinf(half), c = cosf(half);
        int a = m->axis, b = (a+1)%3, d = (a+2)%3;
        const float* r = j->rest;
        float q[4]; /* rest times a turn about the joint's own axis */
        q[a] = r[a]*c+r[3]*s; q[b] = r[b]*c+r[d]*s; q[d] = r[d]*c-r[b]*s; q[3] = r[3]*c-r[a]*s;
        HfFn_UnitSetLocalRotation set = hf_fn_UnitSetLocalRotation(mod);
        if (set) set(unit, j->node, q);
        /* Rotation keeps the separate scale. Restore any stretch formerly in the rotation rows. */
        if (j->scaled_axes && isnan(j->written))
        {
            HfFn_UnitSetLocalScale scale = hf_fn_UnitSetLocalScale(mod);
            if (scale) scale(unit, j->node, j->scale);
        }
    }
    else if (m->kind == KICKS || m->kind == DIGS)
    {
        float p[3];
        for (int k = 0; k < 3; k++) p[k] = j->at[k]+m->offset[k]*j->value;
        HfFn_UnitSetLocalPosition set = hf_fn_UnitSetLocalPosition(mod);
        if (set) set(unit, j->node, p);
    }
    else
    {
        float scale[3] = {j->scale[0]*j->value, j->scale[1]*j->value, j->scale[2]*j->value};
        HfFn_UnitSetLocalScale set = hf_fn_UnitSetLocalScale(mod);
        if (set) set(unit, j->node, scale);
    }
    j->written = j->value;
}

void MotionsTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (!t->entity || (!t->item->motions_n && !t->item->flames_n)) continue;
        int shots = atomic_exchange(&t->motion_shots, 0);
        if (shots)
        {
            float gap = t->firing_window && shots == 1 ? t->motion_age : 0;
            t->firing_window = fminf(1, fmaxf(0.25f, 2*gap)); t->motion_age = 0;
        }
        float firing = fminf(dt, fmaxf(0, t->firing_window-t->motion_age));
        t->motion_age += dt;
        if (!t->item->motions_n) continue;
        if (t->item->opens)
        {
            HfFn_WeaponReloadBusy busy = hf_fn_WeaponReloadBusy(mod);
            t->reload_time = busy && busy(0, t->entity) ? t->reload_time + dt : 0;
        }
        if (!t->unit) { t->motion_unit = 0; continue; }
        if ((t->unit_retry -= dt) > 0) continue;
        t->unit_retry = 0;
        HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
        if (!alive)
        {
            if (!t->item->unit_warned) HF_API(mod)->log(mod, "%s: UnitFromHandle unavailable, retrying", t->item->key);
            t->item->unit_warned = 1;
            t->unit_retry = 1;
            continue;
        }
        if (!alive(t->unit)) { t->motion_unit = 0; continue; }
        int again = (t->refresh += dt) >= 1;
        if (t->motion_unit != t->unit || (again && t->retry)) { Bind(mod, t); t->refresh = 0; }
        if (again) t->refresh = 0;
        int rounds = -1, read = 0;
        for (int k = 0; k < t->item->motions_n; k++)
        {
            const Motion* m = &t->item->motions[k];
            Joint* j = &t->joints[k];
            if (j->node < 0) continue;
            if (m->kind == COUNTS)
            {
                if (!read) { int32_t* row = Magazine(mod, t->entity); rounds = row ? row[1] : Supplies(mod, t->entity); if (rounds < 0) rounds = t->item->feeds_n ? t->item->feeds_n - t->fed : -1; read = 1; }
                j->value = rounds < 0 || rounds >= m->amount ? 1 : 0.001f;
            }
            else if (m->kind == TURNS) Pick(m, j, t->picked, t->item->swap_time, dt);
            else if (m->kind == DIGS) j->value = t->dig * t->dig * (3 - 2 * t->dig);
            else if (m->kind == JETS) j->value = t->flying ? 1 : 0.001f;
            else if (m->kind == OPENS)
            {
                float edge = fminf(t->reload_time-m->out, m->back-t->reload_time);
                float x = fmaxf(0, fminf(1, edge/.15f));
                j->value = m->amount/360 * x*x*(3-2*x);
            }
            else Advance(m, j, shots, firing, dt);
            if (again || j->value != j->written) { Write(mod, t->unit, m, j); t->moved = 1; }
        }
    }
}
