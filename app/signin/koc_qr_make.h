/* QR codes for addresses that change: this PS5's own page, and Steam's sign-in. */
#ifndef KOC_QR_MAKE_H
#define KOC_QR_MAKE_H
#include <stdint.h>
enum { KOC_QR_MAX = 37 };           /* modules across, version 5 */
/* Up to 106 characters. Returns how many modules across (29, 33 or 37), or 0 when the text doesn't fit.
 * Row r, column c is dark when rows[r] >> c & 1. */
int koc_qr_make(const char *text, uint64_t rows[KOC_QR_MAX]);
#endif
