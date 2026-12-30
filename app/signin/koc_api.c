#include "koc_api.h"
#include "koc_net.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- JSON ---------------------------------------------------------------------------------- */

static const char *space(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++; return p; }

static const char *skip_string(const char *p)
{
    for (p++; *p && *p != '"'; p++) if (*p == '\\' && !*++p) return NULL;
    return *p ? p + 1 : NULL;
}

/* Past one value, or NULL when it is broken or nested too deep. */
static const char *skip(const char *p, int depth)
{
    char close;
    p = space(p);
    if (*p == '"') return skip_string(p);
    if (*p != '{' && *p != '[') {
        const char *start = p;
        while (*p && !strchr(",]} \t\r\n", *p)) p++;
        return p > start ? p : NULL;
    }
    if (depth > 16) return NULL;
    close = *p == '{' ? '}' : ']';
    p = space(p + 1);
    if (*p == close) return p + 1;
    for (;;) {
        if (close == '}') {
            if (*p != '"' || !(p = skip_string(p)) || *(p = space(p)) != ':') return NULL;
            p++;
        }
        if (!(p = skip(p, depth + 1))) return NULL;
        p = space(p);
        if (*p == close) return p + 1;
        if (*p != ',') return NULL;
        p = space(p + 1);
    }
}

const char *koc_json_member(const char *p, const char *name)
{
    size_t length = strlen(name);
    if (!p || !skip(p, 0) || *(p = space(p)) != '{') return NULL;
    for (p = space(p + 1); *p == '"'; p = space(p + 1)) {
        const char *key = p + 1, *end = skip_string(p);
        int found = (size_t)(end - 1 - key) == length && !memcmp(key, name, length);
        p = space(space(end) + 1);
        if (found) return p;
        p = space(skip(p, 0));
        if (*p != ',') break;
    }
    return NULL;
}

const char *koc_json_first(const char *p)
{
    if (!p || !skip(p, 0) || *(p = space(p)) != '[') return NULL;
    p = space(p + 1);
    return *p == ']' ? NULL : p;
}

const char *koc_json_next(const char *p)
{
    p = space(skip(p, 0));
    return *p == ',' ? space(p + 1) : NULL;
}

int koc_json_text(const char *p, char *out, size_t size)
{
    size_t used = 0;
    if (!p || *p != '"' || !size) return 0;
    for (p++; *p != '"'; p++) {
        unsigned value = (unsigned char)*p;
        char bytes[4]; size_t count = 1;
        if (!*p) return 0;
        if (*p == '\\') {
            const char *plain = "\"\\/bfnrt", *real = "\"\\/\b\f\n\r\t", *at = *++p ? strchr(plain, *p) : NULL;
            if (at) value = (unsigned char)real[at - plain];
            else if (*p == 'u') {
                char hex[5] = { 0 }, *end;
                for (int i = 0; i < 4; i++) if (!(hex[i] = p[1 + i])) return 0;
                value = (unsigned)strtoul(hex, &end, 16); p += 4;
                if (*end || !value) return 0;
            } else return 0;
            if (value < 0x80) bytes[0] = (char)value;
            else if (value < 0x800) { bytes[0] = (char)(0xc0 | value >> 6); bytes[1] = (char)(0x80 | (value & 63)); count = 2; }
            else { bytes[0] = (char)(0xe0 | value >> 12); bytes[1] = (char)(0x80 | (value >> 6 & 63)); bytes[2] = (char)(0x80 | (value & 63)); count = 3; }
        } else bytes[0] = *p;
        if (used + count >= size) return 0;
        memcpy(out + used, bytes, count); used += count;
    }
    out[used] = 0;
    return 1;
}

int koc_json_number(const char *p, int *out)
{
    char *end;
    long value;
    if (!p || !(*p == '-' || (*p >= '0' && *p <= '9'))) return 0;
    value = strtol(p, &end, 10);
    if (end == p || value < -1000000000L || value > 1000000000L) return 0;
    *out = (int)value;
    return 1;
}

int koc_json_quote(const char *text, char *out, size_t size)
{
    size_t used = 0;
    if (size < 3) return 0;
    out[used++] = '"';
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        if (used + 8 > size) return 0;
        if (c == '"' || c == '\\') { out[used++] = '\\'; out[used++] = (char)c; }
        else if (c < 0x20) used += (size_t)snprintf(out + used, size - used, "\\u%04x", c);
        else out[used++] = (char)c;
    }
    out[used++] = '"'; out[used] = 0;
    return 1;
}

/* ---- what may go into the game's start options ----------------------------------------------- */

static int only(const char *text, const char *extra, size_t least, size_t most)
{
    size_t n = 0;
    for (; text[n]; n++) {
        char c = text[n];
        if (n >= most || !((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || strchr(extra, c))) return 0;
    }
    return n >= least;
}
int koc_plain_name(const char *text, size_t least, size_t most) { return only(text, "_-", least, most); }
int koc_plain_key(const char *text) { return only(text, "._~+/=:-", 3, 400); }
int koc_plain_address(const char *text)
{
    const char *colon = strrchr(text, ':');
    char host[64];
    int port = 0;
    if (!colon || colon == text || (size_t)(colon - text) >= sizeof(host)) return 0;
    memcpy(host, text, (size_t)(colon - text)); host[colon - text] = 0;
    for (const char *p = colon + 1; *p; p++) { if (*p < '0' || *p > '9' || (port = port * 10 + *p - '0') > 65535) return 0; }
    return port > 0 && only(host, ".-", 1, 63);
}

/* ---- the service ----------------------------------------------------------------------------- */

enum { ANSWER = 64 * 1024 };
static char text[ANSWER];      /* one request at a time, and the title's heap is small */

int koc_api_servers(KocServer *servers, int capacity, int *count)
{
    int status = koc_net_request(KOC_API_HOST, "/stats/servers", NULL, text, ANSWER);
    *count = 0;
    if (status == 200 && *space(text) == '[' && skip(text, 0)) {
        for (const char *one = koc_json_first(text); one && *count < capacity; one = koc_json_next(one)) {
            KocServer s;
            char state[16] = "";
            memset(&s, 0, sizeof(s));
            if (!koc_json_text(koc_json_member(one, "name"), s.name, sizeof(s.name)) || !s.name[0] ||
                !koc_json_text(koc_json_member(one, "ip"), s.address, sizeof(s.address)) || !koc_plain_address(s.address)) continue;
            (void)koc_json_text(koc_json_member(one, "region"), s.region, sizeof(s.region));
            (void)koc_json_text(koc_json_member(one, "status"), state, sizeof(state));
            (void)koc_json_number(koc_json_member(one, "players"), &s.players);
            (void)koc_json_number(koc_json_member(one, "maxPlayers"), &s.places);
            s.online = !strcmp(state, "online");
            servers[(*count)++] = s;
        }
        status = KOC_OK;
    } else if (status > 0) status = KOC_STRANGE;
    return status;
}

/* /auth/login/ and /auth/register/ answer alike. */
static int sign(const char *path, const char *body, KocAccount *account, char *message, size_t size)
{
    char kind[48] = "";
    KocAccount got;
    int status = koc_net_request(KOC_API_HOST, path, body, text, ANSWER);
    if (size) message[0] = 0;
    if (status <= 0) return status;
    if (status == 200 || status == 201) {
        status = koc_json_text(koc_json_member(text, "username"), got.name, sizeof(got.name)) && got.name[0] &&
                 koc_json_text(koc_json_member(text, "authToken"), got.token, sizeof(got.token)) && got.token[0] ? KOC_OK : KOC_STRANGE;
        if (status == KOC_OK) *account = got;
        memset(&got, 0, sizeof(got));
    } else {
        (void)koc_json_text(koc_json_member(text, "type"), kind, sizeof(kind));
        if (size && !koc_json_text(koc_json_member(text, "message"), message, size)) message[0] = 0;
        status = !strcmp(kind, "no_account_found") ? KOC_NO_ACCOUNT : status >= 400 && status < 500 ? KOC_REFUSED : KOC_STRANGE;
    }
    memset(text, 0, ANSWER);
    return status;
}

int koc_api_login(const char *code, KocAccount *account, char *message, size_t size)
{
    char quoted[32], body[64];
    if (!koc_json_quote(code, quoted, sizeof(quoted))) return KOC_REFUSED;
    snprintf(body, sizeof(body), "{\"code\":%s}", quoted);
    return sign("/auth/login/", body, account, message, size);
}

int koc_api_register(const char *name, const char *code, KocAccount *account, char *message, size_t size)
{
    char quoted[32], who[96], body[160];
    if (!koc_json_quote(code, quoted, sizeof(quoted)) || !koc_json_quote(name, who, sizeof(who))) return KOC_REFUSED;
    snprintf(body, sizeof(body), "{\"username\":%s,\"code\":%s}", who, quoted);
    return sign("/auth/register/", body, account, message, size);
}

int koc_api_key(const KocAccount *account, const char *address, char *key, size_t size)
{
    char who[160], token[1100], server[96], body[1500];
    int status;
    if (!koc_json_quote(account->name, who, sizeof(who)) || !koc_json_quote(account->token, token, sizeof(token)) ||
        !koc_json_quote(address, server, sizeof(server))) return KOC_NET_SETUP;
    snprintf(body, sizeof(body), "{\"username\":%s,\"authToken\":%s,\"server\":%s}", who, token, server);
    status = koc_net_request(KOC_API_HOST, "/auth/getkey/", body, text, ANSWER);
    if (status == 200) status = koc_json_text(koc_json_member(text, "authkey"), key, size) && koc_plain_key(key) ? KOC_OK : KOC_STRANGE;
    else if (status == 400 || status == 401 || status == 403 || status == 404) status = KOC_REFUSED;
    else if (status > 0) status = KOC_STRANGE;
    if (status != KOC_OK && size) key[0] = 0;
    memset(body, 0, sizeof(body)); memset(token, 0, sizeof(token)); memset(text, 0, ANSWER);
    return status;
}

/* ---- what is kept ---------------------------------------------------------------------------- */

static int load(const char *folder, const char *name, char *into, size_t size)
{
    char path[512];
    FILE *file;
    size_t got;
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    if (!(file = fopen(path, "rb"))) return -1;
    got = fread(into, 1, size - 1, file); fclose(file); into[got] = 0;
    return skip(into, 0) ? 0 : -1;
}

/* Written whole beside the old one, then put in its place, so a power cut leaves one or the other. */
static int save(const char *folder, const char *name, const char *from)
{
    char path[512], fresh[520];
    size_t left = strlen(from);
    int file, bad;
    snprintf(path, sizeof(path), "%s/%s", folder, name); snprintf(fresh, sizeof(fresh), "%s.new", path);
    (void)unlink(fresh);
    if ((file = open(fresh, O_WRONLY | O_CREAT | O_EXCL, 0600)) < 0) return -1;
    while (left) { long wrote = (long)write(file, from, left); if (wrote <= 0) break; from += wrote; left -= (size_t)wrote; }
    bad = left != 0;
    bad |= close(file) != 0;
    if (bad || rename(fresh, path)) { (void)unlink(fresh); return -1; }
    return 0;
}

int koc_account_load(const char *folder, KocAccount *account)
{
    char kept[2048];
    int ok = !load(folder, "koc-account.json", kept, sizeof(kept)) &&
             koc_json_text(koc_json_member(kept, "username"), account->name, sizeof(account->name)) && account->name[0] &&
             koc_json_text(koc_json_member(kept, "token"), account->token, sizeof(account->token)) && account->token[0];
    memset(kept, 0, sizeof(kept));
    if (!ok) memset(account, 0, sizeof(*account));
    return ok ? 0 : -1;
}

int koc_account_save(const char *folder, const KocAccount *account)
{
    char who[160], token[1100], kept[1400];
    int result;
    if (!koc_json_quote(account->name, who, sizeof(who)) || !koc_json_quote(account->token, token, sizeof(token))) return -1;
    snprintf(kept, sizeof(kept), "{ \"username\": %s, \"token\": %s }\n", who, token);
    result = save(folder, "koc-account.json", kept);
    memset(kept, 0, sizeof(kept)); memset(token, 0, sizeof(token));
    return result;
}

void koc_account_forget(const char *folder)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/koc-account.json", folder);
    (void)unlink(path);
}

int koc_choices_load(const char *folder, KocChoices *choices)
{
    char kept[1024];
    KocChoices got;
    memset(&got, 0, sizeof(got));
    if (load(folder, "koc-choices.json", kept, sizeof(kept))) return -1;
    if (koc_json_text(koc_json_member(kept, "server"), got.server, sizeof(got.server))) memcpy(choices->server, got.server, sizeof(got.server));
    if (koc_json_text(koc_json_member(kept, "address"), got.address, sizeof(got.address)) && koc_plain_address(got.address)) memcpy(choices->address, got.address, sizeof(got.address));
    if (koc_json_text(koc_json_member(kept, "player"), got.player, sizeof(got.player)) && koc_plain_name(got.player, 3, 20)) memcpy(choices->player, got.player, sizeof(got.player));
    return 0;
}

int koc_choices_save(const char *folder, const KocChoices *choices)
{
    char server[120], address[140], player[80], kept[420];
    if (!koc_json_quote(choices->server, server, sizeof(server)) || !koc_json_quote(choices->address, address, sizeof(address)) ||
        !koc_json_quote(choices->player, player, sizeof(player))) return -1;
    snprintf(kept, sizeof(kept), "{ \"server\": %s, \"address\": %s, \"player\": %s }\n", server, address, player);
    return save(folder, "koc-choices.json", kept);
}
