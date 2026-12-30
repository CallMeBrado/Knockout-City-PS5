/* The console's network functions, on a PC. */
#include <errno.h>
#include "../../native/ps5log/ps5log_ps5_net.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
int sceNetInit(void) { return 0; }
int sceNetRecv(int s, void *d, size_t n, int f) { return (int)recv(s, d, n, f); }
int sceNetBind(int s, const struct sockaddr *a, socklen_t n) { struct sockaddr_in at; memcpy(&at, a, sizeof(at)); memset(at.sin_zero, 0, 8); return bind(s, (struct sockaddr *)&at, n); }
int sceNetListen(int s, int n) { return listen(s, n); }
int sceNetAccept(int s, struct sockaddr *a, socklen_t *n) { return accept(s, a, n); }
int sceNetGetsockname(int s, struct sockaddr *a, socklen_t *n) { return getsockname(s, a, n); }
int ps5log_ps5_socket(int d, int t, int p) { return socket(d, t, p); }
int ps5log_ps5_close(int s) { return close(s); }
long ps5log_ps5_send(int s, const void *d, size_t n, int f) { (void)f; return send(s, d, n, MSG_NOSIGNAL); }
int ps5log_ps5_setsockopt(int s, int l, int o, const void *v, socklen_t n) { return setsockopt(s, l, o, v, n); }
int ps5log_ps5_getsockopt(int s, int l, int o, void *v, socklen_t *n) { return getsockopt(s, l, o, v, n); }
int ps5log_ps5_shutdown(int s, int how) { return shutdown(s, how); }
int ps5log_ps5_fcntl(int s, int c, ...) { va_list a; va_start(a, c); int f = va_arg(a, int); va_end(a); return fcntl(s, c, f); }
/* One at a time, as on the console. */
int ps5log_ps5_poll(struct pollfd *p, unsigned long n, int t) { if (n != 1) { errno = EINVAL; return -1; } return poll(p, n, t); }
