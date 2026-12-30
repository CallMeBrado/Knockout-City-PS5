/* The import on a PC: import-test ROOT DRIVE. Prints what the TV would show as JSON lines. On its input: n starts it again on the next drive, q ends it. */
#include "host-net.h"
#include "../koc_game.h"
#include "../koc_import.h"
#include <stdio.h>
#include <stdlib.h>
int ps5log_ps5_connect(int s, const struct sockaddr *a, socklen_t n) { struct sockaddr_in to; memcpy(&to, a, sizeof(to)); memset(to.sin_zero, 0, 8); return connect(s, (struct sockaddr *)&to, n); }
int main(int argc, char **argv)
{
    char last[900] = "", line[900], folder[KOC_FOLDER], exe[512] = "Z:\\mnt\\ext1\\KnockoutCity\\game\\KnockoutCity.exe", cwd[512] = "Z:\\mnt\\ext1\\KnockoutCity\\game";
    if (argc < 2) return 2;
    KocDrive drives[KOC_DRIVES_MAX]; int count, at = argc > 2 ? atoi(argv[2]) : 0;
    koc_game_root = argv[1]; setvbuf(stdout, NULL, _IOLBF, 0); count = koc_game_drives(drives);
    int found = koc_game_find(folder), applied = koc_game_apply(exe, sizeof(exe), cwd, sizeof(cwd));
    printf("{\"found\":%d,\"applied\":%d,\"exe\":\"", found, applied); for (char *c = exe; *c; c++) printf(*c == '\\' ? "\\\\" : "%c", *c); printf("\",\"started\":%d,\"drives\":[", koc_import_start(&drives[at]));
    for (int i = 0; i < count; i++) printf("%s[\"%s\",%llu,%llu,%d]", i ? "," : "", drives[i].name, (unsigned long long)drives[i].free, (unsigned long long)drives[i].here, koc_game_fits(&drives[i]));
    puts("]}");
    for (;;) {
        struct pollfd in = { 0, POLLIN, 0 }; KocImport s;
        koc_import_poll(&s);
        snprintf(line, sizeof(line), "{\"host\":\"%s\",\"port\":%u,\"key\":\"%s\",\"file\":\"%s\",\"part\":%d,\"parts\":%d,\"received\":%llu,\"total\":%llu,\"active\":%d,\"complete\":%d,\"failed\":%d,\"bad\":%d,\"message\":\"%s\",\"rate\":%llu}",
                 s.host, s.port, s.key, s.file, s.part, s.parts, (unsigned long long)s.received, (unsigned long long)s.total, s.active, s.complete, s.failed, s.bad, s.message, (unsigned long long)s.rate);
        if (strcmp(line, last)) { puts(line); strcpy(last, line); }
        if (poll(&in, 1, 50) > 0) { char c; if (read(0, &c, 1) != 1 || c == 'q') break; if (c == 'n') { koc_import_stop(); at = (at + 1) % count; koc_import_start(&drives[at]); } }
    }
    koc_import_stop(); printf("{\"ended\":1,\"found\":%d}\n", koc_game_find(folder)); return 0;
}
