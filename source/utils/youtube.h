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

struct YTOAuthDevice {
    char deviceCode[256];
    char userCode[32];
    char verificationUrl[128];
    int intervalSec;
    int expiresIn;
    char error[128];
};

struct YTChannelInfo {
    char title[128];
    char customUrl[64];
    char subscriberCount[32];
    char viewCount[32];
    char videoCount[32];
    char description[256];
    char avatarUrl[256];
    bool loaded;
};

/* Helper: returns true if path begins with yt:// */
bool IsYouTubeUri(const char *path);

/* Official Google OAuth 2.0 TV and Limited-Input Device Sign-In.
 * Reads client_id / client_secret / refresh_token from apps/wiitube/oauth.cfg. */
bool YouTubeOAuthLoadConfig();
bool YouTubeOAuthIsConfigured();
bool YouTubeOAuthIsSignedIn();
bool YouTubeOAuthRequestDeviceCode(YTOAuthDevice *out);
/* Returns: 1 = signed in, 0 = still pending, -1 = error/denied/expired */
int YouTubeOAuthPollToken(const YTOAuthDevice *dev, char *err_out, size_t err_cap);
bool YouTubeOAuthRefreshToken();
bool YouTubeOAuthFetchChannel(YTChannelInfo *out);
const YTChannelInfo *YouTubeOAuthGetChannel();
void YouTubeOAuthSignOut();

/* Wii Tube Device Connect (4-digit TV code web remote) */
bool YouTubeRemoteCreate(char *code_out, size_t code_cap, char *url_out, size_t url_cap, char *err_out, size_t err_cap);
/* Returns: 1 = play video, 2 = stop, 0 = idle, -1 = error/expired */
int  YouTubeRemotePoll(const char *code, char *vid_out, size_t vid_cap, char *title_out, size_t title_cap);

#endif /* _YOUTUBE_H_ */
