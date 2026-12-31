/* The key of a driver, or of who carries it, that digs in. */
#include "works.h"


/* 1 once for each time a key goes down. */
int Pressed(HfMod* mod, int key, int* down)
{
    const int now = KeyDown(key), was = *down;
    *down = now;
    if (now && !was && MenuOpen(mod)) { HF_API(mod)->log(mod, "key %c: a menu is open", key); return 0; }
    return now && !was;
}

static void Stance(HfMod* mod, Track* t, float dt)
{
    const Item* it = t->item;
    if (t->mine || it->worn_sprint > 0.0f)
    {
        char text[80];
        const int worn = it->worn_sprint > 0.0f;
        Body body;
        const int hand = it->hand_stance;
        const int driver = hand ? g_held == t->entity && g_held_type == it->entity && BodyOf(mod,g_body,&body) && !body.record[0x0D] && t->hand_low != 2 : worn ? Worn(mod) == t->entity : Aboard(mod, t->entity), was = t->digs;
        if (!driver) { if (hand || worn) t->dig = 0; t->digs = 0; t->stance_down = 1; }
        else if (Pressed(mod, it->stance_key, &t->stance_down) && !t->flying) t->digs = !t->digs;
        if (hand && !t->digs) t->dig = 0;
        if (t->digs && !was) FlameCue(mod, t, WHEN_DIG);
        if (t->digs != was)
        {
            if (!worn && !hand) ArmsTell(mod, t, t->digs);
            HF_API(mod)->log(mod, "%s: %s", it->key, t->digs ? it->stance : "released");
        }
        snprintf(text, sizeof text, "[%c] %s", it->stance_key, t->digs ? (worn ? "UNBRACE" : "GET UP") : it->stance);
        if (driver) HudKey(0, text, t->digs ? t->dig : 1.0f - t->dig, 1);
    }
    t->dig = t->digs ? fminf(1.0f, t->dig + dt / it->stance_time) : fmaxf(0.0f, t->dig - dt / it->stance_time);
    t->dug = t->dig >= 1.0f;
}

void DriveTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].item->stance_key != 0) Stance(mod, &g_tracks[i], dt);
    BarrageTick(mod, dt);
}
