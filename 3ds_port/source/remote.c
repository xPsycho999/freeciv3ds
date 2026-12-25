#include "remote.h"

#include <string.h>

RemoteMapTile remote_blank_tile(void)
{
    RemoteMapTile t;
    memset(&t, 0, sizeof(t)); // the gaps between the fields too
    t.type = t.info.terrain = t.mini.terrain = TERRAIN_OCEAN;
    t.water = WATER_SHALLOW;
    t.info.unit_owner = t.info.unit_id = t.info.city_owner = t.info.city_id = t.info.tile_owner = -1;
    t.mini.unit_owner = t.mini.city_owner = -1;
    return t;
}

// 0 to 127: so many bytes and one more follow. 128 to 255: 1 to 128 zeros.
size_t remote_pack(const void *data, size_t size, void *out, size_t max)
{
    const uint8_t *in = data;
    uint8_t *o = out;
    size_t n = 0, i = 0;
    while (i < size) {
        size_t zeros = 0;
        while (i + zeros < size && zeros < 128 && in[i + zeros] == 0) zeros++;
        if (zeros > 0) {
            if (n + 1 > max) return 0;
            o[n++] = (uint8_t)(127 + zeros);
            i += zeros;
            continue;
        }
        size_t len = 0;
        // One zero alone costs less inside the bytes than as a run.
        while (i + len < size && len < 128
               && (in[i + len] != 0 || (i + len + 1 < size && in[i + len + 1] != 0))) len++;
        if (n + 1 + len > max) return 0;
        o[n++] = (uint8_t)(len - 1);
        memcpy(o + n, in + i, len);
        n += len;
        i += len;
    }
    return n;
}

long remote_unpack_some(const void *packed, size_t packed_size, void *out, size_t max)
{
    const uint8_t *in = packed;
    uint8_t *o = out;
    size_t n = 0, i = 0;
    while (i < packed_size) {
        int c = in[i++];
        size_t len = c < 128 ? (size_t)c + 1 : (size_t)c - 127;
        if (n + len > max || (c < 128 && i + len > packed_size)) {
            return -1;
        }
        if (c < 128) {
            memcpy(o + n, in + i, len);
            i += len;
        } else {
            memset(o + n, 0, len);
        }
        n += len;
    }
    return (long)n;
}

bool remote_unpack(const void *packed, size_t packed_size, void *out, size_t size)
{
    return remote_unpack_some(packed, packed_size, out, size) == (long)size;
}

uint32_t remote_hash(const void *data, size_t size)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u; // FNV-1a
    for (size_t i = 0; i < size; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
