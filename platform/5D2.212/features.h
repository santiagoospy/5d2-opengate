/*
 * 5D2 OpenGate: minimal feature set.
 *
 * Only the ML core (menu, config, patching) plus the built-in open gate
 * H.264 patch (src/opengate.c). Everything else from all_features.h is
 * left out on purpose.
 */

#define ML_BRAND_NAME "5D2 OpenGate"

/* ROMs are already backed up; don't write ROM0/ROM1 to the card at boot */
#undef CONFIG_AUTOBACKUP_ROM

/* developer task/CPU monitor, not needed */
#undef CONFIG_TSKMON

/* personal build: no daily "development snapshot" screen when opening the menu */
#define CONFIG_RELEASE_BUILD

/* hide core menus that are always built (DOF, lens info, dumps, shoot prefs...);
 * only Movie (Open Gate), Prefs (config), Debug (memory patches) and Help remain */
#define CONFIG_MINIMAL_MENUS
