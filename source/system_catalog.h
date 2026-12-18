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
