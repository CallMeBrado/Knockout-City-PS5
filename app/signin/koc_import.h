/* Takes the game's files from a browser on the same network and puts them on one of the PS5's drives. */
#ifndef KOC_IMPORT_H
#define KOC_IMPORT_H
#include "koc_game.h"
#include <stdint.h>

typedef struct {
    char host[16], key[8];          /* this PS5's address, empty without a network; the TV code */
    unsigned port;
    char file[32]; int part, parts; /* the file on its way, and which one it is */
    uint64_t received, total, rate; /* of all files; bytes a second */
    int active, complete, failed;   /* failed: the page can't be offered */
    char message[120]; int bad;
} KocImport;

/* Onto that drive. The code stays the same for as long as the app runs. */
int koc_import_start(const KocDrive *drive);
void koc_import_poll(KocImport *out);
void koc_import_stop(void);
#endif
