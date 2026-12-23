#ifdef DEBUG
#include "debug.h"
#include "game.h"

static void run_command(const char *command) {
    float x, y, z;
    int map;
    char class_name[64], function[64];
    log_line("command %s", command);

    if (sscanf(command, "speed %f", &x) == 1) {
        Object settings = prop_object(prop_object(scene.world, "PersistentLevel"), "WorldSettings");
        float *dilation = (float *)prop(settings, "TimeDilation");
        if (dilation) *dilation = x;
    } else if (sscanf(command, "map %d", &map) == 1) {
        uint8_t param = (uint8_t)map;
        call_function(find_object("BP_WAGameMode_C", NULL), "SetWAGameMap", &param, sizeof param);
    } else if (sscanf(command, "tp %f %f %f", &x, &y, &z) == 3) {
        set_location(scene.pawn, "K2_SetActorLocation", (FVector){x, y, z});
    } else if (sscanf(command, "call %63s %63s", class_name, function) == 2) {
        uint8_t params[256] = {0};
        log_line("  -> %d", call_function(find_object(class_name, NULL), _strdup(function), params, sizeof params));
    }
}

void debug_update(void) {
    if (scene.frame % 3) return;
    wchar_t path[MOD_PATH_SIZE];
    mod_path(path, L"wd-courage.cmd");
    FILE *file = _wfopen(path, L"r");
    if (!file) return;
    char line[256];
    while (fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = 0;
        run_command(line);
    }
    fclose(file);
    _wremove(path);
}
#endif
