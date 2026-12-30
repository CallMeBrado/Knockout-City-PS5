/* Where the game's files are, on whichever of the PS5's drives. */
#ifndef KOC_GAME_H
#define KOC_GAME_H
#include <stddef.h>
#include <stdint.h>

enum { KOC_DRIVES_MAX = 11, KOC_FOLDER = 128, KOC_FILES = 3 };
#define KOC_GAME_SIZE 23516310178ull
/* free: UINT64_MAX when it can't be told; here: how much of the game is on it already. */
typedef struct { char name[40], mount[16]; uint64_t free, here; } KocDrive;

/* "" on the console; the tests' folder on a PC. */
extern const char *koc_game_root;
/* The drives that are there, the fastest kind first. */
int koc_game_drives(KocDrive drives[KOC_DRIVES_MAX]);
/* Its room now, or UINT64_MAX. */
uint64_t koc_game_room(const KocDrive *drive);
/* Whether the rest of the game fits on it. */
int koc_game_fits(const KocDrive *drive);
/* The folder on that drive the game goes in, made when make is set. 0, or -1 when it can't be made. */
int koc_game_folder(const KocDrive *drive, char folder[KOC_FOLDER], int make);
/* The files the game needs, and which of them a name is, or -1. */
extern const char *const koc_game_files[KOC_FILES];
int koc_game_name(const char *name);
/* The file at path is whole: a program, or a ZIP with its end where it belongs. */
int koc_game_whole(const char *path, const char *name);
/* Everything the game needs is in the folder. */
int koc_game_ready(const char *folder);
int koc_game_find(char folder[KOC_FOLDER]);
/* Puts the found game's place into the profile's two Windows paths; they stay as they are when there is none. */
int koc_game_apply(char *executable, size_t executable_size, char *directory, size_t directory_size);
#endif
