#include "koc_game.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#ifdef __PROSPERO__
#include <sys/param.h>
#include <sys/mount.h>
#endif
#include <unistd.h>

const char *koc_game_root = "";
const char *const koc_game_files[KOC_FILES] = { "KnockoutCity.exe", "data-shared.zip", "data-gen2.zip" };

uint64_t koc_game_room(const KocDrive *drive)
{
    char path[KOC_FOLDER];
    snprintf(path, sizeof(path), "%s%s", koc_game_root, drive->mount);
#ifdef __PROSPERO__
    /* statvfs() crashes an app: it needs statfs(), which the console gives no app. The kernel's own call by an open
     * folder is there. Its answer may be larger than the SDK says. */
    extern int _fstatfs(int, struct statfs *);
    union { struct statfs info; uint64_t more[512]; } room;
    int folder = open(path, O_RDONLY | O_DIRECTORY), status;
    if (folder < 0) return UINT64_MAX;
    memset(&room, 0, sizeof(room));
    status = _fstatfs(folder, &room.info); (void)close(folder);
    return status || !room.info.f_bsize || room.info.f_bavail < 0 ? UINT64_MAX : (uint64_t)room.info.f_bavail * room.info.f_bsize;
#else
    struct statvfs room;
    return statvfs(path, &room) || !room.f_frsize ? UINT64_MAX : (uint64_t)room.f_bavail * room.f_frsize;
#endif
}

int koc_game_drives(KocDrive drives[KOC_DRIVES_MAX])
{
    static const struct { const char *mount, *name; } known[KOC_DRIVES_MAX] = {
        { "/mnt/ext1", "M.2 drive" }, { "/mnt/ext0", "extended storage" }, { "/data", "the PS5's own storage" },
        { "/mnt/usb0", "USB drive" }, { "/mnt/usb1", "USB drive 2" }, { "/mnt/usb2", "USB drive 3" }, { "/mnt/usb3", "USB drive 4" },
        { "/mnt/usb4", "USB drive 5" }, { "/mnt/usb5", "USB drive 6" }, { "/mnt/usb6", "USB drive 7" }, { "/mnt/usb7", "USB drive 8" },
    };
    char path[KOC_FOLDER];
    struct stat above, here;
    int count = 0;

    snprintf(path, sizeof(path), "%s/mnt", koc_game_root);
    if (stat(path, &above)) memset(&above, 0, sizeof(above));
    for (int i = 0; i < KOC_DRIVES_MAX; i++) {
        KocDrive *d = &drives[count];
        snprintf(path, sizeof(path), "%s%s", koc_game_root, known[i].mount);
        /* The folders are there without a drive too; then they are part of the same volume as /mnt. */
        if (stat(path, &here) || !S_ISDIR(here.st_mode) || (!koc_game_root[0] && !strncmp(known[i].mount, "/mnt/", 5) && here.st_dev == above.st_dev)) continue;
        memset(d, 0, sizeof(*d));
        snprintf(d->name, sizeof(d->name), "%s", known[i].name); snprintf(d->mount, sizeof(d->mount), "%s", known[i].mount);
        d->free = koc_game_room(d);
        for (int f = 0; f < KOC_FILES; f++) {
            static const char *const ends[] = { "", ".part" };
            for (int e = 0; e < 2; e++) {
                snprintf(path, sizeof(path), "%s%s/KnockoutCity/game/%s%s", koc_game_root, d->mount, koc_game_files[f], ends[e]);
                if (!stat(path, &here) && here.st_size > 0) d->here += (uint64_t)here.st_size;
            }
        }
        count++;
    }
    return count;
}

int koc_game_fits(const KocDrive *d) { return d->free == UINT64_MAX || d->free + d->here > KOC_GAME_SIZE + 100000000ull; }

int koc_game_folder(const KocDrive *drive, char folder[KOC_FOLDER], int make)
{
    struct stat there;
    int length = snprintf(folder, KOC_FOLDER, "%s%s/KnockoutCity", koc_game_root, drive->mount);
    if (make) (void)mkdir(folder, 0777);
    snprintf(folder + length, KOC_FOLDER - (size_t)length, "/game");
    if (make) (void)mkdir(folder, 0777);
    return stat(folder, &there) || !S_ISDIR(there.st_mode) ? -1 : 0;
}


int koc_game_name(const char *name)
{
    for (int i = 0; i < KOC_FILES; i++) if (!strcmp(name, koc_game_files[i])) return i;
    return -1;
}

static uint64_t number(const uint8_t *at, int bytes) { uint64_t v = 0; while (bytes--) v = v << 8 | at[bytes]; return v; }

int koc_game_whole(const char *path, const char *name)
{
    /* The end of a ZIP: its list of files, a 64-bit record of 56 bytes and its locator of 20 (large ones), 22 bytes. */
    enum { RECORD = 56, LOCATOR = 20, END = 22, ALL = RECORD + LOCATOR + END };
    uint8_t first[4], last[ALL];
    struct stat info;
    uint64_t size, list, offset, after;
    int file = open(path, O_RDONLY), ok = 0;

    if (file < 0) return 0;
    if (!fstat(file, &info) && S_ISREG(info.st_mode) && info.st_size > 4096 && pread(file, first, 4, 0) == 4 && pread(file, last, ALL, info.st_size - ALL) == ALL) {
        const uint8_t *end = last + RECORD + LOCATOR;
        size = (uint64_t)info.st_size;
        if (!strcmp(name, "KnockoutCity.exe")) ok = first[0] == 'M' && first[1] == 'Z' && size > 50000000;
        else if ((!memcmp(first, "VZIP", 4) || !memcmp(first, "PK\3\4", 4)) && !memcmp(end, "PK\5\6", 4)) {
            list = number(end + 12, 4); offset = number(end + 16, 4); after = size - END;
            if (!memcmp(last, "PK\6\6", 4) && !memcmp(last + RECORD, "PK\6\7", 4)) { list = number(last + 40, 8); offset = number(last + 48, 8); after = size - ALL; }
            ok = offset + list == after;
        }
    }
    close(file);
    return ok;
}

int koc_game_ready(const char *folder)
{
    char path[KOC_FOLDER + 40];
    for (int i = 0; i < KOC_FILES; i++) {
        snprintf(path, sizeof(path), "%s/%s", folder, koc_game_files[i]);
        if (!koc_game_whole(path, koc_game_files[i])) return 0;
    }
    return 1;
}

int koc_game_find(char folder[KOC_FOLDER])
{
    KocDrive drives[KOC_DRIVES_MAX];
    int count = koc_game_drives(drives);
    for (int i = 0; i < count; i++) if (!koc_game_folder(&drives[i], folder, 0) && koc_game_ready(folder)) return 1;
    folder[0] = 0;
    return 0;
}

int koc_game_apply(char *executable, size_t executable_size, char *directory, size_t directory_size)
{
    char folder[KOC_FOLDER];
    if (!koc_game_find(folder)) return 0;
    for (char *c = folder; *c; c++) if (*c == '/') *c = '\\';
    if (strlen(folder) + sizeof("Z:\\KnockoutCity.exe") > executable_size || strlen(folder) + sizeof("Z:") > directory_size) return 0;
    snprintf(executable, executable_size, "Z:%s\\KnockoutCity.exe", folder);
    snprintf(directory, directory_size, "Z:%s", folder);
    return 1;
}
