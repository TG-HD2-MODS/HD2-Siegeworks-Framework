/* gear.txt: a line opens an item (`round KEY BASE`), the lines after it say what is different. Anything that is not understood
 * refuses the whole file, with the line. */
#include "works.h"
#include <float.h>

Item* g_items[MAX_ITEMS];
int g_item_count;
Gear g_gear[MAX_GEAR];
int g_gear_count;

#define MAX_WORDS 24
typedef struct Line { char* word[MAX_WORDS]; int n, at; const Gear* gear; int first; char* why; size_t why_size; } Line;

static int Refuse(Line* l, const char* text, const char* what)
{
    if (l->why[0] == 0) snprintf(l->why, l->why_size, "line %d: %s %s", l->at, text, what);
    return 0;
}

/* Splits a line where it stands. "..." is one word. 0: a quote that never ends or too many words. */
static int Split(char* s, Line* l)
{
    l->n = 0;
    for (;;)
    {
        while (*s == ' ' || *s == '\t' || *s == '\r') s++;
        if (*s == 0 || *s == '#') return 1;
        if (l->n == MAX_WORDS) return 0;
        if (*s == '"')
        {
            l->word[l->n++] = ++s;
            while (*s != 0 && *s != '"') s++;
            if (*s == 0) return 0;
            *s++ = 0;
            if (*s != 0 && *s != ' ' && *s != '\t' && *s != '\r') return 0;
        }
        else
        {
            l->word[l->n++] = s;
            while (*s != 0 && *s != ' ' && *s != '\t' && *s != '\r') s++;
            if (*s == 0) return 1;
            *s++ = 0;
        }
    }
}

static int Number(Line* l, int i, double low, double high, double* out)
{
    char* end;
    if (i >= l->n) return Refuse(l, "a number is missing after", l->word[0]);
    double v = strtod(l->word[i], &end);
    if (end == l->word[i] || *end != 0 || !(v >= low && v <= high)) return Refuse(l, "not a number that fits:", l->word[i]);
    *out = v;
    return 1;
}
static int Floats(Line* l, int from, int count, double low, double high, float* out)
{
    double v;
    for (int i = 0; i < count; i++) { if (!Number(l, from + i, low, high, &v)) return 0; out[i] = (float)v; }
    return 1;
}
static int Text(Line* l, int i, char* out, size_t size)
{
    if (i >= l->n || l->word[i][0] == 0) return Refuse(l, "a text is missing after", l->word[0]);
    if (strlen(l->word[i]) >= size) return Refuse(l, "too long:", l->word[i]);
    strcpy(out, l->word[i]);
    return 1;
}

/* The NAME=NUMBER words behind a model's event. */
static int Variables(Line* l, Look* k)
{
    for (int i = 9; i < l->n; i++)
    {
        char* is = strchr(l->word[i], '='), *end = NULL;
        const float value = is != NULL ? strtof(is + 1, &end) : 0.0f;
        if (is == NULL || is == l->word[i] || end == is + 1 || *end || k->vars == 2 || is - l->word[i] >= (int)sizeof k->var[0]) return Refuse(l, "up to two NAME=NUMBER, not", l->word[i]);
        memcpy(k->var[k->vars], l->word[i], (size_t)(is - l->word[i]));
        k->value[k->vars++] = value;
    }
    return 1;
}

static int CompareName(const void* key, const void* row) { return strcmp(key, ((const ConstName*)row)->name); }
static int CompareField(const void* key, const void* row) { return strcmp(key, ((const FieldName*)row)->name); }

static Item* OfFile(const Line* l, const char* key)
{
    for (int i = l->first; i < g_item_count; i++) if (!strcmp(g_items[i]->key, key)) return g_items[i];
    return NULL;
}

/* @key of an item above, a number or 0x... of the game's, or one of HellForge's names, whose kind (`ROUND`) may be left out. */
static int Reference(Line* l, int i, const char* kind, Ref* out)
{
    char full[128];
    if (i >= l->n) return Refuse(l, "something is missing after", l->word[0]);
    const char* w = l->word[i];
    memset(out, 0, sizeof *out);
    if (w[0] == '@') return (out->item = OfFile(l, w + 1)) != NULL ? 1 : Refuse(l, "nothing above is called", w);
    if (w[0] >= '0' && w[0] <= '9')
    {
        char* end;
        out->value = strtoull(w, &end, !strncmp(w, "0x", 2) ? 16 : 10);
        return *end == 0 && out->value != 0 ? 1 : Refuse(l, "not an id:", w);
    }
    const ConstName* found = NULL;
    if (kind != NULL && snprintf(full, sizeof full, "%s_%s", kind, w) < (int)sizeof full) found = bsearch(full, kNames, (size_t)kNameCount, sizeof kNames[0], CompareName);
    if (found == NULL) found = bsearch(w, kNames, (size_t)kNameCount, sizeof kNames[0], CompareName);
    if (found == NULL) return Refuse(l, "HellForge has no name", w);
    out->value = found->value;
    return 1;
}

/* Component.field, or Component.field.2 for the third of a row of values. */
static int FieldOf(Line* l, const char* word, Edit* e)
{
    char name[96];
    long at = 0;
    if (strlen(word) >= sizeof name) return Refuse(l, "no such field:", word);
    strcpy(name, word);
    char* dot = strrchr(name, '.');
    if (dot != NULL && dot[1] >= '0' && dot[1] <= '9') { at = strtol(dot + 1, NULL, 10); *dot = 0; }
    const FieldName* f = bsearch(name, kFields, (size_t)kFieldCount, sizeof kFields[0], CompareField);
    if (f == NULL || at < 0 || at >= f->count) return Refuse(l, "no such field:", word);
    e->field = f->field;
    e->field.offset = (uint16_t)(f->field.offset + at * f->field.size);
    e->field.line = (uint32_t)l->at;
    e->record = f->record;
    e->name = f->name;
    return 1;
}

static int NeedKind(Line* l, const Item* it, unsigned kinds) { return kinds >> it->kind & 1 ? 1 : Refuse(l, "does not belong here:", l->word[0]); }
#define OF(k) (1u << (k))
#define ENTITIES (OF(K_PART) | OF(K_GUN))
#define ROWS (OF(K_HURT) | OF(K_BLAST) | OF(K_ROUND) | OF(K_BEAM))

static int EditLine(Line* l, Item* it)
{
    const char* w = l->word[0];
    if (!NeedKind(l, it, ENTITIES | ROWS)) return 0;
    if (it->edits_n == MAX_EDITS) return Refuse(l, "too many changes for", it->key);
    if (l->n != 3) return Refuse(l, "a field and a value belong after", w);
    Edit* e = &it->edits[it->edits_n];
    if (!FieldOf(l, l->word[1], e)) return 0;
    static const char* const rows[] = {[K_HURT] = "DamageInfo.", [K_BLAST] = "ExplosionSettings.", [K_ROUND] = "ProjectileSettings.", [K_BEAM] = "BeamSettings."};
    if ((ROWS >> it->kind & 1) && strncmp(e->name, rows[it->kind], strlen(rows[it->kind])) != 0) return Refuse(l, "that field is not in its table:", l->word[1]);
    if (!strcmp(w, "take"))
    {
        e->op = EDIT_TAKE;
        if (!(ENTITIES >> it->kind & 1)) return Refuse(l, "only guns and parts can", w);
        if (!Reference(l, 2, "ENTITY", &e->ref)) return 0;
    }
    else if (!strcmp(w, "scale"))
    {
        e->op = EDIT_SCALE;
        if (!Number(l, 2, 0.0, 1000.0, &e->number)) return 0;
        if (e->field.type == HF_TYPE_U64) return Refuse(l, "an id cannot be scaled:", l->word[1]);
    }
    else
    {
        char* end;
        e->op = EDIT_SET;
        if (!strncmp(l->word[2], "joint:", 6)) /* the game keeps a joint as half of its name's hash */
        {
            if (e->field.type != HF_TYPE_U32) return Refuse(l, "a joint does not belong in", l->word[1]);
            l->word[2] += 6;
            if (!Text(l, 2, e->joint, sizeof e->joint)) return 0;
            it->edits_n++;
            return 1;
        }
        e->number = strtod(l->word[2], &end);
        if (*end != 0 || end == l->word[2] || !isfinite(e->number) || (e->field.type == HF_TYPE_U64 && e->number != 0.0)) /* an id is not read as a double, which has too few digits for it */
        {
            if (!Reference(l, 2, NULL, &e->ref)) return 0;
        }
        else if (e->field.type != HF_TYPE_F32 && e->number != floor(e->number)) return Refuse(l, "a whole number belongs in", l->word[1]);
    }
    it->edits_n++;
    return 1;
}

static int KeyCode(const char* w)
{
    if (w[0] != 0 && w[1] == 0 && ((w[0] >= 'A' && w[0] <= 'Z') || (w[0] >= '0' && w[0] <= '9'))) return w[0];
    return 0;
}

static int StageLine(Line* l, Item* it)
{
    static const char* const shapes[SHAPE_COUNT] = {"point", "scatter", "line", "across", "ring"};
    static const char* const whats[WHAT_COUNT] = {"blast", "shell", "burn"};
    static const char* const kinds[WHAT_COUNT] = {"EXPLOSION", "PROJECTILE", "STATUS"};
    double v;
    if (it->stages_n == MAX_STAGES) return Refuse(l, "too many stages in", it->key);
    if (l->n != 9) return Refuse(l, "a stage is: stage START SHAPE A B COUNT EVERY WHAT WHICH, not", l->word[0]);
    Stage* s = &it->stages[it->stages_n];
    if (!Floats(l, 1, 1, 0, 300, &s->at)) return 0;
    for (s->shape = 0; s->shape < SHAPE_COUNT && strcmp(l->word[2], shapes[s->shape]) != 0;) s->shape++;
    if (s->shape == SHAPE_COUNT) return Refuse(l, "no such shape:", l->word[2]);
    if (!Floats(l, 3, 1, 0, 400, &s->a) || !Floats(l, 4, 1, 0, 400, &s->b)) return 0;
    if (!Number(l, 5, 1, 400, &v)) return 0;
    s->count = (int)v;
    if (!Floats(l, 6, 1, 0, 60, &s->every)) return 0;
    for (s->what = 0; s->what < WHAT_COUNT && strcmp(l->word[7], whats[s->what]) != 0;) s->what++;
    if (s->what == WHAT_COUNT) return Refuse(l, "no such effect:", l->word[7]);
    if (!Reference(l, 8, kinds[s->what], &s->ref)) return 0;
    if (s->ref.item != NULL && s->ref.item->kind != (s->what == WHAT_BLAST ? K_BLAST : K_ROUND)) return Refuse(l, "the wrong kind of item:", l->word[8]);
    if (s->what == WHAT_BURN && s->ref.item != NULL) return Refuse(l, "only the game's own statuses burn, not", l->word[8]);
    it->stages_n++;
    return 1;
}

static int Key(Line* l, int i, int* out)
{
    if (i >= l->n) return Refuse(l, "a key is missing after", l->word[0]);
    *out = KeyCode(l->word[i]);
    return *out != 0 ? 1 : Refuse(l, "a key is one of A to Z and 0 to 9, not", l->word[i]);
}
static int StrikeOf(Line* l, int i, Ref* out)
{
    if (!Reference(l, i, NULL, out)) return 0;
    return out->item != NULL && out->item->kind == K_STRIKE ? 1 : Refuse(l, "not a strike of this file:", l->word[i]);
}

static int StrikeOrNone(Line* l, int i, Ref* out) { return (i < l->n && !strcmp(l->word[i], "-")) || StrikeOf(l, i, out); }

static int MotionLine(Line* l, Item* it, MotionKind kind)
{
    static const int words[] = {6, 5, 4, 5, 6, 7, 5, 3, 2};
    if (!NeedKind(l, it, kind == JETS || kind == DIGS ? OF(K_PART) : kind == OPENS ? OF(K_GUN) : ENTITIES)) return 0;
    if (l->n != words[kind]) return Refuse(l, "wrong number of words for", l->word[0]);
    if (it->motions_n == MAX_MOTIONS) return Refuse(l, "too many motions on", it->key);
    Motion* m = &it->motions[it->motions_n];
    if (!Text(l, 1, m->joint, sizeof m->joint)) return 0;
    for (int i = 0; i < it->motions_n; i++)
    {
        const Motion* other = &it->motions[i];
        if (!strcmp(m->joint, other->joint) && ((kind <= OPENS && other->kind <= OPENS) ||
            ((kind == KICKS || kind == DIGS) && (other->kind == KICKS || other->kind == DIGS)) || (kind >= COUNTS && other->kind >= COUNTS) || kind == other->kind))
            return Refuse(l, "two motions change the same thing on", m->joint);
    }
    m->kind = kind;
    it->motions_n++;
    if (kind <= OPENS)
    {
        const char* axis = l->word[2];
        int reverse = *axis == '-';
        axis += reverse;
        if (*axis < 'x' || *axis > 'z' || axis[1]) return Refuse(l, "bad axis:", l->word[2]);
        m->axis = *axis - 'x';
        if (kind == OPENS)
        {
            if (reverse) return Refuse(l, "use the sign on the angle for", m->joint);
            if (!Floats(l, 3, 1, -FLT_MAX, FLT_MAX, &m->amount) || !Floats(l, 4, 1, 0, FLT_MAX, &m->out) ||
                !Floats(l, 5, 1, 0, FLT_MAX, &m->back)) return 0;
            if (m->back <= m->out) return Refuse(l, "TO must follow FROM on", m->joint);
            it->opens = 1;
            return 1;
        }
        if (!Floats(l, 3, 1, 0.1, kind == SPINS ? 60 : 360, &m->amount)) return 0;
        if (reverse) m->amount = -m->amount;
        if (kind == TURNS) return 1; /* in the time swap_key gives */
        if (kind == SWAYS) return Floats(l, 4, 1, 0.1, 10, &m->out);
        if (kind == STEPS) return Floats(l, 4, 1, 0.01, 2, &m->out);
        return Floats(l, 4, 1, 0, 10, &m->out) && Floats(l, 5, 1, 0, 10, &m->back);
    }
    if (kind == DIGS) return Floats(l, 2, 3, -5, 5, m->offset);
    if (kind == KICKS) return Floats(l, 2, 3, -2, 2, m->offset) && Floats(l, 5, 1, 0, 2, &m->out) && Floats(l, 6, 1, 0, 2, &m->back);
    if (kind == COUNTS)
    {
        double n;
        if (!Number(l, 2, 1, 1000, &n)) return 0;
        if (n != (int)n) return Refuse(l, "rounds must be whole on", m->joint);
        m->amount = (float)n;
    }
    return 1;
}

/* copies NEW OLD none|x|y|z SCALE X Y Z */
static int CopyLine(Line* l, Item* it)
{
    if (!NeedKind(l, it, ENTITIES)) return 0;
    if (l->n != 8) return Refuse(l, "a copy is: copies NEW OLD none|x|y|z SCALE X Y Z, not", l->word[0]);
    if (it->copies_n == MAX_COPIES) return Refuse(l, "too many copies on", it->key);
    Copy* c = &it->copies[it->copies_n];
    if (!Text(l, 1, c->to, sizeof c->to) || !Text(l, 2, c->from, sizeof c->from)) return 0;
    for (int i = 0; i < it->copies_n; i++) if (!strcmp(it->copies[i].to, c->to)) return Refuse(l, "two copies move", c->to);
    const char* axis = l->word[3];
    const int none = !strcmp(axis, "none");
    if (!none && (axis[0] < 'x' || axis[0] > 'z' || axis[1])) return Refuse(l, "bad axis:", axis);
    c->mirror = none ? -1 : axis[0] - 'x';
    if (!Floats(l, 4, 1, 0.01, 100, &c->scale) || !Floats(l, 5, 3, -100, 100, c->at)) return 0;
    it->copies_n++;
    return 1;
}

static int Property(Line* l, Item* it)
{
    const char* w = l->word[0];
    double v;
#define IS(name, kinds) (!strcmp(w, name) && (NeedKind(l, it, kinds) || (l->n = -1)))
#define WRONG (l->n < 0)
    if (!strcmp(w, "set") || !strcmp(w, "scale") || !strcmp(w, "take")) return EditLine(l, it);
    if (IS("title", ENTITIES | OF(K_CALL) | OF(K_BOOSTER) | OF(K_ROUND))) return !WRONG && Text(l, 1, it->title, sizeof it->title);
    if (IS("about", ENTITIES | OF(K_CALL) | OF(K_BOOSTER))) return !WRONG && Text(l, 1, it->about, sizeof it->about);
    if (IS("named", ENTITIES)) return !WRONG && Text(l, 1, it->named, sizeof it->named);
    if (IS("damage", OF(K_BLAST) | OF(K_ROUND) | OF(K_BEAM) | OF(K_GUN))) return !WRONG && Reference(l, 1, "DAMAGE", &it->hurt);
    if (IS("radius", OF(K_BLAST))) return !WRONG && Floats(l, 1, 3, 0, 200, it->radius);
    if (IS("size", OF(K_BEAM))) return !WRONG && Floats(l, 1, 2, 0, 1000, it->radius);
    if (IS("hits", OF(K_ROUND))) return !WRONG && Reference(l, 1, "EXPLOSION", &it->hits);
    if (IS("ends", OF(K_ROUND))) return !WRONG && Reference(l, 1, "EXPLOSION", &it->ends);
    if (IS("looks", OF(K_ROUND))) return !WRONG && Reference(l, 1, "PROJECTILE", &it->looks_like);
    if (IS("own_row", OF(K_BEAM))) { if (WRONG) return 0; return l->n == 1 ? (it->own_row = 1) : Refuse(l, "no words follow", w); }
    if (IS("lasting", OF(K_BEAM)))
    {
        Ref r;
        if (WRONG) return 0;
        if (l->n != 3) return Refuse(l, "lasting EFFECT OUR_COPY, not", w);
        if (!Reference(l, 1, "PACKAGE", &r)) return 0;
        it->effect_from = r.value;
        return Text(l, 2, it->effect_to, sizeof it->effect_to);
    }
    if (IS("aims_as", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (l->n != 2) return Refuse(l, "one entity follows", w);
        if (!Reference(l, 1, "ENTITY", &it->aims_as)) return 0;
        const Item* donor = it->aims_as.item;
        return !donor || (donor != it && (donor->kind == K_PART || donor->kind == K_GUN)) || Refuse(l, "not another entity:", l->word[1]);
    }
    if (IS("beam_lasts", OF(K_PART))) return WRONG ? Refuse(l, "beam_lasts SECONDS, not", w) : Floats(l, 1, 1, .5, 60, &it->beam_lasts);
    if (IS("beam_from", OF(K_PART)))
    {
        if (WRONG) return 0;
        return l->n == 2 ? Text(l, 1, it->beam_from, sizeof it->beam_from) : Refuse(l, "one joint follows", w);
    }
    if (IS("beams", ENTITIES)) { if (WRONG || !Reference(l, 1, NULL, &it->beams)) return 0; return it->beams.item != NULL && it->beams.item->kind == K_BEAM ? 1 : Refuse(l, "not one of the file's beams:", l->word[1]); }
    if (IS("fires", OF(K_GUN))) return !WRONG && Reference(l, 1, "PROJECTILE", &it->fires);
    if (IS("sounds", OF(K_GUN))) return !WRONG && Reference(l, 1, "ITEM", &it->sounds);
    if (!strcmp(w, "copies")) return CopyLine(l, it);
    static const char* const motions[] = {"spins", "steps", "turns", "sways", "opens", "kicks", "digs", "counts", "jets"};
    for (int i = SPINS; i <= JETS; i++) if (!strcmp(w, motions[i])) return MotionLine(l, it, (MotionKind)i);
    if (IS("own_look", OF(K_PART)))
    {
        it->own_look = 1;
        if (l->n == 1) return 1;
        if (l->n != 2 || l->word[1][0] != '@') return Refuse(l, "no words follow, or one @part whose model it wears:", w);
        return Reference(l, 1, "ENTITY", &it->look) && it->look.item != NULL && it->look.item->kind == K_PART && it->look.item != it ? 1 : Refuse(l, "not another part of the file:", l->word[1]);
    }
    if (IS("view", OF(K_PART)))
    {
        if (l->n != 4 && l->n != 5) return Refuse(l, "a view is: view BACK UP WIDER [RIGHT], not", w);
        return Floats(l, 1, 2, 0, 30, it->view) && Floats(l, 3, 1, 0.5, 2, it->view + 2) && (l->n < 5 || Floats(l, 4, 1, -10, 10, it->view + 3));
    }
    if (IS("view_dug", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (l->n != 4 && l->n != 5) return Refuse(l, "a view is: view_dug BACK UP WIDER [RIGHT], not", w);
        return Floats(l, 1, 2, 0, 30, it->view_dug) && Floats(l, 3, 1, 0.5, 2, it->view_dug + 2) && (l->n < 5 || Floats(l, 4, 1, -10, 10, it->view_dug + 3));
    }
    if (IS("stance", ENTITIES))
    {
        if (WRONG) return 0;
        if ((l->n != 4 && l->n != 5 && l->n != 6) || it->stance_key != 0) return Refuse(l, "a stance is, once: stance KEY NAME SECONDS, not", w);
        if (l->n == 5 && !(it->hand_stance = !strcmp(l->word[4], "hands"))) return Refuse(l,"a held stance ends in hands:",w);
        if (it->kind == K_GUN && !it->hand_stance) return Refuse(l,"a gun stance needs hands:",w);
        if (l->n == 6 && (strcmp(l->word[4], "worn") || !Floats(l, 5, 1, 0.3, 1, &it->worn_sprint))) return Refuse(l, "a worn stance ends in worn SPRINT, not", w);
        return Key(l, 1, &it->stance_key) && Text(l, 2, it->stance, sizeof it->stance) && Floats(l, 3, 1, 0.1, 10, &it->stance_time);
    }
    if (IS("dug_arc", OF(K_PART))) return !WRONG && l->n == 4 && Floats(l, 1, 1, 0.05, 60, &it->arc_every) && Floats(l, 2, 1, 1, 1000, &it->arc_speed) && Reference(l, 3, "PROJECTILE", &it->arc_blank);
    if (IS("dug_swap", OF(K_PART))) return !WRONG && Text(l, 1, it->dug_name, sizeof it->dug_name) && Reference(l, 2, "PROJECTILE", &it->dug_round);
    if (IS("slam", OF(K_PART)))
    {
        if (WRONG) return 0;
        it->slam_height = 3.0f;
        return StrikeOf(l, 1, &it->slam) && Floats(l, 2, 1, 1, 100, &it->slam_speed) && (l->n == 3 || Floats(l, 3, 1, 0.5, 100, &it->slam_height));
    }
    if (IS("sears", ENTITIES))
    {
        float degrees;
        if (WRONG || (l->n != 5 && l->n != 6) || it->sear_reach > 0.0f) return Refuse(l, "expected one line: sears JOINT METRES DEGREES STRENGTH [ROUND] on", it->key);
        if (l->n == 6 && !Reference(l, 5, "PROJECTILE", &it->sear_round)) return 0;
        if (!Text(l, 1, it->sear_joint, sizeof it->sear_joint) || !Floats(l, 2, 1, 2, 60, &it->sear_reach) || !Floats(l, 3, 1, 1, 180, &degrees) || !Floats(l, 4, 1, 1, 1000, &it->sear_strength)) return 0;
        it->sear_cos = cosf(degrees * 0.0174532925f);
        return 1;
    }
    if (IS("scorches", ENTITIES))
    {
        if (WRONG || l->n != 3 || it->sear_reach <= 0.0f || it->scorch_every > 0.0f) return Refuse(l, "after a sears line: scorches SECONDS STRIKE on", it->key);
        return Floats(l, 1, 1, 0.1, 5, &it->scorch_every) && StrikeOf(l, 2, &it->scorch);
    }
    if (IS("burns", ENTITIES))
    {
        static const char* const when[WHEN_COUNT] = {"jets", "fires", "hot", "dug", "always", "jump", "slam", "dig", "volley", "vent", "charging"};
        Ref r;
        if (WRONG) return 0;
        if (l->n < 4 || l->n > 8) return Refuse(l, "burns takes EFFECT JOINT WHEN and options:", w);
        if (it->flames_n == MAX_BURNS) return Refuse(l, "too many effects on", it->key);
        Flame* f = &it->flames[it->flames_n++];
        f->flash = !strcmp(l->word[1], "flash");
        if ((!f->flash && !Reference(l, 1, "EFFECT", &r)) || !Text(l, 2, f->joint, sizeof f->joint)) return 0;
        if (f->flash && !strcmp(f->joint, "-")) return Refuse(l, "a flash needs the joint of a muzzle on", it->key);
        if (!f->flash && (f->effect = r.value) == 0) return Refuse(l, "not the number of an effect:", l->word[1]);
        for (f->when = 0; f->when < WHEN_COUNT; f->when++) if (!strcmp(l->word[3], when[f->when]))
        {
            if (!IsBurst(f->when))
            {
                if (f->flash) return Refuse(l, "a flash is for a burst, such as volley, not", l->word[3]);
                int at = 4;
                if (at + 2 <= l->n && !strcmp(l->word[at], "ahead")) { if (!Floats(l, at + 1, 1, 0.5, 60, &f->ahead)) return 0; at += 2; }
                if (f->when == WHEN_FIRES && at + 2 <= l->n && !strcmp(l->word[at], "picked"))
                {
                    if (!Number(l, at + 1, 1, MAX_SWAPS, &v) || floor(v) != v) return Refuse(l, "picked needs a swap number on", it->key);
                    f->picked = (int)v;
                    at += 2;
                }
                return at == l->n || Refuse(l, "unexpected tail on burns:", w);
            }
            if (l->n != 5 || !Reference(l, 4, "ENTITY", &r) || r.value == 0) return Refuse(l, "a burst needs a stock projectile weapon for its sound:", w);
            f->sound_from = r.value;
            return 1;
        }
        return Refuse(l, "an effect burns with jets, fires, charging, hot, dug, always, jump, slam, dig, volley or vent, not", l->word[3]);
    }
    if (IS("barrage", OF(K_PART)))
    {
        static const char* const patterns[PATTERNS] = {"spot", "walk", "across", "ring", "marks"};
        Barrage* y = &it->barrage;
        double n;
        if (WRONG) return 0;
        if (y->key != 0) return Refuse(l, "two barrages on", it->key);
        if (l->n < 8) return Refuse(l, "barrage is: barrage KEY|auto TEXT SHOTS EVERY WAIT PATTERN SIZE [dug] [high] [round ROUND], not", w);
        if (!strcmp(l->word[1], "auto")) y->key = -1;
        else if (!Key(l, 1, &y->key)) return 0;
        if (!Text(l, 2, y->name, sizeof y->name) || !Number(l, 3, 2, 24, &n) || !Floats(l, 4, 1, 0.1, 5, &y->every) || !Floats(l, 5, 1, 0.5, 600, &y->wait)) return 0;
        y->shots = (int)n;
        for (y->pattern = 0; y->pattern < PATTERNS && strcmp(l->word[6], patterns[y->pattern]); y->pattern++) {}
        if (y->pattern == PATTERNS) return Refuse(l, "a barrage goes to a spot, walk, across, ring or marks, not", l->word[6]);
        if (!Floats(l, 7, 1, 0, 90, &y->size)) return 0;
        if (y->pattern == AT_MARKS) y->size *= 0.0174532925f;
        for (int i = 8; i < l->n; i++)
        {
            if (!strcmp(l->word[i], "dug")) y->dug = 1;
            else if (!strcmp(l->word[i], "high")) y->high = 1;
            else if (!strcmp(l->word[i], "round") && i + 1 < l->n) { if (!Reference(l, ++i, "PROJECTILE", &y->round)) return 0; }
            else return Refuse(l, "a barrage ends in dug, high or round ROUND, not", l->word[i]);
        }
        return 1;
    }
    if (IS("builds", ENTITIES))
    {
        if (WRONG || (l->n != 6 && l->n != 7) || it->build_time) return Refuse(l,"expected builds SECONDS MOST NAME STRIKE|- LOCK [BURNING_STRIKE] on",it->key);
        return Floats(l,1,1,.1,60,&it->build_time) && Floats(l,2,1,1,20,&it->build_most) && Text(l,3,it->build.name,sizeof it->build.name) && StrikeOrNone(l,4,&it->build.strike) && Floats(l,5,1,.1,60,&it->build.lock) && (l->n == 6 || StrikeOf(l,6,&it->build.burn));
    }
    if (IS("heat", ENTITIES))
    {
        Heat* h = &it->heat;
        if (WRONG) return 0;
        if (h->shots > 0.0f) return Refuse(l, "two heats on", it->key);
        if (l->n != 6 && l->n != 8) return Refuse(l, "heat is: heat SHOTS COOL NAME STRIKE|- LOCK [HOT_ROUND|xTIMES FROM], not", w);
        if (!Floats(l, 1, 1, 2, 2000, &h->shots) || !Floats(l, 2, 1, 0.5, 60, &h->cool) || !Text(l, 3, h->name, sizeof h->name) || !StrikeOrNone(l, 4, &h->strike) || !Floats(l, 5, 1, 0.5, 30, &h->lock)) return 0;
        if (l->n == 8 && l->word[6][0] == 'x')
        {
            char* end;
            h->harder = strtof(l->word[6] + 1, &end);
            if (*end != 0 || !(h->harder > 1.0f && h->harder <= 5.0f)) return Refuse(l, "a hot spray hurts x1.1 to x5 as much, not", l->word[6]);
            return Floats(l, 7, 1, 0.05, 0.95, &h->from);
        }
        return l->n == 6 || (Reference(l, 6, "PROJECTILE", &h->hot) && Floats(l, 7, 1, 0.05, 0.95, &h->from));
    }
    if (IS("spares", OF(K_STRIKE))) { if (WRONG) return 0; it->spares = 1; return 1; }
    if (IS("model", OF(K_PART))) return !WRONG && Reference(l, 1, "ENTITY", &it->model);
    if (IS("mount", OF(K_PART)))
    {
        if (WRONG || !Number(l, 1, 0, 15, &v)) return 0;
        if (it->mounts_n == MAX_MOUNTS) return Refuse(l, "too many mounts on", it->key);
        it->mounts[it->mounts_n].slot = (uint32_t)v;
        return Reference(l, 2, "ENTITY", &it->mounts[it->mounts_n++].ref);
    }
    if (IS("seat", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (l->n != 8) return Refuse(l, "a seat is: seat SLOT @PART NODE X Y Z TURN, not", w);
        if (it->mounts_n == MAX_MOUNTS) return Refuse(l, "too many mounts on", it->key);
        Mounted* m = &it->mounts[it->mounts_n++];
        m->seat = 1;
        if (!Number(l, 1, 0, 4, &v) || !Reference(l, 2, "ENTITY", &m->ref) || !Text(l, 3, m->node, sizeof m->node) || !Floats(l, 4, 3, -50, 50, m->at) || !Floats(l, 7, 1, -360, 360, &m->turn)) return 0;
        m->slot = (uint32_t)v;
        return m->ref.item != NULL && m->ref.item->kind == K_PART ? 1 : Refuse(l, "a seat takes a part of the file, not", l->word[2]);
    }
    if (IS("flies", OF(K_PART))) return !WRONG && Reference(l, 1, "BEHAVIOUR", &it->flies);
    if (IS("flight", OF(K_FLIGHT)))
    {
        if (WRONG || !Floats(l, 1, 6, 0, 600, it->flight) || !Number(l, 7, 0, 100000, &v)) return 0;
        it->reserve = (uint32_t)v;
        return 1;
    }
    if (IS("code", OF(K_CALL)))
    {
        if (WRONG || !Text(l, 1, it->code, sizeof it->code)) return 0;
        size_t n = strlen(it->code);
        return n >= 3 && n <= 9 && strspn(it->code, "UDLR") == n ? 1 : Refuse(l, "a code is 3 to 9 of U, D, L and R, not", it->code);
    }
    if (IS("cooldown", OF(K_CALL))) return !WRONG && Floats(l, 1, 1, 1, 3600, &it->cooldown);
    if (IS("uses", OF(K_CALL))) { if (WRONG || !Number(l, 1, -1, 99, &v)) return 0; it->uses = (int)v; return 1; }
    if (IS("icon", OF(K_BOOSTER) | OF(K_CALL))) { Ref r; if (WRONG || !Reference(l, 1, it->kind == K_CALL ? "STRATAGEM" : NULL, &r)) return 0; it->icon = r.value; return 1; }
    if (IS("untag", ENTITIES)) { Ref r; if (WRONG || !Reference(l, 1, "TAG", &r)) return 0; it->untag |= r.value; return 1; }
    if (IS("drops", OF(K_CALL)))
    {
        if (WRONG || l->n < 2 || l->n > 9) return Refuse(l, "1 to 8 things belong after", w);
        for (it->drops_n = 0; it->drops_n < l->n - 1; it->drops_n++)
            if (!strcmp(l->word[it->drops_n + 1], "-")) memset(&it->drops[it->drops_n], 0, sizeof it->drops[0]);
            else if (!Reference(l, it->drops_n + 1, "ENTITY", &it->drops[it->drops_n])) return 0;
        return 1;
    }
    if (IS("needs", OF(K_CALL))) return !WRONG && Reference(l, 1, "ITEM", &it->needs);
    if (IS("runs", OF(K_CALL))) { if (WRONG || !Reference(l, 1, NULL, &it->runs)) return 0; return it->runs.item != NULL && it->runs.item->kind == K_STRIKE ? 1 : Refuse(l, "not a strike:", l->word[1]); }
    if (IS("traits", OF(K_CALL)))
    {
        Ref r;
        if (WRONG) return 0;
        for (int i = 1; i < l->n; i++) { if (!Reference(l, i, "TRAIT", &r)) return 0; it->traits |= (uint32_t)r.value; }
        return 1;
    }
    if (IS("category", OF(K_CALL))) { Ref r; if (WRONG || !Reference(l, 1, "CATEGORY", &r)) return 0; it->category = (uint32_t)r.value; return 1; }
    if (IS("beacon", OF(K_CALL))) { Ref r; if (WRONG || !Reference(l, 1, "BEAM", &r)) return 0; it->beacon = (uint32_t)r.value; return 1; }
    if (IS("swap", ENTITIES))
    {
        if (WRONG) return 0;
        if (it->swaps_n == MAX_SWAPS) return Refuse(l, "too many rounds to swap on", it->key);
        Swap* s = &it->swaps[it->swaps_n++];
        if (l->n < 5 || !Text(l, 1, s->name, sizeof s->name)) return Refuse(l, "incomplete swap on", it->key);
        if (!Reference(l, 2, "PROJECTILE", &s->round)) return 0;
        if (!Floats(l, 3, 1, 0, 60, &s->every) || !Number(l, 4, 1, 100, &v) || floor(v) != v) return Refuse(l, "invalid interval or round cost on", it->key);
        s->cost = (int)v;
        int at = 5, reached = 0, voiced = 0;
        while (at < l->n)
        {
            if (!strcmp(l->word[at], "reach") && !reached && at + 1 < l->n)
            {
                if (!Floats(l, at + 1, 1, -10, 10, &s->reach)) return 0;
                it->has_reach = reached = 1;
                at += 2;
            }
            else if (!strcmp(l->word[at], "as") && !voiced && at + 1 < l->n)
            {
                if (!Reference(l, at + 1, "ENTITY", &s->sound_from)) return 0;
                voiced = 1;
                at += 2;
            }
            else if (!strcmp(l->word[at], "sounds") && !voiced && at + 2 < l->n)
            {
                double a, b;
                if (!Number(l, at + 1, 0, 4294967295.0, &a) || floor(a) != a || !Number(l, at + 2, 0, 4294967295.0, &b) || floor(b) != b || (a == 0 && b == 0))
                    return Refuse(l, "sounds takes two Wwise ids on", it->key);
                s->sound[0] = (uint32_t)a; s->sound[1] = (uint32_t)b;
                s->has_sounds = voiced = 1;
                at += 3;
            }
            else return Refuse(l, "a swap may end with reach METRES, as ENTITY or sounds START STOP:", w);
        }
        return 1;
    }
    if (IS("reloads", OF(K_PART)))
    {
        if (WRONG) return 0;
        Watch* a = &it->watch;
        double shots;
        if (l->n != 3 || !a->worn || !a->folds_n || a->mag) return Refuse(l, "after a worn watch with folds, once: reloads SHOTS SECONDS, not", w);
        if (!Number(l, 1, 1, 10000, &shots) || !Floats(l, 2, 1, 0.1, 20, &a->dock)) return 0;
        a->mag = (int)shots;
        return 1;
    }
    if (IS("reload_key", OF(K_PART)))
    {
        if (WRONG) return 0;
        ReloadKey* k;
        double at;
        int j = 0;
        if (!it->watch.mag) return Refuse(l, "only after a reloads line:", w);
        if (l->n != 15 || it->reload_keys_n == RELOAD_KEYS) return Refuse(l, "up to 768 lines of reload_key JOINT SECONDS and 12 numbers, not", w);
        while (j < it->reload_joints_n && strcmp(it->reload_joints[j], l->word[1])) j++;
        if (j == RELOAD_JOINTS) return Refuse(l, "a reload moves at most 8 joints, so not", l->word[1]);
        if (j == it->reload_joints_n && !Text(l, 1, it->reload_joints[it->reload_joints_n++], sizeof it->reload_joints[0])) return 0;
        if (it->reload_keys == NULL && (it->reload_keys = malloc(RELOAD_KEYS * sizeof *it->reload_keys)) == NULL) return Refuse(l, "no room for the keys of", it->key);
        k = &it->reload_keys[it->reload_keys_n];
        if (!Number(l, 2, 0, 30, &at) || !Floats(l, 3, 12, -100, 100, k->m)) return 0;
        for (int i = 0; i < it->reload_keys_n; i++)
            if (it->reload_keys[i].joint == j && it->reload_keys[i].at >= (float)at) return Refuse(l, "a joint's keys go in the order of their times:", l->word[1]);
        k->joint = j; k->at = (float)at;
        it->reload_keys_n++;
        return 1;
    }
    if (IS("reload_hide", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (!it->watch.mag) return Refuse(l, "only after a reloads line:", w);
        if (l->n != 4 || it->reload_hidden[0]) return Refuse(l, "once: reload_hide JOINT FROM TO, not", w);
        return Text(l, 1, it->reload_hidden, sizeof it->reload_hidden) && Floats(l, 2, 1, 0, 30, &it->reload_hide_from) && Floats(l, 3, 1, 0, 30, &it->reload_hide_to);
    }
    if (IS("folds", OF(K_PART)))
    {
        if (WRONG) return 0;
        Watch* a = &it->watch;
        double degrees;
        if (l->n != 3 || !a->worn || a->folds_n == MAX_FOLDS || !l->word[1][0] || !strcmp(l->word[1], a->yaw) || strlen(l->word[1]) >= sizeof a->folds[0].joint)
            return Refuse(l, "after a worn watch, up to 3 lines of folds JOINT DEGREES, not", w);
        if (!Number(l, 2, -360.0f, 360.0f, &degrees)) return 0;
        snprintf(a->folds[a->folds_n].joint, sizeof a->folds[0].joint, "%s", l->word[1]);
        a->folds[a->folds_n++].angle = (float)degrees * 0.01745329f;
        return 1;
    }
    if (IS("watch", OF(K_PART)))
    {
        Watch* a = &it->watch;
        double ammo;
        if (WRONG) return 0;
        if (l->n < 9 || a->rate > 0.0f) return Refuse(l, "a watch is, once: watch YAW PITCH MUZZLE ROUND A_MINUTE METRES DEGREES AMMO, not", w);
        if (!Text(l, 1, a->yaw, sizeof a->yaw) || !Text(l, 2, a->pitch, sizeof a->pitch) || !Text(l, 3, a->muzzle, sizeof a->muzzle) || !Reference(l, 4, "PROJECTILE", &a->round)) return 0;
        if (!Floats(l, 5, 1, 1, 1200, &a->rate) || !Floats(l, 6, 1, 5, 200, &a->range) || !Floats(l, 7, 1, 1, 180, &a->arc) || !Number(l, 8, 1, 100000, &ammo)) return 0;
        a->ammo = (int)ammo; a->arc *= 0.0174533f; a->burst = 7; a->pause = 0.7f;
        for (int i = 9; i < l->n; i++)
            if (!strcmp(l->word[i], "driver")) a->driver = 1;
            else if (!strcmp(l->word[i], "dug")) a->dug = 1;
            else if (!strcmp(l->word[i], "worn")) a->worn = 1;
            else if (!strcmp(l->word[i], "burst") && i + 2 < l->n)
            {
                if (!Number(l, i + 1, 1, 100, &ammo) || !Floats(l, i + 2, 1, 0.1, 30, &a->pause)) return 0;
                a->burst = (int)ammo; i += 2;
            }
            else return Refuse(l, "a watch ends in driver, dug, worn or burst SHOTS SECONDS, not", l->word[i]);
        return 1;
    }
    if (IS("suit", OF(K_PART)))
    {
        Ref r = {0};
        if (WRONG) return 0;
        if ((l->n != 3 && l->n != 4) || it->suit_on > 0.0f) return Refuse(l, "a suit is, once: suit SECONDS_ON SECONDS_OFF [SOUND_WEAPON], not", w);
        if (!Floats(l, 1, 1, 0.2, 20, &it->suit_on) || !Floats(l, 2, 1, 0.2, 20, &it->suit_off) || (l->n == 4 && !Reference(l, 3, "ENTITY", &r))) return 0;
        it->suit_sound = r.value;
        return 1;
    }
    if (IS("suit_hides", OF(K_PART))) { if (WRONG) return 0; return l->n == 1 ? (it->suit_hides = 1) : Refuse(l, "no words follow", w); }
    if (IS("suit_reach", OF(K_PART))) {
        if (WRONG) return 0;
        return l->n == 2 ? Floats(l, 1, 1, 0.01, 0.15, &it->suit_reach) : Refuse(l, "expected: suit_reach METRES on", it->key);
    }
    if (IS("suit_wraps", OF(K_PART))) { if (WRONG) return 0; return l->n == 1 ? (it->suit_wraps = 1) : Refuse(l, "no words follow", w); }
    if (IS("suit_paths", OF(K_PART))) { if (WRONG) return 0; return l->n == 1 ? (it->suit_paths = 1) : Refuse(l, "no words follow", w); }
    if (IS("suit_clamp", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (l->n != 2 || it->suit_on <= 0.0f) return Refuse(l, "after a suit line: suit_clamp SECONDS, not", w);
        if (!Floats(l, 1, 1, 0.1, 10, &it->suit_clamp)) return 0;
        return it->suit_clamp < it->suit_on ? 1 : Refuse(l, "a clamp is shorter than the suit's on:", it->key);
    }
    if (IS("suit_piece", OF(K_PART)))
    {
        Piece* a = &it->pieces[it->pieces_n];
        if (WRONG) return 0;
        if (l->n < 4 || it->suit_on <= 0.0f || it->pieces_n == MAX_PIECES) return Refuse(l, "after a suit line, up to 64 of: suit_piece NAME ORDER BONE [at START SECONDS] [on PIECE], not", w);
        if (!Text(l, 1, a->name, sizeof a->name) || !Number(l, 2, 0, 40, &v)) return 0;
        a->order = (int)v;
        if ((a->bone = SuitBone(l->word[3])) < 0) return Refuse(l, "not a bone a piece can move with:", l->word[3]);
        for (int i = 4; i < l->n;)
        {
            if (!strcmp(l->word[i], "at") && i + 2 < l->n)
            {
                if (!Floats(l, i + 1, 1, 0, 20, &a->at) || !Floats(l, i + 2, 1, 0.1, 20, &a->lasts)) return 0;
                if (a->at + a->lasts > it->suit_on + 0.001f) return Refuse(l, "a piece's time runs past the suit's on", a->name);
                i += 3;
            }
            else if (!strcmp(l->word[i], "on") && i + 1 < l->n)
            {
                for (int k = 0; k < it->pieces_n; k++) if (!strcmp(it->pieces[k].name, l->word[i + 1])) a->on = k + 1;
                if (!a->on) return Refuse(l, "a piece hangs on an earlier piece, not", l->word[i + 1]);
                i += 2;
            }
            else return Refuse(l, "a piece ends in at START SECONDS or on PIECE, not", l->word[i]);
        }
        it->pieces_n++;
        return 1;
    }
    if (IS("suit_drags", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (l->n != 3 || it->drags_n == 4) return Refuse(l, "up to 4 of: suit_drags PIECE JOINT, not", w);
        it->drags[it->drags_n].piece = -1;
        for (int k = 0; k < it->pieces_n; k++) if (!strcmp(it->pieces[k].name, l->word[1])) it->drags[it->drags_n].piece = k;
        if (it->drags[it->drags_n].piece < 0) return Refuse(l, "not an earlier suit_piece:", l->word[1]);
        if (!Text(l, 2, it->drags[it->drags_n].joint, sizeof it->drags[0].joint)) return 0;
        it->drags_n++;
        return 1;
    }
    if (IS("swap_key", ENTITIES))
    {
        if (WRONG || l->n < 2) return Refuse(l, "a key is missing after", w);
        if (!Key(l, 1, &it->swap_key)) return 0;
        return Floats(l, 2, 1, 0, 10, &it->swap_time);
    }
    if (IS("twin", OF(K_PART)))
    {
        if (WRONG || !Floats(l, 1, 1, 0.02, 3, &it->twin)) return 0;
        if (l->n > 2 && strcmp(l->word[2], "turns")) return Refuse(l, "twin METRES or twin METRES turns, not", l->word[2]);
        it->twin_turns = l->n > 2;
        return 1;
    }
    if (IS("paced", OF(K_PART))) { if (WRONG) return 0; it->paced = 1; return 1; }
    if (IS("clip", ENTITIES)) { if (WRONG || !Number(l, 1, 1, 2047, &v)) return 0; it->clip = (int)v; return 1; }
    if (IS("spare", ENTITIES)) { if (WRONG || !Number(l, 1, 0, 999, &v)) return 0; it->spare = (int)v; return 1; }
    if (IS("jump", OF(K_PART))) return !WRONG && Floats(l, 1, 4, 0.1, 60, it->jump);
    if (IS("brace", OF(K_PART))) return !WRONG && Floats(l, 1, 1, 0.1, 30, &it->brace);
    if (IS("wears", ENTITIES))
    {
        if (WRONG) return 0;
        if (it->looks_n == MAX_LOOKS) return Refuse(l, "too many models on", it->key);
        Look* k = &it->looks[it->looks_n++];
        return Text(l, 1, k->unit, sizeof k->unit) && Text(l, 2, k->node, sizeof k->node) && Floats(l, 3, 3, -50, 50, k->at) && Floats(l, 6, 1, -360, 360, &k->yaw) && Floats(l, 7, 1, 0.01, 100, &k->scale) && (l->n < 9 || (!strcmp(k->node, "ground") ? Text(l, 8, k->event, sizeof k->event) : Refuse(l, "only a model on the ground takes an event, on", it->key))) && Variables(l, k);
    }
    if (IS("hide_base", ENTITIES)) { if (WRONG) return 0; return l->n == 1 ? (it->hide_base = 1) : Refuse(l, "no words follow", w); }
    if (IS("sinks", ENTITIES)) { if (WRONG) return 0; return l->n == 2 ? Text(l, 1, it->sinks, sizeof it->sinks) : Refuse(l, "one joint follows", w); }
    if (IS("bare", ENTITIES))
    {
        if (WRONG) return 0;
        if (l->n == 1 && !it->bare_slots) { it->bare_slots = 54; return 1; }
        if (l->n == 1) return Refuse(l, "repeated bare slot on", it->key);
        for (int k = 1; k < l->n; k++)
        {
            const char* w = l->word[k];
            int slot = !strcmp(w, "underbarrel") ? 1 : !strcmp(w, "optic") ? 2 : !strcmp(w, "muzzle") ? 4 : !strcmp(w, "magazine") ? 5 : 0;
            if (!slot) return Refuse(l, "unknown bare slot:", w);
            if (it->bare_slots & (1 << slot)) return Refuse(l, "repeated bare slot:", w);
            it->bare_slots |= 1 << slot;
        }
        return 1;
    }
    if (IS("solid", OF(K_PART)))
    {
        if (WRONG) return 0;
        if (it->solids_n == MAX_SOLIDS) return Refuse(l, "too many solid boxes on", it->key);
        Solid* s = &it->solids[it->solids_n++];
        if (!Floats(l, 1, 3, -50, 50, s->at) || !Floats(l, 4, 3, 0.05, 50, s->half) || !Floats(l, 7, 1, -360, 360, &s->yaw)) return 0;
        for (int k = 0; k < 3; k++) s->half[k] *= 0.5f;
        return 1;
    }
    if (IS("feeds", OF(K_PART))) { if (WRONG || !Floats(l, 1, 4, 0.01, 100, it->feeds)) return 0; it->feeds_n = (int)it->feeds[3]; return 1; }
    if (IS("armor", OF(K_PART))) return !WRONG && Floats(l, 1, 1, 0.2, 1, &it->armor);
    if (IS("slow", OF(K_PART))) return !WRONG && Floats(l, 1, 1, 0.3, 1, &it->slow);
    if (IS("steady", OF(K_BOOSTER) | ENTITIES)) return !WRONG && Floats(l, 1, 2, 0.1, 1, it->steady);
    if (IS("warn", OF(K_STRIKE))) return !WRONG && Floats(l, 1, 1, 0, 60, &it->warn) && Text(l, 2, it->warning, sizeof it->warning);
    if (IS("stage", OF(K_STRIKE))) return !WRONG && StageLine(l, it);
    if (IS("sticks", OF(K_STRIKE))) { if (WRONG) return 0; it->sticks = 1; return 1; }
    if (IS("after", OF(K_STRIKE))) { if (WRONG || !Reference(l, 1, NULL, &it->after)) return 0; return it->after.item != NULL && it->after.item->kind == K_BLAST ? 1 : Refuse(l, "not one of the file's blasts:", l->word[1]); }
#undef IS
#undef WRONG
    return l->n < 0 ? 0 : Refuse(l, "not understood:", w);
}

static int Open(Line* l, Kind kind, const char* base, Item** out)
{
    if (l->n < 2) return Refuse(l, "a name is missing after", l->word[0]);
    const char* key = l->word[1];
    if (strlen(key) >= KEY_SIZE || strspn(key, "abcdefghijklmnopqrstuvwxyz0123456789_") != strlen(key)) return Refuse(l, "a name is small letters, digits and _, not", key);
    if (OfFile(l, key) != NULL) return Refuse(l, "there are two called", key);
    if (g_item_count == MAX_ITEMS) return Refuse(l, "no room for another item:", key);
    Item* it = calloc(1, sizeof *it);
    if (it == NULL) return Refuse(l, "out of memory at", key);
    it->kind = kind;
    it->line = l->at;
    it->scale = it->armor = it->slow = 1.0f;
    it->clip = it->spare = -1;
    strcpy(it->key, key);
    snprintf(it->name, sizeof it->name, "%s/%s", l->gear->mod, key);
    if (base != NULL && !Reference(l, 2, base, &it->base)) { free(it); return 0; }
    if (it->base.item != NULL) { free(it); return Refuse(l, "a base is one of the game's own, not", l->word[2]); }
    double v = 1.0;
    if (kind == K_HURT && l->n > 3 && !Number(l, 3, 0.05, 20, &v)) { free(it); return 0; }
    it->scale = (float)v;
    g_items[g_item_count++] = it;
    *out = it;
    return 1;
}

/* Where a seat sits is kept in its part, so a part can be one seat only. */
static int Seats(Line* l, const Item* it)
{
    int seats = 0;
    for (int i = 0; i < it->mounts_n; i++)
    {
        const Mounted* m = &it->mounts[i];
        for (int k = 0; k < i; k++) if (it->mounts[k].slot == m->slot) return Refuse(l, "two things on one slot of", it->key);
        seats += m->seat;
        for (int n = l->first; m->seat && n < g_item_count; n++)
            for (int k = 0; k < g_items[n]->mounts_n; k++)
                if (&g_items[n]->mounts[k] != m && g_items[n]->mounts[k].ref.item == m->ref.item) return Refuse(l, "each seat needs a part of its own, and there are two of", m->ref.item->key);
    }
    for (int i = 0; seats > 0 && i < it->mounts_n; i++) if (it->mounts[i].ref.item != NULL) it->mounts[i].ref.item->crewed = 1;
    return 1;
}

static int Complete(Line* l, const Item* it)
{
    l->at = it->line;
    if (it->suit_reach > 0.0f && !it->pieces_n) return Refuse(l, "suit_reach needs suit_piece on", it->key);
    if (it->suit_clamp > 0.0f && !it->suit_paths) return Refuse(l, "suit_clamp needs suit_paths on", it->key);
    if (it->suit_wraps && !it->pieces_n) return Refuse(l, "suit_wraps needs suit_piece on", it->key);
    if (it->suit_paths && (!it->pieces_n || it->suit_wraps)) return Refuse(l, "suit_paths needs suit_piece and no suit_wraps on", it->key);
    if (it->own_look && (it->model.item || it->model.value)) return Refuse(l, "both own_look and model on", it->key);
    for (int i = 0; i < it->motions_n; i++) if (it->motions[i].kind == JETS && it->jump[0] == 0) return Refuse(l, "jets need jump on", it->key);
    for (int i = 0; i < it->motions_n; i++) if (it->motions[i].kind == TURNS && it->swaps_n == 0) return Refuse(l, "turns need swap on", it->key);
    for (int i = 0; i < it->motions_n; i++) if (it->motions[i].kind == DIGS && it->stance_key == 0) return Refuse(l, "digs need stance on", it->key);
    for (int i = 0; i < it->flames_n; i++)
    {
        if (it->flames[i].when == WHEN_CHARGING && (it->kind != K_PART || (!it->beams.item && !it->beam_from[0]))) return Refuse(l, "charging needs a beam part on", it->key);
        if (it->flames[i].when == WHEN_JETS && it->jump[0] == 0) return Refuse(l, "an effect with jets needs jump on", it->key);
        if (it->flames[i].when == WHEN_HOT && it->heat.shots == 0) return Refuse(l, "an effect with hot needs heat on", it->key);
        if (it->flames[i].when == WHEN_DUG && it->stance_key == 0) return Refuse(l, "an effect with dug needs stance on", it->key);
        if (it->flames[i].picked > it->swaps_n) return Refuse(l, "picked swap is above the number of swaps on", it->key);
    }
    if (it->barrage.shots > 0)
    {
        int seen = 0;
        for (int i = 0; i < it->flames_n; i++) seen |= it->flames[i].when == WHEN_VOLLEY;
        if (!seen) return Refuse(l, "a barrage needs burns EFFECT JOINT volley WEAPON, the flash and sound of its shots, on", it->key);
    }
    if (it->slam.item != NULL && it->jump[0] == 0) return Refuse(l, "slam needs jump on", it->key);
    if (it->view_dug[2] > 0.0f && (it->stance_key == 0 || it->view[2] == 0.0f)) return Refuse(l, "view_dug needs stance and view on", it->key);
    if (it->arc_every && (!it->dug_round.item || it->dug_round.item->kind != K_ROUND)) return Refuse(l, "dug_arc needs a dug_swap round of this file on", it->key);
    if (it->arc_every && (!it->arc_blank.item || it->arc_blank.item->kind != K_ROUND)) return Refuse(l, "dug_arc ends in a round of this file that does nothing, on", it->key);
    if (it->build_time && (!it->beams.item || it->heat.shots)) return Refuse(l,"builds needs beams and its own heat gauge on",it->key);
    if (it->beam_lasts && !it->build_time) return Refuse(l,"beam_lasts needs builds on",it->key);
    if (!Seats(l, it)) return 0;
    if (it->kind == K_CALL && it->runs.item == NULL && it->drops_n == 0) return Refuse(l, "this call neither drops nor runs anything:", it->key);
    if (it->kind == K_CALL && (it->title[0] == 0 || it->code[0] == 0)) return Refuse(l, "a title or a code is missing on", it->key);
    if (it->kind == K_GUN && it->title[0] == 0) return Refuse(l, "a title is missing on", it->key);
    if (it->kind == K_STRIKE && it->stages_n == 0) return Refuse(l, "this strike has no stage:", it->key);
    if (it->swaps_n > 0 && it->swap_key == 0) return Refuse(l, "a swap_key is missing on", it->key);
    if (it->paced && it->swaps_n == 0) return Refuse(l, "paced needs swap on", it->key);
    if (it->after.item != NULL)
        for (int i = 0; i < it->stages_n; i++) if (it->stages[i].ref.item == it->after.item) return Refuse(l, "this strike would start itself again and again:", it->key);
    return 1;
}

int GearParse(Gear* gear, const char* text, char* why, size_t why_size)
{
    static const struct { const char* word; Kind kind; const char* base; } opens[] = {
        {"hurt", K_HURT, "DAMAGE"}, {"blast", K_BLAST, "EXPLOSION"}, {"round", K_ROUND, "PROJECTILE"}, {"beam", K_BEAM, "WEAPON_BEAM"}, {"flight_plan", K_FLIGHT, "BEHAVIOUR"},
        {"part", K_PART, "ENTITY"}, {"gun", K_GUN, "ITEM"}, {"call", K_CALL, "STRATAGEM"}, {"booster", K_BOOSTER, "BOOSTER"}, {"strike", K_STRIKE, NULL}};
    Line l = {.gear = gear, .first = g_item_count, .why = why, .why_size = why_size};
    Item* it = NULL;
    double v;
    int good = 1;
    char* all = malloc(strlen(text) + 1);
    if (all == NULL) return 0;
    strcpy(all, text);
    why[0] = 0;
    for (char *s = all, *next; good && s != NULL; s = next)
    {
        next = strchr(s, '\n');
        if (next != NULL) *next++ = 0;
        l.at++;
        if (!Split(s, &l)) { good = Refuse(&l, "a quote does not end, or there are too many words", ""); break; }
        if (l.n == 0) continue;
        if (!strcmp(l.word[0], "heading")) { good = Text(&l, 1, gear->heading, sizeof gear->heading) && Number(&l, 2, -1000, 1000, &v); gear->order = (int)v; continue; }
        if (!strcmp(l.word[0], "models")) { good = Text(&l, 1, gear->package, sizeof gear->package); continue; }
        if (!strcmp(l.word[0], "holds"))
        {
            for (int i = 1; good && i < l.n; i++)
            {
                Ref r;
                good = gear->holds_n < MAX_HOLDS ? Reference(&l, i, "PACKAGE", &r) : Refuse(&l, "too many packages held at", l.word[i]);
                if (good) gear->holds[gear->holds_n++] = r.value;
            }
            continue;
        }
        size_t k = 0;
        while (k < sizeof opens / sizeof opens[0] && strcmp(l.word[0], opens[k].word) != 0) k++;
        if (k < sizeof opens / sizeof opens[0]) good = Open(&l, opens[k].kind, opens[k].base, &it);
        else good = it != NULL ? Property(&l, it) : Refuse(&l, "nothing is open yet for", l.word[0]);
    }
    if (good && gear->heading[0] == 0) good = Refuse(&l, "the heading is missing", "");
    for (int i = l.first; good && i < g_item_count; i++) good = Complete(&l, g_items[i]);
    free(all);
    if (!good) while (g_item_count > l.first) free(g_items[--g_item_count]);
    gear->first = l.first;
    gear->count = g_item_count - l.first;
    return good;
}
