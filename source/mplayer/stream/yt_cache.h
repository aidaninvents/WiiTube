#ifndef _YT_CACHE_H_
#define _YT_CACHE_H_

#ifdef __cplusplus
extern "C" {
#endif

struct stream;

/* Enable or disable the 3-section USB/SD temporary disk cache. */
void yt_cache_set_enabled(int enabled);
int  yt_cache_is_enabled(void);

/* Attach a 3-section rolling USB/SD temp downloader to an already-opened
 * HTTP/HTTPS stream (takes ownership of stream->fd and drains prebuffered
 * bytes from stream->streaming_ctrl->buffer).
 * Returns 1 if attached, 0 to fall back to regular RAM streaming. */
int yt_cache_attach(struct stream *stream);

/* Delete any temporary cache files left on USB/SD storage. */
void yt_cache_cleanup_all(void);

#ifdef __cplusplus
}
#endif

#endif /* _YT_CACHE_H_ */
