#include <assert.h>
#include <stdio.h>
#include "../source/system_catalog.h"

int main(void) {
    NcmContentMetaKey keys[] = {
        { .type = NcmContentMetaType_Application },
        { .id = UINT64_MAX, .type = NcmContentMetaType_SystemUpdate },
        { .id = 1, .type = NcmContentMetaType_SystemProgram, .version = 1 },
        { .id = 2, .type = NcmContentMetaType_SystemData },
        { .id = 1, .type = NcmContentMetaType_SystemProgram, .version = UINT32_MAX },
        { .type = NcmContentMetaType_Patch },
        { .type = NcmContentMetaType_AddOnContent },
        { .type = NcmContentMetaType_Unknown }
    };
    assert(filter_system_keys(keys, 0) == 0);
    assert(filter_system_keys(keys, sizeof(keys) / sizeof(*keys)) == 4);
    assert(keys[0].id == 1 && keys[0].version == UINT32_MAX);
    assert(keys[1].id == 1 && keys[1].version == 1);
    assert(keys[2].id == 2 && keys[3].id == UINT64_MAX);
    assert(kind(NcmContentMetaType_BootImagePackage));
    assert(kind(NcmContentMetaType_BootImagePackageSafe));
    assert(system_exefs_available(&keys[0], &keys[0]));
    assert(!system_exefs_available(&keys[1], &keys[0]));
    assert(!system_exefs_available(&keys[2], &keys[2]));
    NcmContentMetaKey other = keys[0];
    other.id++;
    assert(!system_exefs_available(&keys[0], &other));
    puts("System catalog tests passed");
}
