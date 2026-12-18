#include <unistd.h>
#include "app_internal.h"
#include "system_catalog.h"

#define ROOT "sdmc:/switch/KaiDump/dumps/system"
#define KEY_LIMIT 2048

static NcmContentMetaKey keys[KEY_LIMIT];
static int count, cursor;
static bool confirm;
static unsigned parts;
static char message[160];

static bool check_rc(Result rc, const char *step) {
    if (R_SUCCEEDED(rc)) return true;
    snprintf(message, sizeof(message), "%s failed (0x%08X)", step, rc);
    return false;
}

void system_refresh(void) {
    count = cursor = 0;
    confirm = false;
    message[0] = 0;
    if (!check_rc(ncmInitialize(), "NCM")) return;
    NcmContentMetaDatabase db;
    if (check_rc(ncmOpenContentMetaDatabase(&db, NcmStorageId_BuiltInSystem),
                 "System database")) {
        s32 total = 0, written = 0;
        if (check_rc(ncmContentMetaDatabaseList(&db, &total, &written, keys,
                KEY_LIMIT, NcmContentMetaType_Unknown, 0, 0, UINT64_MAX,
                NcmContentInstallType_Full), "List titles")) {
            count = filter_system_keys(keys, written);
            if (total > written) strcpy(message, "List truncated at 2048 entries");
            else if (!count) strcpy(message, "No installed system titles found");
        }
        ncmContentMetaDatabaseClose(&db);
    }
    ncmExit();
}

void system_draw(uint32_t highlight, uint32_t text) {
    int first = cursor / ROWS_PER_PAGE * ROWS_PER_PAGE;
    for (int i = first; i < count && i < first + ROWS_PER_PAGE; i++) {
        int y = 104 + (i - first) * 46;
        if (i == cursor) uiFillRoundedRect(54, y, 1172, 44, 8, highlight);
        uiDrawTextf(78, y + 9, 21, text, "%016llX", (unsigned long long)keys[i].id);
        uiDrawTextf(440, y + 9, 21, text, "%s", kind(keys[i].type));
        uiDrawTextf(890, y + 9, 21, text, "v%u", keys[i].version);
    }
    const char *format = parts == COPY_NCA ? "encrypted NCAs" :
                         parts == COPY_EXEFS ? "ExeFS" :
                         parts == COPY_ROMFS ? "RomFS" : "ExeFS + RomFS";
    if (confirm) uiDrawTextf(54, 586, 18, text, "A: Save %s to SD     B: Cancel", format);
    else uiDrawTextf(54, 586, 18, text, "%s", message);
    uiDrawTextf(1080, 586, 18, text, "%d / %d", count ? cursor + 1 : 0, count);
}

static bool io_error(const char *step, int err) {
    snprintf(message, sizeof(message), "%s: %s", step, strerror(err));
    return false;
}

static bool copy_nca(NcmContentStorage *cs, const NcmContentId *id,
                     const char *dir, u8 *buf, PadState *pad) {
    s64 size = 0;
    if (!check_rc(ncmContentStorageGetSizeFromContentId(cs, &size, id), "NCA size"))
        return false;
    if (size <= 0) return io_error("Invalid NCA size", EINVAL);
    char hex[33], path[192];
    for (int i = 0; i < 16; i++) snprintf(hex + 2*i, 3, "%02x", id->c[i]);
    snprintf(path, sizeof(path), "%s/%s.nca", dir, hex);
    FILE *file = fopen(path, "wb");
    if (!file) return io_error("Create NCA", errno);
    Sha256Context hash;
    sha256ContextCreate(&hash);
    bool ok = true;
    for (s64 offset = 0; offset < size;) {
        if (dump_cancelled(pad)) {
            strcpy(message, "Canceled");
            ok = false;
            break;
        }
        if (!(offset % (8 * COPY_BUFFER_SIZE))) {
            snprintf(message, sizeof(message), "Saving %s   %lld%%", hex,
                     (long long)(100 * offset / size));
            draw();
        }
        size_t n = size - offset > COPY_BUFFER_SIZE ? COPY_BUFFER_SIZE : (size_t)(size - offset);
        if (!check_rc(ncmContentStorageReadContentIdFile(cs, buf, n, id, offset), "Read NCA")) {
            ok = false;
            break;
        }
        if (fwrite(buf, 1, n, file) != n) {
            ok = io_error("Write NCA", errno ? errno : EIO);
            break;
        }
        sha256ContextUpdate(&hash, buf, n);
        offset += n;
    }
    if (fclose(file) && ok) ok = io_error("Close NCA", errno);
    if (ok) {
        u8 digest[32];
        sha256ContextGetHash(&hash, digest);
        if (memcmp(id->c, digest, sizeof(id->c))) {
            strcpy(message, "NCA content ID mismatch");
            ok = false;
        }
    }
    if (!ok) remove(path);
    return ok;
}

static bool extract_files(NcmContentMetaDatabase *db, const NcmContentMetaKey *key,
                          const char *dir, PadState *pad) {
    const Result canceled = MAKERESULT(Module_Libnx, KAIDUMP_ERROR_CANCELED);
    const Result empty = MAKERESULT(Module_Libnx, LibnxError_NotFound);
    Result exe = 0, rom = 0;
    char path[160];
    g.copied_files = g.copied_bytes = 0;
    if (parts & COPY_EXEFS) {
        NcmContentMetaKey latest;
        if (!check_rc(ncmContentMetaDatabaseGetLatestContentMetaKey(db, &latest, key->id),
                      "Check installed version")) return false;
        if (!system_exefs_available(key, &latest)) {
            strcpy(message, "Select the latest installed system program");
            return false;
        }
        FsFileSystem fs = {0};
        exe = open_system_exefs(&fs, db, key);
        if (R_SUCCEEDED(exe)) {
            snprintf(path, sizeof(path), "%s%s", dir, parts == COPY_EXEFS ? "" : "/exefs");
            exe = copy_filesystem_tree(&fs, "/", path, "exefs", pad);
            close_code_filesystem(&fs);
            if (R_SUCCEEDED(exe) && !g.copied_files) exe = empty;
        }
        if (exe == canceled || dump_cancelled(pad)) {
            strcpy(message, "Canceled");
            return false;
        }
    }
    if (parts & COPY_ROMFS) {
        const NsApplicationContentMetaStatus status = {
            .application_id = key->id, .version = key->version,
            .storageID = NcmStorageId_BuiltInSystem, .meta_type = key->type
        };
        u64 before = g.copied_files;
        snprintf(path, sizeof(path), "%s/romfs", dir);
        rom = copy_selected_romfs(&status, path, pad);
        if (rom == canceled) {
            strcpy(message, "Canceled");
            return false;
        }
        if (R_SUCCEEDED(rom) && g.copied_files == before) rom = empty;
    }
    if (R_FAILED(exe) || R_FAILED(rom)) {
        snprintf(message, sizeof(message), "%s%s failed (0x%08X)%s",
                 R_FAILED(exe) ? "ExeFS" : "RomFS",
                 R_FAILED(exe) && R_FAILED(rom) ? " + RomFS" : "",
                 R_FAILED(exe) ? exe : rom, g.copied_files ? " - files kept in .partial" : "");
        log_line("system-files id=%016llX exefs=0x%08X romfs=0x%08X",
                 (unsigned long long)key->id, exe, rom);
        return false;
    }
    return true;
}

static void export_title(NcmContentMetaDatabase *db, NcmContentStorage *cs, PadState *pad) {
    const NcmContentMetaKey *key = &keys[cursor];
    char dir[128], final[112];
    snprintf(final, sizeof(final), ROOT "/%016llX-v%u%s",
             (unsigned long long)key->id, key->version,
             parts == COPY_NCA ? "" : parts == COPY_EXEFS ? "-exefs" : "-files");
    int err = ensure_directory(ROOT);
    if (err) { io_error("SD folder", err); return; }
    struct stat st;
    if (!stat(final, &st)) { strcpy(message, "Output already exists"); return; }
    if (errno != ENOENT) { io_error("Check output", errno); return; }
    u8 *buf = malloc(COPY_BUFFER_SIZE);
    if (!buf) { io_error("Buffer", ENOMEM); return; }
    for (unsigned attempt = 0; ; attempt++) {
        snprintf(dir, sizeof(dir), "%s.%u.partial", final, attempt);
        if (!mkdir(dir, 0777)) break;
        if (errno == EEXIST && attempt < 999) continue;
        io_error("Create .partial folder", errno);
        free(buf);
        return;
    }
    if (parts != COPY_NCA) {
        g_copy_buffer = buf;
        bool complete = extract_files(db, key, dir, pad);
        g_copy_buffer = NULL;
        if (complete) {
            if (rename(dir, final)) io_error("Finish export", errno);
            else snprintf(message, sizeof(message), "Saved files to %s", final);
        }
        goto out;
    }
    s32 index = 0;
    for (;;) {
        NcmContentInfo info[16];
        s32 n = 0;
        if (!check_rc(ncmContentMetaDatabaseListContentInfo(db, &n, info, 16,
                key, index), "List content")) break;
        for (int i = 0; i < n; i++)
            if (!copy_nca(cs, &info[i].content_id, dir, buf, pad)) goto out;
        index += n;
        if (n < 16) {
            if (!index) strcpy(message, "No content in this title");
            else if (rename(dir, final)) io_error("Finish export", errno);
            else snprintf(message, sizeof(message), "Saved %d NCA(s) to %s", index, final);
            break;
        }
    }
out:
    free(buf);
    rmdir(dir); /* Only removes an empty staging directory. */
}

void system_input(u64 down, PadState *pad) {
    if (down & HidNpadButton_B) {
        if (confirm) confirm = false;
        else g.screen = SCREEN_TITLES;
    } else if (confirm) {
        if (!(down & HidNpadButton_A)) return;
        confirm = false;
        if (!check_rc(ncmInitialize(), "NCM")) return;
        NcmContentMetaDatabase db;
        NcmContentStorage cs;
        if (check_rc(ncmOpenContentMetaDatabase(&db, NcmStorageId_BuiltInSystem), "System database")) {
            if (parts != COPY_NCA) export_title(&db, NULL, pad);
            else if (check_rc(ncmOpenContentStorage(&cs, NcmStorageId_BuiltInSystem), "System storage")) {
                export_title(&db, &cs, pad);
                ncmContentStorageClose(&cs);
            }
            ncmContentMetaDatabaseClose(&db);
        }
        ncmExit();
    } else if (down & HidNpadButton_X) system_refresh();
    else if (count) {
        message[0] = 0;
        if (down & (HidNpadButton_A | HidNpadButton_Y | HidNpadButton_ZR)) {
            SystemMode mode = down & HidNpadButton_A ? SYSTEM_FILES :
                              down & HidNpadButton_Y ? SYSTEM_EXEFS : SYSTEM_NCA;
            parts = system_parts(keys[cursor].type, mode);
            if (parts) confirm = true;
            else strcpy(message, mode == SYSTEM_EXEFS ? "ExeFS requires a system program" :
                        "No extractable filesystem for this type. ZR: NCA");
        }
        else if (down & HidNpadButton_AnyUp) cursor--;
        else if (down & HidNpadButton_AnyDown) cursor++;
        else if (down & HidNpadButton_L) cursor -= ROWS_PER_PAGE;
        else if (down & HidNpadButton_R) cursor += ROWS_PER_PAGE;
        if (cursor < 0) cursor = 0;
        if (cursor >= count) cursor = count - 1;
    }
}
