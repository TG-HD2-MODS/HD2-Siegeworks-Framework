/* A small panel in the game's own look: which round each arm has, what is left for the jets, and a warning before a big strike.
 * It is drawn on the render thread, from a copy. */
#include "works.h"

#define YELLOW HF_RGBA(255, 233, 0, 255)
#define WHITE HF_RGBA(255, 255, 255, 255)
#define GREY HF_RGBA(150, 150, 150, 255)
#define BACK HF_RGBA(0, 0, 0, 120)
#define KEEP 0.15f /* seconds a line stays without being said again */

typedef struct View { char arm[2][80], warning[64]; float changing[2], fuel, fuel_for, warn_for; int arm_on[2], heat_on[2], key_on[2]; char hot[2][32], key[2][96]; float heat[2], key_share[2]; int locked[2], ready[2], marks_n; float marks[MAX_LOCKS][2], marks_for; } View;
static View g_view, g_panel;
static char g_lock;
static int g_screen, g_open;
static void Lock(void) { while (__atomic_test_and_set(&g_lock, __ATOMIC_ACQUIRE)) { } }
static void Unlock(void) { __atomic_clear(&g_lock, __ATOMIC_RELEASE); }

void HudArm(int side, const char* name, float changing)
{
    Lock();
    snprintf(g_view.arm[side], sizeof g_view.arm[side], "%s", name);
    g_view.changing[side] = changing;
    g_view.arm_on[side] = 1;
    Unlock();
}
void HudClear(void) { Lock(); memset(&g_view, 0, sizeof g_view); memset(&g_panel, 0, sizeof g_panel); Unlock(); }
void HudFuel(float share) { Lock(); g_view.fuel = share; g_view.fuel_for = KEEP; Unlock(); }
void HudHeat(int side, const char* name, float share, int locked)
{
    Lock();
    snprintf(g_view.hot[side], sizeof g_view.hot[side], "%s", name);
    g_view.heat[side] = share; g_view.locked[side] = locked; g_view.heat_on[side] = 1;
    Unlock();
}
void HudKey(int row, const char* text, float share, int ready)
{
    Lock();
    snprintf(g_view.key[row], sizeof g_view.key[row], "%s", text);
    g_view.key_share[row] = share; g_view.ready[row] = ready; g_view.key_on[row] = 1;
    Unlock();
}
void HudMarks(int n, float (*at)[2])
{
    Lock();
    memcpy(g_view.marks, at, (size_t)n * sizeof g_view.marks[0]);
    g_view.marks_n = n; g_view.marks_for = KEEP;
    Unlock();
}
void HudWarn(const char* text, float seconds) { Lock(); snprintf(g_view.warning, sizeof g_view.warning, "%s", text); g_view.warn_for = seconds; Unlock(); }

static void Bar(const HfDraw* d, float x, float y, float wide, float share, HfColour colour)
{
    d->rect(x, y, x + wide, y + 6.0f, HF_RGBA(255, 255, 255, 40), 0, 0.0f);
    d->rect(x, y, x + wide * (share < 0.0f ? 0.0f : share > 1.0f ? 1.0f : share), y + 6.0f, colour, 0, 0.0f);
}

/* Keep longer gear names inside the panel, including translated labels. */
static void Label(const HfDraw* d, float x, float y, const char* text, float size, float room, HfColour colour)
{
    const float width = d->text_width(text, size, HF_FACE_TITLE);
    if (width > room) size *= room / width;
    d->text(x, y, text, size, HF_FACE_TITLE, HF_ALIGN_CENTRE, colour);
}

static int Draw(void* user, const HfDraw* d, const HfInput* in, float dt)
{
    (void)user; (void)dt;
    View v;
    if (in->closing) return 0;
    Lock();
    v = g_panel;
    Unlock();
    /* Keep the lower centre free for pickup and vehicle prompts. Stack status at the left edge. */
    const float mid = d->width * 0.5f, centre = 216.0f, x = centre - 130.0f;
    for (int side = 0; side < 2; side++)
    {
        if (!v.arm_on[side]) continue;
        const float y = 454.0f + 80.0f * side;
        int busy = v.changing[side] > 0.0f;
        d->rect(x, y - 17.0f, x + 260.0f, y + 17.0f, BACK, 0, 0.0f);
        d->rect(side == 0 ? x : x + 257.0f, y - 17.0f, side == 0 ? x + 3.0f : x + 260.0f, y + 17.0f, YELLOW, 0, 0.0f);
        Label(d, centre, y, v.arm[side], 19.0f, 246.0f, busy ? GREY : WHITE);
        if (busy) Bar(d, x + 3.0f, y + 11.0f, 254.0f, 1.0f - v.changing[side], YELLOW);
    }
    for (int side = 0; side < 2; side++)
    {
        if (!v.heat_on[side]) continue;
        const float y = 454.0f + 80.0f * side, h = v.heat[side];
        const HfColour colour = v.locked[side] || h > 0.85f ? HF_RGBA(255, 70, 50, 255) : h > 0.55f ? HF_RGBA(255, 150, 40, 255) : HF_RGBA(255, 233, 160, 255);
        Label(d, centre, y + 31.0f, v.locked[side] ? "VENTING" : v.hot[side], 15.0f, 260.0f, v.locked[side] || h > 0.85f ? colour : WHITE);
        Bar(d, x, y + 44.0f, 260.0f, h, colour);
    }
    for (int row = 0; row < 2; row++)
    {
        if (!v.key_on[row]) continue;
        const float at = 412.0f - 38.0f * (float)row;
        d->rect(centre - 170.0f, at - 16.0f, centre + 170.0f, at + 16.0f, BACK, 0, 0.0f);
        Label(d, centre, at, v.key[row], 18.0f, 328.0f, v.ready[row] ? WHITE : GREY);
        if (v.key_share[row] < 1.0f) Bar(d, centre - 170.0f, at + 10.0f, 340.0f, v.key_share[row], YELLOW);
    }
    for (int i = 0; i < v.marks_n && v.marks_for > 0.0f; i++)
    {
        const float x = mid + v.marks[i][0], at = 540.0f + v.marks[i][1];
        d->rect(x - 17.0f, at - 17.0f, x + 17.0f, at + 17.0f, HF_RGBA(255, 233, 0, 30), YELLOW, 2.0f);
    }
    if (v.fuel_for > 0.0f)
    {
        d->text(centre, 610.0f, "JUMP JETS", 15.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, WHITE);
        Bar(d, centre - 90.0f, 623.0f, 180.0f, v.fuel, v.fuel < 0.25f ? HF_RGBA(255, 110, 100, 255) : YELLOW);
    }
    if (v.warn_for > 0.0f)
    {
        char left[96];
        snprintf(left, sizeof left, "%s  %.0f", v.warning, (double)ceilf(v.warn_for));
        float wide = d->text_width(left, 30.0f, HF_FACE_TITLE) + 60.0f;
        d->rect(mid - wide * 0.5f, 214.0f, mid + wide * 0.5f, 262.0f, HF_RGBA(0, 0, 0, 170), YELLOW, 2.0f);
        d->text(mid, 238.0f, left, 30.0f, HF_FACE_TITLE, HF_ALIGN_CENTRE, YELLOW);
    }
    return 1;
}

void HudAdd(const HfApi* hf, HfMod* mod)
{
    HfScreen s = {.size = sizeof s, .name = "Siegeworks panel", .draw = Draw};
    g_screen = hf->add_screen(mod, &s);
    if (g_screen <= 0) hf->log(mod, "panel: NOT there: %s", hf->last_log(mod));
    else hf->log(mod, "panel: left side, x 46-386, y 358-629");
}

void HudTick(HfMod* mod, float dt)
{
    int want;
    Lock();
    g_view.marks_for -= dt;
    g_view.fuel_for -= dt;
    g_view.warn_for -= dt;
    /* Publish one complete tick. Only weapons still offered next tick will renew their rows. */
    g_panel = g_view;
    want = g_view.marks_for > 0.0f || g_view.fuel_for > 0.0f || g_view.warn_for > 0.0f;
    for (int i = 0; i < 2; i++)
    {
        want |= g_view.arm_on[i] || g_view.heat_on[i] || g_view.key_on[i];
        g_view.arm_on[i] = g_view.heat_on[i] = g_view.key_on[i] = 0;
    }
    Unlock();
    if (g_screen <= 0 || want == g_open) return;
    g_open = want;
    HF_API(mod)->screen_show(mod, g_screen, want);
}
