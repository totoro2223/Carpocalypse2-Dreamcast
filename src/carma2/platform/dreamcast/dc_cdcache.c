/* Dreamcast: the game reads its data files a kilobyte at a time (stdio's buffer),
 * and the disc driver turns each of those into a command to the GD-ROM for one
 * sector: on a real drive every command costs a seek and a turn of the disc, so a
 * load of 13 MB is thousands of them. Here the files of /cd/DATA are read through
 * a window of 8 to 64 KB, in whole sectors into an aligned buffer, which is what lets
 * the driver stream. A cached file's position is kept here (the driver's follows
 * the window), so seeks and tells are answered here too. */
#include <kos.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WINDOW_MIN (8 * 1024)
#define WINDOW_MAX (64 * 1024)
#define MAX_FDS 64

typedef struct {
    int on;
    off_t pos, size;
    off_t start; /* of the window in the file */
    size_t len;  /* what the window holds; 0: nothing */
    size_t size_now, room; /* the next window, the buffer */
    uint8_t* data;
#ifdef CARPOCALYPSE2_DC_LOADTIME
    char path[64]; unsigned refills, bytes;
#endif
} cached_file;

static cached_file gFile[MAX_FDS];

ssize_t __real_fs_read(file_t f, void* buf, size_t n);
off_t __real_fs_seek(file_t f, off_t offset, int whence);
off_t __real_fs_tell(file_t f);
int __real_fs_close(file_t f);

#ifdef CARPOCALYPSE2_DC_LOADTIME
void DCCacheReport(void) {
    int i, n = 0;
    unsigned kb = 0;

    for (i = 0; i < MAX_FDS; i++) {
        if (gFile[i].on && gFile[i].data != NULL) {
            n++;
            kb += gFile[i].room / 1024;
            printf("[open] %zu KB window: %s\n", gFile[i].room / 1024, gFile[i].path);
        }
    }
    printf("[open] %d files hold %u KB\n", n, kb);
}
#endif

void DCCacheOpen(file_t pFile, const char* pPath) {
    cached_file* c;

    if (pFile < 0 || pFile >= MAX_FDS || strncasecmp(pPath, "/cd/DATA/", 9) != 0) {
        return;
    }
    c = &gFile[pFile];
    memset(c, 0, sizeof(*c));
    c->size = fs_total(pFile);
    c->on = c->size > 0;
#ifdef CARPOCALYPSE2_DC_LOADTIME
    strncpy(c->path, pPath, sizeof(c->path) - 1);
#endif
}

static ssize_t Fill(file_t pFile, cached_file* c) {
    off_t start = c->pos & ~(off_t)2047;
    size_t want;
    ssize_t got;

    /* a file read in order gets longer windows; a jump brings it back to the
     * short one, so a pack read here and there is not read whole */
    if (c->len != 0 && start == c->start + (off_t)c->len) {
        c->size_now = c->size_now * 2 > WINDOW_MAX ? WINDOW_MAX : c->size_now * 2;
    } else {
        c->size_now = WINDOW_MIN;
    }
    want = c->size - start < (off_t)c->size_now ? (size_t)(c->size - start) : c->size_now;
    if (c->room < want) {
        free(c->data);
        c->room = 0;
        if ((c->data = memalign(32, c->size_now)) == NULL) {
            return -1;
        }
        c->room = c->size_now;
    }
    c->len = 0;
    /* the driver's position is already here when the file is read in order,
     * and the stream it is running then goes on */
    if (__real_fs_seek(pFile, start, SEEK_SET) < 0 || (got = __real_fs_read(pFile, c->data, want)) < 0) {
        return -1;
    }
    c->start = start;
    c->len = got;
#ifdef CARPOCALYPSE2_DC_LOADTIME
    c->refills++;
    c->bytes += got;
#endif
    return got;
}

ssize_t DCCachedRead(file_t pFile, void* pBuffer, size_t pBytes) {
    cached_file* c = pFile >= 0 && pFile < MAX_FDS ? &gFile[pFile] : NULL;
    uint8_t* out = pBuffer;
    size_t done = 0;

    if (c == NULL || !c->on) {
        return __real_fs_read(pFile, pBuffer, pBytes);
    }
    if (pBytes > (size_t)(c->size - c->pos)) {
        pBytes = c->size - c->pos;
    }
    while (done < pBytes) {
        size_t have, take;

        if (c->len == 0 || c->pos < c->start || c->pos >= c->start + (off_t)c->len) {
            if (Fill(pFile, c) <= 0) {
                return done > 0 ? (ssize_t)done : -1;
            }
        }
        have = c->start + c->len - c->pos;
        take = pBytes - done < have ? pBytes - done : have;
        memcpy(out + done, c->data + (c->pos - c->start), take);
        c->pos += take;
        done += take;
    }
    return done;
}

off_t DCCachedSeek(file_t pFile, off_t pOffset, int pWhence) {
    cached_file* c = pFile >= 0 && pFile < MAX_FDS ? &gFile[pFile] : NULL;
    off_t to;

    if (c == NULL || !c->on) {
        return __real_fs_seek(pFile, pOffset, pWhence);
    }
    to = pWhence == SEEK_SET ? pOffset : pWhence == SEEK_CUR ? c->pos + pOffset : c->size + pOffset;
    if (pWhence > SEEK_END || to < 0) {
        errno = EINVAL;
        return -1;
    }
    c->pos = to > c->size ? c->size : to;
    return c->pos;
}

#ifndef CARPOCALYPSE2_DC_LOADTIME /* dc_loadtime.c times these, then calls the two above */
ssize_t __wrap_fs_read(file_t pFile, void* pBuffer, size_t pBytes) {
    return DCCachedRead(pFile, pBuffer, pBytes);
}

off_t __wrap_fs_seek(file_t pFile, off_t pOffset, int pWhence) {
    return DCCachedSeek(pFile, pOffset, pWhence);
}
#endif

off_t __wrap_fs_tell(file_t pFile) {
    return pFile >= 0 && pFile < MAX_FDS && gFile[pFile].on ? gFile[pFile].pos : __real_fs_tell(pFile);
}

int __wrap_fs_close(file_t pFile) {
    if (pFile >= 0 && pFile < MAX_FDS && gFile[pFile].on) {
#ifdef CARPOCALYPSE2_DC_LOADTIME
        printf("[file] %u KB in %u refills of %u KB: %s\n", gFile[pFile].bytes / 1024, gFile[pFile].refills, (unsigned)(gFile[pFile].size / 1024), gFile[pFile].path);
#endif
        free(gFile[pFile].data);
        memset(&gFile[pFile], 0, sizeof(gFile[pFile]));
    }
    return __real_fs_close(pFile);
}
