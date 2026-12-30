/* The kit's network calls, for a title that only gets the console's own (native/ps5log/ps5log_ps5_net.c). Included
 * before portkit/telemetry.c, after the system's headers. */
#include "ps5log_ps5_net.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
int sceNetRecv(int, void *, size_t, int);
int *sceNetErrnoLoc(void);
int sceNetInit(void);
/* The descriptors that are sockets, to close them as such. */
static int koc_open_sockets[8];
static int koc_kit_socket(int domain, int type, int protocol)
{
    (void)sceNetInit();             /* only the first call does anything */
    const int fd = ps5log_ps5_socket(domain, type, protocol);
    for (int i = 0; fd > 0 && i < 8; i++) {
        int none = 0;
        if (__atomic_compare_exchange_n(&koc_open_sockets[i], &none, fd, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return fd;
    }
    if (fd >= 0) (void)ps5log_ps5_close(fd);
    return -1;
}
static int koc_kit_close(int fd)
{
    for (int i = 0; i < 8; i++) {
        int one = fd;
        if (fd > 0 && __atomic_compare_exchange_n(&koc_open_sockets[i], &one, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return ps5log_ps5_close(fd);
    }
    return close(fd);
}
static int koc_kit_connect(int fd, const struct sockaddr *to, socklen_t length)
{
    struct sockaddr_in whole;
    if (length != sizeof(whole)) return -1;
    memcpy(&whole, to, sizeof(whole)); whole.sin_len = sizeof(whole);
    const int status = ps5log_ps5_connect(fd, (const struct sockaddr *)&whole, sizeof(whole));
    if (status < 0 && errno == EWOULDBLOCK) errno = EINPROGRESS;
    return status;
}
static ssize_t koc_kit_sendto(int fd, const void *data, size_t size, int flags, const struct sockaddr *to, socklen_t length)
{
    return koc_kit_connect(fd, to, length) < 0 ? -1 : ps5log_ps5_send(fd, data, size, flags);
}
static ssize_t koc_kit_recv(int fd, void *data, size_t size, int flags)
{
    const int got = sceNetRecv(fd, data, size, flags);
    if (got < 0) errno = *sceNetErrnoLoc();
    return got < 0 ? -1 : got;
}
#define socket koc_kit_socket
#define close koc_kit_close
#define connect(fd, to, size) koc_kit_connect(fd, to, size)
#define sendto koc_kit_sendto
#define recv koc_kit_recv
#define send(fd, data, size, flags) ps5log_ps5_send(fd, data, size, flags)
#define poll ps5log_ps5_poll
#define getsockopt ps5log_ps5_getsockopt
/* fcntl is only used on sockets there. */
#define fcntl ps5log_ps5_fcntl
