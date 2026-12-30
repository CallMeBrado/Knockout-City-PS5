/* net-test ROOTS.pem|- WHAT: one call through the real client; prints what came of it. "-" uses the app's own roots. */
#include "../koc_api.h"
#include "../koc_net.h"
#include "../koc_roots.h"
#include <dlfcn.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
static void *find(void *library, const char *name) { return dlsym(library, name); }
int main(int argc, char **argv)
{
    static char pem[300000], out[70000]; KocServer s[KOC_SERVERS_MAX]; KocAccount a = { "TestPlayer", "made-up-login" }; int n = 0, r; char message[100] = "", key[512] = "";
    void *library = dlopen("libgnutls.so.30", RTLD_NOW);
    size_t before = mallinfo2().uordblks;
    if (argc < 3 || !library) return 2;
    if (strcmp(argv[1], "-")) { FILE *f = fopen(argv[1], "rb"); if (!f) return 2; pem[fread(pem, 1, sizeof(pem) - 1, f)] = 0; fclose(f); } else memcpy(pem, koc_roots, sizeof(koc_roots));
    if ((r = koc_net_open(find, library, pem, strlen(pem)))) { printf("open %d detail %d\n", r, koc_net_detail()); return 1; }
    size_t opened = mallinfo2().uordblks;
    if (!strcmp(argv[2], "servers")) { r = koc_api_servers(s, KOC_SERVERS_MAX, &n); printf("servers %d count %d", r, n); for (int i = 0; i < n; i++) printf(" [%s|%s|%s|%d/%d|%d]", s[i].name, s[i].region, s[i].address, s[i].players, s[i].places, s[i].online); puts(""); }
    else if (!strcmp(argv[2], "login")) { r = koc_api_login("123456", &a, message, sizeof(message)); printf("login %d name %s token %zu message %s\n", r, a.name, strlen(a.token), message); }
    else if (!strcmp(argv[2], "register")) { r = koc_api_register("New_Player", "123456", &a, message, sizeof(message)); printf("register %d name %s message %s\n", r, a.name, message); }
    else if (!strcmp(argv[2], "key")) { r = koc_api_key(&a, "203.0.113.7:23600", key, sizeof(key)); printf("key %d %s\n", r, key); }
    else { r = koc_net_request(KOC_API_HOST, argv[2], NULL, out, sizeof(out)); printf("get %d %zu %.60s\n", r, strlen(out), out); }
    if (argc > 3) printf("heap: open %zu KB, after %zu KB, detail %d\n", (opened - before) / 1024, (mallinfo2().uordblks - before) / 1024, koc_net_detail());
    return 0;
}
