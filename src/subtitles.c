#include "subtitles.h"
#include "game.h"
#include "language.h"
#include "memory.h"
#include "overlay.h"
#include "state.h"
#include "unreal.h"

#define VOICE_PREFIX "Voice_Dahee_"

enum { MAX_LINES = 16, MAX_CUES = 48 };

typedef struct {
    float start[LANG_COUNT], end[LANG_COUNT];
    wchar_t *text[LANG_COUNT];
} Cue;

typedef struct {
    char name[32];
    int cue_count;
    Cue cues[MAX_CUES];
} Line;

static Line lines[MAX_LINES];
static int line_count;

static void parse_times(char *text, Cue *cue) {
    for (char *part = strtok(text, " "); part; part = strtok(NULL, " ")) {
        char *value = strchr(part, '=');
        if (!value) continue;
        *value++ = 0;
        int language = language_from_name(part);
        if (language >= 0) sscanf(value, "%f-%f", &cue->start[language], &cue->end[language]);
    }
    if (!cue->end[LANG_ZH_HANT]) {
        cue->start[LANG_ZH_HANT] = cue->start[LANG_ZH_HANS];
        cue->end[LANG_ZH_HANT] = cue->end[LANG_ZH_HANS];
    }
}

static void parse_text(char *text, Cue *cue) {
    char *words = strchr(text, ':');
    if (!words) return;
    *words++ = 0;
    while (*words == ' ') words++;
    int language = language_from_name(text);
    wchar_t wide[1024];
    if (language >= 0 && MultiByteToWideChar(CP_UTF8, 0, words, -1, wide, ARRAY_SIZE(wide)))
        cue->text[language] = _wcsdup(wide);
}

void subtitles_load(void) {
    wchar_t path[MOD_PATH_SIZE];
    mod_path(path, L"wd-courage-subtitles.txt");
    FILE *file = _wfopen(path, L"rb");
    if (!file) {
        log_line("subtitles: wd-courage-subtitles.txt not found");
        return;
    }

    char buffer[2048];
    Line *line = NULL;
    int cue_count = 0;
    while (fgets(buffer, sizeof buffer, file)) {
        char *text = buffer;
        if (!memcmp(text, "\xEF\xBB\xBF", 3)) text += 3;
        text[strcspn(text, "\r\n")] = 0;

        if (*text == '[') {
            if (line_count == MAX_LINES) break;
            line = &lines[line_count++];
            text[strcspn(text, "]")] = 0;
            snprintf(line->name, sizeof line->name, "%s", text + 1);
        } else if (*text == '@' && line && line->cue_count < MAX_CUES) {
            parse_times(text + 1, &line->cues[line->cue_count++]);
            cue_count++;
        } else if (line && line->cue_count) {
            parse_text(text, &line->cues[line->cue_count - 1]);
        }
    }
    fclose(file);
    log_line("subtitles: %d lines, %d cues", line_count, cue_count);
}

static volatile struct {
    int line;
    float position;
    int64_t last_update;
} voice = {.line = -1};
static volatile LONG voice_started;

typedef void ParseSound(Object sound, void *device, uint64_t hash, void *active_sound, void *params, void *out);
static ParseSound *original_parse;

static int find_line(const char *name) {
    for (int i = 0; i < line_count; i++)
        if (!strcmp(lines[i].name, name)) return i;
    return -1;
}

static void track_voice(int line, const void *active_sound) {
    static const void *last_sound;
    int64_t now = clock_now();
    float elapsed = (float)((double)(now - voice.last_update) / clock_rate());
    if (line != voice.line || active_sound != last_sound) {
        voice.position = 0;
        last_sound = active_sound;
        voice_started = 1;
        log_line("voice %s", lines[line].name);
    } else if (elapsed < 0.25f && !state.paused) {
        voice.position += elapsed;
    }
    voice.line = line;
    voice.last_update = now;
}

static void parse_sound(Object sound, void *device, uint64_t hash, void *active_sound, void *params, void *out) {
    const char *name = obj_name(sound);
    size_t prefix = strlen(VOICE_PREFIX);
    if (!strncmp(name, VOICE_PREFIX, prefix)) {
        int line = find_line(name + prefix);
        if (line >= 0) track_voice(line, active_sound);
    }
    original_parse(sound, device, hash, active_sound, params, out);
}

static void hook_sounds(void) {
    if (original_parse || scene.frame % 30) return;
    Object any_sound = find_object("SoundWave", NULL);
    if (!any_sound) return;
    void **slot = FIELD(any_sound, 0, void **) + METHOD_SOUND_WAVE_PARSE;
    original_parse = *slot;
    if (replace_method(slot, parse_sound)) log_line("sound hook ok");
}

static const wchar_t *current_text(int spoken_language) {
    int line = voice.line;
    float position = voice.position, silence = (float)((double)(clock_now() - voice.last_update) / clock_rate());
    if (line < 0 || silence >= 0.3f) return NULL;

    const wchar_t *text = NULL;
    for (int i = 0; i < lines[line].cue_count; i++) {
        const Cue *cue = &lines[line].cues[i];
        if (position >= cue->start[spoken_language] && position < cue->end[spoken_language])
            text = cue->text[text_language];
    }
    return text;
}

void subtitles_update(void) {
    static int spoken_language = LANG_EN;
    static const wchar_t *shown;
    if (text_language < 0) return;

    hook_sounds();
    if (InterlockedExchange(&voice_started, 0)) {
        spoken_language = voice_language();
        log_line("spoken in %s", language_names[spoken_language]);
    }

    const wchar_t *text = current_text(spoken_language);
    if (text == shown || state.paused) return;
    shown = text;
    overlay_set_subtitle(text ? text : L"");
}
