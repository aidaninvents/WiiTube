/*
 * Wii Tube - 3-Section Rolling USB/SD Temporary Video Cache
 *
 * Downloads an HTTP/HTTPS media stream in 3 progressive sections to a
 * temporary file on USB (preferred) or SD storage while MPlayer watches
 * from Section 1 onward, then automatically deletes the temp file when
 * playback stops or ends.
 *
 * On servers that restrict unsigned range requests (e.g. YouTube HTTP 403
 * past 1 MB), the background downloader stops cleanly and playback
 * continues smoothly from all bytes already written to disk.
 */

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>

#include "yt_cache.h"
#include "stream.h"
#include "http.h"
#include "url.h"
#include "network.h"
#include "mp_msg.h"

#ifdef GEKKO
#include <ogc/lwp.h>
#include <ogc/mutex.h>
#include <ogc/lwp_watchdog.h>
extern int controlledbygui;
#endif

#define YT_CACHE_MAX_SLOTS     4
#define YT_CACHE_STACK_SIZE    (32 * 1024)
#define YT_CACHE_IO_BUF_SIZE   (32 * 1024)
#define YT_CACHE_FLUSH_BYTES   (128 * 1024)
#define YT_CACHE_WAIT_MS       15000
#define YT_CACHE_SECTIONS      3

static const char *s_cache_roots[] = {
    "usb1:",
    "usb2:",
    "usb:",
    "sd1:",
    "sd:",
    NULL
};

static int s_cache_enabled = 1;
static int s_next_slot_id = 0;

#ifdef GEKKO
typedef struct yt_cache_slot {
    char     path[128];
    FILE    *fp;
    URL_t   *url;
    int      fd;
    volatile int active_fd;
    char    *init_buf;
    int      init_len;
    off_t    total_size;
    off_t    sec_end[YT_CACHE_SECTIONS];
    int      cur_section;
    off_t    downloaded;
    volatile int stop_flag;
    volatile int download_done;
    mutex_t  lock;
    lwp_t    thread;
    void    *stack;
    int      thread_started;
} yt_cache_slot_t;

static void ensure_dir_chain(const char *root)
{
    char dir[128];
    snprintf(dir, sizeof(dir), "%s/apps", root);
    mkdir(dir, 0777);
    snprintf(dir, sizeof(dir), "%s/apps/wiitube", root);
    mkdir(dir, 0777);
    snprintf(dir, sizeof(dir), "%s/apps/wiitube/cache", root);
    mkdir(dir, 0777);
}

static FILE *open_temp_cache_file(char *out_path, size_t out_cap)
{
    int id;
    int r;
    FILE *fp;

    id = s_next_slot_id++ % YT_CACHE_MAX_SLOTS;
    for (r = 0; s_cache_roots[r] != NULL; r++) {
        ensure_dir_chain(s_cache_roots[r]);
        snprintf(out_path, out_cap, "%s/apps/wiitube/cache/yt_%d.tmp",
                 s_cache_roots[r], id);
        fp = fopen(out_path, "w+b");
        if (fp) {
            return fp;
        }
    }
    out_path[0] = '\0';
    return NULL;
}

static void write_chunk_locked(yt_cache_slot_t *slot, const char *data, int len,
                               int *pending_flush)
{
    size_t written;
    if (len <= 0 || !slot->fp)
        return;

    LWP_MutexLock(slot->lock);
    if (slot->fp && !slot->stop_flag) {
        if (fseeko(slot->fp, slot->downloaded, SEEK_SET) == 0) {
            written = fwrite(data, 1, (size_t)len, slot->fp);
            if (written > 0) {
                slot->downloaded += (off_t)written;
                *pending_flush += (int)written;
                if (*pending_flush >= YT_CACHE_FLUSH_BYTES) {
                    fflush(slot->fp);
                    *pending_flush = 0;
                }
            }
        }
    }
    LWP_MutexUnlock(slot->lock);
}

static void update_section(yt_cache_slot_t *slot)
{
    if (slot->total_size <= 0)
        return;
    while (slot->cur_section < YT_CACHE_SECTIONS - 1 &&
           slot->downloaded >= slot->sec_end[slot->cur_section]) {
        slot->cur_section++;
    }
}

static void *yt_cache_thread(void *arg)
{
    yt_cache_slot_t *slot = (yt_cache_slot_t *)arg;
    char *buf;
    int pending_flush = 0;
    int fd;
    int n;
    int hdr_body_size;
    HTTP_header_t *hdr;

    buf = (char *)malloc(YT_CACHE_IO_BUF_SIZE);
    if (!buf) {
        LWP_MutexLock(slot->lock);
        slot->download_done = 1;
        LWP_MutexUnlock(slot->lock);
        return NULL;
    }

    /* 1. Drain any prebuffered bytes from the initial HTTP response */
    if (slot->init_buf && slot->init_len > 0 && !slot->stop_flag) {
        write_chunk_locked(slot, slot->init_buf, slot->init_len, &pending_flush);
        update_section(slot);
    }
    if (slot->init_buf) {
        free(slot->init_buf);
        slot->init_buf = NULL;
        slot->init_len = 0;
    }

    fd = slot->fd;
    slot->fd = -1;
    LWP_MutexLock(slot->lock);
    slot->active_fd = fd;
    LWP_MutexUnlock(slot->lock);

    /* 2. Download across 3 progressive sections while user watches */
    while (!slot->stop_flag && controlledbygui != 2) {
        /* Read current open socket until EOF or section/chunk boundary */
        while (fd >= 0 && !slot->stop_flag && controlledbygui != 2) {
            if (slot->total_size > 0 && slot->downloaded >= slot->total_size)
                break;

            n = recv(fd, buf, YT_CACHE_IO_BUF_SIZE, 0);
            if (n <= 0)
                break;

            write_chunk_locked(slot, buf, n, &pending_flush);
            update_section(slot);
        }

        if (fd >= 0) {
            int close_fd = -1;
            LWP_MutexLock(slot->lock);
            if (slot->active_fd == fd) {
                close_fd = fd;
                slot->active_fd = -1;
            }
            LWP_MutexUnlock(slot->lock);
            fd = -1;
            if (close_fd >= 0)
                closesocket(close_fd);
        }

        /* Flush after every chunk / section boundary */
        if (pending_flush > 0) {
            LWP_MutexLock(slot->lock);
            if (slot->fp)
                fflush(slot->fp);
            LWP_MutexUnlock(slot->lock);
            pending_flush = 0;
        }

        if (slot->stop_flag || controlledbygui == 2)
            break;

        if (slot->total_size <= 0 || slot->downloaded >= slot->total_size)
            break;

        if (!slot->url)
            break;

        /* Open next range chunk to continue filling current/next section */
        fd = http_send_request(slot->url, slot->downloaded);
        if (fd < 0)
            break;
        LWP_MutexLock(slot->lock);
        if (slot->stop_flag) {
            LWP_MutexUnlock(slot->lock);
            closesocket(fd);
            fd = -1;
            break;
        }
        slot->active_fd = fd;
        LWP_MutexUnlock(slot->lock);

        hdr = http_read_response(fd);
        if (!hdr || (hdr->status_code != 200 && hdr->status_code != 206)) {
            int close_fd = -1;
            if (hdr)
                http_free(hdr);
            LWP_MutexLock(slot->lock);
            if (slot->active_fd == fd) {
                close_fd = fd;
                slot->active_fd = -1;
            }
            LWP_MutexUnlock(slot->lock);
            fd = -1;
            if (close_fd >= 0)
                closesocket(close_fd);
            break;
        }

        hdr_body_size = (int)hdr->body_size;
        if (hdr_body_size > 0 && hdr->body) {
            write_chunk_locked(slot, hdr->body, hdr_body_size, &pending_flush);
            update_section(slot);
        }
        http_free(hdr);
    }

    if (fd >= 0) {
        int close_fd = -1;
        LWP_MutexLock(slot->lock);
        if (slot->active_fd == fd) {
            close_fd = fd;
            slot->active_fd = -1;
        }
        LWP_MutexUnlock(slot->lock);
        fd = -1;
        if (close_fd >= 0)
            closesocket(close_fd);
    }

    LWP_MutexLock(slot->lock);
    if (slot->fp)
        fflush(slot->fp);
    slot->download_done = 1;
    LWP_MutexUnlock(slot->lock);

    free(buf);
    return NULL;
}

static int yt_cache_fill_buffer(stream_t *stream, char *buffer, int max_len)
{
    yt_cache_slot_t *slot;
    int waited_ms = 0;
    off_t avail;
    int to_read;
    size_t got = 0;

    if (!stream || !stream->priv || !buffer || max_len <= 0)
        return 0;

    slot = (yt_cache_slot_t *)stream->priv;

    while (1) {
        if (slot->stop_flag || controlledbygui == 2)
            return 0;

        LWP_MutexLock(slot->lock);
        if (stream->pos < slot->downloaded) {
            avail = slot->downloaded - stream->pos;
            to_read = (avail < (off_t)max_len) ? (int)avail : max_len;
            if (slot->fp && fseeko(slot->fp, stream->pos, SEEK_SET) == 0) {
                got = fread(buffer, 1, (size_t)to_read, slot->fp);
            }
            LWP_MutexUnlock(slot->lock);
            return (got > 0) ? (int)got : 0;
        }

        if (slot->download_done) {
            LWP_MutexUnlock(slot->lock);
            return 0;
        }
        LWP_MutexUnlock(slot->lock);

        if (waited_ms >= YT_CACHE_WAIT_MS)
            return 0;

        usleep(10000);
        waited_ms += 10;
    }
}

static int yt_cache_seek(stream_t *stream, off_t pos)
{
    yt_cache_slot_t *slot;
    int ok = 1;

    if (!stream || !stream->priv || pos < 0)
        return 0;

    slot = (yt_cache_slot_t *)stream->priv;
    LWP_MutexLock(slot->lock);
    if (slot->total_size > 0 && pos >= slot->total_size)
        ok = 0;
    else if (slot->download_done && pos >= slot->downloaded)
        ok = 0;
    LWP_MutexUnlock(slot->lock);

    if (!ok)
        return 0;

    stream->pos = pos;
    return 1;
}

static void yt_cache_close(stream_t *stream)
{
    yt_cache_slot_t *slot;
    void *ret = NULL;

    if (!stream || !stream->priv)
        return;

    slot = (yt_cache_slot_t *)stream->priv;
    stream->priv = NULL;

    slot->stop_flag = 1;
    {
        int afd = -1;
        LWP_MutexLock(slot->lock);
        afd = slot->active_fd;
        slot->active_fd = -1;
        LWP_MutexUnlock(slot->lock);
        if (afd >= 0)
            closesocket(afd);
    }
    if (slot->thread_started) {
        LWP_JoinThread(slot->thread, &ret);
        slot->thread_started = 0;
    }

    if (slot->fd >= 0) {
        closesocket(slot->fd);
        slot->fd = -1;
    }
    if (slot->init_buf) {
        free(slot->init_buf);
        slot->init_buf = NULL;
    }
    if (slot->fp) {
        fclose(slot->fp);
        slot->fp = NULL;
    }
    if (slot->path[0]) {
        unlink(slot->path);
        slot->path[0] = '\0';
    }
    if (slot->url) {
        url_free(slot->url);
        slot->url = NULL;
    }
    if (slot->stack) {
        free(slot->stack);
        slot->stack = NULL;
    }
    LWP_MutexDestroy(slot->lock);
    free(slot);
}
#endif /* GEKKO */

void yt_cache_set_enabled(int enabled)
{
    s_cache_enabled = enabled ? 1 : 0;
}

int yt_cache_is_enabled(void)
{
    return s_cache_enabled;
}

void yt_cache_cleanup_all(void)
{
    char path[128];
    int r;
    int i;

    for (r = 0; s_cache_roots[r] != NULL; r++) {
        for (i = 0; i < YT_CACHE_MAX_SLOTS; i++) {
            snprintf(path, sizeof(path), "%s/apps/wiitube/cache/yt_%d.tmp",
                     s_cache_roots[r], i);
            unlink(path);
        }
    }
}

int yt_cache_attach(struct stream *stream)
{
#ifndef GEKKO
    (void)stream;
    return 0;
#else
    yt_cache_slot_t *slot;
    int prebuf_len;

    if (!s_cache_enabled || !stream || !stream->streaming_ctrl || !stream->streaming_ctrl->url)
        return 0;

    if (!stream->streaming_ctrl->url->url || !stream->streaming_ctrl->url->url[0])
        return 0;

    slot = (yt_cache_slot_t *)calloc(1, sizeof(yt_cache_slot_t));
    if (!slot)
        return 0;

    slot->fd = -1;
    slot->active_fd = -1;
    slot->fp = open_temp_cache_file(slot->path, sizeof(slot->path));
    if (!slot->fp) {
        free(slot);
        return 0;
    }

    slot->url = url_new(stream->streaming_ctrl->url->url);
    if (!slot->url) {
        fclose(slot->fp);
        unlink(slot->path);
        free(slot);
        return 0;
    }

    slot->stack = calloc(1, YT_CACHE_STACK_SIZE);
    if (!slot->stack) {
        url_free(slot->url);
        fclose(slot->fp);
        unlink(slot->path);
        free(slot);
        return 0;
    }

    if (LWP_MutexInit(&slot->lock, false) != 0) {
        free(slot->stack);
        url_free(slot->url);
        fclose(slot->fp);
        unlink(slot->path);
        free(slot);
        return 0;
    }

    /* Copy any prebuffered initial bytes out of streaming_ctrl */
    prebuf_len = stream->streaming_ctrl->buffer_size - stream->streaming_ctrl->buffer_pos;
    if (prebuf_len > 0 && stream->streaming_ctrl->buffer) {
        slot->init_buf = (char *)malloc((size_t)prebuf_len);
        if (slot->init_buf) {
            memcpy(slot->init_buf,
                   stream->streaming_ctrl->buffer + stream->streaming_ctrl->buffer_pos,
                   (size_t)prebuf_len);
            slot->init_len = prebuf_len;
        }
        stream->streaming_ctrl->buffer_pos = stream->streaming_ctrl->buffer_size;
    }

    slot->total_size = stream->end_pos;
    if (slot->total_size > 0) {
        slot->sec_end[0] = slot->total_size / YT_CACHE_SECTIONS;
        slot->sec_end[1] = (slot->total_size * 2) / YT_CACHE_SECTIONS;
        slot->sec_end[2] = slot->total_size;
    }

    /* Transfer socket ownership to background download thread */
    slot->fd = stream->fd;
    stream->fd = -1;

    if (LWP_CreateThread(&slot->thread, yt_cache_thread, slot,
                         slot->stack, YT_CACHE_STACK_SIZE, 40) != 0) {
        /* Restore socket ownership and fall back cleanly */
        stream->fd = slot->fd;
        slot->fd = -1;
        LWP_MutexDestroy(slot->lock);
        free(slot->init_buf);
        free(slot->stack);
        url_free(slot->url);
        fclose(slot->fp);
        unlink(slot->path);
        free(slot);
        return 0;
    }
    slot->thread_started = 1;

    stream->priv = slot;
    stream->streaming_ctrl->streaming_read = NULL;
    stream->fill_buffer = yt_cache_fill_buffer;
    stream->seek = yt_cache_seek;
    stream->close = yt_cache_close;
    stream->flags |= MP_STREAM_SEEK;
    return 1;
#endif
}
