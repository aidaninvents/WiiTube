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
    char channelId[32];
    char title[128];
    char customUrl[64];
    char subscriberCount[32];
    char viewCount[32];
    char videoCount[32];
    char description[1024];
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

struct YTVideoCard {
    char videoId[32];    /* 11-char videoId, or UC... channelId when isChannel == true */
    char title[128];
    char meta[96];
    char thumbUrl[256];
    int durationSec;
    bool isChannel;
    bool isLive;
    /* Community Post extras (populated when videoId == "post") */
    char postLikes[24];
    int  postImageCount;
    char postImages[4][200];
    int  pollCount;
    char pollChoices[4][56];
    char pollPercents[4][12];
    int  pollPctInt[4];
};

/* Fetch the signed-in user's uploaded videos via YouTube Data API v3. */
int YouTubeGetChannelVideos(YTVideoCard *out, int max_out);

/* Search YouTube and return video cards (and channels when searching users). */
int YouTubeSearchCards(const char *query, YTVideoCard *out, int max_out);

/* Fetch real short-form YouTube Shorts (<= 60s), rotating seeds for infinite scrolling. */
int YouTubeSearchShorts(YTVideoCard *out, int max_out);
int YouTubeSearchShortsMore(YTVideoCard *out, int max_out, int seed_index,
                            const char (*seen_ids)[32], int seen_count);

/* Fetch public channel metadata (handle, subs, video count, bio, avatar) by UC... channelId. */
bool YouTubeFetchPublicChannelInfo(const char *channel_id, const char *fallback_title, YTChannelInfo *out);

/* Fetch channel cards for a tab: 0=Home, 1=Videos, 2=Shorts, 3=Live, 4=Playlists, 5=Posts. */
/* Fetch real community posts (backstagePostRenderer) from featured + signed-in channels. */
int YouTubeGetGlobalPosts(YTVideoCard *out, int max_out);

int YouTubeGetChannelTabCards(const YTChannelInfo *ch, const char *channel_id,
                              int tab, YTVideoCard *out, int max_out);

/* Fetch public channel videos by channel title/id for clicking channel cards. */
int YouTubeGetPublicChannelVideos(const char *channel_name, YTVideoCard *out, int max_out);

/* Currently resolved YouTube video ID (11 chars, empty if not YouTube). */
const char *YouTubeGetCurrentVideoId();

/* Real YouTube Data API v3 private 'Save for Watch Later' playlist helpers. */
bool YouTubeOAuthEnsureWatchLaterPlaylist(char *outPlaylistId, size_t outCap, char *outErr, size_t errCap);
bool YouTubeOAuthAddToWatchLater(const char *videoId, char *outErr, size_t errCap);
int YouTubeOAuthGetPlaylistVideos(const char *playlistId, YTVideoCard *out, int max_out);

struct YTPlaylistItem {
    char id[48];
    char title[128];
    char privacy[24];
};

/* Manage own YouTube playlists, private/unlisted videos, title editing, and MP4 uploads. */
int YouTubeOAuthListMyPlaylists(YTPlaylistItem *out, int max_out);
bool YouTubeOAuthAddToPlaylist(const char *playlistId, const char *videoId, char *outErr, size_t errCap);
int YouTubeOAuthGetAllMyVideos(YTVideoCard *out, int max_out);
bool YouTubeOAuthUpdateVideoTitle(const char *videoId, const char *newTitle, char *outErr, size_t errCap);
bool YouTubeOAuthUploadVideo(const char *filePath, const char *title, const char *privacy,
                             char *outVideoId, size_t vidCap, char *outErr, size_t errCap,
                             void (*status_cb)(const char *));

/* Check GitHub Releases API for the latest Wii Tube version and download URL. */
bool YouTubeCheckUpdate(const char *current_ver, char *latest_out, size_t latest_cap,
                        char *dl_url_out, size_t dl_url_cap, bool *update_avail);

/* Download WiiTube.zip into a sibling wiitube_new folder, copy oauth.cfg and
 * settings.xml, verify boot.dol, and swap into place (wiitube_old cleaned on next launch). */
bool YouTubeDownloadUpdate(const char *zip_url, char *err_out, size_t err_cap);
void YouTubeCleanupOldUpdate();
bool YouTubeInstallChannelInstaller(char *out_dir, size_t out_dir_cap, char *err_out, size_t err_cap);

/* Wii Tube Device Connect (4-digit TV code web remote) */
bool YouTubeRemoteCreate(char *code_out, size_t code_cap, char *url_out, size_t url_cap, char *err_out, size_t err_cap);
/* Returns: 1=play, 2=stop, 3=pause, 4=seek_back(-10s), 5=seek_fwd(+10s), 0=idle, -1=error/expired */
int  YouTubeRemotePoll(const char *code, char *vid_out, size_t vid_cap, char *title_out, size_t title_cap);
bool YouTubeRemoteReportState(const char *code, const char *state, const char *title, const char *videoId);
void YouTubeSetActiveRemoteCode(const char *code);
const char *YouTubeGetActiveRemoteCode();
void YouTubeSetNextIsLive(bool isLive);

/* Local Search & Watch History (saved to sd:/wiitube/, up to 20 entries) */
void YouTubeRecordSearchHistory(const char *query);
int  YouTubeLoadSearchHistory(char out[][96], int max_out);
void YouTubeRecordWatchHistory(const char *videoId, const char *title);
int  YouTubeLoadWatchHistory(char ids[][16], char titles[][96], int max_out);
void YouTubeClearWatchHistory();
void YouTubeClearSearchHistory();

/* SponsorBlock segments fetched via proxy /api/sponsorblock */
typedef struct {
    float start;
    float end;
    char category[24];
} YTSponsorSegment;
int YouTubeFetchSponsorBlock(const char *videoId, YTSponsorSegment *out, int max_out);
bool YouTubeFetchCaptionsVtt(const char *videoId, const char *outPath, char *err_out, size_t err_cap);

/* Video details (description, views, likes, title), comments, and OAuth actions */
struct YTVideoDetails {
    char title[160];
    char views[40];
    char likes[40];
    char description[1400];
    bool loaded;
};

struct YTComment {
    char author[48];
    char authorAvatarUrl[192];
    char text[240];
    char likes[24];
    char commentId[64];
    char authorId[48];
};

bool YouTubeFetchVideoDetails(const char *videoId, YTVideoDetails *out);
int  YouTubeFetchComments(const char *videoId, YTComment *out, int max_out, char *err_out, size_t err_cap);
bool YouTubeOAuthLikeVideo(const char *videoId, char *outErr, size_t errCap);
bool YouTubeOAuthPostComment(const char *videoId, const char *text, char *outErr, size_t errCap);
/* Poll Railway 1-time force-ssl OAuth callback (/api/oauth/poll?code=...).
 * Returns: 1 = token saved & ready, 0 = still waiting, -1 = error. */
/* Secure pairing: server issues a short user code + private device secret.
 * Begin -> user opens <proxy>/oauth/start?code=CODE -> Poll until ready.
 * Poll returns: 1 = token saved, 0 = waiting, -1 = error (retry), -2 = code expired. */
bool YouTubeForceSslBegin(char *code_out, size_t code_cap, char *err_out, size_t err_cap);
int  YouTubePollForceSslToken(const char *code, char *err_out, size_t err_cap);
/* True when a commenting (force-ssl) grant is stored on this Wii. */
bool YouTubeCommentAuthReady();
bool YouTubeOAuthEditComment(const char *commentId, const char *newText, char *outErr, size_t errCap);
bool YouTubeOAuthReplyComment(const char *parentId, const char *text, char *outErr, size_t errCap);
int  YouTubeFetchCommentReplies(const char *parentId, YTComment *out, int max_out);
bool YouTubeOAuthDeleteComment(const char *commentId, char *outErr, size_t errCap);
bool YouTubeOAuthSubscribe(const char *channelId, char *outErr, size_t errCap);
int  YouTubeOAuthGetSubscriptionsFeed(YTVideoCard *out, int max_out);

/* v1.1.0-beta1 features */
struct YTChapter {
    int seconds;
    char title[64];
};
struct YTBackendHealth {
    bool railwayOk;
    bool riitubeOk;
    bool liveOk;
};
int  YouTubeParseChapters(const char *desc, YTChapter *out, int max_out);
void YouTubeSaveResumePos(const char *videoId, int seconds);
int  YouTubeGetResumePos(const char *videoId);
bool YouTubeOAuthCreatePlaylist(const char *title, char *outId, size_t idCap, char *outErr, size_t errCap);
bool YouTubeOAuthRenamePlaylist(const char *playlistId, const char *newTitle, char *outErr, size_t errCap);
bool YouTubeOAuthDeletePlaylist(const char *playlistId, char *outErr, size_t errCap);
bool YouTubeOAuthRemoveFromPlaylist(const char *playlistItemId, char *outErr, size_t errCap);
bool YouTubeOAuthRateComment(const char *commentId, bool like, char *outErr, size_t errCap);
int  YouTubeFetchSearchSuggestions(const char *query, char out[][64], int max_out);
void YouTubeCheckBackendHealth(YTBackendHealth *out);
void YouTubeSaveCardsCache(const char *tag, const YTVideoCard *cards, int count);
int  YouTubeLoadCardsCache(const char *tag, YTVideoCard *out, int max_out);
const char *YouTubeGetLiveBaseUrl();

/* v1.1.1-beta17: Direct in-memory SRT captions overlay (bypasses MPlayer subfont/sd1 issues) */
bool YouTubeLoadCaptionsInMemory(const char *videoId, char *err_out, size_t err_cap, int *cue_count_out);
void YouTubeClearCaptionsInMemory(void);
const char *YouTubeGetActiveCaptionText(double posSec);

/* v1.1.3: Subscribed channels list, unread dots, and notification bell count */
struct YTSubscriptionChannel {
    char channelId[32];
    char title[64];
    char avatarUrl[200];
    char latestVideoId[16];
    char latestTitle[96];
    bool hasNew;
};
int  YouTubeOAuthGetSubscribedChannels(YTSubscriptionChannel *out, int max_out);
void YouTubeMarkChannelSeen(const char *channelId, const char *videoId);
int  YouTubeGetUnreadNotificationCount(void);

/* v1.1.6: Release picker for Reinstall / Select Version updater */
struct YTReleaseItem {
    char tag[32];
    char dlUrl[256];
    bool isLatest;
};
int YouTubeFetchRecentReleases(YTReleaseItem *out, int max_out);

#endif /* _YOUTUBE_H_ */
