#include "koc_net.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The few things of gnutls.h that are used; its values are part of GnuTLS's stable interface. */
typedef struct { unsigned char *data; unsigned int size; } Datum;
typedef void *Session;
typedef void *Credentials;
enum { TLS_CLIENT = 1 << 1, TLS_NO_SIGNAL = 1 << 6, TLS_CERTIFICATE = 1, TLS_PEM = 1, TLS_NAME_DNS = 1,
       TLS_AGAIN = -28, TLS_INTERRUPTED = -52, TLS_PREMATURE_END = -110, WAIT_MS = 12000, SLICE_MS = 250, ANSWER_MAX = 256 * 1024 };

/* The title's heap is small, and only one request runs at a time. */
static char text[ANSWER_MAX + 1];

static struct {
    int ready, detail;
    Credentials credentials;
    int (*global_init)(void);
    int (*credentials_new)(Credentials *);
    int (*trust)(Credentials, const Datum *, int);
    int (*init)(Session *, unsigned int);
    void (*deinit)(Session);
    int (*priority)(Session, const char *, const char **);
    int (*credentials_set)(Session, int, void *);
    int (*server_name)(Session, int, const void *, size_t);
    void (*set_ptr)(Session, void *);
    void (*set_push)(Session, long (*)(void *, const void *, size_t));
    void (*set_pull)(Session, long (*)(void *, void *, size_t));
    void (*set_errno)(Session, int);
    int (*handshake)(Session);
    int (*verify)(Session, const char *, unsigned int *);
    int (*fatal)(int);
    long (*send)(Session, const void *, size_t);
    long (*recv)(Session, void *, size_t);
    int (*bye)(Session, int);
} tls;

int koc_net_detail(void) { return tls.detail; }

int koc_net_open(KocFind find, void *context, const char *roots, size_t size)
{
    const struct { const char *name; void *slot; } needed[] = {
        { "gnutls_global_init", &tls.global_init }, { "gnutls_certificate_allocate_credentials", &tls.credentials_new },
        { "gnutls_certificate_set_x509_trust_mem", &tls.trust }, { "gnutls_init", &tls.init }, { "gnutls_deinit", &tls.deinit },
        { "gnutls_priority_set_direct", &tls.priority }, { "gnutls_credentials_set", &tls.credentials_set },
        { "gnutls_server_name_set", &tls.server_name }, { "gnutls_transport_set_ptr", &tls.set_ptr },
        { "gnutls_transport_set_push_function", &tls.set_push }, { "gnutls_transport_set_pull_function", &tls.set_pull },
        { "gnutls_transport_set_errno", &tls.set_errno }, { "gnutls_handshake", &tls.handshake },
        { "gnutls_certificate_verify_peers3", &tls.verify }, { "gnutls_error_is_fatal", &tls.fatal },
        { "gnutls_record_send", &tls.send }, { "gnutls_record_recv", &tls.recv }, { "gnutls_bye", &tls.bye },
    };
    Datum bundle = { (unsigned char *)(uintptr_t)roots, (unsigned int)size };

    if (tls.ready) return 0;
    for (size_t i = 0; i < sizeof(needed) / sizeof(needed[0]); i++) {
        void *address = find(context, needed[i].name);
        if (!address) { tls.detail = -1000 - (int)i; return KOC_NET_SETUP; }
        memcpy(needed[i].slot, &address, sizeof(address));
    }
    if ((tls.detail = tls.global_init()) < 0 || (tls.detail = tls.credentials_new(&tls.credentials)) < 0) return KOC_NET_SETUP;
    /* How many roots were read: none would make every server untrusted. */
    if (!roots || !size || (tls.detail = tls.trust(tls.credentials, &bundle, TLS_PEM)) <= 0) return KOC_NET_SETUP;
    tls.ready = 1;
    return 0;
}

/* Waits in short steps, so a stop doesn't have to wait for the network. */
static int over(const KocLink *link, int waited) { return waited >= WAIT_MS || (link->stop && atomic_load(link->stop)); }

static long push(void *pointer, const void *data, size_t size)
{
    KocLink *link = pointer;
    long sent;
    for (int waited = 0; (sent = koc_socket_write(link->socket, data, size, SLICE_MS)) == KOC_NET_TIMEOUT;) if (over(link, waited += SLICE_MS)) break;
    if (sent >= 0) return sent;
    link->timed_out |= sent == KOC_NET_TIMEOUT;
    tls.set_errno(link->session, sent == KOC_NET_TIMEOUT ? 4 /* EINTR: it can go on later */ : 5 /* EIO */);
    return -1;
}

static long pull(void *pointer, void *data, size_t size)
{
    KocLink *link = pointer;
    long got;
    for (int waited = 0; (got = koc_socket_read(link->socket, data, size, SLICE_MS)) == KOC_NET_TIMEOUT;) if (over(link, waited += SLICE_MS)) break;
    if (got >= 0) return got;
    link->timed_out |= got == KOC_NET_TIMEOUT;
    tls.set_errno(link->session, got == KOC_NET_TIMEOUT ? 4 : 5);
    return -1;
}

static int again(long result) { return result == TLS_AGAIN || result == TLS_INTERRUPTED; }

void koc_link_close(KocLink *link)
{
    if (link->session) tls.deinit(link->session);
    if (link->socket >= 0) koc_socket_close(link->socket);
    link->session = NULL; link->socket = -1;
}

int koc_link_open(KocLink *link, const char *host, int port, const atomic_int *stop)
{
    unsigned int wrong = 0;
    int result = KOC_NET_SETUP, got;

    memset(link, 0, sizeof(*link)); link->socket = -1; link->stop = stop;
    if (!tls.ready) return KOC_NET_SETUP;
    if ((link->socket = koc_socket_open(host, port, WAIT_MS)) < 0) { got = link->socket; link->socket = -1; return got; }
    if ((got = tls.init(&link->session, TLS_CLIENT | TLS_NO_SIGNAL)) < 0) { link->session = NULL; goto end; }
    if ((got = tls.priority(link->session, "NORMAL:-VERS-ALL:+VERS-TLS1.3:+VERS-TLS1.2", NULL)) < 0 ||
        (got = tls.credentials_set(link->session, TLS_CERTIFICATE, tls.credentials)) < 0 ||
        (got = tls.server_name(link->session, TLS_NAME_DNS, host, strlen(host))) < 0) goto end;
    tls.set_ptr(link->session, link); tls.set_push(link->session, push); tls.set_pull(link->session, pull);
    result = KOC_NET_CONNECT;
    do got = tls.handshake(link->session); while (got < 0 && !link->timed_out && !tls.fatal(got));
    if (got < 0) { if (link->timed_out) result = KOC_NET_TIMEOUT; goto end; }
    /* Who is there? Only now does anything of the player's go out. */
    if ((got = tls.verify(link->session, host, &wrong)) < 0 || wrong) { if (wrong) got = (int)wrong; result = KOC_NET_UNTRUSTED; goto end; }
    tls.detail = 0;
    return 0;
end:
    tls.detail = got;
    koc_link_close(link);
    return result;
}

long koc_link_read(KocLink *link, void *data, size_t size)
{
    link->timed_out = 0;
    for (;;) {
        long got = tls.recv(link->session, data, size);
        if (got >= 0) return got;
        if (got == TLS_PREMATURE_END) return 0;         /* whoever reads knows whether it is whole */
        if (again(got) && !link->timed_out) continue;
        tls.detail = (int)got;
        return link->timed_out ? KOC_NET_TIMEOUT : KOC_NET_CONNECT;
    }
}

int koc_link_write(KocLink *link, const void *data, size_t size)
{
    link->timed_out = 0;
    for (const char *at = data; size;) {
        long sent = tls.send(link->session, at, size);
        if (sent > 0) { at += sent; size -= (size_t)sent; }
        else if (!again(sent) || link->timed_out) { tls.detail = (int)sent; return link->timed_out ? KOC_NET_TIMEOUT : KOC_NET_CONNECT; }
    }
    return 0;
}

/* Case-blind search for "name:" among the header lines; the value, or NULL. */
static const char *header(const char *head, const char *name)
{
    size_t length = strlen(name);
    for (const char *line = strstr(head, "\r\n"); line; line = strstr(line, "\r\n")) {
        size_t i = 0;
        line += 2;
        while (i < length && line[i] && (line[i] | 0x20) == name[i]) i++;
        if (i == length && line[i] == ':') { for (line += i + 1; *line == ' ' || *line == '\t'; line++) {} return line; }
    }
    return NULL;
}

/* The answer in raw (ending in 0): its status, with the body copied to out. */
static int answer(char *raw, size_t size, char *out, size_t capacity)
{
    char *body = strstr(raw, "\r\n\r\n");
    const char *value;
    int status;
    size_t left, used = 0;

    if (!body || (sscanf(raw, "HTTP/1.%*1[01] %3d", &status) != 1) || status < 100 || status > 599) return KOC_NET_ANSWER;
    body[2] = 0; body += 4; left = size - (size_t)(body - raw);
    if ((value = header(raw, "transfer-encoding")) && !strncmp(value, "chunked", 7)) {
        for (;;) {
            char *end;
            unsigned long chunk = strtoul(body, &end, 16);
            char *data = strstr(end, "\r\n");
            if (end == body || !data) return KOC_NET_ANSWER;
            data += 2;
            if (!chunk) break;
            left = size - (size_t)(data - raw);
            if (chunk > left || used + chunk >= capacity) return KOC_NET_ANSWER;
            memcpy(out + used, data, chunk); used += chunk; body = data + chunk;
            if (size - (size_t)(body - raw) < 2) return KOC_NET_ANSWER;
            body += 2;
        }
    } else {
        if ((value = header(raw, "content-length"))) {
            unsigned long whole = strtoul(value, NULL, 10);
            if (whole > left) return KOC_NET_ANSWER;     /* broke off */
            left = whole;
        }
        if (left >= capacity) return KOC_NET_ANSWER;
        memcpy(out, body, left); used = left;
    }
    out[used] = 0;
    return status;
}

int koc_net_request(const char *host, const char *path, const char *body, char *out, size_t capacity)
{
    KocLink link;
    size_t length, done;
    int result;
    long got;

    if (!capacity) return KOC_NET_ANSWER;
    out[0] = 0;
    if ((result = koc_link_open(&link, host, 443, NULL))) return result;
    length = (size_t)snprintf(text, ANSWER_MAX, "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: knockout-city-ps5/1.0\r\nAccept: application/json\r\n"
                              "Accept-Encoding: identity\r\nConnection: close\r\n", body ? "POST" : "GET", path, host);
    if (length < ANSWER_MAX)
        length += (size_t)(body ? snprintf(text + length, ANSWER_MAX - length, "Content-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s", strlen(body), body)
                                : snprintf(text + length, ANSWER_MAX - length, "\r\n"));
    result = KOC_NET_ANSWER;
    if (length >= ANSWER_MAX) goto end;
    if ((result = koc_link_write(&link, text, length))) goto end;
    memset(text, 0, length);                     /* it held the login */
    for (done = 0;; done += (size_t)got) {
        result = KOC_NET_ANSWER;
        if (done == ANSWER_MAX) goto end;
        if (!(got = koc_link_read(&link, text + done, ANSWER_MAX - done))) break;       /* answer() sees whether it is whole */
        if (got < 0) { result = (int)got; goto end; }
    }
    text[done] = 0;
    if (memchr(text, 0, done)) goto end;
    result = answer(text, done, out, capacity);
    (void)tls.bye(link.session, 1);
end:
    koc_link_close(&link);
    memset(text, 0, sizeof(text));
    return result;
}
