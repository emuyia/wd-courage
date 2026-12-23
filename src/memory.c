#include "common.h"
#include "memory.h"

int patch_memory(void *address, const void *expected, size_t expected_size, const void *patch, size_t patch_size) {
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address, &info, sizeof info) || info.State != MEM_COMMIT) return 0;
    if (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    if (memcmp(address, expected, expected_size)) return 0;

    int is_code =
        (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
    DWORD old;
    if (!VirtualProtect(address, patch_size, is_code ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &old)) return 0;
    memcpy(address, patch, patch_size);
    VirtualProtect(address, patch_size, old, &old);
    if (is_code) FlushInstructionCache(GetCurrentProcess(), address, patch_size);
    return 1;
}

void *replace_method(void **slot, void *method) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return NULL;
    void *original = *slot;
    *slot = method;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return original;
}
