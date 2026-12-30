/* zlib's inflate (third_party/zlib), for data that is in memory as a whole. */
#include "koc_unpack.h"
#include <string.h>
#define Z_SOLO                  /* as build-title.sh compiles zlib: no memory, files or gzip of its own */
#define NO_GZIP
#include "third_party/zlib/zlib.h"

typedef struct { _Alignas(16) uint8_t bytes[48 << 10]; size_t used; } Room;

static void *room_take(void *opaque, unsigned count, unsigned size)
{
    Room *room = opaque; void *at = room->bytes + room->used; const size_t all = ((size_t)count * size + 15) & ~(size_t)15;
    if (all > sizeof(room->bytes) - room->used) return NULL;
    room->used += all;
    return at;
}

static void room_give(void *opaque, void *at) { (void)opaque; (void)at; }

long koc_inflate(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity)
{
    Room room; z_stream z;
    room.used = 0;
    if (packed > 1u << 30 || capacity > 1u << 30) return -1;
    memset(&z, 0, sizeof(z)); z.zalloc = room_take; z.zfree = room_give; z.opaque = &room;
    z.next_in = (Bytef *)(uintptr_t)in; z.avail_in = (uInt)packed; z.next_out = out; z.avail_out = (uInt)capacity;
    if (inflateInit2(&z, -15) != Z_OK) return -1;
    return inflate(&z, Z_FINISH) == Z_STREAM_END ? (long)(capacity - z.avail_out) : -1;
}
