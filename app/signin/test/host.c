/* Sockets for the tests. KOC_TEST_PORT sends every connection to this machine instead. */
#include "../koc_net.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
int koc_socket_open(const char *host, int port, int timeout)
{
    const char *test = getenv("KOC_TEST_PORT"); char number[8]; struct addrinfo want = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *found; int s;
    (void)timeout;
    if (test) { host = "127.0.0.1"; port = atoi(test); }
    snprintf(number, sizeof(number), "%d", port);
    if (getaddrinfo(host, number, &want, &found)) return KOC_NET_NAME;
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (connect(s, found->ai_addr, found->ai_addrlen)) { close(s); s = KOC_NET_CONNECT; }
    freeaddrinfo(found); return s;
}
long koc_socket_read(int s, void *d, size_t n, int timeout) { struct pollfd p = { s, POLLIN, 0 }; if (getenv("KOC_TEST_WAIT")) timeout = atoi(getenv("KOC_TEST_WAIT")); return poll(&p, 1, timeout) == 1 ? recv(s, d, n, 0) : KOC_NET_TIMEOUT; }
long koc_socket_write(int s, const void *d, size_t n, int timeout) { (void)timeout; return send(s, d, n, MSG_NOSIGNAL); }
void koc_socket_close(int s) { close(s); }
