#ifndef _YOUTUBE_H_
#define _YOUTUBE_H_

#include <stddef.h>

#define YT_MAX_URL 2048

struct YTStreamInfo {
    char videoUrl[YT_MAX_URL];
    char audioUrl[YT_MAX_URL];
    char userAgent[160];
    char title[256];
    char error[128];
};

/* Populate the Wii Tube browser with YouTube Home entries
 * (Search YouTube, Trending, Music, Gaming, Tech & Homebrew). */
void YouTubeShowHome();

/* Query YouTube InnerTube search and fill the file browser with real results.
 * Returns number of videos found (>0 on success), or 0 on error. */
int YouTubeSearch(const char *query);

/* Resolve a yt://watch/<videoId> (or raw 11-char videoId) directly via
 * YouTube InnerTube player API into direct HTTPS MP4 video + AAC audio URLs.
 * Returns true on success. */
bool YouTubeResolveStream(const char *ytUri, YTStreamInfo *out);

/* Helper: returns true if path begins with yt:// */
bool IsYouTubeUri(const char *path);

#endif /* _YOUTUBE_H_ */
