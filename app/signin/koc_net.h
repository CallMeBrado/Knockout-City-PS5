/* HTTPS requests for the start screen: GnuTLS over plain sockets, before Wine is loaded.
 * GnuTLS is the copy the app ships for Wine, reached through find() by name, so the same code runs on a PC
 * (dlsym) and on the console (koc_ps5.c). The server's certificate is always checked against the app's list of
 * roots and the host's name before a byte is sent. */
#ifndef KOC_NET_H
#define KOC_NET_H
#include <stdatomic.h>
#include <stddef.h>

enum {
    KOC_NET_SETUP = -1,         /* GnuTLS or the list of roots could not be used */
    KOC_NET_NAME = -2,          /* the host's name was not found: usually no internet */
    KOC_NET_CONNECT = -3,       /* no connection, or it broke off */
    KOC_NET_TIMEOUT = -4,
    KOC_NET_UNTRUSTED = -5,     /* the certificate is not this host's: nothing was sent */
    KOC_NET_ANSWER = -6,        /* the answer was not HTTP, or too long */
};

typedef void *(*KocFind)(void *context, const char *name);
/* Once, before any request. roots is a PEM bundle. 0 or KOC_NET_SETUP. */
int koc_net_open(KocFind find, void *context, const char *roots, size_t size);
/* body NULL for GET, else JSON for POST. The answer's body goes to out, ending in 0.
 * Returns the HTTP status (100..599) or a KOC_NET_ error. Redirects are not followed. */
int koc_net_request(const char *host, const char *path, const char *body, char *out, size_t capacity);
/* The GnuTLS code of the last failure, for the log. */
int koc_net_detail(void);

/* A connection that stays open, for the download from Steam: several at once, each used by one thread. A set stop
 * ends every wait early. */
typedef struct { int socket, timed_out; void *session; const atomic_int *stop; } KocLink;
int koc_link_open(KocLink *link, const char *host, int port, const atomic_int *stop);    /* 0, or KOC_NET_ */
long koc_link_read(KocLink *link, void *data, size_t size);                              /* 0 at the end, or KOC_NET_ */
int koc_link_write(KocLink *link, const void *data, size_t size);                        /* all of it: 0, or KOC_NET_ */
void koc_link_close(KocLink *link);

/* The platform's: gets GnuTLS and calls koc_net_open(), once, from any thread. 0 when requests can be made. */
int koc_net_ready(void);
/* The platform's log. Never a name, a code, a login or a key. */
void koc_net_say(const char *line);

/* The platform's sockets (koc_ps5.c, test/host.c). */
int koc_socket_open(const char *host, int port, int timeout_ms);                /* a socket, or KOC_NET_ */
long koc_socket_read(int socket, void *data, size_t size, int timeout_ms);      /* 0 at the end, -1, or KOC_NET_TIMEOUT */
long koc_socket_write(int socket, const void *data, size_t size, int timeout_ms);
void koc_socket_close(int socket);
#endif
