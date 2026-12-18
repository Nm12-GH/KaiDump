#pragma once
#include <stdlib.h>
#include <switch/services/ncm_types.h>

static const char *kind(u8 type) {
    switch (type) {
        case NcmContentMetaType_SystemProgram: return "System program";
        case NcmContentMetaType_SystemData: return "System data";
        case NcmContentMetaType_SystemUpdate: return "System update";
        case NcmContentMetaType_BootImagePackage: return "Boot image";
        case NcmContentMetaType_BootImagePackageSafe: return "Safe boot image";
        default: return NULL;
    }
}

typedef enum { SYSTEM_FILES, SYSTEM_EXEFS, SYSTEM_NCA } SystemMode;
enum { COPY_EXEFS = 1, COPY_ROMFS = 2, COPY_NCA = 4 };

static inline unsigned system_parts(u8 type, SystemMode mode) {
    if (mode == SYSTEM_NCA) return COPY_NCA;
    if (type == NcmContentMetaType_SystemProgram)
        return mode == SYSTEM_EXEFS ? COPY_EXEFS : COPY_EXEFS | COPY_ROMFS;
    if (type == NcmContentMetaType_SystemData && mode == SYSTEM_FILES)
        return COPY_ROMFS;
    return 0;
}

static inline bool system_exefs_available(const NcmContentMetaKey *key,
                                          const NcmContentMetaKey *latest) {
    return key->type == NcmContentMetaType_SystemProgram &&
           key->type == latest->type && key->id == latest->id &&
           key->version == latest->version && key->install_type == latest->install_type;
}

static int compare_keys(const void *a, const void *b) {
    const NcmContentMetaKey *x = a, *y = b;
    if (x->id != y->id) return x->id < y->id ? -1 : 1;
    return (x->version < y->version) - (x->version > y->version);
}

static int filter_system_keys(NcmContentMetaKey *items, int length) {
    int used = 0;
    for (int i = 0; i < length; i++)
        if (kind(items[i].type)) items[used++] = items[i];
    qsort(items, used, sizeof(*items), compare_keys);
    return used;
}
