#pragma once
#include "common.h"

// build 5772394
enum {
    EXE_WORLD = 0x2a73608,
    EXE_NAMES = 0x284acc0,
    EXE_OBJECTS = 0x2990350,
    EXE_CONFIG = 0x2879e40,
    EXE_GAME_INI_NAME = 0x28861f8,
    EXE_LOCALISER = 0x2615d10,
    EXE_MIRROR_RECT = 0x283eda8,
    EXE_RESOLUTION = 0x26a4920,

    EXE_STARTUP_CHECK = 0x8defe1,
    EXE_MAKE_NAME = 0x29e130,
    EXE_CONFIG_SET_STRING = 0x25f820,
    EXE_CONFIG_EMPTY_SECTION = 0x24a030,
    EXE_SET_GROUP_LANGUAGE = 0x105e990,
    EXE_LOCALISE_PACKAGE = 0x2f93f0,
    EXE_REQUEST_RESOLUTION = 0x130c0a0,
};

enum { METHOD_PROCESS_EVENT = 63, METHOD_SOUND_WAVE_PARSE = 78 };

enum {
    OBJECT_INDEX = 0x0c,
    OBJECT_CLASS = 0x10,
    OBJECT_NAME = 0x18,
    OBJECT_OUTER = 0x20,

    FIELD_NEXT = 0x28,
    STRUCT_PARENT = 0x30,
    STRUCT_FIRST_FIELD = 0x38,

    PROPERTY_OFFSET = 0x44,
    BOOL_BYTE_OFFSET = 0x71,
    BOOL_MASK = 0x73,

    FUNCTION_SCRIPT = 0x48,
    FUNCTION_SCRIPT_SIZE = 0x50,
    FUNCTION_REFERENCES = 0x78,
    FUNCTION_REFERENCE_COUNT = 0x80,
    FUNCTION_PARAMS_SIZE = 0x8e,
    FUNCTION_NATIVE = 0xb0,

    DATA_TABLE_ROWS = 0x30,
    DATA_TABLE_ROW_COUNT = 0x38,
    DATA_TABLE_ROW_SIZE = 24,
};

#define FIELD(object, offset, type) (*(type *)((char *)(object) + (offset)))

typedef char *Object;

typedef struct {
    float x, y, z;
} FVector;
typedef struct __attribute__((aligned(16))) {
    float rotation[4], position[4], scale[4];
} FTransform;
typedef struct {
    const wchar_t *text;
    int length, capacity;
} FString;
typedef uint64_t FName;

FString fstring(const wchar_t *text);
FName make_name(const wchar_t *text);

void unreal_init(void);
int unreal_known_version(void);
int unreal_objects_exist(void);

void *exe_address(uint32_t offset);
void *exe_function(uint32_t offset, const uint8_t expected[8]);

const char *name_text(int index);
const char *obj_name(Object object);
Object obj_class(Object object);
Object obj_outer(Object object);
int obj_is_a(Object object, const char *class_name);
int obj_class_starts_with(Object object, const char *prefix);

int object_count(void);
Object object_at(int index);
int object_index(Object object);
Object resolve_weak_pointer(const int *pointer);

Object find_object(const char *class_name, const char *name);
Object function_library(const char *name);

char *prop(Object object, const char *name);
Object prop_object(Object object, const char *name);
int prop_bool(Object object, const char *name);
void set_prop_bool(Object object, const char *name, int value);

int call_function(Object object, const char *name, void *params, int size);
void forget_lookups(void);

int get_transform(Object component, FTransform *transform);
FVector transform_forward(const FTransform *transform);
void set_location(Object object, const char *function, FVector location);
void set_scale(Object object, const char *function, FVector scale);
void set_actor_hidden(Object actor, int hidden);
