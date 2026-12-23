#include "language.h"
#include "config.h"
#include "game.h"
#include "player.h"
#include "unreal.h"

#define TEXT_TABLE_PACKAGE L"/Game/BluePrints/GameData/StringDataTable"

const char *const language_names[LANG_COUNT] = {"ko", "en", "ja", "zh-Hans", "zh-Hant"};
int text_language = -1;

int language_from_name(const char *name) {
    for (int i = 0; i < LANG_COUNT; i++)
        if (!_stricmp(name, language_names[i])) return i;
    for (int i = LANG_KO; i <= LANG_JA; i++)
        if (!_strnicmp(name, language_names[i], 2)) return i;
    if (!_strnicmp(name, "zh", 2)) return LANG_ZH_HANS;
    if (!_strnicmp(name, "kr", 2)) return LANG_KO;
    return -1;
}

static void widen(wchar_t out[16], int language) { mbstowcs(out, language_names[language], 16); }

// separate text language
#define GROUP_SECTION L"Internationalization.AssetGroupClasses"
#define GROUP_NAME L"ModText"

static int section_added;

static int set_group_language(void) {
    uint8_t (*set_language)(FName, FString *, int) = exe_address(EXE_SET_GROUP_LANGUAGE);
    wchar_t name[16];
    widen(name, text_language);
    FString language = fstring(name);
    return set_language(make_name(GROUP_NAME), &language, 0);
}

static int text_code_ok(void) {
    static const uint8_t set_string[8] = {0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x57, 0x41};
    static const uint8_t empty_section[8] = {0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53, 0x56};
    static const uint8_t set_language[8] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x4c};
    return exe_function(EXE_CONFIG_SET_STRING, set_string) && exe_function(EXE_CONFIG_EMPTY_SECTION, empty_section) &&
           exe_function(EXE_SET_GROUP_LANGUAGE, set_language);
}

void language_pin_text(void) {
    if (text_language < 0 || !unreal_known_version() || section_added) return;
    if (!text_code_ok()) {
        log_line("text language: unexpected code");
        return;
    }
    void *engine_config = FIELD(exe_address(EXE_CONFIG), 0, void *);
    FString *ini_name = exe_address(EXE_GAME_INI_NAME);
    if (!engine_config || ini_name->length < 2) {
        log_line("text language: config not ready");
        return;
    }

    void (*set_string)(void *, const wchar_t *, const wchar_t *, const wchar_t *, FString *) =
        exe_address(EXE_CONFIG_SET_STRING);
    set_string(engine_config, GROUP_SECTION, GROUP_NAME, L"DataTable", ini_name);
    section_added = 1;

    void **package_list = (void **)((char *)exe_address(EXE_LOCALISER) + 0x50);
    int was_built = package_list[0] != NULL;
    if (was_built) package_list[0] = package_list[1] = NULL;

    int ok = set_group_language();
    log_line("text language %s: %s%s", language_names[text_language], ok ? "ok" : "failed",
             was_built ? ", rebuilt" : "");
}

static void remove_config_section(void) {
    if (!section_added) return;
    static int done;
    if (done) return;
    done = 1;
    void (*empty_section)(void *, const wchar_t *, FString *) = exe_address(EXE_CONFIG_EMPTY_SECTION);
    empty_section(FIELD(exe_address(EXE_CONFIG), 0, void *), GROUP_SECTION, exe_address(EXE_GAME_INI_NAME));
}

static void build_package_list(void) {
    if (text_language < 0 || !unreal_known_version()) return;
    static const uint8_t code[8] = {0x4c, 0x89, 0x44, 0x24, 0x18, 0x55, 0x57, 0x48};
    void *(*localise)(void *, FName *, FName) = exe_function(EXE_LOCALISE_PACKAGE, code);
    if (!localise) return;

    FName result = 0;
    set_group_language();
    localise(exe_address(EXE_LOCALISER), &result, make_name(TEXT_TABLE_PACKAGE));
    log_line("texts from %s", result ? name_text((int)result) : "original");
}

typedef void NativeFunction(Object context, char *frame, void *result);
static NativeFunction *original_get_language;

static void title_get_language(Object context, char *frame, void *result) {
    original_get_language(context, frame, result);

    Object calling_function = FIELD(frame, 0x10, Object);
    Object caller = calling_function ? obj_outer(calling_function) : NULL;
    if (!caller || strcmp(obj_name(caller), "BP_TitleSpawner_C")) return;

    log_line("title");
    player_look_level();
    FString *language = result;
    if (text_language >= 0 && language->text && language->length > 2) {
        wchar_t *text = (wchar_t *)language->text;
        text[0] = language_names[text_language][0];
        text[1] = language_names[text_language][1];
        text[2] = 0;
    }
}

static void hook_title_language(void) {
    if (original_get_language) return;
    Object library = find_object("Class", "KismetInternationalizationLibrary");
    Object function = library ? FIELD(library, STRUCT_FIRST_FIELD, Object) : NULL;
    while (function && strcmp(obj_name(function), "GetCurrentLanguage")) function = FIELD(function, FIELD_NEXT, Object);
    if (function) {
        original_get_language = FIELD(function, FUNCTION_NATIVE, void *);
        FIELD(function, FUNCTION_NATIVE, void *) = title_get_language;
    }
    log_line("logo language %s", function ? "ok" : "not set");
}

static Object internationalisation(void) { return function_library("Default__KismetInternationalizationLibrary"); }

int voice_language(void) {
    FString result = {0};
    char name[32] = "";
    if (call_function(internationalisation(), "GetCurrentLanguage", &result, sizeof result) && result.text)
        for (size_t i = 0; i < sizeof name - 1 && result.text[i]; i++) {
            name[i] = (char)result.text[i];
            name[i + 1] = 0;
        }
    int language = language_from_name(name);
    return language < 0 ? LANG_KO : language;
}

static void set_voice_from_config(void) {
    int wanted = language_from_name(config.voice);
    if (wanted < 0) return;
    if (voice_language() == wanted) {
        log_line("voices in %s", language_names[wanted]);
        return;
    }

    wchar_t name[16];
    widen(name, wanted);
    struct {
        FString language;
        uint8_t save, return_value, padding[6];
    } params = {.language = fstring(name), .save = 1};
    call_function(internationalisation(), "SetCurrentLanguage", &params, sizeof params);
    log_line("voices in %s: %s", language_names[wanted], params.return_value ? "ok" : "failed");
    build_package_list();
}

static void save_voice_if_changed(void) {
    int now = voice_language(), saved = language_from_name(config.voice);
    if (saved < 0 || saved == now) return;
    wchar_t name[16];
    widen(name, now);
    strcpy(config.voice, language_names[now]);
    log_line("ini: Voice=%s %s", config.voice, config_save(L"Voice", name) ? "saved" : "not saved");
}

typedef struct {
    void **address;
    Object function;
    int function_index;
} TableReference;

static TableReference references[256];
static int reference_count;

static void take_reference(void **address, Object function) {
    references[reference_count++] = (TableReference){address, function, object_index(function)};
    *address = NULL;
}

static void clear_table_references(Object table) {
    reference_count = 0;
    for (int i = 0, count = object_count(); i < count; i++) {
        Object function = object_at(i);
        if (!function || strcmp(obj_name(obj_class(function)), "Function")) continue;

        Object *used = FIELD(function, FUNCTION_REFERENCES, Object *);
        int used_count = FIELD(function, FUNCTION_REFERENCE_COUNT, int);
        if (!used || used_count <= 0 || used_count > 10000) continue;
        for (int k = 0; k < used_count; k++)
            if (used[k] == table && reference_count < ARRAY_SIZE(references))
                take_reference((void **)&used[k], function);

        char *script = FIELD(function, FUNCTION_SCRIPT, char *);
        int size = FIELD(function, FUNCTION_SCRIPT_SIZE, int);
        for (int k = 0; script && k + (int)sizeof(Object) <= size; k++)
            if (*(Object *)(script + k) == table && reference_count < ARRAY_SIZE(references)) {
                take_reference((void **)(script + k), function);
                k += sizeof(Object) - 1;
            }
    }
}

static void restore_table_references(Object table) {
    for (int i = 0; i < reference_count; i++) {
        const TableReference *r = &references[i];
        if (object_at(r->function_index) == r->function && !*r->address) *r->address = table;
    }
    log_line("text table: %d references", reference_count);
    reference_count = 0;
}

static Object load_text_table(void) {
    struct {
        FName object_path, package_name, package_path, asset_class;
        uint8_t other_asset_data[0x30];
        Object return_value;
    } params = {
        .object_path = make_name(TEXT_TABLE_PACKAGE L".StringDataTable"),
        .package_name = make_name(TEXT_TABLE_PACKAGE),
        .package_path = make_name(L"/Game/BluePrints/GameData"),
        .asset_class = make_name(L"DataTable"),
    };
    call_function(function_library("Default__AssetRegistryHelpers"), "GetAsset", &params, sizeof params);
    return params.return_value;
}

static void follow_voice_language(int new_level) {
    enum { TIMEOUT = 60 };
    static int language = -1, waiting, frames;

    if (new_level && !waiting) {
        int now = voice_language(), changed = language >= 0 && now != language;
        language = now;
        Object table = changed ? find_object("DataTable", "StringDataTable") : NULL;
        Object system = function_library("Default__KismetSystemLibrary");
        if (!table || !system) return;

        clear_table_references(table);
        uint8_t no_params[8] = {0};
        call_function(system, "CollectGarbage", no_params, sizeof no_params);
        waiting = 1;
        frames = 0;
        log_line("text language is now %s", language_names[language]);
        return;
    }

    if (!waiting || ++frames <= 2) return;
    Object table = find_object("DataTable", "StringDataTable");
    if (table && frames < TIMEOUT) return;

    if (table)
        log_line("text table: still in use");
    else
        table = load_text_table();
    restore_table_references(table);
    waiting = 0;
    log_line("text table %s", table ? "loaded" : "missing");

    uint8_t no_params[8] = {0};
    if (table && frames < TIMEOUT)
        call_function(prop_object(scene.world, "AuthorityGameMode"), "RestartGame", no_params, sizeof no_params);
}

void language_init(void) {
    static int done;
    build_package_list();
    if (done || !unreal_known_version() || !unreal_objects_exist()) return;
    done = 1;
    set_voice_from_config();
    hook_title_language();
}

void language_update(int new_level) {
    if (new_level) save_voice_if_changed();
    remove_config_section();
    if (text_language < 0)
        follow_voice_language(new_level);
    else if (new_level)
        set_group_language();
}
