#ifndef NUWORLD_MENUS_REGISTRY_H
#define NUWORLD_MENUS_REGISTRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frontend/settings.h"

#define NW_MENU_SIZES 32
#define NW_MENU_CHOICES (NW_MENU_SIZES + 1)
#define NW_KEY_NAME 32

typedef enum NwTab {
    NW_TAB_VIDEO,
    NW_TAB_AUDIO,
    NW_TAB_CONTROLS,
    NW_TAB_GAMEPLAY,
    NW_TAB_EXTRAS,
    NW_TAB_TRIALS,
    NW_TAB_SYSTEM,
    NW_TAB_COUNT,
    NW_TAB_NONE = 255,
} NwTab;

typedef enum NwRowKind { NW_KIND_SECTION, NW_KIND_TOGGLE, NW_KIND_CHOICE, NW_KIND_SLIDER, NW_KIND_LINK } NwRowKind;
typedef enum NwRowHome { NW_HOME_NONE, NW_HOME_SETTINGS, NW_HOME_SAVE } NwRowHome;
typedef enum NwRowWhen { NW_WHEN_NOW, NW_WHEN_SETTLED, NW_WHEN_NEXT_START } NwRowWhen;
typedef enum NwRowRun { NW_RUN_FREE, NW_RUN_FIXED } NwRowRun;
typedef enum NwRowType {
    NW_TYPE_NONE,
    NW_TYPE_BOOL,
    NW_TYPE_INT,
    NW_TYPE_FLOAT,
    NW_TYPE_TEXT,
    NW_TYPE_SIZE,
    NW_TYPE_MOVEMENT,
    NW_TYPE_CONTROLS,
} NwRowType;

typedef enum NwMenuShown {
    NW_MENU_ALWAYS,
    NW_MENU_PLAY,    /* not with --level or --pad-script */
    NW_MENU_NUWORLD, /* not in retail runs */
} NwMenuShown;

typedef enum NwBindWhat { NW_BIND_LISTEN, NW_BIND_CLEAR, NW_BIND_DEFAULTS, NW_BIND_WHATS } NwBindWhat;

typedef struct NwBind {
    NwBindWhat what;
    bool keys;
    int target;
} NwBind;

typedef struct NwKeyName {
    uint16_t source;
    char name[NW_KEY_NAME];
} NwKeyName;

typedef struct NwMenuFacts {
    int resolutions;
    NwResolution resolution[NW_MENU_SIZES];
    int cards;
    char card[NW_GPU_CARDS][NW_GPU_NAME];
    bool can_pick_card, android, launcher;
    bool in_page; /* a browser sizes, paces and updates the game */
    char card_used[NW_GPU_NAME];
    bool play;
    NwMovement custom;
    int listening; /* a NwBind's value */
    bool refused;
    bool has_pad;
    NwPromptStyle pad_style;
    NwKeyName key[NW_CONTROL_TARGETS * NW_CONTROL_BINDS];
} NwMenuFacts;

enum { NW_AUTOSAVE_OFF, NW_AUTOSAVE_ON, NW_AUTOSAVE_OVER_NEWER };

typedef struct NwSaveOptions {
    int music, sfx, language;
    bool surround, autosave;
    bool can_language, can_autosave, newer_autosave;
} NwSaveOptions;

typedef struct NwMenuView {
    NwSettings s;
    NwMenuFacts f;
    NwSaveOptions save;
} NwMenuView;

typedef enum NwValueWord {
    NW_VALUE_NONE,
    NW_VALUE_OFF,
    NW_VALUE_ON,
    NW_VALUE_WINDOWED,
    NW_VALUE_BORDERLESS,
    NW_VALUE_FULLSCREEN,
    NW_VALUE_AUTO,
    NW_VALUE_ADAPTIVE,
    NW_VALUE_REFRESH,
    NW_VALUE_EDGES,
    NW_VALUE_INSIDE_WIDE,
    NW_VALUE_INSIDE_OLD,
    NW_VALUE_RETAIL,
    NW_VALUE_ENHANCED,
    NW_VALUE_BILINEAR,
    NW_VALUE_KEYBOARD,
    NW_VALUE_CUSTOM,
    NW_VALUE_STICK,
    NW_VALUE_D_PAD,
    NW_VALUE_HOLD,
    NW_VALUE_TOGGLE,
    NW_VALUE_COUNT,
} NwValueWord;

typedef struct NwChoice {
    float value;
    const char *name;
    NwValueWord word;
} NwChoice;

typedef struct NwRow {
    uint16_t id;
    uint8_t tab, kind, home, when, run, shown, type;
    const char *panel, *name, *hint;
    size_t field, size;
    const NwChoice *choice;
    int choices;
    int min, max, step;
    int ps2, nuworld;
} NwRow;

#define NW_ROWS(S, X) \
    S(DISPLAY, VIDEO, "Settings/Video", "Display") \
    X(WINDOW, VIDEO, CHOICE, SETTINGS, SETTLED, FREE, "Settings/Video", "Window", window, \
      NW_CHOICES(nw_row_windows)) \
    X(RESOLUTION, VIDEO, CHOICE, SETTINGS, SETTLED, FREE, "Settings/Video", "Resolution", resolution, \
      NW_CHOICES(nw_row_resolutions)) \
    X(VSYNC, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "VSync", vsync, NW_CHOICES(nw_row_vsyncs)) \
    X(FRAME_RATE, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "Frame rate", fps, NW_CHOICES(nw_row_rates)) \
    X(ASPECT, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "Aspect", aspect, NW_CHOICES(nw_row_aspects)) \
    X(HUD, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "HUD", hud, NW_CHOICES(nw_row_huds)) \
    X(GRAPHICS_CARD, VIDEO, CHOICE, SETTINGS, NEXT_START, FREE, "Settings/Video", "Graphics card", gpu, \
      NW_CHOICES(nw_row_cards), \
      .hint = "Auto lets Windows and the graphics driver choose; NuWorld asks for the faster card.") \
    S(IMAGE, VIDEO, "Settings/Video", "Image") \
    X(INTERNAL_SCALE, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "Internal scale", scale, \
      NW_CHOICES(nw_row_scales)) \
    X(MSAA, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "MSAA", msaa, NW_CHOICES(nw_row_samples)) \
    X(TEXTURE_FILTER, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "Texture filter", filter, \
      NW_CHOICES(nw_row_filters)) \
    X(INTERPOLATION, VIDEO, TOGGLE, SETTINGS, NOW, FREE, "Settings/Video", "Interpolation", interpolation, \
      NW_CHOICES(nw_row_offon)) \
    S(EFFECTS, VIDEO, "Settings/Video", "Effects") \
    X(GEMS, VIDEO, CHOICE, SETTINGS, NOW, FREE, "Settings/Video", "Gems and relics", gems, NW_CHOICES(nw_row_looks)) \
    X(DRAW_DISTANCE, VIDEO, SLIDER, SETTINGS, NOW, FIXED, "Settings/Video", "Draw distance %", draw_distance, \
      .min = 100, .max = NW_DRAW_DISTANCE_MAX, .step = 25, .ps2 = 100, .nuworld = 400, \
      .hint = "How far objects are drawn; 100 is the PS2's") \
    X(FOG, VIDEO, SLIDER, SETTINGS, NOW, FREE, "Settings/Video", "Fog %", fog, .max = 100, .step = 10, .ps2 = 100, \
      .nuworld = 40, \
      .hint = "How strong the levels' fog is; Smokey and the Bandicoot and Fahrenheit Frenzy start at 100 and put " \
              "yours back after") \
    X(DISTANCE_BLUR, VIDEO, TOGGLE, SETTINGS, NOW, FREE, "Settings/Video", "Distance blur", blur, \
      NW_CHOICES(nw_row_offon), .hint = "The PS2 blurs what the fog covers") \
    X(HEAT_HAZE, VIDEO, TOGGLE, SETTINGS, NOW, FREE, "Settings/Video", "Heat haze", haze, NW_CHOICES(nw_row_offon), \
      .hint = "The shimmer in the fire and underwater levels and over candle flames") \
    S(VOLUME, AUDIO, "Settings/Audio", "Volume") \
    X(MASTER, AUDIO, SLIDER, SETTINGS, NOW, FREE, "Settings/Audio", "Master", master_volume, .max = 100, .step = 10) \
    X(MUSIC, AUDIO, SLIDER, SAVE, NOW, FREE, "Settings/Audio", "Music", music, .max = 100, .step = 5) \
    X(SFX, AUDIO, SLIDER, SAVE, NOW, FREE, "Settings/Audio", "SFX", sfx, .max = 100, .step = 5) \
    X(VOICE, AUDIO, SLIDER, SETTINGS, NOW, FREE, "Settings/Audio", "Voice", voice_volume, .max = 100, .step = 10) \
    X(SURROUND, AUDIO, TOGGLE, SAVE, NOW, FREE, NULL, "Surround", surround) \
    S(SUBTITLES_SECTION, AUDIO, "Settings/Audio", "Subtitles") \
    X(SUBTITLES, AUDIO, TOGGLE, SETTINGS, NOW, FREE, "Settings/Audio", "Subtitles", subtitles) \
    X(TITLE_SUBTITLES, AUDIO, TOGGLE, SETTINGS, NOW, FREE, "Settings/Audio", "Subtitles on title screen", \
      title_subtitles) \
    S(GAMEPAD, CONTROLS, NULL, "Gamepad") \
    X(RUMBLE, CONTROLS, SLIDER, SETTINGS, NOW, FREE, "Settings/Controls", "Rumble %", controls.rumble, .max = 100, \
      .step = 10) \
    X(LEFT_DEADZONE, CONTROLS, SLIDER, SETTINGS, NOW, FREE, "Settings/Controls", "Left stick deadzone %", \
      controls.left_deadzone, .max = 90, .step = 5) \
    X(RIGHT_DEADZONE, CONTROLS, SLIDER, SETTINGS, NOW, FREE, "Settings/Controls", "Right stick deadzone %", \
      controls.right_deadzone, .max = 90, .step = 5) \
    X(TRIGGER_PRESS, CONTROLS, SLIDER, SETTINGS, NOW, FREE, "Settings/Controls", "Trigger press point %", \
      controls.trigger_press, .min = 1, .max = 100, .step = 5) \
    X(PROMPTS, CONTROLS, CHOICE, SETTINGS, NOW, FREE, "Settings/Controls", "Button prompts", controls.prompts, \
      NW_CHOICES(nw_row_prompts)) \
    S(BUTTONS_SECTION, CONTROLS, NULL, "Buttons") \
    X(BUTTONS, CONTROLS, LINK, SETTINGS, NOW, FIXED, NULL, "Change buttons", controls) \
    S(TOUCH, CONTROLS, NULL, "Touch") \
    X(TOUCH_SIZE, CONTROLS, SLIDER, SETTINGS, NOW, FREE, NULL, "Touch button size %", touch.size, .min = 60, \
      .max = 150, .step = 10) \
    X(TOUCH_OPACITY, CONTROLS, SLIDER, SETTINGS, NOW, FREE, NULL, "Touch button opacity %", touch.opacity, .min = 10, \
      .max = 100, .step = 10) \
    X(TOUCH_MOVEMENT, CONTROLS, CHOICE, SETTINGS, NOW, FREE, NULL, "Touch movement", touch.dpad, \
      NW_CHOICES(nw_row_touch_moves)) \
    X(TOUCH_SHOULDERS, CONTROLS, CHOICE, SETTINGS, NOW, FREE, NULL, "Touch shoulder buttons", touch.latch, \
      NW_CHOICES(nw_row_touch_shoulders)) \
    S(MOVEMENT, GAMEPLAY, NULL, "Movement") \
    X(PROFILE, GAMEPLAY, CHOICE, SETTINGS, NOW, FIXED, NULL, "Profile", movement, NW_CHOICES(nw_row_profiles)) \
    S(HUD_SECTION, GAMEPLAY, "Gameplay", "HUD") \
    X(AIR_INDICATOR, GAMEPLAY, TOGGLE, SETTINGS, NOW, FIXED, "Gameplay", "Air indicator", air_indicator) \
    X(BOSS_HEALTH, GAMEPLAY, TOGGLE, SETTINGS, NOW, FIXED, "Gameplay", "Boss health visuals", boss_health) \
    S(CAMERA, GAMEPLAY, NULL, "Camera") \
    X(CAMERA_STABILITY, GAMEPLAY, SLIDER, SETTINGS, NOW, FIXED, "Gameplay/Camera", "Jump stability %", \
      camera_stability, .max = 100, .step = 10, .ps2 = 0, .nuworld = 50, \
      .hint = "0 follows the jump as the PS2, 100 holds the height until he lands") \
    S(HINTS_AND_FIXES, GAMEPLAY, "Gameplay", "Hints and fixes") \
    X(VEHICLE_HINTS, GAMEPLAY, TOGGLE, SETTINGS, NOW, FIXED, "Gameplay", "Vehicle control hints", vehicle_hints) \
    X(BUG_FIXES, GAMEPLAY, TOGGLE, SETTINGS, NOW, FIXED, "Gameplay", "PS2 bug fixes", bug_fixes) \
    S(MINIGAMES, EXTRAS, "Extras", "Minigames") \
    X(HUB_MINIGAME, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Crunch loading minigame", hub_minigame) \
    X(LOADING_MINIGAME, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Play minigame on loading screen", \
      loading_minigame) \
    S(WARP_ROOM, EXTRAS, "Extras", "Warp Room", .shown = NW_MENU_NUWORLD) \
    X(BOSS_PICS, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Show boss level previews", boss_pics, \
      .shown = NW_MENU_NUWORLD) \
    X(LEVEL_PREVIEWS, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Show new level previews", level_previews, \
      .shown = NW_MENU_NUWORLD) \
    X(LASER_GATES, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "New laser gates", laser_gates, \
      .shown = NW_MENU_NUWORLD) \
    S(STORY, EXTRAS, "Extras", "Story") \
    X(FIRST_BOSS_CUT, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Play unused Aku Aku cutscene", first_boss_cut) \
    S(FUN, EXTRAS, "Extras", "Fun") \
    X(HOLIDAY, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "Holiday changes", holiday) \
    X(WOMBAT, EXTRAS, TOGGLE, SETTINGS, NOW, FIXED, "Extras", "WOMBAT cheat", wombat) \
    S(RECORDS, TRIALS, NULL, "Records") \
    X(LONG_NAMES, TRIALS, TOGGLE, SETTINGS, NOW, FIXED, "Time Trials", "Names of up to 8 letters", long_time_names) \
    X(RELIC_SPIN, TRIALS, TOGGLE, SETTINGS, NOW, FIXED, "Time Trials", "Turning relic on records", relic_spin) \
    S(GAME, SYSTEM, NULL, "Game") \
    X(LANGUAGE, SYSTEM, CHOICE, SAVE, NOW, FREE, NULL, "Language", language, NW_CHOICES(nw_row_languages)) \
    X(AUTOSAVE, SYSTEM, TOGGLE, SAVE, NOW, FIXED, NULL, "Autosave", autosave) \
    X(HARDWARE_SPEED, SYSTEM, TOGGLE, SETTINGS, NOW, FIXED, "Settings/System", "PS2 load times (hardware speed)", \
      hardware_speed) \
    S(NUWORLD, SYSTEM, NULL, "NuWorld") \
    X(DISCORD, SYSTEM, TOGGLE, SETTINGS, NOW, FREE, "Settings/System", "Discord Rich Presence", discord, \
      .shown = NW_MENU_PLAY) \
    X(UPDATES, SYSTEM, TOGGLE, SETTINGS, NOW, FREE, "Settings/System", "Check for updates", updates, \
      .shown = NW_MENU_PLAY) \
    X(HITBOXES, NONE, TOGGLE, SETTINGS, NOW, FIXED, "Debug", "Hitboxes", hitboxes, .shown = NW_MENU_NUWORLD) \
    X(NATIVE_MENUS, NONE, TOGGLE, SETTINGS, NOW, FIXED, "Settings/System", "Native menus", native_menus, \
      .shown = NW_MENU_NUWORLD)

#define NW_ROW_ID(id, ...) NW_ROW_##id,
typedef enum NwRowId { NW_ROWS(NW_ROW_ID, NW_ROW_ID) NW_ROW_COUNT } NwRowId;
#undef NW_ROW_ID

const NwRow *nw_rows(int *count);
const NwRow *nw_row(int id);
bool nw_row_shown(const NwRow *r, bool play, bool nuworld);
bool nw_row_open(const NwRow *r, const NwMenuView *v, bool counted);
int nw_row_count(const NwRow *r, const NwMenuView *v);
bool nw_row_waits(const NwRow *r, const NwMenuView *v);
int nw_row_get(const NwRow *r, const NwMenuView *v);
int nw_row_step(const NwRow *r, const NwMenuView *v, int by, bool again);
bool nw_row_set(const NwRow *r, const NwMenuView *v, NwSettings *s, int value);
const char *nw_row_name(const NwRow *r, const NwMenuView *v, int index, char *buf, size_t size);

int nw_bind_value(NwBind b);
bool nw_bind_of(int value, NwBind *b);

#endif
