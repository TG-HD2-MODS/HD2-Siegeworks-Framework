/* Return a steadied WeaponData record only for the gun in these hands. */
#include "works.h"

static HfFn_WeaponDataRecord original;
static void* held_desc;
static HfWeaponData steady_row;
static uint32_t active;

static void* WeaponRow(void* desc)
{
    return desc && desc == held_desc ? &steady_row : original(desc);
}

void HandClear(void) { held_desc = NULL; active = 0; }

void HandHook(HfMod* mod)
{
    for (int i = 0; i < g_item_count; i++)
        if (g_items[i]->id && (g_items[i]->hand_stance || (g_items[i]->kind != K_BOOSTER && g_items[i]->steady[0])))
        {
            if (hf_hook_WeaponDataRecord(mod,WeaponRow,&original,0)) HF_API(mod)->log(mod,"steady refused: weapon data hook unavailable");
            return;
        }
}

void HandTick(HfMod* mod)
{
    Track* t = TrackOf(g_held);
    held_desc = NULL;
    int use = 0;
    if (t && g_body && g_held_type == t->item->entity && (t->item->hand_stance || t->item->steady[0]))
    {
        uint32_t unit = 0;
        float head[3], root[3];
        int found = TypeOf(mod,g_body,&unit) == HELLDIVER && Facing(mod,unit,root,NULL) && JointAt(mod,unit,JointId(mod,"head"),head);
        float height = found ? head[2]-root[2] : -1;
        int low = height > 0.05f && height < 1.4f ? (height < .7f ? 2 : 1) : 0;
        if (!found && t->hand_low != -1) HF_API(mod)->log(mod,"%s: posture unavailable, head joint missing",t->item->key);
        t->hand_low = found ? low : -1;
        use = t->item->hand_stance ? t->dug && low != 2 : low != 0;
        if (use && original)
        {
            HfFn_EntityDescriptor lookup = hf_fn_EntityDescriptor(mod);
            void* desc = lookup ? lookup(t->entity) : NULL;
            void* row = desc ? original(desc) : NULL;
            if (row && HF_API(mod)->read((uintptr_t)row,&steady_row,sizeof steady_row) == 0)
            {
                float spread = t->item->hand_stance ? .2f : t->item->steady[0];
                float recoil = t->item->hand_stance ? .2f : t->item->steady[1];
                steady_row.horizontal_spread *= spread; steady_row.vertical_spread *= spread;
                steady_row.recoil_multiplier_horizontal *= recoil; steady_row.recoil_multiplier_vertical *= recoil;
                held_desc = desc;
            }
        }
    }
    uint32_t now = use && held_desc ? t->entity : 0;
    if (active != now) HF_API(mod)->log(mod,"steady: entity %u released, entity %u steadied",active,now);
    active = now;
}
