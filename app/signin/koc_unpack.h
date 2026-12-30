/* What the download from Steam needs to open its pieces: AES-256, SHA-1, and Zstandard, LZMA and ZIP. */
#ifndef KOC_UNPACK_H
#define KOC_UNPACK_H
#include <stddef.h>
#include <stdint.h>

typedef struct { _Alignas(16) uint8_t round[15][16]; } KocKey;
void koc_key(KocKey *key, const uint8_t secret[32]);
/* Steam's way of encrypting: a first block that, decrypted by itself, starts the chain of the others. In place:
 * the text begins at data + 16. Its size, or -1. */
long koc_decrypt(const KocKey *key, uint8_t *data, size_t size);
void koc_sha1(const void *data, size_t size, uint8_t out[20]);

/* The working memory a piece needs. */
size_t koc_unpack_room(void);
/* One piece of a file, decrypted, to exactly size bytes. 0, or -1. */
int koc_unpack(const uint8_t *in, size_t packed, uint8_t *out, size_t size, void *room, size_t room_size);
/* Deflated data as it is, the first file of a ZIP, and gzip. The size, or -1. */
long koc_inflate(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity);
long koc_unzip(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity);
long koc_gunzip(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity);

/* The published examples of AES and SHA-1 come out right: 0, or which one didn't. */
int koc_unpack_check(void);
#endif
