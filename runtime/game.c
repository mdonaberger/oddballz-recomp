/* game.c - the Oddballz facts pcrecomp's Win16 host runtime needs. */
#include "recomp_game.h"
#include "ne_resources.h"
extern const char *recomp_resource_module_leaf(uint16_t hinst);
#include <string.h>
#include <strings.h>

static int intro_alias(uint16_t hinst, const char *name, int ordinal,
                       uint16_t *seg, uint16_t *off) {
    const char *leaf = recomp_resource_module_leaf(hinst);
    if (!leaf) return 0;
    int is_intro = !strcasecmp(leaf, "ODDZITRO.DLL") || !strcasecmp(leaf, "ODDZITRX.DLL") ||
                   !strcasecmp(leaf, "ODDZREZ.DLL") || !strcasecmp(leaf, "ODDZREZX.DLL") ||
                   !strcasecmp(leaf, "ODDZSND.DLL") || !strcasecmp(leaf, "ODDZSNDX.DLL");
    int is_egg = 0;
    if (!is_intro) {
        static const char *const eggs[] = {
            "DYNAROO.ODD","DYNAROO.ODX","HONKER.ODD","HONKER.ODX",
            "LIPS.ODD","LIPS.ODX","MODVARK.ODD","MODVARK.ODX",
            "QUADRPUS.ODD","QUADRPUS.ODX","WALRET.ODD","WALRET.ODX",
            "ZOTT.ODD","ZOTT.ODX",
        };
        for (unsigned i = 0; i < sizeof eggs / sizeof eggs[0]; i++)
            if (!strcasecmp(leaf, eggs[i])) { is_egg = 1; break; }
    }
    const RecompModule *target = NULL;
    if (is_intro) {
        for (int i = 0; i < RECOMP_NUM_MODULES; i++)
            if (!strcasecmp(RECOMP_MODULES[i].file, "ODDZITRO.DLL")) { target = &RECOMP_MODULES[i]; break; }
        if (!target) return 0;
        if (!((name && (!strcasecmp(name, "_GetDLLVersion") || !strcasecmp(name, "WEP")))
              || (!name && (ordinal == 1 || ordinal == 2))))
            return 0;
    } else if (is_egg) {
        for (int i = 0; i < RECOMP_NUM_MODULES; i++)
            if (!strcasecmp(RECOMP_MODULES[i].file, "WALRET.ODD")) { target = &RECOMP_MODULES[i]; break; }
        if (!target) return 0;
        if (!((name && (!strcasecmp(name, "@GetEggResourceInstance$qv") || !strcasecmp(name, "WEP")))
              || (!name && (ordinal == 1 || ordinal == 2))))
            return 0;
    } else {
        return 0;
    }
    return ne_proc_address(target->dgroup, name, ordinal, seg, off);
}

const RecompGame recomp_game = {
    .title      = "Oddballz",
    .guest_dir  = "C:\\ODDBALLZ",
    .ini_fallbacks = { "ODDBALLZ.INI", "Oddballz.ini", NULL },
    .path_anchor = "ptzfiles",
    .ini_defaults = { "Playpen Bitmap", "PLAIN.BMP", NULL },
    .palette_type = 0, .palette_id = 0,
    .resource_tags = 1,
    .resource_fallback = 0,
    .serial_key = "Serial Number",
    .serial_help = "[oddballz] Supply your own serial in %s/ODDBALLZ.INI under [ODDBALLZ].\n",
    .real_windows = 0,
    .proc_address = intro_alias,
    .create_message = 0,
    .destroy_message = 0,
    .wing_screen_palette = 0,
    .static_colors = 0,
    .start = NULL,
    .selector_step = 1,
    .real_clock = 1,
};
