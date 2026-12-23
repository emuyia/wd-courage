#include "menu.h"
#include "display.h"
#include "game.h"
#include "player.h"
#include "state.h"

static void update_menu_pointer(void) {
    static Object flashlight_taken_from;
    if (flashlight_taken_from != scene.pawn) flashlight_taken_from = NULL;

    Object pointer = prop_object(scene.left_hand, "WidgetInteractionComp");
    float *reach = (float *)prop(pointer, "InteractionDistance");
    if (reach) *reach = 300;

    int holds_flashlight = prop_bool(scene.pawn, "IsSelectedFlash");
    state.left_hand_full = holds_flashlight || flashlight_taken_from;
    if (state.paused) {
        if (holds_flashlight) {
            flashlight_taken_from = scene.pawn;
            set_prop_bool(scene.pawn, "IsSelectedFlash", 0);
        }
        set_prop_bool(pointer, "bEnableHitTesting", 1);
    } else if (flashlight_taken_from) {
        set_prop_bool(pointer, "bEnableHitTesting", 0);
        set_prop_bool(scene.pawn, "IsSelectedFlash", 1);
        flashlight_taken_from = NULL;
    }
}

static void patch_language_quit(void) {
    enum { SCRIPT_SIZE = 7922, CHECKED_AT = 4683, JUMP_AT = 4697 };
    enum { OP_CHECKED = 0x1b, OP_END_OF_THREAD = 0x4d };
    static const uint8_t jump[5] = {0x06, 15, 0, 0, 0};

    Object function = find_object("Function", "ExecuteUbergraph_WBP_SteamMenu");
    if (!function || FIELD(function, FUNCTION_SCRIPT_SIZE, int) != SCRIPT_SIZE) return;
    uint8_t *script = FIELD(function, FUNCTION_SCRIPT, uint8_t *);
    if (!script || script[CHECKED_AT] != OP_CHECKED || memcmp(script + JUMP_AT, jump, sizeof jump)) return;
    script[JUMP_AT] = OP_END_OF_THREAD;
    log_line("menu quit patched");
}

static void fit_menu_to_window(void) {
    enum { STATE_END_MENU = 4 };
    const float DISTANCE = 70, FILL = 0.96f;

    Object menu = prop_object(scene.pawn, "OptionMenu"), board = prop_object(menu, "Widget");
    const int *size = (int *)prop(board, "DrawSize");
    const float *pivot = (float *)prop(board, "Pivot");
    FTransform eye;
    if (!size || !pivot || size[0] < 1 || size[1] < 1 || !get_transform(scene.camera, &eye)) return;

    FVector forward = transform_forward(&eye);
    float length = sqrtf(forward.x * forward.x + forward.y * forward.y);
    if (length < 0.01f) return;
    forward.x /= length;
    forward.y /= length;

    float extent_x, extent_y;
    view_extent(&extent_x, &extent_y);
    float scale = 2 * DISTANCE * FILL * fminf(extent_x / size[0], extent_y / size[1]);
    float side = (pivot[0] - 0.5f) * size[0] * scale, up = (0.5f - pivot[1]) * size[1] * scale;

    const char *menu_state = prop(prop_object(menu, "SteamMenu"), "MenuState");
    if (menu_state && *menu_state == STATE_END_MENU) up -= DISTANCE * extent_y * 0.42f;

    const float *p = eye.position;
    set_scale(board, "SetWorldScale3D", (FVector){scale, scale, scale});
    set_location(board, "K2_SetWorldLocation",
                 (FVector){p[0] + forward.x * DISTANCE - forward.y * side,
                           p[1] + forward.y * DISTANCE + forward.x * side, p[2] + up});
}

static void capitalise_close_button(void) {
    Object table = find_object("DataTable", "StringDataTable");
    if (!table) return;
    char *rows = FIELD(table, DATA_TABLE_ROWS, char *);
    int count = FIELD(table, DATA_TABLE_ROW_COUNT, int);
    if (!rows || count >= 1000) return;

    for (int i = 0; i < count; i++) {
        char *row = rows + i * DATA_TABLE_ROW_SIZE;
        if (strcmp(name_text(FIELD(row, 0, int)), "LEADERBOARD_BOARD_BUTTON_EXIT")) continue;
        FString *text = FIELD(row, 8, FString *);
        if (!text || !text->text || text->length != 6 || wcscmp(text->text, L"close")) continue;
        *(wchar_t *)text->text = L'C';
        log_line("Close");
    }
}

void menu_update(int new_level) {
    static int was_paused = -1;
    int changed = state.paused != was_paused;
    was_paused = state.paused;

    if (changed || new_level) capitalise_close_button();
    if (changed && state.paused) patch_language_quit();
    update_menu_pointer();
    if (state.paused) fit_menu_to_window();
}

#define SQUASHED 0.02f
#define TITLE_DISTANCE 150

#define GIRL_SCALE 0.86f
static const float SIGHT_Y = 40, SIGHT_Z = 237;

typedef struct {
    float left, bottom, right, top;
    float width_share, height_share;
    float raised;
} LogoLayout;

static const LogoLayout KOREAN_LOGO = {-1080, -737, 1119, 886, 0.70f, 0.58f, 0.07f};
static const LogoLayout ENGLISH_LOGO = {-600, -207, 594, 548, 0.706f, 0.535f, 0.027f};

static Object find_title(void) {
    static Object spawner;
    static int spawner_index, wait;
    if (spawner && object_at(spawner_index) != spawner) spawner = NULL;
    if (!spawner && wait++ % 16 == 0) {
        spawner = find_object("BP_TitleSpawner_C", NULL);
        if (spawner) spawner_index = object_index(spawner);
    }
    Object title = prop_object(spawner, "Title");
    return prop_bool(title, "bActorIsBeingDestroyed") ? NULL : title;
}

static void squash_title(Object title) {
    Object girl = prop_object(title, "BG");
    const float *scale = (float *)prop(girl, "RelativeScale3D"), *place = (float *)prop(girl, "RelativeLocation");
    if (!scale || !place || fabsf(scale[1] - GIRL_SCALE) < 0.001f) return;

    set_location(
        girl, "K2_SetRelativeLocation",
        (FVector){place[0], SIGHT_Y + GIRL_SCALE * (place[1] - SIGHT_Y), SIGHT_Z + GIRL_SCALE * (place[2] - SIGHT_Z)});
    set_scale(girl, "SetRelativeScale3D", (FVector){1, GIRL_SCALE, GIRL_SCALE});

    char *layers = prop(title, "Widgets");
    Object *layer = layers ? FIELD(layers, 0, Object *) : NULL;
    int count = layers ? FIELD(layers, 8, int) : 0;
    for (int i = 0; i < count; i++) {
        const float *depth = (float *)prop(layer[i], "RelativeLocation");
        const float *parent_depth = (float *)prop(prop_object(layer[i], "AttachParent"), "RelativeLocation");
        if (!depth || !parent_depth) continue;
        int priority = 1000 + (int)(*depth + *parent_depth);
        call_function(layer[i], "SetTranslucentSortPriority", &priority, sizeof priority);
    }
    log_line("title %s", obj_name(title));
}

static void place_title(Object title, const FTransform *eye) {
    const LogoLayout *logo = obj_is_a(title, "BP_Title_en_C") ? &ENGLISH_LOGO : &KOREAN_LOGO;
    float width, height;
    view_extent(&width, &height);
    width *= 2 * TITLE_DISTANCE;
    height *= 2 * TITLE_DISTANCE;

    const float *p = eye->position;
    float x = p[0] - TITLE_DISTANCE;

    float scale = fminf(logo->width_share * width / (logo->right - logo->left),
                        logo->height_share * height / (logo->top - logo->bottom));
    set_scale(title, "SetActorScale3D", (FVector){scale * SQUASHED, scale, scale});
    set_location(title, "K2_SetActorLocation",
                 (FVector){x, p[1] - scale * (logo->left + logo->right) / 2,
                           p[2] + logo->raised * height - scale * (logo->bottom + logo->top) / 2});

    Object line = prop_object(title, "Widget_TitleNotify");
    float line_scale = fminf(5.91e-4f * width, 7.08e-4f * height);
    set_scale(line, "SetWorldScale3D", (FVector){line_scale * SQUASHED, line_scale, line_scale});
    set_location(line, "K2_SetWorldLocation", (FVector){x, p[1], p[2] - 0.36f * height});
}

void title_update(void) {
    const char *stage = prop(scene.game_instance, "IntroState");
    state.test_running = stage && *stage >= STAGE_TEST;

    Object title = stage && *stage == STAGE_TITLE ? find_title() : NULL;
    state.at_title = title != NULL;
    if (!title) return;

    if (prop_bool(title, "bHidden") != state.paused)
        set_actor_hidden(title, state.paused);

    FTransform eye;
    if (!get_transform(scene.camera, &eye)) return;
    FVector forward = transform_forward(&eye);
    float off = atan2f(forward.y, -forward.x);
    if (isfinite(off)) player_turn(-off);

    squash_title(title);
    place_title(title, &eye);
}
