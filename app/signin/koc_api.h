/* What the start screen asks of Pirate Radio's service (kocity.cc), and what it keeps on the console. */
#ifndef KOC_API_H
#define KOC_API_H
#include <stddef.h>

#define KOC_API_HOST "api.kocity.cc"
/* Signs in, or makes an account, on a phone, and ends on a page with a 6-digit code. */
#define KOC_LOGIN_PAGE "https://api.kocity.cc/web/login"

enum { KOC_SERVERS_MAX = 32 };
enum {
    KOC_OK = 0,
    KOC_NO_ACCOUNT = 1,     /* the code is good, but has no player name yet: register */
    KOC_REFUSED = 2,        /* a wrong or old code, a taken name, or a login that has ended */
    KOC_STRANGE = 3,        /* an answer this version doesn't know */
};                          /* or a KOC_NET_ error, below 0 */

typedef struct { char name[40], region[12], address[64]; int players, places, online; } KocServer;
typedef struct { char name[64], token[1024]; } KocAccount;
typedef struct { char server[40], address[64], player[24]; } KocChoices;    /* last joined; the private server */

int koc_api_servers(KocServer *servers, int capacity, int *count);
int koc_api_login(const char *code, KocAccount *account, char *message, size_t size);
int koc_api_register(const char *name, const char *code, KocAccount *account, char *message, size_t size);
/* A key for one start on that server: it works once, for about ten minutes. */
int koc_api_key(const KocAccount *account, const char *address, char *key, size_t size);

/* Whether a value may stand in the game's start options, and in an address:port. */
int koc_plain_name(const char *text, size_t least, size_t most);
int koc_plain_key(const char *text);
int koc_plain_address(const char *text);

/* <folder>/koc-account.json and koc-choices.json; the account's file is only for its owner. 0 or -1. */
int koc_account_load(const char *folder, KocAccount *account);
int koc_account_save(const char *folder, const KocAccount *account);
void koc_account_forget(const char *folder);
int koc_choices_load(const char *folder, KocChoices *choices);
int koc_choices_save(const char *folder, const KocChoices *choices);

/* JSON, as far as it is needed: the value of a name in an object, and an array's elements. */
const char *koc_json_member(const char *object, const char *name);
const char *koc_json_first(const char *array);
const char *koc_json_next(const char *element);
int koc_json_text(const char *value, char *out, size_t size);       /* 1 for a string that fits */
int koc_json_number(const char *value, int *out);
int koc_json_quote(const char *text, char *out, size_t size);       /* with its quotes; 0 if it doesn't fit */
#endif
