#include "../koc_qr_make.h"
#include <stdio.h>
int main(int argc, char **argv) { uint64_t r[KOC_QR_MAX]; for (int a = 1; a < argc; a++) { int n = koc_qr_make(argv[a], r); printf("%d\n", n); for (int i = 0; i < n; i++) { for (int c = 0; c < n; c++) putchar(r[i] >> c & 1 ? '1' : '0'); puts(""); } } return 0; }
