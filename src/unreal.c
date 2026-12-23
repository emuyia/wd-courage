#include "unreal.h"
#include "memory.h"

static int known_version;

void *exe_address(uint32_t offset) {
    static char *base;
    if (!base) base = (char *)GetModuleHandleW(NULL);
    return base + offset;
}

void *exe_function(uint32_t offset, const uint8_t expected[8]) {
    void *code = exe_address(offset);
    return memcmp(code, expected, 8) ? NULL : code;
}

// startup crash
void unreal_init(void) {
    if (known_version) return;
    static const uint8_t original[] = {0x49, 0x8B, 0x07, 0xFF, 0x50, 0x08, 0x48, 0x85, 0xC0, 0x75, 0x19, 0x48};
    static const uint8_t jump[] = {0xEB, 0x4A};
    known_version = patch_memory(exe_address(EXE_STARTUP_CHECK), original, sizeof original, jump, sizeof jump);
    log_line("startup fix %s", known_version ? "ok" : "unknown version");
}

int unreal_known_version(void) { return known_version; }
int unreal_objects_exist(void) { return FIELD(exe_address(EXE_OBJECTS), 0, void *) != NULL; }

const char *name_text(int index) {
    enum { NAMES_PER_BLOCK = 0x4000, NAME_TEXT = 0x10 };
    char ***blocks = FIELD(exe_address(EXE_NAMES), 0, char ***);
    if (!blocks || index < 0 || !blocks[index / NAMES_PER_BLOCK]) return "?";
    char *entry = blocks[index / NAMES_PER_BLOCK][index % NAMES_PER_BLOCK];
    return entry ? entry + NAME_TEXT : "?";
}

FName make_name(const wchar_t *text) {
    void (*constructor)(FName *, const wchar_t *, int) = exe_address(EXE_MAKE_NAME);
    FName name;
    constructor(&name, text, 1);
    return name;
}

FString fstring(const wchar_t *text) {
    int length = (int)wcslen(text) + 1;
    return (FString){text, length, length};
}

const char *obj_name(Object object) { return object ? name_text(FIELD(object, OBJECT_NAME, int)) : "None"; }
Object obj_class(Object object) { return FIELD(object, OBJECT_CLASS, Object); }
Object obj_outer(Object object) { return FIELD(object, OBJECT_OUTER, Object); }
int object_index(Object object) { return FIELD(object, OBJECT_INDEX, int); }

int obj_is_a(Object object, const char *class_name) {
    if (!object) return 0;
    for (Object c = obj_class(object); c; c = FIELD(c, STRUCT_PARENT, Object))
        if (!strcmp(obj_name(c), class_name)) return 1;
    return 0;
}

int obj_class_starts_with(Object object, const char *prefix) {
    return object && !strncmp(obj_name(obj_class(object)), prefix, strlen(prefix));
}

typedef struct {
    Object object;
    int flags, cluster, serial, padding;
} ObjectSlot;
typedef struct {
    ObjectSlot *slots;
    int capacity, count;
} ObjectTable;
_Static_assert(sizeof(ObjectSlot) == 24, "object slot layout");

static const ObjectTable *object_table(void) { return exe_address(EXE_OBJECTS); }

int object_count(void) { return object_table()->count; }
Object object_at(int index) {
    return index >= 0 && index < object_count() ? object_table()->slots[index].object : NULL;
}

Object resolve_weak_pointer(const int *pointer) {
    int index = pointer[0], serial = pointer[1];
    if (!serial || index < 0 || index >= object_count()) return NULL;
    return object_table()->slots[index].serial == serial ? object_at(index) : NULL;
}

Object find_object(const char *class_name, const char *name) {
    for (int i = 0, count = object_count(); i < count; i++) {
        Object object = object_at(i);
        if (!object || (name && strcmp(obj_name(object), name))) continue;
        if (strcmp(obj_name(obj_class(object)), class_name)) continue;
        if (!name && !strncmp(obj_name(object), "Default__", 9)) continue;
        return object;
    }
    return NULL;
}

Object function_library(const char *name) {
    static struct {
        const char *name;
        Object object;
    } known[8];
    size_t used = 0;
    for (; used < ARRAY_SIZE(known) && known[used].name; used++)
        if (!strcmp(known[used].name, name)) return known[used].object;
    if (used == ARRAY_SIZE(known)) return NULL;

    for (int i = 0, count = object_count(); i < count; i++) {
        Object object = object_at(i);
        if (!object || strcmp(obj_name(object), name)) continue;
        known[used].name = name;
        known[used].object = object;
        return object;
    }
    return NULL;
}

enum { LOOKUP_SIZE = 1024, LOOKUP_LIMIT = 900 };

typedef struct {
    Object class;
    const char *key;
    Object field;
    int class_index, class_name, field_index;
} Lookup;

static Lookup lookups[LOOKUP_SIZE];

void forget_lookups(void) { memset(lookups, 0, sizeof lookups); }

static int lookup_is_valid(const Lookup *l) {
    if (object_at(l->class_index) != l->class || FIELD(l->class, OBJECT_NAME, int) != l->class_name) return 0;
    return !l->field || object_at(l->field_index) == l->field;
}

static Object search_field(Object class, const char *name) {
    for (Object c = class; c; c = FIELD(c, STRUCT_PARENT, Object))
        for (Object f = FIELD(c, STRUCT_FIRST_FIELD, Object); f; f = FIELD(f, FIELD_NEXT, Object))
            if (!strcmp(obj_name(f), name)) return f;
    return NULL;
}

static Object find_field(Object class, const char *name) {
    unsigned slot = (unsigned)(((uintptr_t)class >> 4) * 31 + ((uintptr_t)name >> 1)) % LOOKUP_SIZE, steps = 0;
    for (; steps < LOOKUP_SIZE && lookups[slot].class; steps++, slot = (slot + 1) % LOOKUP_SIZE) {
        const Lookup *l = &lookups[slot];
        if (l->class != class || l->key != name) continue;
        if (lookup_is_valid(l)) return l->field;
        break;
    }

    Object field = search_field(class, name);
    if (!field) log_line("engine: no '%s' in %s", name, obj_name(class));
    if (steps > LOOKUP_LIMIT) forget_lookups();
    lookups[slot] = (Lookup){
        class, name, field, object_index(class), FIELD(class, OBJECT_NAME, int), field ? object_index(field) : 0};
    return field;
}

static Object field_of(Object object, const char *name) { return object ? find_field(obj_class(object), name) : NULL; }

char *prop(Object object, const char *name) {
    Object property = field_of(object, name);
    return property ? object + FIELD(property, PROPERTY_OFFSET, int) : NULL;
}

Object prop_object(Object object, const char *name) {
    char *value = prop(object, name);
    return value ? *(Object *)value : NULL;
}

static uint8_t *bool_byte(Object object, const char *name, uint8_t *mask) {
    Object property = field_of(object, name);
    if (!property) return NULL;
    *mask = FIELD(property, BOOL_MASK, uint8_t);
    return (uint8_t *)object + FIELD(property, PROPERTY_OFFSET, int) + FIELD(property, BOOL_BYTE_OFFSET, uint8_t);
}

int prop_bool(Object object, const char *name) {
    uint8_t mask, *byte = bool_byte(object, name, &mask);
    return byte && (*byte & mask);
}

void set_prop_bool(Object object, const char *name, int value) {
    uint8_t mask, *byte = bool_byte(object, name, &mask);
    if (byte) *byte = value ? *byte | mask : *byte & ~mask;
}

int call_function(Object object, const char *name, void *params, int size) {
    Object function = field_of(object, name);
    if (!function) return 0;
    int needed = FIELD(function, FUNCTION_PARAMS_SIZE, uint16_t);
    if (needed > size) {
        log_line("engine: %s wants %d bytes, not %d", name, needed, size);
        return 0;
    }
    void **methods = FIELD(object, 0, void **);
    void (*process_event)(Object, Object, void *) = methods[METHOD_PROCESS_EVENT];
    process_event(object, function, params);
    return 1;
}

int get_transform(Object component, FTransform *transform) {
    return call_function(component, "K2_GetComponentToWorld", transform, sizeof *transform);
}

FVector transform_forward(const FTransform *transform) {
    const float *q = transform->rotation;
    return (FVector){1 - 2 * (q[1] * q[1] + q[2] * q[2]), 2 * (q[0] * q[1] + q[3] * q[2]),
                     2 * (q[0] * q[2] - q[3] * q[1])};
}

void set_location(Object object, const char *function, FVector location) {
    struct {
        FVector location;
        uint8_t sweep, padding[3];
        char hit_result[0x88];
        uint8_t teleport, return_value, padding2[6];
    } params = {.location = location, .teleport = 1};
    call_function(object, function, &params, sizeof params);
}

void set_scale(Object object, const char *function, FVector scale) {
    call_function(object, function, &scale, sizeof scale);
}

void set_actor_hidden(Object actor, int hidden) {
    uint8_t param = (uint8_t)hidden;
    call_function(actor, "SetActorHiddenInGame", &param, sizeof param);
}
