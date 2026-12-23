#include "game.h"
#include "config.h"
#include "input.h"
#include "language.h"
#include "display.h"
#include "menu.h"
#include "overlay.h"
#include "player.h"
#include "state.h"
#include "subtitles.h"
#ifdef DEBUG
#include "debug.h"
#endif

volatile GameState state;
Scene scene;

static Object interaction_of(Object component, Object actor) {
    for (Object c = component; c; c = prop_object(c, "AttachParent"))
        if (obj_class(c) == scene.interaction_class) return c;
    struct {
        Object class, return_value;
    } params = {.class = scene.interaction_class};
    return actor && call_function(actor, "GetComponentByClass", &params, sizeof params) ? params.return_value : NULL;
}

static Object sweep_view(float radius, int exact_shapes, float *distance) {
    static struct __attribute__((packed)) {
        Object context;
        FVector start, end;
        float radius;
        uint8_t channel, exact_shapes, padding[2];
        Object *ignored;
        int ignored_count, ignored_capacity;
        uint8_t draw_debug, padding2[7];
        char *hits;
        int hit_count, hit_capacity;
        uint8_t ignore_self, padding3[3];
        float colours[8], draw_time;
        uint8_t return_value, padding4[7];
    } trace;
    enum { HIT_SIZE = 0x88, HIT_DISTANCE = 0x08, HIT_ACTOR = 0x64, HIT_COMPONENT = 0x6c };
    const float START = 15, END = config.reach * 100;

    FTransform eye;
    if (!scene.interaction_class || !get_transform(scene.camera, &eye)) return NULL;
    const float *p = eye.position;
    FVector forward = transform_forward(&eye);
    Object hands[2] = {scene.left_hand, scene.right_hand};

    trace.context = scene.pawn;
    trace.start = (FVector){p[0] + forward.x * START, p[1] + forward.y * START, p[2] + forward.z * START};
    trace.end = (FVector){p[0] + forward.x * END, p[1] + forward.y * END, p[2] + forward.z * END};
    trace.radius = radius;
    trace.channel = 2;
    trace.exact_shapes = exact_shapes;
    trace.ignored = hands;
    trace.ignored_count = trace.ignored_capacity = 2;
    trace.ignore_self = 1;
    if (!call_function(function_library("Default__KismetSystemLibrary"), "SphereTraceMulti", &trace, sizeof trace))
        return NULL;

    for (int i = 0; i < trace.hit_count; i++) {
        char *hit = trace.hits + i * HIT_SIZE;
        Object component = resolve_weak_pointer((int *)(hit + HIT_COMPONENT));
        Object actor = resolve_weak_pointer((int *)(hit + HIT_ACTOR));
        Object interaction = interaction_of(component, actor);
        if (interaction && prop_bool(interaction, "bAllowInteraction")) {
            *distance = (START + FIELD(hit, HIT_DISTANCE, float)) / 100;
            return interaction;
        }
    }
    return NULL;
}

static int belongs_to_item(Object interaction) {
    return interaction && obj_class_starts_with(obj_outer(interaction), "BP_Item");
}

static Object aim_target(float *distance) {
    float thick_distance = 0, thin_distance = 0;
    Object thick = sweep_view(4, 0, &thick_distance), thin = sweep_view(0.7f, 1, &thin_distance);
    if (thin && (!thick || (belongs_to_item(thin) && !belongs_to_item(thick)))) {
        *distance = thin_distance;
        return thin;
    }
    *distance = thick_distance;
    return thick;
}

static Object aimed_at;

static void update_aim(void) {
    float distance = 0;
    Object thing = state.paused ? NULL : aim_target(&distance);
    state.aim_with_left = thing && !state.left_hand_full && obj_is_a(obj_outer(thing), "BP_Item_Base_Flashlight_C");
    state.target = thing ? distance : 0;
    aimed_at = thing;
}

static void update_click(void) {
    enum { HOLD_FRAMES = 4, NOTICE_TIME = 300, RETRY_TIME = 250, MAX_RETRIES = 3 };
    static enum { IDLE, WAITING, PULLING } phase;
    static int was_down, frames, retries;
    static DWORD phase_start;
    static Object item;

    DWORD now = GetTickCount();
    int down = window_focused() && key_down(VK_LBUTTON), clicked = down && !was_down;
    was_down = down;

    if (state.paused || !state.playing) {
        state.trigger_left = down;
        state.trigger_right = down && !state.paused;
        phase = IDLE;
        item = NULL;
        return;
    }

    if (clicked) {
        phase = WAITING;
        phase_start = now;
        item = NULL;
        retries = 0;
    }

    if (phase == WAITING) {
        Object hand = state.aim_with_left ? scene.left_hand : scene.right_hand;
        int noticed = prop_object(hand, "HightLightInteractionComponent") != NULL;
        if (!state.target || noticed || now - phase_start > NOTICE_TIME) {
            phase = PULLING;
            frames = 0;
            item = belongs_to_item(aimed_at) ? aimed_at : NULL;
        }
    }
    if (phase == PULLING && ++frames > HOLD_FRAMES && !down) {
        phase = IDLE;
        phase_start = now;
    }

    if (phase == IDLE && item && now - phase_start > RETRY_TIME) {
        if (aimed_at == item && retries < MAX_RETRIES) {
            retries++;
            phase = PULLING;
            frames = 0;
            log_line("click again");
        } else {
            item = NULL;
        }
    }

    state.trigger_left = phase == PULLING && state.aim_with_left;
    state.trigger_right = phase == PULLING && !state.aim_with_left;
}

static void set_movement(Object movement, const char *name, float value) {
    float *current = (float *)prop(movement, name);
    if (!current || *current == value) return;
    log_line("%s %g -> %g", name, *current, value);
    *current = value;
}

static void update_walking(void) {
    Object movement = prop_object(scene.pawn, "CharacterMovement");

    set_movement(movement, "MaxAcceleration", 1600);
    set_movement(movement, "BrakingDecelerationWalking", 1000);
    set_movement(movement, "GroundFriction", 8);

    static int was_running;
    float *minimum_speed = (float *)prop(movement, "MinAnalogWalkSpeed");
    int now_running = player_is_running();
    if (minimum_speed && config.shift_speed > 0 && (now_running || was_running)) {
        *minimum_speed = now_running ? config.shift_speed * 100 : 0;
        was_running = now_running;
    }
}

static void set_component_visible(Object actor, const char *component_name, int visible) {
    Object component = prop_object(actor, component_name);
    if (!component || prop_bool(component, "bVisible") == visible) return;
    uint8_t params[2] = {(uint8_t)visible, 0};
    call_function(component, "SetVisibility", params, sizeof params);
}

static void show_hand(Object hand, int visible) {
    set_component_visible(hand, "HandMesh", visible);
    set_component_visible(hand, "SplineMesh", visible);
    set_component_visible(hand, "DefaultControllerMesh", 0);
}

static void update_list(void) {
    const char *stage = prop(scene.game_instance, "IntroState"), *map = prop(scene.game_instance, "eCurrMap");
    int allowed = prop_bool(scene.pawn, "bUseAbleItemPaper") && stage && *stage <= STAGE_TEST && map &&
                  *map <= MAP_STORAGE_ROOM && !prop_object(scene.right_hand, "AttachedActor");
    int is_open = prop_bool(scene.pawn, "IsSelectedItemPaper");

    static DWORD closed_by_game;
    DWORD now = GetTickCount();
    if (allowed && player_list_raised() >= 1 && !is_open) closed_by_game = now;
    state.has_list = allowed && now - closed_by_game > 150;

    if (!state.has_list && is_open) {
        uint8_t hidden[8] = {1};
        call_function(scene.right_hand, "ActiveItemPaper", hidden, sizeof hidden);
        set_prop_bool(scene.pawn, "IsSelectedItemPaper", 0);
    }
}

static void update_hands(void) {
    int show_watch = player_watch_raised() > 0, show_list = player_list_raised() > 0;
    show_hand(scene.left_hand, show_watch && !state.paused);
    show_hand(scene.right_hand, show_list && !state.paused);
    set_component_visible(prop_object(scene.left_hand, "Flash"), "FlashMesh", !state.paused);

    Object watch = prop_object(scene.left_hand, "Watch");
    if (watch && prop_bool(watch, "bHidden") == show_watch) set_actor_hidden(watch, !show_watch);
}

static void find_player(void) {
    scene.game_instance = prop_object(scene.world, "OwningGameInstance");
    Object **local_players = (Object **)prop(scene.game_instance, "LocalPlayers");
    Object controller = local_players && *local_players ? prop_object(**local_players, "PlayerController") : NULL;
    Object pawn = prop_object(controller, "AcknowledgedPawn");
    if (!obj_is_a(pawn, "BP_VRPawnNew_C")) pawn = NULL;

    scene.pawn = pawn;
    scene.left_hand = prop_object(pawn, "LeftController");
    scene.right_hand = prop_object(pawn, "RightController");
    scene.camera = prop_object(pawn, "VRReplicatedCamera");
    state.playing = scene.left_hand && scene.right_hand && scene.camera;

    Object settings = prop_object(prop_object(scene.world, "PersistentLevel"), "WorldSettings");
    int paused = prop_object(settings, "Pauser") != NULL;
    lock_state();
    state.paused = paused;
    unlock_state();
}

static void find_interaction_class(void) {
    if (scene.interaction_class) return;
    Object any = prop_object(scene.right_hand, "HightLightInteractionComponent");
    if (!any) any = find_object("BP_InteractionComponent_C", NULL);
    if (any) scene.interaction_class = obj_class(any);
}

static int pointer_style(void) {
    if (state.paused) return POINTER_MOUSE;
    if (!config.crosshair || state.at_title || player_list_raised() > 0.5f) return POINTER_NONE;
    return state.target > 0 ? POINTER_RING : POINTER_DOT;
}

static int layout_ok(void) {
    static int checked, ok;
    if (checked) return ok;
    checked = 1;
    ok = !strcmp(name_text(0), "None");
    if (ok)
        log_line("game thread %lu", GetCurrentThreadId());
    else
        log_line("engine: unknown layout");
    return ok;
}

void game_update(void) {
    static int64_t last_update;
    int64_t now = clock_now();
    if (!unreal_known_version() || now - last_update < clock_rate() / 1000 || !layout_ok()) return;
    last_update = now;

    Object world = FIELD(exe_address(EXE_WORLD), 0, Object);
    if (!world) return;
    int new_level = world != scene.world;
    if (new_level) {
        forget_lookups();
        scene = (Scene){.world = world};
        log_line("level %s", obj_name(world));
        player_look_level();
    }
    scene.frame++;

    window_mode_update();
    language_update(new_level);
    find_player();
    if (state.playing) {
        find_interaction_class();
        title_update();
        menu_update(new_level);
        update_walking();
        update_list();
        update_hands();
        update_aim();
    } else {
        state.at_title = state.has_list = state.aim_with_left = state.left_hand_full = 0;
        state.target = 0;
        aimed_at = NULL;
    }
    update_click();
    subtitles_update();
    overlay_set_pointer(pointer_style());
#ifdef DEBUG
    debug_update();
#endif
}
