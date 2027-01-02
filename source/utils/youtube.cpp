/*
 * Wii Tube - Direct YouTube InnerTube client (no computer proxy required).
 * Uses BearSSL TLS 1.2 via http_post_json() directly against www.youtube.com.
 */

#include "youtube.h"

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/iosupport.h>

/* Real-Wii crash fix (v1.1.2): newlib mkdir() does devoptab_list[FindDevice(path)]->mkdir_r
 * without checking for FindDevice() == -1, causing a DSI NULL deref (DAR=0x34) when "sd:"
 * is not mounted (WiiMC mounts SD as "sd1:"). */
static int wt_safe_mkdir(const char *path)
{
    if (!path || !path[0]) return -1;
    int dev = FindDevice(path);
    if (dev < 0 || !devoptab_list[dev] || !devoptab_list[dev]->mkdir_r)
        return -1;
    return mkdir(path, 0777);
}

static const char *wt_wiitube_dir()
{
    if (FindDevice("sd1:/") >= 0) return "sd1:/wiitube";
    if (FindDevice("sd:/") >= 0) return "sd:/wiitube";
    if (FindDevice("usb1:/") >= 0) return "usb1:/wiitube";
    return NULL;
}

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "wiimc.h"
#include "http.h"
#include "filebrowser.h"
#include "unzip/unzip.h"
#include "menu.h"
#include "settings.h"
#include "mem2_manager.h"

#define YT_SEARCH_URL       "https://www.youtube.com/youtubei/v1/search?prettyPrint=false"
#define YT_BROWSE_URL       "https://www.youtube.com/youtubei/v1/browse?prettyPrint=false"
#define YT_PLAYER_URL       "https://www.youtube.com/youtubei/v1/player?prettyPrint=false"
#define YT_OAUTH_DEVICE_URL "https://oauth2.googleapis.com/device/code"
#define YT_OAUTH_TOKEN_URL  "https://oauth2.googleapis.com/token"
#define YT_OAUTH_SCOPE      "https://www.googleapis.com/auth/youtube"
#define YT_ANDROID_UA       "com.google.android.youtube/20.10.38 (Linux; U; Android 14) gzip"
#define YT_WEB_UA           "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36"

#define YT_MAX_RESPONSE (1536 * 1024)
#define YT_MAX_RESULTS  25

static bool g_oauth_loaded = false;
static char g_oauth_cfg_path[128] = "sd1:/apps/wiitube/oauth.cfg";
static char g_oauth_client_id[256] = {0};
static char g_oauth_client_secret[256] = {0};
static char g_oauth_refresh_token[512] = {0};
static char g_oauth_access_token[1024] = {0};
static u64  g_oauth_expires_at = 0;
static YTChannelInfo g_oauth_channel = {0};
static char g_current_video_id[16] = {0};
static char g_watch_later_pl_id[48] = {0};
static bool json_find_string_multiline(const char *s, const char *end, const char *key, char *out, size_t cap);
/* Separate web-client (force-ssl) grant used ONLY for posting comments. */
static char g_cmt_access[1024] = {0};
static char g_cmt_refresh[512] = {0};
static char g_cmt_pair_secret[64] = {0};
static u64  g_cmt_expires_at = 0;
static const char *comment_active_token();
static bool comment_refresh_now();


const char *YouTubeGetCurrentVideoId()
{
    return g_current_video_id;
}

static void trim_ws(char *s)
{
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n' || s[len - 1] == ' ' || s[len - 1] == '\t'))
        s[--len] = 0;
    char *start = s;
    while (*start == ' ' || *start == '\t') start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
}

static void url_encode(const char *src, char *dst, size_t dst_cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; src && *src && o + 4 < dst_cap; src++)
    {
        unsigned char c = (unsigned char)*src;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            dst[o++] = (char)c;
        else
        {
            dst[o++] = '%';
            dst[o++] = hex[c >> 4];
            dst[o++] = hex[c & 0x0F];
        }
    }
    dst[o] = 0;
}

static void oauth_save_config()
{
    static const char *const savePaths[] = {
        NULL,
        "sd1:/apps/wiitube/oauth.cfg",
        "sd:/apps/wiitube/oauth.cfg",
        "usb1:/apps/wiitube/oauth.cfg",
        "usb2:/apps/wiitube/oauth.cfg",
        "usb:/apps/wiitube/oauth.cfg",
        "sd1:/wiitube/oauth.cfg",
        "usb1:/wiitube/oauth.cfg",
        "oauth.cfg",
        NULL
    };
    FILE *fp = fopen(g_oauth_cfg_path, "wb");
    if (!fp)
    {
        for (int i = 1; savePaths[i]; i++)
        {
            const char *p = savePaths[i];
            if (strstr(p, "sd1:/wiitube")) wt_safe_mkdir("sd1:/wiitube");
            else if (strstr(p, "usb1:/wiitube")) wt_safe_mkdir("usb1:/wiitube");
            else if (strstr(p, "sd1:/apps/wiitube")) { wt_safe_mkdir("sd1:/apps"); wt_safe_mkdir("sd1:/apps/wiitube"); }
            else if (strstr(p, "sd:/apps/wiitube")) { wt_safe_mkdir("sd:/apps"); wt_safe_mkdir("sd:/apps/wiitube"); }
            else if (strstr(p, "usb1:/apps/wiitube")) { wt_safe_mkdir("usb1:/apps"); wt_safe_mkdir("usb1:/apps/wiitube"); }
            fp = fopen(p, "wb");
            if (fp)
            {
                strncpy(g_oauth_cfg_path, p, sizeof(g_oauth_cfg_path) - 1);
                g_oauth_cfg_path[sizeof(g_oauth_cfg_path) - 1] = 0;
                break;
            }
        }
    }
    if (!fp)
        return;
    fprintf(fp, "# Wii Tube YouTube OAuth 2.0 configuration\n");
    if (g_oauth_client_id[0])
        fprintf(fp, "client_id=%s\n", g_oauth_client_id);
    if (g_oauth_client_secret[0])
        fprintf(fp, "client_secret=%s\n", g_oauth_client_secret);
    if (g_oauth_refresh_token[0])
        fprintf(fp, "refresh_token=%s\n", g_oauth_refresh_token);
    if (g_cmt_refresh[0])
        fprintf(fp, "comment_refresh_token=%s\n", g_cmt_refresh);
    fclose(fp);
}

bool YouTubeOAuthLoadConfig()
{
    static const char *const paths[] = {
        "sd1:/apps/wiitube/oauth.cfg",
        "sd:/apps/wiitube/oauth.cfg",
        "usb1:/apps/wiitube/oauth.cfg",
        "usb2:/apps/wiitube/oauth.cfg",
        "usb:/apps/wiitube/oauth.cfg",
        "sd1:/wiitube/oauth.cfg",
        "usb1:/wiitube/oauth.cfg",
        "apps/wiitube/oauth.cfg",
        "oauth.cfg",
        NULL
    };
    g_oauth_loaded = true;
    g_oauth_client_id[0] = 0;
    g_oauth_client_secret[0] = 0;
    g_oauth_refresh_token[0] = 0;
    g_cmt_refresh[0] = 0;

    FILE *fp = NULL;
    for (int i = 0; paths[i]; i++)
    {
        fp = fopen(paths[i], "rb");
        if (fp)
        {
            strncpy(g_oauth_cfg_path, paths[i], sizeof(g_oauth_cfg_path) - 1);
            g_oauth_cfg_path[sizeof(g_oauth_cfg_path) - 1] = 0;
            break;
        }
    }
    if (!fp)
        return false;

    char line[768];
    while (fgets(line, sizeof(line), fp))
    {
        trim_ws(line);
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line;
        char *v = eq + 1;
        trim_ws(k);
        trim_ws(v);
        if (strcmp(k, "client_id") == 0)
            strncpy(g_oauth_client_id, v, sizeof(g_oauth_client_id) - 1);
        else if (strcmp(k, "client_secret") == 0)
            strncpy(g_oauth_client_secret, v, sizeof(g_oauth_client_secret) - 1);
        else if (strcmp(k, "refresh_token") == 0)
            strncpy(g_oauth_refresh_token, v, sizeof(g_oauth_refresh_token) - 1);
        else if (strcmp(k, "comment_refresh_token") == 0)
            strncpy(g_cmt_refresh, v, sizeof(g_cmt_refresh) - 1);
    }
    fclose(fp);
    return (g_oauth_client_id[0] != 0 || g_cmt_refresh[0] != 0);
}

bool YouTubeOAuthIsConfigured()
{
    if (!g_oauth_loaded)
        YouTubeOAuthLoadConfig();
    return g_oauth_client_id[0] != 0;
}

bool YouTubeOAuthIsSignedIn()
{
    if (!g_oauth_loaded)
        YouTubeOAuthLoadConfig();
    return (g_cmt_access[0] != 0 || g_cmt_refresh[0] != 0 || g_oauth_access_token[0] != 0 || g_oauth_refresh_token[0] != 0);
}

void YouTubeOAuthSignOut()
{
    g_oauth_access_token[0] = 0;
    g_oauth_refresh_token[0] = 0;
    g_oauth_expires_at = 0;
    g_cmt_access[0] = 0;
    g_cmt_refresh[0] = 0;
    g_cmt_expires_at = 0;
    memset(&g_oauth_channel, 0, sizeof(g_oauth_channel));
    g_watch_later_pl_id[0] = 0;
    oauth_save_config();
}

const YTChannelInfo *YouTubeOAuthGetChannel()
{
    return g_oauth_channel.loaded ? &g_oauth_channel : NULL;
}

bool IsYouTubeUri(const char *path)
{
    return path && strncmp(path, "yt://", 5) == 0;
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode a JSON string literal starting at the opening '"' (p points to '"').
 * Writes NUL-terminated output into dst[dst_cap]. Returns pointer after closing '"'. */
static const char *json_decode_string(const char *p, char *dst, size_t dst_cap)
{
    if (!p || *p != '"' || !dst || dst_cap == 0)
        return NULL;
    p++;
    size_t o = 0;
    while (*p && *p != '"')
    {
        unsigned char ch = 0;
        if (*p == '\\' && p[1])
        {
            p++;
            if (*p == '"' || *p == '\\' || *p == '/') ch = (unsigned char)*p;
            else if (*p == 'n' || *p == 'r' || *p == 't') ch = ' ';
            else if (*p == 'u' && p[1] && p[2] && p[3] && p[4])
            {
                int h1 = hex_val(p[1]), h2 = hex_val(p[2]), h3 = hex_val(p[3]), h4 = hex_val(p[4]);
                if (h1 >= 0 && h2 >= 0 && h3 >= 0 && h4 >= 0)
                {
                    unsigned int cp = (unsigned int)((h1 << 12) | (h2 << 8) | (h3 << 4) | h4);
                    p += 4;
                    if (cp < 0x80)
                    {
                        ch = (unsigned char)cp;
                    }
                    else
                    {
                        /* Encode basic UTF-8 for accented titles */
                        if (cp < 0x800 && o + 2 < dst_cap)
                        {
                            dst[o++] = (char)(0xC0 | (cp >> 6));
                            dst[o++] = (char)(0x80 | (cp & 0x3F));
                        }
                        else if (o + 3 < dst_cap)
                        {
                            dst[o++] = (char)(0xE0 | (cp >> 12));
                            dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                            dst[o++] = (char)(0x80 | (cp & 0x3F));
                        }
                        p++;
                        continue;
                    }
                }
                else
                {
                    ch = '?';
                }
            }
            else ch = (unsigned char)*p;
        }
        else
        {
            ch = (unsigned char)*p;
        }
        if (o + 1 < dst_cap)
            dst[o++] = (char)ch;
        p++;
    }
    dst[o] = 0;
    return (*p == '"') ? p + 1 : p;
}

/* Find `"key":"..."` within [start, end). Returns true if decoded into dst. */
static bool json_find_string(const char *start, const char *end, const char *key, char *dst, size_t dst_cap)
{
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);
    const char *p = start;
    while (p && p < end)
    {
        const char *hit = strstr(p, pat);
        if (!hit || hit >= end)
            return false;
        const char *q = hit + plen;
        while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q < end && *q == ':')
        {
            q++;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
            if (q < end && *q == '"')
            {
                json_decode_string(q, dst, dst_cap);
                return true;
            }
        }
        p = hit + plen;
    }
    return false;
}

/* Find `"key":123` within [start, end). */
static bool json_find_int(const char *start, const char *end, const char *key, int *out_val)
{
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);
    const char *p = start;
    while (p && p < end)
    {
        const char *hit = strstr(p, pat);
        if (!hit || hit >= end)
            return false;
        const char *q = hit + plen;
        while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q < end && *q == ':')
        {
            q++;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
            if (q < end && (isdigit((unsigned char)*q) || *q == '-'))
            {
                *out_val = (int)strtol(q, NULL, 10);
                return true;
            }
        }
        p = hit + plen;
    }
    return false;
}

/* Escape a string safely for embedding inside a JSON double-quoted string. */
static void json_escape(const char *src, char *dst, size_t dst_cap)
{
    size_t o = 0;
    for (; src && *src && o + 2 < dst_cap; src++)
    {
        if (*src == '"' || *src == '\\')
        {
            dst[o++] = '\\';
            dst[o++] = *src;
        }
        else if ((unsigned char)*src >= 0x20)
        {
            dst[o++] = *src;
        }
    }
    dst[o] = 0;
}

static void add_yt_entry(const char *uri, const char *display, int type, int icon,
                         const char *image, const char *desc, const char *year)
{
    BROWSERENTRY *e = AddEntryFiles();
    if (!e) return;
    e->file = mem2_strdup((char *)uri, MEM2_BROWSER);
    e->display = mem2_strdup((char *)display, MEM2_BROWSER);
    if (!e->file || !e->display)
    {
        DeleteEntryFiles(e);
        return;
    }
    if (image && image[0])
        e->image = mem2_strdup((char *)image, MEM2_DESC);
    if (desc && desc[0])
        e->desc = mem2_strdup((char *)desc, MEM2_DESC);
    if (year && year[0])
        e->year = mem2_strdup((char *)year, MEM2_DESC);
    e->length = 0;
    e->type = type;
    e->icon = icon;
}

void YouTubeShowHome()
{
    ResetFiles();
    strcpy(browser.dir, "yt://home");
    browser.selIndex = browser.first;
    browser.pageIndex = 0;
}

static const char *oauth_active_token()
{
    if (!g_oauth_loaded)
        YouTubeOAuthLoadConfig();
    const char *ct = comment_active_token();
    if (ct && ct[0])
        return ct;
    if (g_oauth_access_token[0])
    {
        if (g_oauth_expires_at == 0 || gettime() < g_oauth_expires_at)
            return g_oauth_access_token;
    }
    if (g_oauth_refresh_token[0] && YouTubeOAuthRefreshToken())
        return g_oauth_access_token;
    return NULL;
}

bool YouTubeOAuthFetchChannel(YTChannelInfo *out)
{
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
        return false;

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp)
        return false;

    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/channels?part=snippet,statistics&mine=true",
        "WiiTube/1.0", tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return false;
    }

    YTChannelInfo info;
    memset(&info, 0, sizeof(info));
    const char *end = resp + n;
    json_find_string(resp, end, "id", info.channelId, sizeof(info.channelId));
    const char *snip = strstr(resp, "\"snippet\"");
    if (snip)
    {
        json_find_string(snip, end, "title", info.title, sizeof(info.title));
        json_find_string(snip, end, "customUrl", info.customUrl, sizeof(info.customUrl));
        json_find_string_multiline(snip, end, "description", info.description, sizeof(info.description));
        const char *th = strstr(snip, "\"thumbnails\"");
        if (th && th < end)
        {
            const char *def = strstr(th, "\"default\"");
            if (def && def < end)
                json_find_string(def, end, "url", info.avatarUrl, sizeof(info.avatarUrl));
        }
    }
    const char *stats = strstr(resp, "\"statistics\"");
    if (stats)
    {
        json_find_string(stats, end, "subscriberCount", info.subscriberCount, sizeof(info.subscriberCount));
        json_find_string(stats, end, "viewCount", info.viewCount, sizeof(info.viewCount));
        json_find_string(stats, end, "videoCount", info.videoCount, sizeof(info.videoCount));
    }
    mem2_free(resp, MEM2_OTHER);

    if (!info.title[0])
        return false;
    info.loaded = true;
    g_oauth_channel = info;
    if (out)
        *out = info;
    return true;
}

bool YouTubeOAuthRequestDeviceCode(YTOAuthDevice *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->intervalSec = 5;

    if (!YouTubeOAuthLoadConfig())
    {
        strcpy(out->error, "Add client_id to sd:/apps/wiitube/oauth.cfg");
        return false;
    }

    char enc_id[512], enc_scope[160], body[768];
    url_encode(g_oauth_client_id, enc_id, sizeof(enc_id));
    url_encode(YT_OAUTH_SCOPE, enc_scope, sizeof(enc_scope));
    snprintf(body, sizeof(body), "client_id=%s&scope=%s", enc_id, enc_scope);

    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp)
    {
        strcpy(out->error, "Out of memory.");
        return false;
    }

    u32 status = 0;
    u32 n = http_post_form(YT_OAUTH_DEVICE_URL, "WiiTube/0.1", body, resp, 16384, true, &status);
    if (n == 0)
    {
        const char *he = http_last_error();
        snprintf(out->error, sizeof(out->error), "%s", (he && he[0]) ? he : "Could not reach Google OAuth.");
        mem2_free(resp, MEM2_OTHER);
        return false;
    }

    const char *end = resp + n;
    if (status != 200)
    {
        if (!json_find_string(resp, end, "error_description", out->error, sizeof(out->error)))
            if (!json_find_string(resp, end, "error", out->error, sizeof(out->error)))
                snprintf(out->error, sizeof(out->error), "OAuth HTTP %u", (unsigned)status);
        mem2_free(resp, MEM2_OTHER);
        return false;
    }

    json_find_string(resp, end, "device_code", out->deviceCode, sizeof(out->deviceCode));
    json_find_string(resp, end, "user_code", out->userCode, sizeof(out->userCode));
    if (!json_find_string(resp, end, "verification_url", out->verificationUrl, sizeof(out->verificationUrl)))
        json_find_string(resp, end, "verification_uri", out->verificationUrl, sizeof(out->verificationUrl));
    json_find_int(resp, end, "interval", &out->intervalSec);
    json_find_int(resp, end, "expires_in", &out->expiresIn);
    if (out->intervalSec < 1) out->intervalSec = 5;

    mem2_free(resp, MEM2_OTHER);
    if (!out->deviceCode[0] || !out->userCode[0])
    {
        strcpy(out->error, "Invalid OAuth device response.");
        return false;
    }
    return true;
}

int YouTubeOAuthPollToken(const YTOAuthDevice *dev, char *err_out, size_t err_cap)
{
    if (!dev || !dev->deviceCode[0] || !g_oauth_client_id[0])
    {
        if (err_out && err_cap) snprintf(err_out, err_cap, "OAuth not initialized.");
        return -1;
    }

    char enc_id[512], enc_sec[512], enc_dc[512], body[1800];
    url_encode(g_oauth_client_id, enc_id, sizeof(enc_id));
    url_encode(g_oauth_client_secret, enc_sec, sizeof(enc_sec));
    url_encode(dev->deviceCode, enc_dc, sizeof(enc_dc));
    if (g_oauth_client_secret[0])
    {
        snprintf(body, sizeof(body),
            "client_id=%s&client_secret=%s&device_code=%s&grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code",
            enc_id, enc_sec, enc_dc);
    }
    else
    {
        snprintf(body, sizeof(body),
            "client_id=%s&device_code=%s&grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code",
            enc_id, enc_dc);
    }

    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp)
    {
        if (err_out && err_cap) snprintf(err_out, err_cap, "Out of memory.");
        return -1;
    }

    u32 status = 0;
    u32 n = http_post_form(YT_OAUTH_TOKEN_URL, "WiiTube/0.1", body, resp, 16384, true, &status);
    if (n == 0)
    {
        const char *he = http_last_error();
        if (err_out && err_cap)
            snprintf(err_out, err_cap, "%s", (he && he[0]) ? he : "Token request failed.");
        mem2_free(resp, MEM2_OTHER);
        return -1;
    }

    const char *end = resp + n;
    if (status == 200)
    {
        int expires_in = 3600;
        json_find_string(resp, end, "access_token", g_oauth_access_token, sizeof(g_oauth_access_token));
        json_find_string(resp, end, "refresh_token", g_oauth_refresh_token, sizeof(g_oauth_refresh_token));
        json_find_int(resp, end, "expires_in", &expires_in);
        if (expires_in > 120) expires_in -= 60;
        g_oauth_expires_at = gettime() + secs_to_ticks((u32)(expires_in > 0 ? expires_in : 300));
        oauth_save_config();
        mem2_free(resp, MEM2_OTHER);
        return g_oauth_access_token[0] ? 1 : -1;
    }

    char err_code[64] = {0};
    json_find_string(resp, end, "error", err_code, sizeof(err_code));
    if (strcmp(err_code, "authorization_pending") == 0 || strcmp(err_code, "slow_down") == 0)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    if (err_out && err_cap)
    {
        if (!json_find_string(resp, end, "error_description", err_out, err_cap))
            snprintf(err_out, err_cap, "%s", err_code[0] ? err_code : "OAuth sign-in failed.");
    }
    mem2_free(resp, MEM2_OTHER);
    return -1;
}

bool YouTubeOAuthRefreshToken()
{
    if (!g_oauth_client_id[0] || !g_oauth_refresh_token[0])
        return false;

    char enc_id[512], enc_sec[512], enc_rt[1024], body[2200];
    url_encode(g_oauth_client_id, enc_id, sizeof(enc_id));
    url_encode(g_oauth_client_secret, enc_sec, sizeof(enc_sec));
    url_encode(g_oauth_refresh_token, enc_rt, sizeof(enc_rt));
    if (g_oauth_client_secret[0])
    {
        snprintf(body, sizeof(body),
            "client_id=%s&client_secret=%s&refresh_token=%s&grant_type=refresh_token",
            enc_id, enc_sec, enc_rt);
    }
    else
    {
        snprintf(body, sizeof(body),
            "client_id=%s&refresh_token=%s&grant_type=refresh_token",
            enc_id, enc_rt);
    }

    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp) return false;

    u32 status = 0;
    u32 n = http_post_form(YT_OAUTH_TOKEN_URL, "WiiTube/0.1", body, resp, 16384, true, &status);
    bool ok = false;
    if (n > 0 && status == 200)
    {
        const char *end = resp + n;
        int expires_in = 3600;
        json_find_string(resp, end, "access_token", g_oauth_access_token, sizeof(g_oauth_access_token));
        json_find_int(resp, end, "expires_in", &expires_in);
        if (expires_in > 120) expires_in -= 60;
        g_oauth_expires_at = gettime() + secs_to_ticks((u32)(expires_in > 0 ? expires_in : 300));
        ok = (g_oauth_access_token[0] != 0);
    }
    mem2_free(resp, MEM2_OTHER);
    return ok;
}

static int youtube_search_data_api(const char *query, const char *token)
{
    if (!query || !query[0] || !token || !token[0])
        return 0;

    char enc_q[256];
    url_encode(query, enc_q, sizeof(enc_q));

    char url[512];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/search?part=snippet&type=video&maxResults=%d&q=%s",
        YT_MAX_RESULTS, enc_q);

    char *resp = (char *)mem2_malloc(262144, MEM2_OTHER);
    if (!resp)
        return 0;

    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/0.1", token, resp, 262144, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    ResetFiles();
    snprintf(browser.dir, sizeof(browser.dir), "yt://search/%s", query);
    add_yt_entry("yt://home", " .. (YouTube Home)", TYPE_FOLDER, ICON_HOME, NULL, NULL, NULL);

    int added = 0;
    char seen[YT_MAX_RESULTS][16];
    const char *scan = resp;
    const char *resp_end = resp + n;

    while (added < YT_MAX_RESULTS && scan < resp_end)
    {
        const char *idsec = strstr(scan, "\"videoId\"");
        if (!idsec) break;
        const char *next_id = strstr(idsec + 9, "\"videoId\"");
        const char *block_end = next_id ? next_id : resp_end;
        if (block_end - idsec > 4096)
            block_end = idsec + 4096;

        char vid[24] = {0};
        if (!json_find_string(idsec, block_end, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
        {
            scan = idsec + 9;
            continue;
        }
        scan = block_end;

        bool dup = false;
        for (int i = 0; i < added; i++)
        {
            if (strcmp(seen[i], vid) == 0) { dup = true; break; }
        }
        if (dup) continue;
        strcpy(seen[added], vid);

        char title[256] = {0};
        const char *snip = strstr(idsec, "\"snippet\"");
        if (snip && snip < block_end)
            json_find_string(snip, block_end, "title", title, sizeof(title));
        if (!title[0])
            snprintf(title, sizeof(title), "Video %s", vid);

        char author[128] = {0};
        if (snip && snip < block_end)
            json_find_string(snip, block_end, "channelTitle", author, sizeof(author));

        char uri[64];
        snprintf(uri, sizeof(uri), "yt://watch/%s", vid);
        char thumb[96];
        snprintf(thumb, sizeof(thumb), "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);

        add_yt_entry(uri, title, TYPE_FILE, ICON_PLAY, thumb,
                     author[0] ? author : "YouTube", NULL);
        added++;
    }

    mem2_free(resp, MEM2_OTHER);
    browser.selIndex = browser.first;
    browser.pageIndex = 0;
    return added;
}

int YouTubeSearch(const char *query)
{
    if (!query || !query[0])
        return 0;

    /* When signed in with a Google Cloud OAuth token, use official YouTube Data API v3
     * (InnerTube rejects third-party GCP Bearer tokens with HTTP 403). */
    const char *tok = oauth_active_token();
    if (tok && tok[0])
    {
        int api_found = youtube_search_data_api(query, tok);
        if (api_found > 0)
            return api_found;
    }

    char esc_q[256];
    json_escape(query, esc_q, sizeof(esc_q));

    char body[512];
    snprintf(body, sizeof(body),
        "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.01.00\","
        "\"hl\":\"en\",\"gl\":\"US\"}},\"query\":\"%s\"}",
        esc_q);

    char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
    if (!resp)
        return 0;

    u32 n = http_post_json(YT_SEARCH_URL, YT_WEB_UA, body, resp, YT_MAX_RESPONSE, true);
    if (n == 0)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    ResetFiles();
    snprintf(browser.dir, sizeof(browser.dir), "yt://search/%s", query);
    add_yt_entry("yt://home", " .. (YouTube Home)", TYPE_FOLDER, ICON_HOME, NULL, NULL, NULL);

    int added = 0;
    char seen[YT_MAX_RESULTS][16];
    const char *scan = resp;
    const char *resp_end = resp + n;

    while (added < YT_MAX_RESULTS && scan < resp_end)
    {
        const char *vr = strstr(scan, "\"videoRenderer\":");
        if (!vr) break;
        scan = vr + 16;

        /* Bound this renderer loosely up to the next videoRenderer or +16 KB */
        const char *next_vr = strstr(scan, "\"videoRenderer\":");
        const char *block_end = next_vr ? next_vr : resp_end;
        if (block_end - scan > 16384)
            block_end = scan + 16384;

        char vid[24] = {0};
        if (!json_find_string(scan, block_end, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
            continue;

        bool dup = false;
        for (int i = 0; i < added; i++)
        {
            if (strcmp(seen[i], vid) == 0) { dup = true; break; }
        }
        if (dup) continue;
        strcpy(seen[added], vid);

        char title[256] = {0};
        const char *tsec = strstr(scan, "\"title\":");
        if (tsec && tsec < block_end)
        {
            if (!json_find_string(tsec, block_end, "text", title, sizeof(title)))
                json_find_string(tsec, block_end, "simpleText", title, sizeof(title));
        }
        if (!title[0])
            snprintf(title, sizeof(title), "Video %s", vid);

        char author[128] = {0};
        const char *asec = strstr(scan, "\"ownerText\":");
        if (!asec || asec >= block_end)
            asec = strstr(scan, "\"longBylineText\":");
        if (asec && asec < block_end)
            json_find_string(asec, block_end, "text", author, sizeof(author));

        char dur[32] = {0};
        const char *dsec = strstr(scan, "\"lengthText\":");
        if (dsec && dsec < block_end)
            json_find_string(dsec, block_end, "simpleText", dur, sizeof(dur));

        char views[48] = {0};
        const char *vsec = strstr(scan, "\"viewCountText\":");
        if (vsec && vsec < block_end)
        {
            if (!json_find_string(vsec, block_end, "simpleText", views, sizeof(views)))
                json_find_string(vsec, block_end, "text", views, sizeof(views));
        }

        char subline[180];
        if (author[0] && views[0])
            snprintf(subline, sizeof(subline), "%s • %s", author, views);
        else if (views[0])
            snprintf(subline, sizeof(subline), "%s", views);
        else
            snprintf(subline, sizeof(subline), "%s", author[0] ? author : "YouTube");

        char uri[64];
        snprintf(uri, sizeof(uri), "yt://watch/%s", vid);
        char thumb[96];
        snprintf(thumb, sizeof(thumb), "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);

        add_yt_entry(uri, title, TYPE_FILE, ICON_PLAY, thumb,
                     subline, dur[0] ? dur : NULL);
        added++;
    }

    mem2_free(resp, MEM2_OTHER);
    browser.selIndex = browser.first;
    browser.pageIndex = 0;
    return added;
}

static int video_itag_score(int itag)
{
    /* Respect user's Video Quality preference (0=144p, 1=240p, 2=360p, 3=480p) */
    int q = WiiSettings.ytQuality;
    if (q == 0)
    {
        /* 144p: longest duration per MB & lightest Wii CPU decode */
        switch (itag)
        {
            case 160: return 1200; /* adaptive 144p H.264 */
            case 133: return 950;  /* adaptive 240p H.264 */
            case 134: return 800;  /* adaptive 360p H.264 */
            case 18:  return 750;  /* progressive 360p H.264+AAC */
            case 135: return 650;  /* adaptive 480p H.264 */
            case 22:  return 500;  /* progressive 720p H.264+AAC */
            default:  return 0;
        }
    }
    if (q == 1)
    {
        /* 240p */
        switch (itag)
        {
            case 133: return 1200; /* adaptive 240p H.264 */
            case 160: return 950;  /* adaptive 144p H.264 */
            case 134: return 850;  /* adaptive 360p H.264 */
            case 18:  return 800;  /* progressive 360p H.264+AAC */
            case 135: return 700;  /* adaptive 480p H.264 */
            case 22:  return 500;  /* progressive 720p H.264+AAC */
            default:  return 0;
        }
    }
    if (q == 3)
    {
        /* 480p */
        switch (itag)
        {
            case 135: return 1200; /* adaptive 480p H.264 */
            case 134: return 1000; /* adaptive 360p H.264 */
            case 18:  return 950;  /* progressive 360p H.264+AAC */
            case 22:  return 900;  /* progressive 720p H.264+AAC */
            case 133: return 800;  /* adaptive 240p H.264 */
            case 160: return 600;  /* adaptive 144p H.264 */
            default:  return 0;
        }
    }
    /* Default (q == 2): 360p H.264 balanced */
    switch (itag)
    {
        case 18:  return 1200; /* progressive 360p H.264+AAC */
        case 134: return 1100; /* adaptive 360p H.264 */
        case 22:  return 900;  /* progressive 720p H.264+AAC */
        case 133: return 800;  /* adaptive 240p H.264 */
        case 135: return 700;  /* adaptive 480p H.264 */
        case 160: return 600;  /* adaptive 144p H.264 */
        default:  return 0;
    }
}

static int audio_itag_score(int itag)
{
    switch (itag)
    {
        case 140: return 200; /* AAC-LC ~128kbps */
        case 139: return 100; /* HE-AAC ~48kbps */
        default:  return 0;
    }
}

/* Scan a JSON array section ("formats" or "adaptiveFormats") of objects `{...}` */
static void scan_formats_array(const char *arr_start, const char *arr_end,
                               char *best_vid, int *best_vid_score,
                               char *best_aud, int *best_aud_score,
                               bool progressive)
{
    const char *p = arr_start;
    while (p && p < arr_end)
    {
        const char *obj = strchr(p, '{');
        if (!obj || obj >= arr_end) break;

        /* Find matching closing '}' (tracking string literals so URLs never confuse depth) */
        int depth = 0;
        bool in_str = false;
        const char *q = obj;
        while (q < arr_end)
        {
            if (in_str)
            {
                if (*q == '\\' && q + 1 < arr_end) q++;
                else if (*q == '"') in_str = false;
            }
            else
            {
                if (*q == '"') in_str = true;
                else if (*q == '{') depth++;
                else if (*q == '}')
                {
                    depth--;
                    if (depth == 0) { q++; break; }
                }
            }
            q++;
        }
        if (depth != 0) break;

        int itag = 0;
        if (json_find_int(obj, q, "itag", &itag))
        {
            char url[YT_MAX_URL] = {0};
            if (json_find_string(obj, q, "url", url, sizeof(url)) && url[0])
            {
                int vs = video_itag_score(itag);
                int as = progressive ? 0 : audio_itag_score(itag);
                if (as > 0)
                {
                    /* Prefer original / default audio track over auto-dubbed languages */
                    const char *is_def = strstr(obj, "\"audioIsDefault\":true");
                    const char *is_dub = strstr(obj, "\"isAutoDubbed\":true");
                    if (is_def && is_def < q)
                        as += 50;
                    if (is_dub && is_dub < q)
                        as -= 25;
                    /* Prefer AAC-LC / HE-AAC MP4 streams (skip incompatible codecs) */
                    char mime[128] = {0};
                    if (json_find_string(obj, q, "mimeType", mime, sizeof(mime)) && mime[0])
                    {
                        if (strstr(mime, "mp4a") == NULL && strstr(mime, "aac") == NULL)
                            as = 0;
                    }
                }
                if (vs > *best_vid_score)
                {
                    *best_vid_score = vs;
                    strncpy(best_vid, url, YT_MAX_URL - 1);
                    best_vid[YT_MAX_URL - 1] = 0;
                }
                if (as > *best_aud_score)
                {
                    *best_aud_score = as;
                    strncpy(best_aud, url, YT_MAX_URL - 1);
                    best_aud[YT_MAX_URL - 1] = 0;
                }
            }
        }
        p = q;
    }
}

static const char *find_json_array_end(const char *arr_open, const char *limit)
{
    int depth = 0;
    bool in_str = false;
    const char *q = arr_open;
    while (q < limit)
    {
        if (in_str)
        {
            if (*q == '\\' && q + 1 < limit) q++;
            else if (*q == '"') in_str = false;
        }
        else
        {
            if (*q == '"') in_str = true;
            else if (*q == '[') depth++;
            else if (*q == ']')
            {
                depth--;
                if (depth == 0) return q + 1;
            }
        }
        q++;
    }
    return limit;
}

static bool g_next_is_live_hint = false;

void YouTubeSetNextIsLive(bool isLive)
{
    g_next_is_live_hint = isLive;
}

bool YouTubeResolveStream(const char *ytUri, YTStreamInfo *out)
{
    if (!ytUri || !out)
        return false;
    memset(out, 0, sizeof(*out));
    strncpy(out->userAgent, YT_ANDROID_UA, sizeof(out->userAgent) - 1);

    const char *vid = ytUri;
    if (strncmp(vid, "yt://watch/", 11) == 0)
        vid += 11;
    if (strlen(vid) < 11)
    {
        strcpy(out->error, "Invalid YouTube video ID.");
        return false;
    }
    char id11[12];
    memcpy(id11, vid, 11);
    id11[11] = 0;
    strcpy(g_current_video_id, id11);

    /* Normal VOD playback uses RiiTube (plain HTTP, full-length WiiMC stream).
     * Live streams (and custom LAN proxies) use the proxy/Railway pipeline
     * with avc1 30fps + -live_start_index -3 + continuous timestamps. */
    bool is_live_hint = g_next_is_live_hint;
    g_next_is_live_hint = false;
    bool is_default_railway = (!WiiSettings.ytProxyUrl[0] ||
        strstr(WiiSettings.ytProxyUrl, "wiitube-proxy-production.up.railway.app") != NULL);
    if (WiiSettings.ytUseProxy > 0 && is_default_railway && !is_live_hint)
    {
        snprintf(out->videoUrl, sizeof(out->videoUrl),
                 "http://riitube.rc24.xyz/video/wii/?q=%s", id11);
        strncpy(out->userAgent, "WiiTube/" APPVERSION, sizeof(out->userAgent) - 1);
        out->audioUrl[0] = 0;
        return true;
    }

    /* ytUseProxy: 0 = Off (Direct), 1 = Auto (Proxy -> Direct fallback), 2 = Proxy Only */
    static u64 g_proxy_cooldown_until_ms = 0;
    u64 now_ms = ticks_to_millisecs(gettime());
    bool try_proxy = (WiiSettings.ytUseProxy > 0 && WiiSettings.ytProxyUrl[0]);
    if (try_proxy && WiiSettings.ytUseProxy == 1 && now_ms < g_proxy_cooldown_until_ms)
        try_proxy = false;

    if (try_proxy)
    {
        char base[128];
        if (is_live_hint && is_default_railway)
            strncpy(base, YouTubeGetLiveBaseUrl(), sizeof(base) - 1);
        else
            strncpy(base, WiiSettings.ytProxyUrl, sizeof(base) - 1);
        base[sizeof(base) - 1] = 0;
        size_t blen = strlen(base);
        while (blen > 0 && (base[blen - 1] == '/' || base[blen - 1] == ' '))
            base[--blen] = 0;
        if (blen > 11 && strcmp(base + blen - 11, "/api/stream") == 0)
        {
            blen -= 11;
            base[blen] = 0;
        }
        while (blen > 0 && base[blen - 1] == '/')
            base[--blen] = 0;

        char proxy_api[256];
        int q = (WiiSettings.ytQuality >= 0 && WiiSettings.ytQuality <= 3) ? WiiSettings.ytQuality : 2;
        snprintf(proxy_api, sizeof(proxy_api), "%s/api/stream?id=%s&q=%d", base, id11, q);

        char *presp = (char *)mem2_malloc(16384, MEM2_OTHER);
        if (presp)
        {
            u32 pstatus = 0;
            http_set_read_timeout_ms(60000);
            u32 pn = http_get_auth(proxy_api, "WiiTube/" APPVERSION, NULL, presp, 16384, &pstatus);
            http_set_read_timeout_ms(15000);

            if (pn > 0 && pstatus == 200)
            {
                const char *pend = presp + pn;
                json_find_string(presp, pend, "streamUrl", out->videoUrl, sizeof(out->videoUrl));
                json_find_string(presp, pend, "title", out->title, sizeof(out->title));
                if (out->videoUrl[0])
                {
                    g_proxy_cooldown_until_ms = 0;
                    strncpy(out->userAgent, "WiiTube/" APPVERSION, sizeof(out->userAgent) - 1);
                    out->audioUrl[0] = 0; /* combined H.264+AAC stream from proxy */
                    mem2_free(presp, MEM2_OTHER);
                    return true;
                }
            }
            /* Skip blocked/offline proxy for 60s in Auto mode so next videos load fast */
            if (WiiSettings.ytUseProxy == 1)
                g_proxy_cooldown_until_ms = ticks_to_millisecs(gettime()) + 60000ULL;
            if (pn > 0)
            {
                const char *pend = presp + pn;
                json_find_string(presp, pend, "error", out->error, sizeof(out->error));
            }
            mem2_free(presp, MEM2_OTHER);

            /* Only abort on Proxy Only mode (2); Auto mode (1) falls back cleanly to Direct! */
            if (WiiSettings.ytUseProxy == 2)
            {
                if (!out->error[0])
                {
                    const char *he = http_last_error();
                    snprintf(out->error, sizeof(out->error), "Proxy error (%u): %s",
                             (unsigned)pstatus,
                             (he && he[0]) ? he : "Try Direct mode or self-host proxy/.");
                }
                return false;
            }
            out->error[0] = 0;
        }
    }

    char body[512];
    snprintf(body, sizeof(body),
        "{\"context\":{\"client\":{\"clientName\":\"ANDROID\",\"clientVersion\":\"20.10.38\","
        "\"androidSdkVersion\":34,\"osName\":\"Android\",\"osVersion\":\"14\","
        "\"hl\":\"en\",\"gl\":\"US\"}},\"videoId\":\"%s\","
        "\"contentCheckOk\":true,\"racyCheckOk\":true}",
        id11);

    char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
    if (!resp)
    {
        strcpy(out->error, "Out of memory.");
        return false;
    }

    /* Do NOT send third-party GCP OAuth Bearer tokens to InnerTube /player (causes HTTP 403). */
    u32 n = http_post_json(YT_PLAYER_URL, YT_ANDROID_UA, body, resp, YT_MAX_RESPONSE, true);
    if (n == 0)
    {
        mem2_free(resp, MEM2_OTHER);
        const char *he = http_last_error();
        snprintf(out->error, sizeof(out->error), "%s", (he && he[0]) ? he : "Could not connect to YouTube.");
        return false;
    }

    const char *resp_end = resp + n;

    /* Extract optional title */
    const char *vd = strstr(resp, "\"videoDetails\":");
    if (vd)
        json_find_string(vd, resp_end, "title", out->title, sizeof(out->title));

    /* Check playability status */
    char pstatus[32] = {0};
    const char *ps = strstr(resp, "\"playabilityStatus\":");
    if (ps)
        json_find_string(ps, resp_end, "status", pstatus, sizeof(pstatus));

    int best_vid_score = 0;
    int best_aud_score = 0;

    const char *fsec = strstr(resp, "\"formats\":[");
    if (fsec)
    {
        const char *open = strchr(fsec, '[');
        const char *close = find_json_array_end(open, resp_end);
        scan_formats_array(open, close, out->videoUrl, &best_vid_score,
                           out->audioUrl, &best_aud_score, true);
    }

    if (best_vid_score < 900) /* No progressive MP4 found -> pick adaptive H.264 + AAC */
    {
        const char *asec = strstr(resp, "\"adaptiveFormats\":[");
        if (asec)
        {
            const char *open = strchr(asec, '[');
            const char *close = find_json_array_end(open, resp_end);
            scan_formats_array(open, close, out->videoUrl, &best_vid_score,
                               out->audioUrl, &best_aud_score, false);
        }
    }

    if (!out->videoUrl[0])
    {
        if (ps && !json_find_string(ps, resp_end, "reason", out->error, sizeof(out->error)))
            snprintf(out->error, sizeof(out->error), "Stream unavailable (%s).", pstatus[0] ? pstatus : "unknown");
        mem2_free(resp, MEM2_OTHER);
        return false;
    }

    /* If progressive MP4 was selected, don't attach a separate audio stream */
    if (best_vid_score >= 900)
        out->audioUrl[0] = 0;

    mem2_free(resp, MEM2_OTHER);
    return true;
}

#define YT_PUBLIC_REMOTE_URL "https://wiitube-proxy-production.up.railway.app"

/* Device Connect always uses the public HTTPS relay so phones on any network
 * (cellular or another Wi-Fi) can pair and control the Wii even when video
 * streaming uses a local LAN proxy. */
static void remote_base_url(char *out, size_t cap)
{
    strncpy(out, YT_PUBLIC_REMOTE_URL, cap - 1);
    out[cap - 1] = 0;
}

static bool is_valid_remote_code(const char *code)
{
    if (!code || strlen(code) != 9) return false;
    for (int i = 0; i < 4; i++)
        if (code[i] < '0' || code[i] > '9') return false;
    if (code[4] != '-') return false;
    if (code[5] < 'a' || code[5] > 'z') return false;
    if (code[6] < 'A' || code[6] > 'Z') return false;
    if (code[7] < 'a' || code[7] > 'z') return false;
    if (code[8] < 'A' || code[8] > 'Z') return false;
    return true;
}

bool YouTubeRemoteCreate(char *code_out, size_t code_cap, char *url_out, size_t url_cap, char *err_out, size_t err_cap)
{
    if (!code_out || code_cap < 10) return false;
    code_out[0] = 0;
    if (url_out && url_cap > 0) url_out[0] = 0;
    if (err_out && err_cap > 0) err_out[0] = 0;

    char base[128], api[256];
    remote_base_url(base, sizeof(base));
    snprintf(api, sizeof(api), "%s/api/remote/create", base);

    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Out of memory.");
        return false;
    }

    u32 status = 0;
    http_set_read_timeout_ms(5000);
    u32 n = http_post_raw(api, "WiiTube/" APPVERSION, "application/json", NULL, "{}", resp, 4096, true, &status);
    http_set_read_timeout_ms(15000);
    bool ok = false;
    if (n > 0 && status == 200)
    {
        const char *end = resp + n;
        json_find_string(resp, end, "code", code_out, code_cap);
        if (url_out && url_cap > 0)
            json_find_string(resp, end, "remoteUrl", url_out, url_cap);
        ok = is_valid_remote_code(code_out);
    }
    if (!ok && err_out && err_cap > 0)
    {
        if (n > 0) json_find_string(resp, resp + n, "error", err_out, err_cap);
        if (!err_out[0])
        {
            const char *he = http_last_error();
            snprintf(err_out, err_cap, "%s", (he && he[0]) ? he : "Could not reach Device Connect server.");
        }
    }
    mem2_free(resp, MEM2_OTHER);
    return ok;
}

int YouTubeRemotePoll(const char *code, char *vid_out, size_t vid_cap, char *title_out, size_t title_cap)
{
    if (!is_valid_remote_code(code)) return -1;
    if (vid_out && vid_cap > 0) vid_out[0] = 0;
    if (title_out && title_cap > 0) title_out[0] = 0;

    char base[128], api[256];
    remote_base_url(base, sizeof(base));
    snprintf(api, sizeof(api), "%s/api/remote/poll?code=%s", base, code);

    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return -1;

    u32 status = 0;
    http_set_read_timeout_ms(4000);
    u32 n = http_get_auth(api, "WiiTube/" APPVERSION, NULL, resp, 4096, &status);
    http_set_read_timeout_ms(15000);
    int res = 0;
    if (n > 0 && status == 200)
    {
        char action[24] = {0};
        const char *end = resp + n;
        json_find_string(resp, end, "action", action, sizeof(action));
        if (strcmp(action, "play") == 0)
        {
            if (vid_out && vid_cap > 0)
                json_find_string(resp, end, "videoId", vid_out, vid_cap);
            if (title_out && title_cap > 0)
                json_find_string(resp, end, "title", title_out, title_cap);
            res = (vid_out && strlen(vid_out) == 11) ? 1 : 0;
        }
        else if (strcmp(action, "stop") == 0)
        {
            res = 2;
        }
        else if (strcmp(action, "pause") == 0)
        {
            res = 3;
        }
        else if (strcmp(action, "seek_back") == 0)
        {
            res = 4;
        }
        else if (strcmp(action, "seek_fwd") == 0)
        {
            res = 5;
        }
        else if (strcmp(action, "expired") == 0 || strcmp(action, "error") == 0)
        {
            res = -1;
        }
    }
    mem2_free(resp, MEM2_OTHER);
    return res;
}

static char g_active_remote_code[16] = {0};

void YouTubeSetActiveRemoteCode(const char *code)
{
    if (!is_valid_remote_code(code))
        g_active_remote_code[0] = 0;
    else
    {
        memcpy(g_active_remote_code, code, 9);
        g_active_remote_code[9] = 0;
    }
}

const char *YouTubeGetActiveRemoteCode()
{
    return g_active_remote_code[0] ? g_active_remote_code : NULL;
}

bool YouTubeRemoteReportState(const char *code, const char *state, const char *title, const char *videoId)
{
    if (!is_valid_remote_code(code) || !state || !state[0])
        return false;

    char base[128], api[256], body[512];
    remote_base_url(base, sizeof(base));
    snprintf(api, sizeof(api), "%s/api/remote/state", base);

    char safe_title[128] = {0};
    if (title)
    {
        size_t j = 0;
        for (size_t i = 0; title[i] && j < sizeof(safe_title) - 1; i++)
        {
            char c = title[i];
            if (c == '"' || c == '\\') safe_title[j++] = ' ';
            else if ((unsigned char)c >= 32) safe_title[j++] = c;
        }
        safe_title[j] = 0;
    }

    snprintf(body, sizeof(body),
             "{\"code\":\"%s\",\"state\":\"%s\",\"title\":\"%s\",\"videoId\":\"%s\"}",
             code, state, safe_title, videoId ? videoId : "");

    char *resp = (char *)mem2_malloc(2048, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    http_set_read_timeout_ms(4000);
    u32 n = http_post_raw(api, "WiiTube/" APPVERSION, "application/json", NULL, body, resp, 2048, true, &status);
    http_set_read_timeout_ms(15000);
    mem2_free(resp, MEM2_OTHER);
    return (n > 0 && status == 200);
}

bool YouTubeCheckUpdate(const char *current_ver, char *latest_out, size_t latest_cap,
                        char *dl_url_out, size_t dl_url_cap, bool *update_avail)
{
    if (latest_out && latest_cap > 0) latest_out[0] = 0;
    if (dl_url_out && dl_url_cap > 0) dl_url_out[0] = 0;
    if (update_avail) *update_avail = false;

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return false;

    u32 status = 0;
    u32 n = http_get_auth("https://api.github.com/repos/aidaninvents/WiiTube/releases/latest",
                          "WiiTube/" APPVERSION, NULL, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return false;
    }

    char tag[48] = {0};
    const char *end = resp + n;
    json_find_string(resp, end, "tag_name", tag, sizeof(tag));

    if (dl_url_out && dl_url_cap > 0)
    {
        /* Find browser_download_url for WiiTube.zip */
        const char *scan = resp;
        while (scan && scan < end)
        {
            const char *bd = strstr(scan, "\"browser_download_url\"");
            if (!bd || bd >= end) break;
            char cand[512] = {0};
            if (json_find_string(bd, end, "browser_download_url", cand, sizeof(cand)))
            {
                if (strstr(cand, "WiiTube.zip") != NULL)
                {
                    snprintf(dl_url_out, dl_url_cap, "%s", cand);
                    break;
                }
            }
            scan = bd + 22;
        }
    }
    mem2_free(resp, MEM2_OTHER);

    if (!tag[0]) return false;
    const char *ver = (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag;
    if (latest_out && latest_cap > 0)
        snprintf(latest_out, latest_cap, "%s", ver);

    if (update_avail && current_ver)
    {
        /* Compare dotted numeric versions (e.g. 1.0.4.6 vs 1.0.5) */
        int a[4] = {0}, b[4] = {0};
        sscanf(current_ver, "%d.%d.%d.%d", &a[0], &a[1], &a[2], &a[3]);
        sscanf(ver, "%d.%d.%d.%d", &b[0], &b[1], &b[2], &b[3]);
        for (int i = 0; i < 4; i++)
        {
            if (b[i] > a[i]) { *update_avail = true; break; }
            if (b[i] < a[i]) { *update_avail = false; break; }
        }
    }
    return true;
}

static bool extract_one_to_file(unzFile uf, const char *dst_path, u32 *out_bytes)
{
    if (out_bytes) *out_bytes = 0;
    if (unzOpenCurrentFile(uf) != UNZ_OK)
        return false;

    FILE *fp = fopen(dst_path, "wb");
    if (!fp)
    {
        unzCloseCurrentFile(uf);
        return false;
    }

    u8 *buf = (u8 *)mem2_malloc(32768, MEM2_OTHER);
    if (!buf)
    {
        fclose(fp);
        unzCloseCurrentFile(uf);
        return false;
    }

    u32 total = 0;
    bool ok = true;
    int got;
    while ((got = unzReadCurrentFile(uf, buf, 32768)) > 0)
    {
        if (fwrite(buf, 1, (size_t)got, fp) != (size_t)got)
        {
            ok = false;
            break;
        }
        total += (u32)got;
    }
    if (got < 0) ok = false;

    mem2_free(buf, MEM2_OTHER);
    fflush(fp);
    fclose(fp);
    unzCloseCurrentFile(uf);

    if (!ok)
        unlink(dst_path);
    else if (out_bytes)
        *out_bytes = total;
    return ok;
}

static void strip_trailing_slashes(char *path)
{
    if (!path) return;
    size_t len = strlen(path);
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\'))
        path[--len] = 0;
}

static bool get_parent_dir(const char *path, char *out, size_t cap)
{
    if (!path || !out || cap == 0) return false;
    snprintf(out, cap, "%s", path);
    strip_trailing_slashes(out);
    char *slash = strrchr(out, '/');
    if (!slash) return false;
    *slash = 0;
    return out[0] != 0;
}

static bool copy_file_checked(const char *src, const char *dst)
{
    struct stat st;
    if (stat(src, &st) != 0 || st.st_size < 0)
        return false;

    FILE *in = fopen(src, "rb");
    if (!in) return false;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return false; }

    u8 *buf = (u8 *)mem2_malloc(32768, MEM2_OTHER);
    if (!buf) { fclose(in); fclose(out); unlink(dst); return false; }

    size_t got, total = 0;
    bool ok = true;
    while ((got = fread(buf, 1, 32768, in)) > 0)
    {
        if (fwrite(buf, 1, got, out) != got) { ok = false; break; }
        total += got;
    }
    if (ferror(in)) ok = false;
    mem2_free(buf, MEM2_OTHER);
    fclose(in);
    if (fflush(out) != 0) ok = false;
    if (fclose(out) != 0) ok = false;

    if (!ok || (off_t)total != st.st_size)
    {
        unlink(dst);
        return false;
    }
    return true;
}

static void remove_dir_flat(const char *dir_path)
{
    DIR *dp = opendir(dir_path);
    if (!dp) return;
    struct dirent *de;
    char child[320];
    while ((de = readdir(dp)) != NULL)
    {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        snprintf(child, sizeof(child), "%s/%s", dir_path, de->d_name);
        unlink(child);
    }
    closedir(dp);
    rmdir(dir_path);
}

void YouTubeCleanupOldUpdate()
{
    const char *roots[5] = {
        appPath[0] ? appPath : NULL,
        "sd1:/apps/wiitube",
        "usb1:/apps/wiitube",
        "sd:/apps/wiitube",
        "usb:/apps/wiitube"
    };
    for (int i = 0; i < 5; i++)
    {
        if (!roots[i] || !roots[i][0]) continue;
        char cur[180], parent[180], old_dir[220], new_dir[220], zip_path[220];
        snprintf(cur, sizeof(cur), "%s", roots[i]);
        strip_trailing_slashes(cur);
        snprintf(zip_path, sizeof(zip_path), "%s/update.zip", cur);
        unlink(zip_path);
        if (get_parent_dir(cur, parent, sizeof(parent)))
        {
            snprintf(old_dir, sizeof(old_dir), "%s/wiitube_old", parent);
            snprintf(new_dir, sizeof(new_dir), "%s/wiitube_new", parent);
            remove_dir_flat(old_dir);
            remove_dir_flat(new_dir);
        }
    }
}

bool YouTubeDownloadUpdate(const char *zip_url, char *err_out, size_t err_cap)
{
    if (err_out && err_cap > 0) err_out[0] = 0;
    if (!zip_url || !zip_url[0])
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Missing download URL.");
        return false;
    }

    const char *dirs[5] = {
        appPath[0] ? appPath : NULL,
        "sd1:/apps/wiitube",
        "usb1:/apps/wiitube",
        "sd:/apps/wiitube",
        "usb:/apps/wiitube"
    };

    char target_dir[160] = {0};
    char zip_path[220] = {0};
    FILE *zfp = NULL;
    for (int i = 0; i < 5; i++)
    {
        if (!dirs[i] || !dirs[i][0]) continue;
        char clean[160];
        snprintf(clean, sizeof(clean), "%s", dirs[i]);
        strip_trailing_slashes(clean);
        snprintf(zip_path, sizeof(zip_path), "%s/update.zip", clean);
        zfp = fopen(zip_path, "wb");
        if (zfp)
        {
            snprintf(target_dir, sizeof(target_dir), "%s", clean);
            break;
        }
    }
    if (!zfp)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No writable SD/USB app folder found.");
        return false;
    }

    char url_copy[1024];
    snprintf(url_copy, sizeof(url_copy), "%s", zip_url);
    u32 dl_bytes = http_request(url_copy, zfp, NULL, 15 * 1024 * 1024, false);
    fflush(zfp);
    fclose(zfp);

    if (dl_bytes < 512 * 1024)
    {
        const char *he = http_last_error();
        unlink(zip_path);
        if (err_out && err_cap > 0)
        {
            if (he && he[0])
                snprintf(err_out, err_cap, "Download failed (%u B): %.72s", (unsigned)dl_bytes, he);
            else
                snprintf(err_out, err_cap, "Update download failed (%u B).", (unsigned)dl_bytes);
        }
        return false;
    }

    /* Stage new build in sibling folder <apps>/wiitube_new */
    char apps_dir[160] = {0};
    if (!get_parent_dir(target_dir, apps_dir, sizeof(apps_dir)))
    {
        unlink(zip_path);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Invalid app directory path.");
        return false;
    }

    char new_dir[200], old_dir[200];
    snprintf(new_dir, sizeof(new_dir), "%s/wiitube_new", apps_dir);
    snprintf(old_dir, sizeof(old_dir), "%s/wiitube_old", apps_dir);
    remove_dir_flat(new_dir);
    wt_safe_mkdir(new_dir);

    ShowAction("Extracting update...");
    unzFile uf = unzOpen(zip_path);
    if (!uf)
    {
        unlink(zip_path);
        remove_dir_flat(new_dir);
        CancelAction();
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Downloaded zip could not be opened.");
        return false;
    }

    char dol_new[240], icon_new[240], meta_new[240], cfgex_new[240];
    snprintf(dol_new, sizeof(dol_new), "%s/boot.dol", new_dir);
    snprintf(icon_new, sizeof(icon_new), "%s/icon.png", new_dir);
    snprintf(meta_new, sizeof(meta_new), "%s/meta.xml", new_dir);
    snprintf(cfgex_new, sizeof(cfgex_new), "%s/oauth.cfg.example", new_dir);

    u32 dol_size = 0;
    bool got_dol = false, got_icon = false, got_meta = false;

    if (unzGoToFirstFile(uf) == UNZ_OK)
    {
        do
        {
            char name[256] = {0};
            unz_file_info info;
            if (unzGetCurrentFileInfo(uf, &info, name, sizeof(name) - 1, NULL, 0, NULL, 0) != UNZ_OK)
                break;

            for (char *p = name; *p; p++)
                if (*p == '\\') *p = '/';

            size_t nlen = strlen(name);
            if (nlen == 0 || name[nlen - 1] == '/')
                continue;

            if (strstr(name, "boot.dol") != NULL)
                got_dol = extract_one_to_file(uf, dol_new, &dol_size);
            else if (strstr(name, "icon.png") != NULL)
                got_icon = extract_one_to_file(uf, icon_new, NULL);
            else if (strstr(name, "meta.xml") != NULL)
                got_meta = extract_one_to_file(uf, meta_new, NULL);
            else if (strstr(name, "oauth.cfg.example") != NULL)
                extract_one_to_file(uf, cfgex_new, NULL);
        } while (unzGoToNextFile(uf) == UNZ_OK);
    }
    unzClose(uf);
    unlink(zip_path);

    if (!got_dol || dol_size < 1024 * 1024)
    {
        remove_dir_flat(new_dir);
        CancelAction();
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Invalid boot.dol in update zip (%u B).", (unsigned)dol_size);
        return false;
    }

    /* Copy user config & settings into wiitube_new before swapping */
    const char *keep_files[] = {
        "oauth.cfg",
        "settings.xml",
        "onlinemedia.xml",
        "restore_points",
        NULL
    };
    for (int i = 0; keep_files[i] != NULL; i++)
    {
        char src[240], dst[240];
        struct stat st;
        snprintf(src, sizeof(src), "%s/%s", target_dir, keep_files[i]);
        snprintf(dst, sizeof(dst), "%s/%s", new_dir, keep_files[i]);
        if (stat(src, &st) == 0)
        {
            if (!copy_file_checked(src, dst) && strcmp(keep_files[i], "oauth.cfg") == 0)
            {
                remove_dir_flat(new_dir);
                CancelAction();
                if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Failed to copy oauth.cfg to new folder.");
                return false;
            }
        }
    }

    /* Try atomic folder swap: target -> wiitube_old, wiitube_new -> target.
     * wiitube_old is deleted automatically on the next launch. */
    remove_dir_flat(old_dir);
    bool installed = false;
    if (rename(target_dir, old_dir) == 0)
    {
        if (rename(new_dir, target_dir) == 0)
        {
            installed = true;
        }
        else
        {
            /* Roll back immediately so the app is never left missing */
            rename(old_dir, target_dir);
        }
    }

    /* Fallback if FAT32/USB refuses renaming the active folder: verified file copy */
    if (!installed)
    {
        char dol_dst[240], icon_dst[240], meta_dst[240];
        snprintf(dol_dst, sizeof(dol_dst), "%s/boot.dol", target_dir);
        snprintf(icon_dst, sizeof(icon_dst), "%s/icon.png", target_dir);
        snprintf(meta_dst, sizeof(meta_dst), "%s/meta.xml", target_dir);

        if (copy_file_checked(dol_new, dol_dst))
        {
            if (got_icon) copy_file_checked(icon_new, icon_dst);
            if (got_meta) copy_file_checked(meta_new, meta_dst);
            installed = true;
        }
        remove_dir_flat(new_dir);
    }

    CancelAction();

    if (!installed)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Could not replace boot.dol on disk.");
        return false;
    }

    /* Final verification on disk before reporting success */
    char final_dol[240];
    struct stat fst;
    snprintf(final_dol, sizeof(final_dol), "%s/boot.dol", target_dir);
    if (stat(final_dol, &fst) != 0 || (u32)fst.st_size != dol_size)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Update verification failed after install.");
        return false;
    }
    return true;
}

int YouTubeGetChannelVideos(YTVideoCard *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return 0;

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;

    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/channels?part=contentDetails&mine=true",
        "WiiTube/1.0.4.2", tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    char uploads[64] = {0};
    const char *rp = strstr(resp, "\"relatedPlaylists\"");
    if (rp)
        json_find_string(rp, resp + n, "uploads", uploads, sizeof(uploads));
    if (!uploads[0])
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    char url[256];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/playlistItems?part=snippet,contentDetails&maxResults=%d&playlistId=%s",
        max_out > 20 ? 20 : max_out, uploads);
    status = 0;
    n = http_get_auth(url, "WiiTube/1.0.4.2", tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    int count = 0;
    const char *scan = resp;
    const char *end = resp + n;
    while (count < max_out && scan < end)
    {
        const char *snip = strstr(scan, "\"snippet\"");
        if (!snip) break;
        const char *next_snip = strstr(snip + 9, "\"snippet\"");
        const char *bend = next_snip ? next_snip : end;
        scan = bend;

        char vid[24] = {0};
        const char *rid = strstr(snip, "\"resourceId\"");
        if (rid && rid < bend)
            json_find_string(rid, bend, "videoId", vid, sizeof(vid));
        if (strlen(vid) != 11) continue;

        memset(&out[count], 0, sizeof(out[count]));
        strcpy(out[count].videoId, vid);
        json_find_string(snip, bend, "title", out[count].title, sizeof(out[count].title));
        if (!out[count].title[0])
            snprintf(out[count].title, sizeof(out[count].title), "Video %s", vid);

        char pub[32] = {0};
        json_find_string(snip, bend, "publishedAt", pub, sizeof(pub));
        if (strlen(pub) >= 10) pub[10] = 0;
        snprintf(out[count].meta, sizeof(out[count].meta), "%s", pub[0] ? pub : "Uploaded");
        snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl),
                 "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);
        count++;
    }

    mem2_free(resp, MEM2_OTHER);
    return count;
}

int YouTubeSearchCards(const char *query, YTVideoCard *out, int max_out)
{
    if (!query || !query[0] || !out || max_out <= 0)
        return 0;

    char body[512];
    snprintf(body, sizeof(body),
        "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\","
        "\"hl\":\"en\",\"gl\":\"US\"}},\"query\":\"%s\"}", query);

    char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
    if (!resp) return 0;

    u32 n = http_post_json(YT_SEARCH_URL, YT_WEB_UA, body, resp, YT_MAX_RESPONSE, true);
    if (n == 0)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    int count = 0;
    const char *scan = resp;
    const char *resp_end = resp + n;

    /* 1. Include up to 3 matching channelRenderer cards when searching usernames/creators */
    const char *cscan = resp;
    int ch_added = 0;
    while (count < max_out && ch_added < 3 && cscan < resp_end)
    {
        const char *cr = strstr(cscan, "\"channelRenderer\":");
        if (!cr) break;
        cscan = cr + 18;
        const char *next_cr = strstr(cscan, "\"channelRenderer\":");
        const char *block_end = next_cr ? next_cr : resp_end;
        if (block_end - cscan > 12288) block_end = cscan + 12288;

        char cid[32] = {0};
        if (!json_find_string(cscan, block_end, "channelId", cid, sizeof(cid)) || strlen(cid) < 10)
            continue;

        bool dup = false;
        for (int i = 0; i < count; i++)
            if (strcmp(out[i].videoId, cid) == 0) { dup = true; break; }
        if (dup) continue;

        memset(&out[count], 0, sizeof(out[count]));
        out[count].isChannel = true;
        snprintf(out[count].videoId, sizeof(out[count].videoId), "%s", cid);

        const char *tsec = strstr(cscan, "\"title\":");
        if (tsec && tsec < block_end)
        {
            if (!json_find_string(tsec, block_end, "simpleText", out[count].title, sizeof(out[count].title)))
                json_find_string(tsec, block_end, "text", out[count].title, sizeof(out[count].title));
        }
        if (!out[count].title[0])
            snprintf(out[count].title, sizeof(out[count].title), "Channel");

        char subs[48] = {0};
        const char *ssec = strstr(cscan, "\"subscriberCountText\":");
        if (ssec && ssec < block_end)
        {
            if (!json_find_string(ssec, block_end, "simpleText", subs, sizeof(subs)))
                json_find_string(ssec, block_end, "text", subs, sizeof(subs));
        }
        if (subs[0])
            snprintf(out[count].meta, sizeof(out[count].meta), "CHANNEL  |  %s", subs);
        else
            snprintf(out[count].meta, sizeof(out[count].meta), "CHANNEL");

        /* Grab channel avatar thumbnail URL (normalize protocol-relative // URLs) */
        const char *thsec = strstr(cscan, "\"thumbnail\":");
        if (thsec && thsec < block_end)
        {
            char raw_url[256] = {0};
            if (json_find_string(thsec, block_end, "url", raw_url, sizeof(raw_url)) && raw_url[0])
            {
                if (strncmp(raw_url, "//", 2) == 0)
                    snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "https:%s", raw_url);
                else
                    snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "%s", raw_url);
            }
        }
        count++;
        ch_added++;
    }

    /* 2. Add matching videoRenderer cards (including LIVE streams) */
    while (count < max_out && scan < resp_end)
    {
        const char *vr = strstr(scan, "\"videoRenderer\":");
        if (!vr) break;
        scan = vr + 16;
        const char *next_vr = strstr(scan, "\"videoRenderer\":");
        const char *block_end = next_vr ? next_vr : resp_end;
        if (block_end - scan > 16384) block_end = scan + 16384;

        char vid[24] = {0};
        if (!json_find_string(scan, block_end, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
            continue;

        bool dup = false;
        for (int i = 0; i < count; i++)
            if (strcmp(out[i].videoId, vid) == 0) { dup = true; break; }
        if (dup) continue;

        memset(&out[count], 0, sizeof(out[count]));
        strcpy(out[count].videoId, vid);

        const char *tsec = strstr(scan, "\"title\":");
        if (tsec && tsec < block_end)
        {
            if (!json_find_string(tsec, block_end, "text", out[count].title, sizeof(out[count].title)))
                json_find_string(tsec, block_end, "simpleText", out[count].title, sizeof(out[count].title));
        }
        if (!out[count].title[0])
            snprintf(out[count].title, sizeof(out[count].title), "Video %s", vid);

        /* Detect LIVE badges */
        bool is_live = false;
        const char *lbadge = strstr(scan, "\"BADGE_STYLE_TYPE_LIVE_NOW\"");
        if (lbadge && lbadge < block_end) is_live = true;
        if (!is_live)
        {
            const char *lstyle = strstr(scan, "\"style\":\"LIVE\"");
            if (lstyle && lstyle < block_end) is_live = true;
        }
        out[count].isLive = is_live;

        char views[48] = {0};
        const char *vsec = strstr(scan, "\"viewCountText\":");
        if (vsec && vsec < block_end)
        {
            if (!json_find_string(vsec, block_end, "simpleText", views, sizeof(views)))
                json_find_string(vsec, block_end, "text", views, sizeof(views));
        }
        char dur[24] = {0};
        const char *dsec = strstr(scan, "\"lengthText\":");
        if (dsec && dsec < block_end)
            json_find_string(dsec, block_end, "simpleText", dur, sizeof(dur));
        if (dur[0])
        {
            int parts[3] = {0, 0, 0}, np = 0;
            const char *dp = dur;
            while (*dp && np < 3)
            {
                if (isdigit((unsigned char)*dp))
                {
                    parts[np++] = atoi(dp);
                    while (isdigit((unsigned char)*dp)) dp++;
                }
                else dp++;
            }
            if (np == 3) out[count].durationSec = parts[0]*3600 + parts[1]*60 + parts[2];
            else if (np == 2) out[count].durationSec = parts[0]*60 + parts[1];
            else if (np == 1) out[count].durationSec = parts[0];
        }

        if (is_live)
            snprintf(out[count].meta, sizeof(out[count].meta), "LIVE NOW%s%s", views[0] ? "  |  " : "", views);
        else if (views[0] && dur[0])
            snprintf(out[count].meta, sizeof(out[count].meta), "%s  (%s)", views, dur);
        else if (views[0])
            snprintf(out[count].meta, sizeof(out[count].meta), "%s", views);
        else if (dur[0])
            snprintf(out[count].meta, sizeof(out[count].meta), "%s", dur);
        else
            snprintf(out[count].meta, sizeof(out[count].meta), "YouTube");

        snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl),
                 "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);
        count++;
    }

    mem2_free(resp, MEM2_OTHER);
    return count;
}

static int parse_duration_text(const char *dur)
{
    if (!dur || !dur[0]) return 0;
    int parts[3] = {0, 0, 0}, np = 0;
    const char *dp = dur;
    while (*dp && np < 3)
    {
        if (isdigit((unsigned char)*dp))
        {
            parts[np++] = atoi(dp);
            while (isdigit((unsigned char)*dp)) dp++;
        }
        else dp++;
    }
    if (np == 3) return parts[0]*3600 + parts[1]*60 + parts[2];
    if (np == 2) return parts[0]*60 + parts[1];
    if (np == 1) return parts[0];
    return 0;
}

static bool str_contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle || !needle[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++)
    {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen) return true;
    }
    return false;
}

static bool id_in_seen(const char *vid, const char (*seen_ids)[32], int seen_count,
                       const YTVideoCard *out, int out_count)
{
    for (int i = 0; i < out_count; i++)
        if (strcmp(out[i].videoId, vid) == 0) return true;
    if (seen_ids)
        for (int i = 0; i < seen_count; i++)
            if (strcmp(seen_ids[i], vid) == 0) return true;
    return false;
}

static bool is_bad_short_title(const char *title)
{
    if (!title) return true;
    return str_contains_ci(title, "compilation") ||
           str_contains_ci(title, "how to make") ||
           str_contains_ci(title, "how to get") ||
           str_contains_ci(title, "about youtube shorts") ||
           str_contains_ci(title, "what are shorts") ||
           str_contains_ci(title, "tutorial");
}

static int parse_shorts_lockup_cards(const char *resp, const char *resp_end,
                                     const char (*seen_ids)[32], int seen_count,
                                     YTVideoCard *out, int out_start, int max_out,
                                     bool skip_bad_titles)
{
    int kept = out_start;
    const char *scan = resp;
    while (kept < max_out && scan < resp_end)
    {
        const char *sl = strstr(scan, "\"shortsLockupViewModel\":");
        if (!sl) break;
        scan = sl + 24;
        const char *next_sl = strstr(scan, "\"shortsLockupViewModel\":");
        const char *bend = next_sl ? next_sl : resp_end;
        if (bend - scan > 8192) bend = scan + 8192;

        /* Extract 11-char video ID from "entityId":"shorts-shelf-item-XXXXXXXXXXX" */
        char vid[24] = {0};
        const char *ent = strstr(scan, "shorts-shelf-item-");
        if (ent && ent < bend)
        {
            ent += 18;
            if (ent + 11 <= bend)
            {
                memcpy(vid, ent, 11);
                vid[11] = 0;
            }
        }
        if (strlen(vid) != 11)
        {
            if (!json_find_string(scan, bend, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
                continue;
        }
        if (id_in_seen(vid, seen_ids, seen_count, out, kept))
            continue;

        char acc[220] = {0};
        json_find_string(scan, bend, "accessibilityText", acc, sizeof(acc));
        /* Strip trailing " - play Short" */
        char *ps = strstr(acc, " - play Short");
        if (ps) *ps = 0;

        char views[64] = {0};
        /* Strip trailing ", <time> ago" if present, then pull ", <views>" */
        char *comma = strrchr(acc, ',');
        if (comma && str_contains_ci(comma + 1, "ago"))
        {
            *comma = 0;
            comma = strrchr(acc, ',');
        }
        if (comma && str_contains_ci(comma + 1, "view"))
        {
            const char *vp = comma + 1;
            while (*vp == ' ') vp++;
            snprintf(views, sizeof(views), "%s", vp);
            *comma = 0;
        }
        if (!acc[0]) snprintf(acc, sizeof(acc), "YouTube Short");
        if (skip_bad_titles && is_bad_short_title(acc)) continue;

        memset(&out[kept], 0, sizeof(out[kept]));
        strcpy(out[kept].videoId, vid);
        snprintf(out[kept].title, sizeof(out[kept].title), "%s", acc);
        snprintf(out[kept].meta, sizeof(out[kept].meta), "SHORT%s%s", views[0] ? "  |  " : "", views);
        snprintf(out[kept].thumbUrl, sizeof(out[kept].thumbUrl),
                 "https://i.ytimg.com/vi/%s/hqdefault.jpg", vid);
        out[kept].durationSec = 30;
        kept++;
    }
    return kept - out_start;
}

int YouTubeSearchShortsMore(YTVideoCard *out, int max_out, int seed_index,
                            const char (*seen_ids)[32], int seen_count)
{
    static const char *kSeeds[] = {
        "funny cat #shorts", "gaming clip #shorts", "magic trick #shorts",
        "amazing moment #shorts", "cooking #shorts", "satisfying #shorts",
        "basketball #shorts", "science experiment #shorts", "dog #shorts",
        "soccer #shorts", "aviation #shorts", "music cover #shorts",
        "diy craft #shorts", "fail #shorts", "street food #shorts",
        "car #shorts", "minecraft #shorts", "nature #shorts"
    };
    const int kNumSeeds = (int)(sizeof(kSeeds) / sizeof(kSeeds[0]));
    if (!out || max_out <= 0) return 0;

    char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
    if (!resp) return 0;

    int kept = 0;
    /* Try up to 3 consecutive seeds to fill a real <=60s batch */
    for (int attempt = 0; attempt < 3 && kept < max_out; attempt++)
    {
        const char *q = kSeeds[(seed_index + attempt) % kNumSeeds];
        char body[512];
        /* params=EgIYAQ== filters YouTube search to short videos (<4 min) */
        snprintf(body, sizeof(body),
            "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\","
            "\"hl\":\"en\",\"gl\":\"US\"}},\"query\":\"%s\",\"params\":\"EgIYAQ==\"}", q);

        u32 n = http_post_json(YT_SEARCH_URL, YT_WEB_UA, body, resp, YT_MAX_RESPONSE, true);
        if (n == 0) continue;
        const char *resp_end = resp + n;

        /* 0. Parse YouTube 2026 shortsLockupViewModel cards (real vertical Shorts) */
        kept += parse_shorts_lockup_cards(resp, resp_end, seen_ids, seen_count, out, kept, max_out, true);
        /* 1. Parse native reelItemRenderer cards (real vertical YouTube Shorts) */
        const char *rscan = resp;
        while (kept < max_out && rscan < resp_end)
        {
            const char *rr = strstr(rscan, "\"reelItemRenderer\":");
            if (!rr) break;
            rscan = rr + 19;
            const char *next_rr = strstr(rscan, "\"reelItemRenderer\":");
            const char *bend = next_rr ? next_rr : resp_end;
            if (bend - rscan > 8192) bend = rscan + 8192;

            char vid[24] = {0};
            if (!json_find_string(rscan, bend, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
                continue;
            if (id_in_seen(vid, seen_ids, seen_count, out, kept))
                continue;

            char title[128] = {0};
            const char *hs = strstr(rscan, "\"headline\":");
            if (hs && hs < bend)
            {
                if (!json_find_string(hs, bend, "simpleText", title, sizeof(title)))
                    json_find_string(hs, bend, "text", title, sizeof(title));
            }
            if (!title[0]) snprintf(title, sizeof(title), "YouTube Short");
            if (is_bad_short_title(title)) continue;

            char views[48] = {0};
            const char *vs = strstr(rscan, "\"viewCountText\":");
            if (vs && vs < bend)
            {
                if (!json_find_string(vs, bend, "simpleText", views, sizeof(views)))
                    json_find_string(vs, bend, "text", views, sizeof(views));
            }

            memset(&out[kept], 0, sizeof(out[kept]));
            strcpy(out[kept].videoId, vid);
            snprintf(out[kept].title, sizeof(out[kept].title), "%s", title);
            snprintf(out[kept].meta, sizeof(out[kept].meta), "SHORT%s%s", views[0] ? "  |  " : "", views);
            snprintf(out[kept].thumbUrl, sizeof(out[kept].thumbUrl),
                     "https://i.ytimg.com/vi/%s/hqdefault.jpg", vid);
            out[kept].durationSec = 30;
            kept++;
        }

        /* 2. Parse videoRenderer cards strictly filtered to <= 60s */
        const char *scan = resp;
        while (kept < max_out && scan < resp_end)
        {
            const char *vr = strstr(scan, "\"videoRenderer\":");
            if (!vr) break;
            scan = vr + 16;
            const char *next_vr = strstr(scan, "\"videoRenderer\":");
            const char *bend = next_vr ? next_vr : resp_end;
            if (bend - scan > 16384) bend = scan + 16384;

            char vid[24] = {0};
            if (!json_find_string(scan, bend, "videoId", vid, sizeof(vid)) || strlen(vid) != 11)
                continue;
            if (id_in_seen(vid, seen_ids, seen_count, out, kept))
                continue;
            if (strstr(scan, "\"BADGE_STYLE_TYPE_LIVE_NOW\"") && strstr(scan, "\"BADGE_STYLE_TYPE_LIVE_NOW\"") < bend)
                continue;

            char dur[24] = {0};
            const char *dsec = strstr(scan, "\"lengthText\":");
            if (dsec && dsec < bend)
                json_find_string(dsec, bend, "simpleText", dur, sizeof(dur));
            int dval = parse_duration_text(dur);
            if (dval <= 0 || dval > 60)
                continue;

            char title[128] = {0};
            const char *tsec = strstr(scan, "\"title\":");
            if (tsec && tsec < bend)
            {
                if (!json_find_string(tsec, bend, "text", title, sizeof(title)))
                    json_find_string(tsec, bend, "simpleText", title, sizeof(title));
            }
            if (!title[0] || is_bad_short_title(title)) continue;

            char views[48] = {0};
            const char *vsec = strstr(scan, "\"viewCountText\":");
            if (vsec && vsec < bend)
            {
                if (!json_find_string(vsec, bend, "simpleText", views, sizeof(views)))
                    json_find_string(vsec, bend, "text", views, sizeof(views));
            }

            memset(&out[kept], 0, sizeof(out[kept]));
            strcpy(out[kept].videoId, vid);
            snprintf(out[kept].title, sizeof(out[kept].title), "%s", title);
            if (views[0])
                snprintf(out[kept].meta, sizeof(out[kept].meta), "SHORT  |  %s  (%s)", views, dur);
            else
                snprintf(out[kept].meta, sizeof(out[kept].meta), "SHORT  (%s)", dur);
            snprintf(out[kept].thumbUrl, sizeof(out[kept].thumbUrl),
                     "https://i.ytimg.com/vi/%s/hqdefault.jpg", vid);
            out[kept].durationSec = dval;
            kept++;
        }
    }

    mem2_free(resp, MEM2_OTHER);
    return kept;
}

int YouTubeSearchShorts(YTVideoCard *out, int max_out)
{
    return YouTubeSearchShortsMore(out, max_out, 0, NULL, 0);
}

static void normalize_thumb_url(const char *raw, char *out, size_t cap)
{
    if (!raw || !raw[0] || !out || cap == 0) return;
    if (strncmp(raw, "//", 2) == 0)
        snprintf(out, cap, "https:%s", raw);
    else
        snprintf(out, cap, "%s", raw);
}

bool YouTubeFetchPublicChannelInfo(const char *channel_id, const char *fallback_title, YTChannelInfo *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (channel_id) snprintf(out->channelId, sizeof(out->channelId), "%s", channel_id);
    if (fallback_title) snprintf(out->title, sizeof(out->title), "%s", fallback_title);

    if (!channel_id || strncmp(channel_id, "UC", 2) != 0 || strlen(channel_id) < 20)
        return out->title[0] != 0;

    char body[384];
    snprintf(body, sizeof(body),
        "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\","
        "\"hl\":\"en\",\"gl\":\"US\"}},\"browseId\":\"%s\"}", channel_id);

    char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
    if (!resp) return out->title[0] != 0;

    u32 n = http_post_json(YT_BROWSE_URL, YT_WEB_UA, body, resp, YT_MAX_RESPONSE, true);
    if (n == 0)
    {
        mem2_free(resp, MEM2_OTHER);
        return out->title[0] != 0;
    }

    const char *end = resp + n;
    const char *meta = strstr(resp, "\"channelMetadataRenderer\":");
    if (meta)
    {
        const char *mend = meta + 16384;
        if (mend > end) mend = end;
        char t[128] = {0};
        if (json_find_string(meta, mend, "title", t, sizeof(t)) && t[0])
            snprintf(out->title, sizeof(out->title), "%s", t);
        json_find_string_multiline(meta, mend, "description", out->description, sizeof(out->description));
        json_find_string(meta, mend, "vanityChannelUrl", out->customUrl, sizeof(out->customUrl));
        /* Shorten http://www.youtube.com/@Handle -> @Handle */
        const char *at = strchr(out->customUrl, '@');
        if (at)
        {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%s", at);
            snprintf(out->customUrl, sizeof(out->customUrl), "%s", tmp);
        }
        const char *av = strstr(meta, "\"avatar\":");
        if (av && av < mend)
        {
            char raw_av[256] = {0};
            if (json_find_string(av, mend, "url", raw_av, sizeof(raw_av)))
            {
                char *sz = strstr(raw_av, "=s");
                if (sz)
                {
                    char *dash = strchr(sz + 2, '-');
                    if (dash && (dash - (sz + 2)) >= 3)
                    {
                        char tmp_av[256];
                        size_t pre = (size_t)(sz - raw_av);
                        if (pre + 6 + strlen(dash) < sizeof(tmp_av))
                        {
                            memcpy(tmp_av, raw_av, pre);
                            strcpy(tmp_av + pre, "=s176");
                            strcat(tmp_av, dash);
                            strcpy(raw_av, tmp_av);
                        }
                    }
                }
                normalize_thumb_url(raw_av, out->avatarUrl, sizeof(out->avatarUrl));
            }
        }
    }

    /* Grab subscriber & video counts from header (supports both classic and pageHeaderRenderer) */
    const char *hdr = strstr(resp, "\"c4TabbedHeaderRenderer\":");
    if (!hdr) hdr = strstr(resp, "\"pageHeaderViewModel\":");
    if (hdr)
    {
        const char *hend = hdr + 24576;
        if (hend > end) hend = end;
        const char *ss = strstr(hdr, "\"subscriberCountText\":");
        if (ss && ss < hend)
        {
            if (!json_find_string(ss, hend, "simpleText", out->subscriberCount, sizeof(out->subscriberCount)))
                json_find_string(ss, hend, "text", out->subscriberCount, sizeof(out->subscriberCount));
        }
        const char *vc = strstr(hdr, "\"videosCountText\":");
        if (vc && vc < hend)
        {
            if (!json_find_string(vc, hend, "simpleText", out->videoCount, sizeof(out->videoCount)))
                json_find_string(vc, hend, "text", out->videoCount, sizeof(out->videoCount));
        }
        if (!out->subscriberCount[0])
        {
            const char *sub_m = strstr(hdr, "\"content\":\"");
            while (sub_m && sub_m < hend)
            {
                char val[64] = {0};
                if (json_find_string(sub_m, hend, "content", val, sizeof(val)))
                {
                    if (!out->customUrl[0] && val[0] == '@')
                        snprintf(out->customUrl, sizeof(out->customUrl), "%s", val);
                    else if (!out->subscriberCount[0] && str_contains_ci(val, "subscriber"))
                        snprintf(out->subscriberCount, sizeof(out->subscriberCount), "%s", val);
                    else if (!out->videoCount[0] && str_contains_ci(val, "video"))
                        snprintf(out->videoCount, sizeof(out->videoCount), "%s", val);
                }
                sub_m = strstr(sub_m + 11, "\"content\":\"");
            }
        }
    }

    mem2_free(resp, MEM2_OTHER);
    out->loaded = (out->title[0] != 0);
    return out->loaded;
}

static int parse_channel_cards_from_browse(const char *resp, u32 n, int tab, YTVideoCard *out, int max_out)
{
    int count = 0;
    const char *end = resp + n;

    /* Verify YouTube returned the requested tab instead of silently falling back to Home */
    if (tab >= 1 && tab <= 5)
    {
        static const char *kExpectSel[] = {
            "",
            "\"title\":\"Videos\",\"selected\":true",
            "\"title\":\"Shorts\",\"selected\":true",
            "\"title\":\"Live\",\"selected\":true",
            "\"title\":\"Playlists\",\"selected\":true",
            "\"title\":\"Posts\",\"selected\":true"
        };
        if (strstr(resp, kExpectSel[tab]) == NULL &&
            strstr(resp, "\"title\":\"Home\",\"selected\":true") != NULL)
            return 0;
    }

    if (tab == 2) /* Shorts tab: YouTube 2026 returns shortsLockupViewModel */
    {
        count += parse_shorts_lockup_cards(resp, end, NULL, 0, out, count, max_out, false);
        if (count > 0) return count;
    }

    if (tab == 5) /* Posts tab: backstagePostRenderer */
    {
        const char *scan = resp;
        while (count < max_out && scan < end)
        {
            const char *bp = strstr(scan, "\"backstagePostRenderer\":");
            if (!bp) break;
            scan = bp + 24;
            const char *next_bp = strstr(scan, "\"backstagePostRenderer\":");
            const char *bend = next_bp ? next_bp : end;
            if (bend - scan > 16384) bend = scan + 16384;

            char text[128] = {0};
            const char *ct = strstr(scan, "\"contentText\":");
            if (ct && ct < bend)
                json_find_string(ct, bend, "text", text, sizeof(text));
            /* Skip invisible zero-width spacer posts if empty */
            bool has_vis = false;
            for (const char *q = text; *q; q++)
                if ((unsigned char)*q > 0x20 && (unsigned char)*q != 0xE2) { has_vis = true; break; }
            if (!has_vis)
                snprintf(text, sizeof(text), "Community Post");

            char pub[48] = {0};
            const char *pt = strstr(scan, "\"publishedTimeText\":");
            if (pt && pt < bend)
                json_find_string(pt, bend, "text", pub, sizeof(pub));

            char th[256] = {0};
            const char *ps = scan;
            while (ps < bend && !th[0])
            {
                const char *u = strstr(ps, "\"url\":\"https://");
                if (!u || u >= bend) break;
                u += 7;
                if (strncmp(u, "https://yt3.ggpht.com/", 22) == 0 ||
                    strncmp(u, "https://yt3.googleusercontent.com/", 32) == 0 ||
                    strncmp(u, "https://i.ytimg.com/", 20) == 0)
                {
                    const char *ue = strchr(u, '"');
                    if (ue && ue < bend && (size_t)(ue - u) < sizeof(th) - 1)
                    {
                        size_t ulen = (size_t)(ue - u);
                        memcpy(th, u, ulen);
                        th[ulen] = 0;
                        /* Skip tiny author avatar URLs if a bigger post image/poll exists later */
                        if (strstr(th, "=s48-") || strstr(th, "=s88-") || strstr(th, "=s68-"))
                            th[0] = 0;
                    }
                }
                ps = u + 8;
            }

            memset(&out[count], 0, sizeof(out[count]));
            strcpy(out[count].videoId, "post");
            snprintf(out[count].title, sizeof(out[count].title), "%s", text);
            snprintf(out[count].meta, sizeof(out[count].meta), "POST%s%s", pub[0] ? "  |  " : "", pub);
            snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "%s", th);
            /* Likes (voteCount) */
            const char *vc = strstr(scan, "\"voteCount\":");
            if (vc && vc < bend)
            {
                if (!json_find_string(vc, bend, "simpleText", out[count].postLikes, sizeof(out[count].postLikes)))
                    json_find_string(vc, bend, "text", out[count].postLikes, sizeof(out[count].postLikes));
            }
            /* Multi-image URLs (up to 4) */
            const char *ms = scan;
            int nimg = 0;
            while (ms < bend && nimg < 4)
            {
                const char *u = strstr(ms, "\"url\":\"https://");
                if (!u || u >= bend) break;
                u += 7;
                const char *ue = strchr(u, '"');
                if (!ue || ue >= bend) break;
                size_t ulen = (size_t)(ue - u);
                if (ulen > 20 && ulen < sizeof(out[count].postImages[0]) &&
                    (strncmp(u, "https://yt3.ggpht.com/", 22) == 0 ||
                     strncmp(u, "https://yt3.googleusercontent.com/", 32) == 0))
                {
                    char tmpUrl[200];
                    memcpy(tmpUrl, u, ulen);
                    tmpUrl[ulen] = '\0';
                    bool isAvatar = (strstr(tmpUrl, "=s48-") || strstr(tmpUrl, "=s68-") || strstr(tmpUrl, "=s88-"));
                    if (!isAvatar)
                    {
                        bool dup = false;
                        for (int d = 0; d < nimg; d++)
                            if (strcmp(out[count].postImages[d], tmpUrl) == 0) dup = true;
                        if (!dup)
                        {
                            strcpy(out[count].postImages[nimg], tmpUrl);
                            nimg++;
                        }
                    }
                }
                ms = ue + 1;
            }
            if (nimg == 0 && th[0] && strlen(th) < sizeof(out[count].postImages[0]))
            {
                strcpy(out[count].postImages[0], th);
                nimg = 1;
            }
            out[count].postImageCount = nimg;
            /* Poll choices + vote percentages (pollRenderer) */
            const char *pr = strstr(scan, "\"pollRenderer\":");
            if (pr && pr < bend)
            {
                const char *chp = pr;
                int npoll = 0;
                while (chp < bend && npoll < 4)
                {
                    const char *tk = strstr(chp, "\"text\":{\"runs\":[{\"text\":\"");
                    if (!tk || tk >= bend) break;
                    const char *ts = tk + 25;
                    const char *te = strchr(ts, '"');
                    if (!te || te >= bend) break;
                    size_t tlen = (size_t)(te - ts);
                    if (tlen >= sizeof(out[count].pollChoices[0])) tlen = sizeof(out[count].pollChoices[0]) - 1;
                    memcpy(out[count].pollChoices[npoll], ts, tlen);
                    out[count].pollChoices[npoll][tlen] = '\0';

                    /* Bound percentage search to just before the next choice */
                    const char *nextTk = strstr(te + 1, "\"text\":{\"runs\":[{\"text\":\"");
                    const char *pend = (nextTk && nextTk < bend) ? nextTk : bend;
                    char pct[16] = {0};
                    const char *vp = strstr(te + 1, "\"votePercentageIfNotSelected\"");
                    if (!vp || vp >= pend) vp = strstr(te + 1, "\"votePercentageIfSelected\"");
                    if (vp && vp < pend)
                    {
                        if (!json_find_string(vp, pend, "simpleText", pct, sizeof(pct)))
                            json_find_string(vp, pend, "text", pct, sizeof(pct));
                    }
                    if (pct[0])
                    {
                        snprintf(out[count].pollPercents[npoll], sizeof(out[count].pollPercents[0]), "%s", pct);
                        out[count].pollPctInt[npoll] = atoi(pct);
                        if (out[count].pollPctInt[npoll] < 0) out[count].pollPctInt[npoll] = 0;
                        if (out[count].pollPctInt[npoll] > 100) out[count].pollPctInt[npoll] = 100;
                    }
                    npoll++;
                    chp = te + 1;
                }
                out[count].pollCount = npoll;
            }
            count++;
        }
        return count;
    }

    /* YouTube 2026 lockupViewModel (Home / Videos / Live / Playlists) */
    {
        const char *scan = resp;
        while (count < max_out && scan < end)
        {
            const char *lv = strstr(scan, "\"lockupViewModel\":");
            if (!lv) break;
            scan = lv + 18;
            const char *next_lv = strstr(scan, "\"lockupViewModel\":");
            const char *bend = next_lv ? next_lv : end;
            if (bend - scan > 20480) bend = scan + 20480;

            char cid[48] = {0};
            json_find_string(scan, bend, "contentId", cid, sizeof(cid));
            char ctype[48] = {0};
            json_find_string(scan, bend, "contentType", ctype, sizeof(ctype));
            bool is_pl = (tab == 4 || strstr(ctype, "PLAYLIST") != NULL || strncmp(cid, "PL", 2) == 0);
            if (!is_pl && strlen(cid) != 11) continue;
            if (is_pl && !cid[0]) continue;
            if (tab != 4 && is_pl) continue;

            bool dup = false;
            for (int i = 0; i < count; i++)
                if (strcmp(out[i].videoId, cid) == 0) { dup = true; break; }
            if (dup) continue;

            char title[128] = {0};
            const char *md = strstr(scan, "\"lockupMetadataViewModel\":");
            if (md && md < bend)
            {
                const char *ts = strstr(md, "\"title\":");
                if (ts && ts < bend)
                    json_find_string(ts, bend, "content", title, sizeof(title));
            }
            if (!title[0]) snprintf(title, sizeof(title), is_pl ? "Playlist" : "Video %s", cid);

            char views[48] = {0};
            const char *mp = strstr(scan, "\"metadataParts\":");
            if (mp && mp < bend)
                json_find_string(mp, bend, "content", views, sizeof(views));

            char dur[24] = {0};
            const char *tb = strstr(scan, "\"thumbnailBadgeViewModel\":");
            if (tb && tb < bend)
                json_find_string(tb, bend, "text", dur, sizeof(dur));
            bool is_live = (tab == 3 || str_contains_ci(dur, "LIVE"));

            char th[256] = {0};
            if (is_pl)
            {
                const char *src = strstr(scan, "\"sources\":");
                if (src && src < bend)
                {
                    char raw[256] = {0};
                    if (json_find_string(src, bend, "url", raw, sizeof(raw)))
                        normalize_thumb_url(raw, th, sizeof(th));
                }
            }
            else
            {
                snprintf(th, sizeof(th), "https://i.ytimg.com/vi/%s/mqdefault.jpg", cid);
            }

            memset(&out[count], 0, sizeof(out[count]));
            snprintf(out[count].videoId, sizeof(out[count].videoId), "%s", cid);
            snprintf(out[count].title, sizeof(out[count].title), "%s", title);
            out[count].isLive = is_live;
            out[count].durationSec = parse_duration_text(dur);
            if (is_pl)
                snprintf(out[count].meta, sizeof(out[count].meta), "PLAYLIST%s%s", dur[0] ? "  |  " : "", dur);
            else if (is_live && !dur[0])
                snprintf(out[count].meta, sizeof(out[count].meta), "LIVE%s%s", views[0] ? "  |  " : "", views);
            else if (views[0] && dur[0])
                snprintf(out[count].meta, sizeof(out[count].meta), "%s  (%s)", views, dur);
            else if (views[0])
                snprintf(out[count].meta, sizeof(out[count].meta), "%s", views);
            else if (dur[0])
                snprintf(out[count].meta, sizeof(out[count].meta), "%s", dur);
            else
                snprintf(out[count].meta, sizeof(out[count].meta), "YouTube");
            snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "%s", th);
            count++;
        }
        if (count > 0) return count;
    }

    /* Fallback: legacy gridPlaylistRenderer / videoRenderer / gridVideoRenderer */
    if (tab == 4)
    {
        const char *scan = resp;
        while (count < max_out && scan < end)
        {
            const char *pr = strstr(scan, "\"gridPlaylistRenderer\":");
            if (!pr) pr = strstr(scan, "\"playlistRenderer\":");
            if (!pr) break;
            scan = pr + 20;
            const char *bend = scan + 12288;
            if (bend > end) bend = end;
            char pid[48] = {0};
            if (!json_find_string(scan, bend, "playlistId", pid, sizeof(pid)) || !pid[0]) continue;
            char title[128] = {0};
            const char *ts = strstr(scan, "\"title\":");
            if (ts && ts < bend)
                if (!json_find_string(ts, bend, "simpleText", title, sizeof(title)))
                    json_find_string(ts, bend, "text", title, sizeof(title));
            if (!title[0]) snprintf(title, sizeof(title), "Playlist");
            char th[256] = {0};
            const char *ths = strstr(scan, "\"thumbnail\":");
            if (ths && ths < bend)
            {
                char raw[256] = {0};
                if (json_find_string(ths, bend, "url", raw, sizeof(raw)))
                    normalize_thumb_url(raw, th, sizeof(th));
            }
            memset(&out[count], 0, sizeof(out[count]));
            snprintf(out[count].videoId, sizeof(out[count].videoId), "%s", pid);
            snprintf(out[count].title, sizeof(out[count].title), "%s", title);
            snprintf(out[count].meta, sizeof(out[count].meta), "PLAYLIST");
            snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "%s", th);
            count++;
        }
        return count;
    }

    const char *scan = resp;
    while (count < max_out && scan < end)
    {
        const char *vr = strstr(scan, "\"gridVideoRenderer\":");
        const char *vr2 = strstr(scan, "\"videoRenderer\":");
        if (vr2 && (!vr || vr2 < vr)) vr = vr2;
        if (!vr) break;
        scan = vr + 16;
        const char *bend = scan + 12288;
        if (bend > end) bend = end;
        char vid[24] = {0};
        if (!json_find_string(scan, bend, "videoId", vid, sizeof(vid)) || strlen(vid) != 11) continue;
        bool dup = false;
        for (int i = 0; i < count; i++)
            if (strcmp(out[i].videoId, vid) == 0) { dup = true; break; }
        if (dup) continue;
        bool is_live = (strstr(scan, "\"BADGE_STYLE_TYPE_LIVE_NOW\"") && strstr(scan, "\"BADGE_STYLE_TYPE_LIVE_NOW\"") < bend);
        char dur[24] = {0};
        const char *ds = strstr(scan, "\"lengthText\":");
        if (ds && ds < bend) json_find_string(ds, bend, "simpleText", dur, sizeof(dur));
        int dval = parse_duration_text(dur);
        char title[128] = {0};
        const char *ts = strstr(scan, "\"title\":");
        if (ts && ts < bend)
            if (!json_find_string(ts, bend, "simpleText", title, sizeof(title)))
                json_find_string(ts, bend, "text", title, sizeof(title));
        if (!title[0]) snprintf(title, sizeof(title), "Video %s", vid);
        if (tab == 1 && is_live) continue;
        if (tab == 2 && (is_live || dval <= 0 || dval > 60)) continue;
        if (tab == 3 && !is_live && !str_contains_ci(title, "live")) continue;
        char views[48] = {0};
        const char *vs = strstr(scan, "\"viewCountText\":");
        if (!vs || vs >= bend) vs = strstr(scan, "\"shortViewCountText\":");
        if (vs && vs < bend)
            if (!json_find_string(vs, bend, "simpleText", views, sizeof(views)))
                json_find_string(vs, bend, "text", views, sizeof(views));
        memset(&out[count], 0, sizeof(out[count]));
        strcpy(out[count].videoId, vid);
        snprintf(out[count].title, sizeof(out[count].title), "%s", title);
        out[count].isLive = is_live;
        out[count].durationSec = dval;
        snprintf(out[count].meta, sizeof(out[count].meta), "%s%s%s", views, (views[0] && dur[0]) ? "  (" : "", dur);
        if (views[0] && dur[0]) strcat(out[count].meta, ")");
        snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);
        count++;
    }
    return count;
}

int YouTubeGetChannelTabCards(const YTChannelInfo *ch, const char *channel_id,
                              int tab, YTVideoCard *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    const char *cid = (channel_id && channel_id[0]) ? channel_id : (ch ? ch->channelId : "");

    /* Signed-in own channel Videos tab: include private & unlisted uploads via Data API v3 */
    if (tab == 1 && YouTubeOAuthIsSignedIn() && g_oauth_channel.loaded && cid &&
        strcmp(cid, g_oauth_channel.channelId) == 0)
    {
        int mine = YouTubeOAuthGetAllMyVideos(out, max_out);
        if (mine > 0) return mine;
    }

    /* Use InnerTube channel browse strictly scoped to this channel's UC... ID (never mix other creators!) */
    if (cid && strncmp(cid, "UC", 2) == 0 && strlen(cid) >= 20)
    {
        static const char *kTabParams[] = {
            "EghmZWF0dXJlZPIGBAoCMgA=",
            "EgZ2aWRlb3PyBgQKAjoA",
            "EgZzaG9ydHPyBgUKA5oBAA==",
            "EgdzdHJlYW1z8gYECgJ6AA==",
            "EglwbGF5bGlzdHPyBgoKCEIGCgIQaCIA",
            "EgVwb3N0c_IGBAoCSgA="
        };
        if (tab < 0 || tab > 5) tab = 0;
        char body[512];
        snprintf(body, sizeof(body),
            "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\","
            "\"hl\":\"en\",\"gl\":\"US\"}},\"browseId\":\"%s\",\"params\":\"%s\"}",
            cid, kTabParams[tab]);

        char *resp = (char *)mem2_malloc(YT_MAX_RESPONSE, MEM2_OTHER);
        if (resp)
        {
            u32 n = http_post_json(YT_BROWSE_URL, YT_WEB_UA, body, resp, YT_MAX_RESPONSE, true);
            if (n > 0)
            {
                int offset = 0;
                if (tab == 4 && YouTubeOAuthIsSignedIn() && g_oauth_channel.loaded &&
                    strcmp(cid, g_oauth_channel.channelId) == 0 && max_out > 1)
                {
                    memset(&out[0], 0, sizeof(out[0]));
                    snprintf(out[0].videoId, sizeof(out[0].videoId), "%s",
                             g_watch_later_pl_id[0] ? g_watch_later_pl_id : "wl_private");
                    snprintf(out[0].title, sizeof(out[0].title), "Save for Watch Later");
                    snprintf(out[0].meta, sizeof(out[0].meta), "PRIVATE PLAYLIST  |  Watch Later");
                    offset = 1;
                }
                int found = parse_channel_cards_from_browse(resp, n, tab, out + offset, max_out - offset);
                mem2_free(resp, MEM2_OTHER);
                /* Channel Videos tab (tab == 1): prefer landscape / >3min videos, skip obvious Shorts */
                if (tab == 1 && found > 0)
                {
                    int keep = 0;
                    for (int i = 0; i < found; i++)
                    {
                        bool isShortTag = (strstr(out[offset + i].title, "#shorts") ||
                                           strstr(out[offset + i].title, "#Shorts") ||
                                           strstr(out[offset + i].meta, "SHORT"));
                        if (out[offset + i].durationSec >= 180 || (!isShortTag && out[offset + i].durationSec == 0) ||
                            (!isShortTag && out[offset + i].durationSec > 60))
                        {
                            if (keep != i) out[offset + keep] = out[offset + i];
                            keep++;
                        }
                    }
                    if (keep > 0) found = keep;
                }
                /* Channel Home tab (tab == 0): Latest Video, Latest Short, Latest Post, Latest Live, 1 Random Short, 1 Random Video */
                if (tab == 0 && max_out >= 6)
                {
                    static int s_home_pick = 0;
                    s_home_pick++;
                    YTVideoCard vids[8], shorts[8], posts[4], lives[4];
                    int nv = YouTubeGetChannelTabCards(ch, cid, 1, vids, 8);
                    int ns = YouTubeGetChannelTabCards(ch, cid, 2, shorts, 8);
                    int np = YouTubeGetChannelTabCards(ch, cid, 5, posts, 4);
                    int nl = YouTubeGetChannelTabCards(ch, cid, 3, lives, 4);
                    int mixed = 0;
                    if (nv > 0 && mixed < max_out) out[mixed++] = vids[0];
                    if (ns > 0 && mixed < max_out) out[mixed++] = shorts[0];
                    if (np > 0 && mixed < max_out) out[mixed++] = posts[0];
                    if (nl > 0 && mixed < max_out) { lives[0].isLive = true; out[mixed++] = lives[0]; }
                    if (ns > 1 && mixed < max_out) {
                        int ri = 1 + ((int)(gettime() + s_home_pick) % (ns - 1));
                        out[mixed++] = shorts[ri];
                    }
                    if (nv > 1 && mixed < max_out) {
                        int ri = 1 + ((int)(gettime() + s_home_pick * 7) % (nv - 1));
                        out[mixed++] = vids[ri];
                    }
                    /* Top up with any remaining browse cards if some tabs were empty */
                    if (mixed >= 3) return mixed;
                }
                return found + offset;
            }
            mem2_free(resp, MEM2_OTHER);
        }
        return 0;
    }

    /* Signed-in own Home fallback if no UC channelId was loaded yet */
    if (tab == 0 && YouTubeOAuthIsSignedIn())
        return YouTubeGetChannelVideos(out, max_out);
    return 0;
}

int YouTubeGetPublicChannelVideos(const char *channel_name, YTVideoCard *out, int max_out)
{
    if (!channel_name || !channel_name[0] || !out || max_out <= 0) return 0;
    YTVideoCard tmp[24];
    int cap = (max_out > 24) ? 24 : max_out;
    int raw = YouTubeSearchCards(channel_name, tmp, cap);
    int kept = 0;
    for (int i = 0; i < raw && kept < max_out; i++)
    {
        if (tmp[i].isChannel) continue;
        out[kept++] = tmp[i];
    }
    return kept;
}


bool YouTubeOAuthEnsureWatchLaterPlaylist(char *outPlaylistId, size_t outCap, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in first to use Watch Later.");
        return false;
    }
    if (g_watch_later_pl_id[0])
    {
        if (outPlaylistId && outCap) snprintf(outPlaylistId, outCap, "%s", g_watch_later_pl_id);
        return true;
    }
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/playlists?part=snippet,status&mine=true&maxResults=50",
        "WiiTube/1.0.5", tok, resp, 65536, &status);
    if (n > 0 && status == 200)
    {
        const char *scan = resp;
        const char *end = resp + n;
        while (scan < end)
        {
            const char *it = strstr(scan, "\"kind\": \"youtube#playlist\"");
            if (!it) it = strstr(scan, "\"kind\":\"youtube#playlist\"");
            if (!it) break;
            const char *next_it = strstr(it + 20, "youtube#playlist");
            const char *bend = next_it ? next_it : end;
            char pid[48] = {0}, ptitle[128] = {0};
            json_find_string(it, bend, "id", pid, sizeof(pid));
            json_find_string(it, bend, "title", ptitle, sizeof(ptitle));
            if (pid[0] && (strcasecmp(ptitle, "Save for Watch Later") == 0 || strcasecmp(ptitle, "WiiTube Watch Later") == 0))
            {
                snprintf(g_watch_later_pl_id, sizeof(g_watch_later_pl_id), "%s", pid);
                mem2_free(resp, MEM2_OTHER);
                if (outPlaylistId && outCap) snprintf(outPlaylistId, outCap, "%s", g_watch_later_pl_id);
                return true;
            }
            scan = bend;
        }
    }
    /* Not found yet -> create a real private YouTube playlist */
    const char *body = "{\"snippet\":{\"title\":\"Save for Watch Later\",\"description\":\"Private Watch Later playlist saved from Wii Tube.\"},\"status\":{\"privacyStatus\":\"private\"}}";
    status = 0;
    n = http_post_raw("https://www.googleapis.com/youtube/v3/playlists?part=snippet,status",
        "WiiTube/1.0.5", "application/json", tok, body, resp, 65536, true, &status);
    if (n > 0 && (status == 200 || status == 201))
    {
        json_find_string(resp, resp + n, "id", g_watch_later_pl_id, sizeof(g_watch_later_pl_id));
        mem2_free(resp, MEM2_OTHER);
        if (g_watch_later_pl_id[0])
        {
            if (outPlaylistId && outCap) snprintf(outPlaylistId, outCap, "%s", g_watch_later_pl_id);
            return true;
        }
    }
    if (outErr && errCap)
    {
        if (status == 403 || status == 401)
            snprintf(outErr, errCap, "Sign out and sign in again to enable Watch Later.");
        else
            snprintf(outErr, errCap, "Could not create Watch Later (HTTP %u).", (unsigned)status);
    }
    mem2_free(resp, MEM2_OTHER);
    return false;
}

bool YouTubeOAuthAddToWatchLater(const char *videoId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!videoId || strlen(videoId) != 11)
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Not a valid YouTube video.");
        return false;
    }
    char pid[48] = {0};
    if (!YouTubeOAuthEnsureWatchLaterPlaylist(pid, sizeof(pid), outErr, errCap))
        return false;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return false;
    char body[256];
    snprintf(body, sizeof(body),
        "{\"snippet\":{\"playlistId\":\"%s\",\"resourceId\":{\"kind\":\"youtube#video\",\"videoId\":\"%s\"}}}",
        pid, videoId);
    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/playlistItems?part=snippet",
        "WiiTube/1.0.5", "application/json", tok, body, resp, 16384, true, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && (status == 200 || status == 201))
        return true;
    if (outErr && errCap)
    {
        if (status == 403 || status == 401)
            snprintf(outErr, errCap, "Sign out and sign in again to enable Watch Later.");
        else
            snprintf(outErr, errCap, "Save failed (HTTP %u).", (unsigned)status);
    }
    return false;
}

int YouTubeOAuthGetPlaylistVideos(const char *playlistId, YTVideoCard *out, int max_out)
{
    if (!playlistId || !playlistId[0] || !out || max_out <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return 0;
    char pid[48] = {0};
    if (strcmp(playlistId, "wl_private") == 0)
    {
        char err[128] = {0};
        if (!YouTubeOAuthEnsureWatchLaterPlaylist(pid, sizeof(pid), err, sizeof(err)))
            return 0;
    }
    else snprintf(pid, sizeof(pid), "%s", playlistId);
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;
    char url[256];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/playlistItems?part=snippet,contentDetails&maxResults=%d&playlistId=%s",
        max_out > 25 ? 25 : max_out, pid);
    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/1.0.5", tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }
    int count = 0;
    const char *scan = resp;
    const char *end = resp + n;
    while (count < max_out && scan < end)
    {
        const char *snip = strstr(scan, "\"snippet\"");
        if (!snip) break;
        const char *next_snip = strstr(snip + 9, "\"snippet\"");
        const char *bend = next_snip ? next_snip : end;
        scan = bend;
        char vid[24] = {0};
        const char *rid = strstr(snip, "\"resourceId\"");
        if (rid && rid < bend)
            json_find_string(rid, bend, "videoId", vid, sizeof(vid));
        if (strlen(vid) != 11) continue;
        memset(&out[count], 0, sizeof(out[count]));
        strcpy(out[count].videoId, vid);
        json_find_string(snip, bend, "title", out[count].title, sizeof(out[count].title));
        if (!out[count].title[0]) snprintf(out[count].title, sizeof(out[count].title), "Video %s", vid);
        snprintf(out[count].meta, sizeof(out[count].meta), "Watch Later");
        snprintf(out[count].thumbUrl, sizeof(out[count].thumbUrl), "https://i.ytimg.com/vi/%s/mqdefault.jpg", vid);
        count++;
    }
    mem2_free(resp, MEM2_OTHER);
    return count;
}

static void json_escape_str(const char *src, char *dst, size_t cap)
{
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 2 < cap; i++)
    {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') { dst[j++] = '\\'; dst[j++] = (char)c; }
        else if (c < 32) { dst[j++] = ' '; }
        else dst[j++] = (char)c;
    }
    dst[j] = 0;
}

int YouTubeOAuthListMyPlaylists(YTPlaylistItem *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return 0;
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;
    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/playlists?part=snippet,status&mine=true&maxResults=25",
        "WiiTube/1.0.6", tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }
    int count = 0;
    const char *scan = resp;
    const char *end = resp + n;
    while (count < max_out && scan < end)
    {
        const char *it = strstr(scan, "\"kind\": \"youtube#playlist\"");
        if (!it) it = strstr(scan, "\"kind\":\"youtube#playlist\"");
        if (!it) break;
        const char *next_it = strstr(it + 20, "youtube#playlist");
        const char *bend = next_it ? next_it : end;
        memset(&out[count], 0, sizeof(out[count]));
        json_find_string(it, bend, "id", out[count].id, sizeof(out[count].id));
        json_find_string(it, bend, "title", out[count].title, sizeof(out[count].title));
        json_find_string(it, bend, "privacyStatus", out[count].privacy, sizeof(out[count].privacy));
        if (out[count].id[0] && out[count].title[0]) count++;
        scan = bend;
    }
    mem2_free(resp, MEM2_OTHER);
    return count;
}

bool YouTubeOAuthAddToPlaylist(const char *playlistId, const char *videoId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!playlistId || !playlistId[0] || !videoId || strlen(videoId) != 11)
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid playlist or video ID.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in first.");
        return false;
    }
    char body[256];
    snprintf(body, sizeof(body),
        "{\"snippet\":{\"playlistId\":\"%s\",\"resourceId\":{\"kind\":\"youtube#video\",\"videoId\":\"%s\"}}}",
        playlistId, videoId);
    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/playlistItems?part=snippet",
        "WiiTube/1.0.6", "application/json", tok, body, resp, 16384, true, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && (status == 200 || status == 201))
        return true;
    if (outErr && errCap)
        snprintf(outErr, errCap, (status == 401 || status == 403) ? "Sign out & in again for playlist access." : "Save failed (HTTP %u).", (unsigned)status);
    return false;
}

int YouTubeOAuthGetAllMyVideos(YTVideoCard *out, int max_out)
{
    int count = YouTubeGetChannelVideos(out, max_out);
    if (count <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return count;

    char ids[400] = {0};
    for (int i = 0; i < count && i < 20; i++)
    {
        if (i > 0) strcat(ids, ",");
        strncat(ids, out[i].videoId, 12);
    }
    char url[512];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/videos?part=status&id=%s", ids);
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return count;
    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/1.0.6", tok, resp, 65536, &status);
    if (n > 0 && status == 200)
    {
        const char *scan = resp;
        const char *end = resp + n;
        while (scan < end)
        {
            const char *it = strstr(scan, "youtube#video");
            if (!it) break;
            const char *next_it = strstr(it + 16, "youtube#video");
            const char *bend = next_it ? next_it : end;
            char vid[24] = {0}, priv[24] = {0};
            json_find_string(it, bend, "id", vid, sizeof(vid));
            json_find_string(it, bend, "privacyStatus", priv, sizeof(priv));
            for (int i = 0; i < count; i++)
            {
                if (strcmp(out[i].videoId, vid) == 0 && priv[0])
                {
                    if (strcmp(priv, "private") == 0)
                        snprintf(out[i].meta, sizeof(out[i].meta), "PRIVATE  |  Click to Edit/Watch");
                    else if (strcmp(priv, "unlisted") == 0)
                        snprintf(out[i].meta, sizeof(out[i].meta), "UNLISTED  |  Click to Edit/Watch");
                    else
                        snprintf(out[i].meta, sizeof(out[i].meta), "PUBLIC  |  Click to Edit/Watch");
                }
            }
            scan = bend;
        }
    }
    mem2_free(resp, MEM2_OTHER);
    return count;
}

bool YouTubeOAuthUpdateVideoTitle(const char *videoId, const char *newTitle, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!videoId || strlen(videoId) != 11 || !newTitle || !newTitle[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid video ID or title.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in first.");
        return false;
    }
    char *resp = (char *)mem2_malloc(32768, MEM2_OTHER);
    if (!resp) return false;
    char gurl[192];
    snprintf(gurl, sizeof(gurl), "https://www.googleapis.com/youtube/v3/videos?part=snippet&id=%s", videoId);
    u32 status = 0;
    u32 n = http_get_auth(gurl, "WiiTube/1.0.6", tok, resp, 32768, &status);
    char catId[16] = "22";
    char desc[256] = {0};
    if (n > 0 && status == 200)
    {
        json_find_string(resp, resp + n, "categoryId", catId, sizeof(catId));
        if (!catId[0]) strcpy(catId, "22");
        json_find_string_multiline(resp, resp + n, "description", desc, sizeof(desc));
    }
    char escTitle[256], escDesc[512], body[1024];
    json_escape_str(newTitle, escTitle, sizeof(escTitle));
    json_escape_str(desc, escDesc, sizeof(escDesc));
    snprintf(body, sizeof(body),
        "{\"id\":\"%s\",\"snippet\":{\"title\":\"%s\",\"description\":\"%s\",\"categoryId\":\"%s\"}}",
        videoId, escTitle, escDesc, catId);
    status = 0;
    n = http_put_json_auth("https://www.googleapis.com/youtube/v3/videos?part=snippet",
        "WiiTube/1.0.6", tok, body, resp, 32768, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && status == 200)
        return true;
    if (outErr && errCap)
        snprintf(outErr, errCap, (status == 401 || status == 403) ? "Sign out & in again for edit permission." : "Edit failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthUploadVideo(const char *filePath, const char *title, const char *privacy,
                             char *outVideoId, size_t vidCap, char *outErr, size_t errCap,
                             void (*status_cb)(const char *))
{
    if (outVideoId && vidCap) outVideoId[0] = 0;
    if (outErr && errCap) outErr[0] = 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in first to upload videos.");
        return false;
    }
    char escTitle[256], meta[512];
    json_escape_str((title && title[0]) ? title : "Wii Tube Upload", escTitle, sizeof(escTitle));
    const char *pv = (privacy && privacy[0]) ? privacy : "private";
    snprintf(meta, sizeof(meta),
        "{\"snippet\":{\"title\":\"%s\",\"description\":\"Uploaded from Nintendo Wii via Wii Tube.\",\"categoryId\":\"22\"},"
        "\"status\":{\"privacyStatus\":\"%s\"}}",
        escTitle, pv);

    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp) return false;
    resp[0] = 0;
    u32 status = 0;
    bool ok = http_upload_youtube_mp4(
        "https://www.googleapis.com/upload/youtube/v3/videos?uploadType=resumable&part=snippet,status",
        tok, meta, filePath, resp, 16384, &status, outErr, errCap, status_cb);
    if (ok && outVideoId && vidCap)
        json_find_string(resp, resp + strlen(resp), "id", outVideoId, vidCap);
    mem2_free(resp, MEM2_OTHER);
    return ok;
}

/* -------------------------------------------------------------------------
 * Local Search & Watch History (sd:/wiitube/, capped at 20 entries each)
 * ------------------------------------------------------------------------- */
static void yt_history_path(const char *filename, char *out, size_t cap)
{
    snprintf(out, cap, "sd:/wiitube/%s", filename);
}

static void yt_history_prepend_line(const char *filename, const char *line, int max_keep)
{
    if (!line || !line[0]) return;
    wt_safe_mkdir("sd:/wiitube");
    char path[128];
    yt_history_path(filename, path, sizeof(path));

    char *buf = (char *)malloc(160);
    char (*lines)[160] = (char (*)[160])malloc(24 * 160);
    if (!buf || !lines)
    {
        if (buf) free(buf);
        if (lines) free(lines);
        return;
    }

    int count = 0;
    snprintf(lines[count++], 160, "%s", line);

    FILE *rf = fopen(path, "r");
    if (rf)
    {
        while (count < max_keep && count < 24 && fgets(buf, 160, rf))
        {
            size_t len = strlen(buf);
            while (len > 0 && (buf[len - 1] == '\r' || buf[len - 1] == '\n'))
                buf[--len] = 0;
            if (len > 0 && strcmp(buf, line) != 0)
                snprintf(lines[count++], 160, "%s", buf);
        }
        fclose(rf);
    }

    FILE *wf = fopen(path, "w");
    if (wf)
    {
        for (int i = 0; i < count; i++)
            fprintf(wf, "%s\n", lines[i]);
        fclose(wf);
    }
    free(lines);
    free(buf);
}

void YouTubeRecordSearchHistory(const char *query)
{
    if (!query || !query[0]) return;
    char clean[96];
    size_t j = 0;
    for (size_t i = 0; query[i] && j < sizeof(clean) - 1; i++)
    {
        char c = query[i];
        clean[j++] = (c == '\r' || c == '\n' || c == '\t') ? ' ' : c;
    }
    clean[j] = 0;
    yt_history_prepend_line("search_history.txt", clean, 20);
}

int YouTubeLoadSearchHistory(char out[][96], int max_out)
{
    if (!out || max_out <= 0) return 0;
    char path[128];
    yt_history_path("search_history.txt", path, sizeof(path));
    FILE *rf = fopen(path, "r");
    if (!rf) return 0;
    int count = 0;
    char buf[160];
    while (count < max_out && fgets(buf, sizeof(buf), rf))
    {
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\r' || buf[len - 1] == '\n'))
            buf[--len] = 0;
        if (len > 0)
            snprintf(out[count++], 96, "%s", buf);
    }
    fclose(rf);
    return count;
}

void YouTubeRecordWatchHistory(const char *videoId, const char *title)
{
    if (!videoId || strlen(videoId) != 11) return;
    char cleanTitle[96];
    size_t j = 0;
    const char *src = (title && title[0]) ? title : videoId;
    for (size_t i = 0; src[i] && j < sizeof(cleanTitle) - 1; i++)
    {
        char c = src[i];
        cleanTitle[j++] = (c == '\r' || c == '\n' || c == '\t') ? ' ' : c;
    }
    cleanTitle[j] = 0;
    char entry[140];
    snprintf(entry, sizeof(entry), "%s\t%s", videoId, cleanTitle);
    yt_history_prepend_line("watch_history.txt", entry, 20);
}

int YouTubeLoadWatchHistory(char ids[][16], char titles[][96], int max_out)
{
    if (!ids || !titles || max_out <= 0) return 0;
    char path[128];
    yt_history_path("watch_history.txt", path, sizeof(path));
    FILE *rf = fopen(path, "r");
    if (!rf) return 0;
    int count = 0;
    char buf[180];
    while (count < max_out && fgets(buf, sizeof(buf), rf))
    {
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\r' || buf[len - 1] == '\n'))
            buf[--len] = 0;
        char *tab = strchr(buf, '\t');
        if (tab && (tab - buf) == 11)
        {
            *tab = 0;
            snprintf(ids[count], 16, "%s", buf);
            snprintf(titles[count], 96, "%s", tab + 1);
            count++;
        }
    }
    fclose(rf);
    return count;
}

/* -------------------------------------------------------------------------
 * SponsorBlock skip-segment fetcher (via proxy /api/sponsorblock)
 * ------------------------------------------------------------------------- */
int YouTubeFetchSponsorBlock(const char *videoId, YTSponsorSegment *out, int max_out)
{
    if (!videoId || strlen(videoId) != 11 || !out || max_out <= 0) return 0;
    char base[128], api[256];
    remote_base_url(base, sizeof(base));
    snprintf(api, sizeof(api), "%s/api/sponsorblock?id=%s", base, videoId);

    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return 0;
    u32 status = 0;
    http_set_read_timeout_ms(4000);
    u32 n = http_get_auth(api, "WiiTube/" APPVERSION, NULL, resp, 4096, &status);
    http_set_read_timeout_ms(15000);
    int count = 0;
    if (n > 0 && status == 200)
    {
        resp[n < 4095 ? n : 4095] = 0;
        const char *p = resp;
        while (count < max_out && (p = strstr(p, "\"start\"")) != NULL)
        {
            const char *colon = strchr(p, ':');
            if (!colon) break;
            float st = (float)atof(colon + 1);
            const char *ep = strstr(colon, "\"end\"");
            if (!ep) break;
            const char *ec = strchr(ep, ':');
            if (!ec) break;
            float en = (float)atof(ec + 1);
            if (en > st)
            {
                out[count].start = st;
                out[count].end = en;
                snprintf(out[count].category, sizeof(out[count].category), "sponsor");
                count++;
            }
            p = ec + 1;
        }
    }
    mem2_free(resp, MEM2_OTHER);
    return count;
}

/* -------------------------------------------------------------------------
 * Optional in-app Wii Tube Channel Installer downloader (keeps both apps)
 * ------------------------------------------------------------------------- */
bool YouTubeInstallChannelInstaller(char *out_dir, size_t out_dir_cap, char *err_out, size_t err_cap)
{
    if (out_dir && out_dir_cap > 0) out_dir[0] = 0;
    if (err_out && err_cap > 0) err_out[0] = 0;

    const char *dirs[5] = {
        appPath[0] ? appPath : NULL,
        "sd1:/apps/wiitube",
        "usb1:/apps/wiitube",
        "sd:/apps/wiitube",
        "usb:/apps/wiitube"
    };

    char apps_dir[160] = {0};
    char zip_path[220] = {0};
    FILE *zfp = NULL;
    for (int i = 0; i < 5; i++)
    {
        if (!dirs[i] || !dirs[i][0]) continue;
        char clean[160];
        snprintf(clean, sizeof(clean), "%s", dirs[i]);
        strip_trailing_slashes(clean);
        if (!get_parent_dir(clean, apps_dir, sizeof(apps_dir))) continue;
        snprintf(zip_path, sizeof(zip_path), "%s/wt_installer_dl.zip", apps_dir);
        zfp = fopen(zip_path, "wb");
        if (zfp) break;
    }
    if (!zfp)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No writable SD/USB apps folder found.");
        return false;
    }

    char dl_url[256];
    snprintf(dl_url, sizeof(dl_url),
        "https://github.com/aidaninvents/WiiTube-Channel-Installer/releases/latest/download/WiiTubeChannelInstaller.zip");
    http_set_read_timeout_ms(60000);
    u32 dl_bytes = http_request(dl_url, zfp, NULL, 15 * 1024 * 1024, false);
    http_set_read_timeout_ms(15000);
    fflush(zfp);
    fclose(zfp);

    if (dl_bytes < 100 * 1024)
    {
        const char *he = http_last_error();
        unlink(zip_path);
        if (err_out && err_cap > 0)
            snprintf(err_out, err_cap, (he && he[0]) ? "Download failed: %.80s" : "Installer download failed.", he ? he : "");
        return false;
    }

    char dest_dir[220];
    snprintf(dest_dir, sizeof(dest_dir), "%s/wiitube_channel_installer", apps_dir);
    wt_safe_mkdir(dest_dir);

    ShowAction("Extracting Channel Installer...");
    unzFile uf = unzOpen(zip_path);
    if (!uf)
    {
        unlink(zip_path);
        CancelAction();
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Could not open installer zip.");
        return false;
    }

    int extracted = 0;
    if (unzGoToFirstFile(uf) == UNZ_OK)
    {
        char *buf = (char *)malloc(32768);
        if (buf)
        {
            do
            {
                char fname[256] = {0};
                unz_file_info finfo;
                if (unzGetCurrentFileInfo(uf, &finfo, fname, sizeof(fname) - 1, NULL, 0, NULL, 0) != UNZ_OK)
                    continue;
                size_t flen = strlen(fname);
                if (flen == 0 || fname[flen - 1] == '/') continue;
                const char *base = strrchr(fname, '/');
                base = base ? (base + 1) : fname;
                if (!base[0]) continue;
                if (unzOpenCurrentFile(uf) != UNZ_OK) continue;
                char out_path[320];
                snprintf(out_path, sizeof(out_path), "%s/%s", dest_dir, base);
                FILE *ofp = fopen(out_path, "wb");
                if (ofp)
                {
                    int n;
                    while ((n = unzReadCurrentFile(uf, buf, 32768)) > 0)
                        fwrite(buf, 1, (size_t)n, ofp);
                    fclose(ofp);
                    extracted++;
                }
                unzCloseCurrentFile(uf);
            } while (unzGoToNextFile(uf) == UNZ_OK);
            free(buf);
        }
    }
    unzClose(uf);
    unlink(zip_path);
    CancelAction();

    if (extracted <= 0)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No files extracted from installer zip.");
        return false;
    }
    if (out_dir && out_dir_cap > 0)
        snprintf(out_dir, out_dir_cap, "%s", dest_dir);
    return true;
}

bool YouTubeFetchCaptionsVtt(const char *videoId, const char *outPath, char *err_out, size_t err_cap)
{
    if (err_out && err_cap > 0) err_out[0] = 0;
    if (!videoId || strlen(videoId) != 11 || !outPath || !outPath[0])
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No active video.");
        return false;
    }

    char *subBuf = (char *)mem2_malloc(131072, MEM2_OTHER);
    if (!subBuf)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Out of memory.");
        return false;
    }

    char base[128], api[256];
    remote_base_url(base, sizeof(base));
    const char *bases[3];
    int nb = 0;
    const char *liveBase = YouTubeGetLiveBaseUrl();
    bases[nb++] = "https://live.wiitube.org";
    if (liveBase && liveBase[0]) bases[nb++] = liveBase;
    bases[nb++] = base;

    u32 got = 0, lastSt = 0;
    for (int bi = 0; bi < nb; bi++)
    {
        if (bi > 0 && strcmp(bases[bi], bases[bi - 1]) == 0) continue;
        /* Single server-side request with &raw=srt avoids YouTube timedtext HTTP 429 on Wii! */
        snprintf(api, sizeof(api), "%s/api/captions?id=%s&lang=en&raw=srt", bases[bi], videoId);
        u32 st = 0;
        http_set_read_timeout_ms(18000);
        u32 n = http_get_auth(api, "WiiTube/" APPVERSION, NULL, subBuf, 131072, &st);
        lastSt = st;
        if (n >= 16 && st == 200 && strstr(subBuf, "-->"))
        {
            got = n;
            break;
        }
    }
    http_set_read_timeout_ms(15000);

    if (got < 16)
    {
        mem2_free(subBuf, MEM2_OTHER);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No captions available (HTTP %u).", (unsigned)lastSt);
        return false;
    }

    wt_safe_mkdir("sd:/wiitube");
    FILE *fp = fopen(outPath, "wb");
    if (!fp)
    {
        wt_safe_mkdir("sd:/apps/wiitube");
        fp = fopen("sd:/apps/wiitube/captions.srt", "wb");
    }
    if (!fp)
    {
        wt_safe_mkdir("sd1:/wiitube");
        fp = fopen("sd1:/wiitube/captions.srt", "wb");
    }
    if (!fp)
    {
        wt_safe_mkdir("usb1:/wiitube");
        fp = fopen("usb1:/wiitube/captions.srt", "wb");
    }
    if (!fp)
    {
        fp = fopen("captions.srt", "wb");
    }
    if (!fp)
    {
        mem2_free(subBuf, MEM2_OTHER);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Could not save captions file.");
        return false;
    }
    fwrite(subBuf, 1, got, fp);
    fclose(fp);
    mem2_free(subBuf, MEM2_OTHER);
    return true;
}


struct YTCaptionCue {
    double start;
    double end;
    char text[160];
};

static YTCaptionCue *g_ytCcCues = NULL;
static int g_ytCcCount = 0;
static int g_ytCcCap = 0;
static char g_ytCcVid[16] = {0};

static bool yt_parse_srt_ts(const char *s, double *out)
{
    int hh = 0, mm = 0, ss = 0, ms = 0;
    if (!s || !out) return false;
    if (sscanf(s, "%d:%d:%d,%d", &hh, &mm, &ss, &ms) == 4 ||
        sscanf(s, "%d:%d:%d.%d", &hh, &mm, &ss, &ms) == 4)
    {
        *out = hh * 3600.0 + mm * 60.0 + ss + ms / 1000.0;
        return true;
    }
    return false;
}

static void yt_cc_clean_text(char *dst, size_t cap, const char *src)
{
    size_t j = 0;
    bool inTag = false;
    bool prevSpace = true;
    for (size_t i = 0; src[i] && j + 1 < cap; i++)
    {
        char c = src[i];
        if (c == '<') { inTag = true; continue; }
        if (c == '>') { inTag = false; continue; }
        if (inTag) continue;
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == ' ')
        {
            if (prevSpace) continue;
            prevSpace = true;
        }
        else
        {
            prevSpace = false;
        }
        dst[j++] = c;
    }
    while (j > 0 && dst[j - 1] == ' ') j--;
    dst[j] = 0;
}

void YouTubeClearCaptionsInMemory(void)
{
    g_ytCcCount = 0;
    g_ytCcVid[0] = 0;
}

const char *YouTubeGetActiveCaptionText(double posSec)
{
    if (!g_ytCcCues || g_ytCcCount <= 0 || posSec < 0.0) return NULL;
    for (int i = 0; i < g_ytCcCount; i++)
    {
        if (posSec >= g_ytCcCues[i].start && posSec <= g_ytCcCues[i].end)
        {
            if (g_ytCcCues[i].text[0]) return g_ytCcCues[i].text;
        }
        else if (g_ytCcCues[i].start > posSec + 1.0)
        {
            break;
        }
    }
    return NULL;
}

static int yt_parse_srt_buffer(const char *buf, size_t len)
{
    if (!g_ytCcCues)
    {
        g_ytCcCap = 1024;
        g_ytCcCues = (YTCaptionCue *)mem2_malloc(sizeof(YTCaptionCue) * g_ytCcCap, MEM2_OTHER);
        if (!g_ytCcCues) { g_ytCcCap = 0; return 0; }
    }
    g_ytCcCount = 0;

    const char *p = buf;
    const char *end = buf + len;
    while (p < end && g_ytCcCount < g_ytCcCap)
    {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;

        /* Read a line */
        char line[256];
        size_t li = 0;
        while (p < end && *p != '\n' && li + 1 < sizeof(line))
        {
            if (*p != '\r') line[li++] = *p;
            p++;
        }
        line[li] = 0;
        while (p < end && *p != '\n') p++;
        if (p < end) p++;

        const char *arrow = strstr(line, "-->");
        if (!arrow) continue;

        double ts0 = 0.0, ts1 = 0.0;
        if (!yt_parse_srt_ts(line, &ts0)) continue;
        const char *rhs = arrow + 3;
        while (*rhs == ' ' || *rhs == '\t') rhs++;
        if (!yt_parse_srt_ts(rhs, &ts1)) continue;
        if (ts1 <= ts0) ts1 = ts0 + 2.0;

        /* Gather text lines until blank line */
        char raw[320];
        size_t ri = 0;
        while (p < end && ri + 2 < sizeof(raw))
        {
            const char *ls = p;
            while (p < end && *p != '\n') p++;
            size_t llen = (size_t)(p - ls);
            while (llen > 0 && ls[llen - 1] == '\r') llen--;
            if (p < end) p++;
            if (llen == 0) break;
            if (ri > 0) raw[ri++] = ' ';
            size_t copy = llen;
            if (ri + copy + 1 >= sizeof(raw)) copy = sizeof(raw) - ri - 1;
            memcpy(raw + ri, ls, copy);
            ri += copy;
        }
        raw[ri] = 0;

        char cleaned[160];
        yt_cc_clean_text(cleaned, sizeof(cleaned), raw);
        if (!cleaned[0]) continue;

        /* Skip consecutive duplicate lines (common in auto-generated VTT->SRT) */
        if (g_ytCcCount > 0 && strcmp(g_ytCcCues[g_ytCcCount - 1].text, cleaned) == 0)
        {
            if (ts1 > g_ytCcCues[g_ytCcCount - 1].end)
                g_ytCcCues[g_ytCcCount - 1].end = ts1;
            continue;
        }

        YTCaptionCue *c = &g_ytCcCues[g_ytCcCount++];
        c->start = ts0;
        c->end = ts1;
        strncpy(c->text, cleaned, sizeof(c->text) - 1);
        c->text[sizeof(c->text) - 1] = 0;
    }
    return g_ytCcCount;
}

bool YouTubeLoadCaptionsInMemory(const char *videoId, char *err_out, size_t err_cap, int *cue_count_out)
{
    if (err_out && err_cap > 0) err_out[0] = 0;
    if (cue_count_out) *cue_count_out = 0;
    if (!videoId || strlen(videoId) != 11)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "No active video.");
        return false;
    }

    char *subBuf = (char *)mem2_malloc(131072, MEM2_OTHER);
    if (!subBuf)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Out of memory.");
        return false;
    }

    char base[128], api[256];
    remote_base_url(base, sizeof(base));
    const char *bases[3];
    int nb = 0;
    const char *liveBase = YouTubeGetLiveBaseUrl();
    bases[nb++] = "https://live.wiitube.org";
    if (liveBase && liveBase[0]) bases[nb++] = liveBase;
    bases[nb++] = base;

    u32 got = 0, lastSt = 0;
    bool gotAvailFalse = false;
    for (int bi = 0; bi < nb; bi++)
    {
        if (bi > 0 && strcmp(bases[bi], bases[bi - 1]) == 0) continue;
        snprintf(api, sizeof(api), "%s/api/captions?id=%s&lang=en&raw=srt", bases[bi], videoId);
        u32 st = 0;
        http_set_read_timeout_ms(18000);
        u32 n = http_get_auth(api, "WiiTube/" APPVERSION, NULL, subBuf, 131072, &st);
        lastSt = st;
        if (n >= 16 && st == 200 && strstr(subBuf, "-->"))
        {
            got = n;
            break;
        }
        if (n > 0 && st == 200 && strstr(subBuf, "\"available\":false"))
        {
            gotAvailFalse = true;
            break;
        }
    }
    http_set_read_timeout_ms(15000);

    if (got < 16)
    {
        mem2_free(subBuf, MEM2_OTHER);
        if (err_out && err_cap > 0)
        {
            if (gotAvailFalse)
                snprintf(err_out, err_cap, "This video has no English captions.");
            else
                snprintf(err_out, err_cap, "No captions available (HTTP %u).", (unsigned)lastSt);
        }
        return false;
    }

    int cues = yt_parse_srt_buffer(subBuf, got);
    mem2_free(subBuf, MEM2_OTHER);
    if (cues <= 0)
    {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Failed to parse captions.");
        return false;
    }
    strncpy(g_ytCcVid, videoId, sizeof(g_ytCcVid) - 1);
    g_ytCcVid[sizeof(g_ytCcVid) - 1] = 0;
    if (cue_count_out) *cue_count_out = cues;
    return true;
}

static void yt_json_escape_copy(const char *src, char *dst, size_t cap)
{
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 3 < cap; i++)
    {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') { dst[j++] = '\\'; dst[j++] = (char)c; }
        else if (c == '\n') { dst[j++] = '\\'; dst[j++] = 'n'; }
        else if (c == '\r') continue;
        else if (c >= 32) dst[j++] = (char)c;
    }
    dst[j] = '\0';
}

static bool json_find_string_multiline(const char *s, const char *end, const char *key, char *out, size_t cap)
{
    if (!s || !key || !out || cap == 0) return false;
    out[0] = '\0';
    char pat[80];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(s, pat);
    if (!p || (end && p >= end)) return false;
    p += strlen(pat);
    while ((!end || p < end) && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if ((end && p >= end) || *p != '"') return false;
    p++;
    size_t j = 0;
    while ((!end || p < end) && *p && *p != '"' && j + 1 < cap)
    {
        if (*p == '\\' && (!end || p + 1 < end))
        {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 'r') { /* skip */ }
            else if (*p == 't') out[j++] = ' ';
            else if (*p == 'u' && (!end || p + 4 < end)) { p += 4; out[j++] = ' '; }
            else out[j++] = *p;
        }
        else out[j++] = *p;
        p++;
    }
    out[j] = '\0';
    return j > 0;
}

bool YouTubeFetchVideoDetails(const char *videoId, YTVideoDetails *out)
{
    if (!videoId || strlen(videoId) != 11 || !out) return false;
    memset(out, 0, sizeof(*out));
    strncpy(out->views, "N/A", sizeof(out->views) - 1);
    strncpy(out->likes, "N/A", sizeof(out->likes) - 1);

    /* 1) If signed in with OAuth, Data API v3 gives exact views, likes, title & description */
    const char *tok = oauth_active_token();
    if (tok && tok[0])
    {
        char *resp = (char *)mem2_malloc(32768, MEM2_OTHER);
        if (resp)
        {
            char url[256];
            snprintf(url, sizeof(url),
                "https://www.googleapis.com/youtube/v3/videos?part=snippet,statistics&id=%s", videoId);
            u32 status = 0;
            u32 n = http_get_auth(url, "WiiTube/" APPVERSION, tok, resp, 32768, &status);
            if (n > 0 && status == 200)
            {
                const char *end = resp + n;
                json_find_string(resp, end, "title", out->title, sizeof(out->title));
                json_find_string_multiline(resp, end, "description", out->description, sizeof(out->description));
                json_find_string(resp, end, "viewCount", out->views, sizeof(out->views));
                json_find_string(resp, end, "likeCount", out->likes, sizeof(out->likes));
                out->loaded = (out->title[0] != 0 || out->description[0] != 0);
            }
            mem2_free(resp, MEM2_OTHER);
            if (out->loaded) return true;
        }
    }

    /* 2) Fallback: InnerTube player endpoint (works signed out too) */
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return false;
    char body[256];
    snprintf(body, sizeof(body),
        "{\"videoId\":\"%s\",\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\"}}}",
        videoId);
    u32 status = 0;
    u32 n = http_post_raw("https://www.youtube.com/youtubei/v1/player",
        YT_WEB_UA, "application/json", NULL, body, resp, 65536, true, &status);
    if (n > 0 && status == 200)
    {
        const char *end = resp + n;
        const char *vd = strstr(resp, "\"videoDetails\"");
        const char *s = vd ? vd : resp;
        json_find_string(s, end, "title", out->title, sizeof(out->title));
        json_find_string(s, end, "viewCount", out->views, sizeof(out->views));
        json_find_string_multiline(s, end, "shortDescription", out->description, sizeof(out->description));
        out->loaded = (out->title[0] != 0 || out->description[0] != 0);
    }
    mem2_free(resp, MEM2_OTHER);
    return out->loaded;
}

int YouTubeFetchComments(const char *videoId, YTComment *out, int max_out, char *err_out, size_t err_cap)
{
    if (err_out && err_cap) err_out[0] = 0;
    if (!videoId || strlen(videoId) != 11 || !out || max_out <= 0) return 0;

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp)
    {
        if (err_out && err_cap) snprintf(err_out, err_cap, "Out of memory.");
        return 0;
    }

    int lim = (max_out > 15) ? 15 : max_out;
    u32 status = 0;
    u32 n = 0;

    /* 1) Primary: configured proxy /api/comments (trim trailing slash, 1 retry + Railway fallback) */
    const char *candidates[2];
    char cleanProxy[192] = {0};
    const char *cfg = (WiiSettings.ytProxyUrl[0]) ? WiiSettings.ytProxyUrl
                      : "https://wiitube-proxy-production.up.railway.app";
    strncpy(cleanProxy, cfg, sizeof(cleanProxy) - 1);
    size_t clen = strlen(cleanProxy);
    while (clen > 0 && cleanProxy[clen - 1] == '/') cleanProxy[--clen] = 0;
    candidates[0] = cleanProxy;
    candidates[1] = (strcmp(cleanProxy, "https://wiitube-proxy-production.up.railway.app") == 0)
                    ? NULL : "https://wiitube-proxy-production.up.railway.app";
    char url[256];
    for (int ci = 0; ci < 2 && candidates[ci]; ci++)
    {
        for (int att = 0; att < 2; att++)
        {
            status = 0;
            snprintf(url, sizeof(url), "%s/api/comments?id=%s&max=%d", candidates[ci], videoId, lim);
            n = http_get_auth(url, "WiiTube/" APPVERSION, NULL, resp, 65536, &status);
            if (n > 0 && status == 200) break;
            usleep(250000);
        }
        if (n > 0 && status == 200) break;
    }
    if (n > 0 && status == 200)
    {
        int count = 0;
        const char *p = resp;
        const char *end = resp + n;
        while (count < max_out && (p = strstr(p, "{\"author\"")) != NULL)
        {
            const char *nextItem = strstr(p + 9, "{\"author\"");
            const char *itemEnd = nextItem ? nextItem : end;
            YTComment *c = &out[count];
            memset(c, 0, sizeof(*c));
            json_find_string(p, itemEnd, "author", c->author, sizeof(c->author));
            json_find_string(p, itemEnd, "authorAvatarUrl", c->authorAvatarUrl, sizeof(c->authorAvatarUrl));
            json_find_string(p, itemEnd, "text", c->text, sizeof(c->text));
            json_find_string(p, itemEnd, "likes", c->likes, sizeof(c->likes));
            json_find_string(p, itemEnd, "commentId", c->commentId, sizeof(c->commentId));
            json_find_string(p, itemEnd, "authorId", c->authorId, sizeof(c->authorId));
            if (c->text[0]) count++;
            p = itemEnd;
        }
        mem2_free(resp, MEM2_OTHER);
        if (count == 0 && err_out && err_cap)
        {
            char note[96] = {0};
            json_find_string(resp, end, "note", note, sizeof(note));
            snprintf(err_out, err_cap, "%s", note[0] ? note : "No comments found for this video.");
        }
        return count;
    }

    mem2_free(resp, MEM2_OTHER);
    if (err_out && err_cap)
        snprintf(err_out, err_cap, "Could not load comments (HTTP %u).", (unsigned)status);
    return 0;
}

bool YouTubeOAuthLikeVideo(const char *videoId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!videoId || strlen(videoId) != 11)
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid YouTube video ID.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in with Google OAuth to like videos.");
        return false;
    }
    char url[256];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/videos/rate?id=%s&rating=like", videoId);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    http_post_raw(url, "WiiTube/" APPVERSION, "application/json", tok, "", resp, 8192, true, &status);
    mem2_free(resp, MEM2_OTHER);
    if (status == 204 || status == 200) return true;
    if (outErr && errCap)
    {
        if (status == 401 || status == 403)
            snprintf(outErr, errCap, "Sign out & in again to enable Like.");
        else
            snprintf(outErr, errCap, "Like failed (HTTP %u).", (unsigned)status);
    }
    return false;
}

bool YouTubeOAuthPostComment(const char *videoId, const char *text, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!videoId || strlen(videoId) != 11 || !text || !text[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Empty comment or invalid video.");
        return false;
    }
    const char *tok = comment_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Comment auth needed (force-ssl). Use Enable Comments.");
        return false;
    }
    char esc[512];
    yt_json_escape_copy(text, esc, sizeof(esc));
    char body[768];
    snprintf(body, sizeof(body),
        "{\"snippet\":{\"videoId\":\"%s\",\"topLevelComment\":{\"snippet\":{\"textOriginal\":\"%s\"}}}}",
        videoId, esc);
    char *resp = (char *)mem2_malloc(16384, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/commentThreads?part=snippet",
        "WiiTube/" APPVERSION, "application/json", tok, body, resp, 16384, true, &status);
    if (status == 401 && comment_refresh_now())
    {
        tok = g_cmt_access;
        n = http_post_raw("https://www.googleapis.com/youtube/v3/commentThreads?part=snippet",
            "WiiTube/" APPVERSION, "application/json", tok, body, resp, 16384, true, &status);
    }
    if (n > 0 && (status == 200 || status == 201))
    {
        mem2_free(resp, MEM2_OTHER);
        return true;
    }
    if (outErr && errCap)
    {
        char msg[128] = {0};
        if (n > 0)
        {
            json_find_string(resp, resp + n, "message", msg, sizeof(msg));
            if (!msg[0]) json_find_string(resp, resp + n, "reason", msg, sizeof(msg));
        }
        if (status == 403 || status == 401)
            snprintf(outErr, errCap, "HTTP %u: force-ssl auth needed. Use Enable Comments.", (unsigned)status);
        else if (msg[0])
            snprintf(outErr, errCap, "HTTP %u: %.96s", (unsigned)status, msg);
        else
            snprintf(outErr, errCap, "Comment failed (HTTP %u).", (unsigned)status);
    }
    mem2_free(resp, MEM2_OTHER);
    return false;
}

static const char *comment_proxy_base()
{
    /* v1.1.3: Always pin OAuth / Direct Commenting to Railway (which holds Google OAuth creds)
     * so switching Proxy Server URL to a video tunnel never breaks pairing. */
    return "https://oauth.wiitube.org";
}

static bool comment_refresh_now()
{
    if (!g_cmt_refresh[0]) return false;
    char enc[640];
    url_encode(g_cmt_refresh, enc, sizeof(enc));
    char body[700];
    snprintf(body, sizeof(body), "rt=%s", enc);
    char url[256];
    snprintf(url, sizeof(url), "%s/api/oauth/refresh", comment_proxy_base());
    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw(url, "WiiTube/" APPVERSION, "application/x-www-form-urlencoded",
                          NULL, body, resp, 4096, true, &status);
    bool ok = false;
    if (n > 0 && status == 200)
    {
        json_find_string(resp, resp + n, "access_token", g_cmt_access, sizeof(g_cmt_access));
        if (g_cmt_access[0])
        {
            g_cmt_expires_at = gettime() + secs_to_ticks(3000);
            ok = true;
        }
    }
    mem2_free(resp, MEM2_OTHER);
    return ok;
}

static const char *comment_active_token()
{
    if (!g_oauth_loaded)
        YouTubeOAuthLoadConfig();
    if (g_cmt_access[0] && (g_cmt_expires_at == 0 || gettime() < g_cmt_expires_at))
        return g_cmt_access;
    if (g_cmt_refresh[0] && comment_refresh_now())
        return g_cmt_access;
    return NULL;
}

bool YouTubeCommentAuthReady()
{
    if (!g_oauth_loaded)
        YouTubeOAuthLoadConfig();
    return g_cmt_refresh[0] != 0 || g_cmt_access[0] != 0;
}

bool YouTubeForceSslBegin(char *code_out, size_t code_cap, char *err_out, size_t err_cap)
{
    if (code_out && code_cap) code_out[0] = 0;
    if (err_out && err_cap) err_out[0] = 0;
    g_cmt_pair_secret[0] = 0;
    char url[256];
    snprintf(url, sizeof(url), "%s/api/oauth/begin", comment_proxy_base());
    char *resp = (char *)mem2_malloc(2048, MEM2_OTHER);
    if (!resp)
    {
        if (err_out && err_cap) snprintf(err_out, err_cap, "Out of memory.");
        return false;
    }
    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/" APPVERSION, NULL, resp, 2048, &status);
    bool ok = false;
    if (n > 0 && status == 200)
    {
        json_find_string(resp, resp + n, "code", code_out, code_cap);
        json_find_string(resp, resp + n, "secret", g_cmt_pair_secret, sizeof(g_cmt_pair_secret));
        ok = (code_out && code_out[0] && g_cmt_pair_secret[0]);
    }
    if (!ok && err_out && err_cap)
        snprintf(err_out, err_cap, "Could not reach pairing server (HTTP %u).", (unsigned)status);
    mem2_free(resp, MEM2_OTHER);
    return ok;
}

int YouTubePollForceSslToken(const char *code, char *err_out, size_t err_cap)
{
    if (err_out && err_cap) err_out[0] = 0;
    if (!code || !code[0] || !g_cmt_pair_secret[0]) return -1;
    char url[320];
    snprintf(url, sizeof(url), "%s/api/oauth/poll?code=%s&secret=%s",
             comment_proxy_base(), code, g_cmt_pair_secret);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp)
    {
        if (err_out && err_cap) snprintf(err_out, err_cap, "Out of memory.");
        return -1;
    }
    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/" APPVERSION, NULL, resp, 8192, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        if (err_out && err_cap) snprintf(err_out, err_cap, "Server busy (HTTP %u)", (unsigned)status);
        return -1;
    }
    const char *end = resp + n;
    if (strstr(resp, "\"expired\":true"))
    {
        mem2_free(resp, MEM2_OTHER);
        if (err_out && err_cap) snprintf(err_out, err_cap, "Code expired.");
        return -2;
    }
    if (strstr(resp, "\"ready\":true"))
    {
        char acc[1024] = {0};
        char ref[512] = {0};
        json_find_string(resp, end, "access_token", acc, sizeof(acc));
        json_find_string(resp, end, "refresh_token", ref, sizeof(ref));
        mem2_free(resp, MEM2_OTHER);
        if (!acc[0] && !ref[0])
        {
            if (err_out && err_cap) snprintf(err_out, err_cap, "Server returned no token.");
            return -1;
        }
        strncpy(g_cmt_access, acc, sizeof(g_cmt_access) - 1);
        g_cmt_access[sizeof(g_cmt_access) - 1] = 0;
        if (ref[0])
        {
            strncpy(g_cmt_refresh, ref, sizeof(g_cmt_refresh) - 1);
            g_cmt_refresh[sizeof(g_cmt_refresh) - 1] = 0;
        }
        g_cmt_expires_at = gettime() + secs_to_ticks(3000);
        g_cmt_pair_secret[0] = 0;
        oauth_save_config();
        return 1;
    }
    mem2_free(resp, MEM2_OTHER);
    return 0;
}

void YouTubeClearWatchHistory()
{
    char path[128];
    yt_history_path("watch_history.txt", path, sizeof(path));
    FILE *wf = fopen(path, "w");
    if (wf) fclose(wf);
}

void YouTubeClearSearchHistory()
{
    char path[128];
    yt_history_path("search_history.txt", path, sizeof(path));
    FILE *wf = fopen(path, "w");
    if (wf) fclose(wf);
}

int YouTubeGetGlobalPosts(YTVideoCard *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    static const char *const featured_channels[] = {
        "UCX6OQ3DkcsbYNE6H8uQQuVA", /* MrBeast */
        "UCBJycsmduvYEL83R_U4JriQ", /* MKBHD */
        "UC_x5XG1OV2P6uZZ5FSM9Ttw", /* Google for Developers */
        "UCVHFbw7woebKtffvGU304vA", /* Android Developers */
        NULL
    };
    int total = 0;
    /* Include signed-in user's own posts first */
    const YTChannelInfo *mine = YouTubeOAuthGetChannel();
    if (mine && mine->loaded && mine->channelId[0])
    {
        int got = YouTubeGetChannelTabCards(mine, mine->channelId, 5, out + total,
                                            (max_out - total > 6) ? 6 : (max_out - total));
        if (got > 0) total += got;
    }
    for (int ci = 0; featured_channels[ci] && total < max_out; ci++)
    {
        if (mine && mine->channelId[0] && strcmp(mine->channelId, featured_channels[ci]) == 0)
            continue;
        int want = (max_out - total > 5) ? 5 : (max_out - total);
        YTChannelInfo dummy;
        memset(&dummy, 0, sizeof(dummy));
        int got = YouTubeGetChannelTabCards(&dummy, featured_channels[ci], 5, out + total, want);
        if (got > 0) total += got;
    }
    return total;
}

bool YouTubeOAuthEditComment(const char *commentId, const char *newText, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!commentId || !commentId[0] || !newText || !newText[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Missing comment ID or text.");
        return false;
    }
    const char *tok = comment_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in with Enable Comments first.");
        return false;
    }
    char esc[512];
    yt_json_escape_copy(newText, esc, sizeof(esc));
    char body[768];
    snprintf(body, sizeof(body), "{\"id\":\"%s\",\"snippet\":{\"textOriginal\":\"%s\"}}", commentId, esc);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_put_json_auth("https://www.googleapis.com/youtube/v3/comments?part=snippet",
                          "WiiTube/" APPVERSION, tok, body, resp, 8192, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && status == 200) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Edit failed (HTTP %u). You can only edit your own comment.", (unsigned)status);
    return false;
}

bool YouTubeOAuthReplyComment(const char *parentId, const char *text, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!parentId || !parentId[0] || !text || !text[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Missing comment ID or reply text.");
        return false;
    }
    const char *tok = comment_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in with Enable Comments first.");
        return false;
    }
    char esc[512];
    yt_json_escape_copy(text, esc, sizeof(esc));
    char body[768];
    snprintf(body, sizeof(body), "{\"snippet\":{\"parentId\":\"%s\",\"textOriginal\":\"%s\"}}", parentId, esc);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/comments?part=snippet",
                          "WiiTube/" APPVERSION, "application/json", tok, body, resp, 8192, true, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && (status == 200 || status == 201)) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Reply failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthDeleteComment(const char *commentId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!commentId || !commentId[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Missing comment ID.");
        return false;
    }
    const char *tok = comment_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in with Enable Comments first.");
        return false;
    }
    char url[256];
    snprintf(url, sizeof(url), "https://www.googleapis.com/youtube/v3/comments?id=%s", commentId);
    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_delete_auth(url, "WiiTube/" APPVERSION, tok, resp, 4096, &status);
    (void)n;
    mem2_free(resp, MEM2_OTHER);
    if (status == 204 || status == 200) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Delete failed (HTTP %u). You can only delete your own comment.", (unsigned)status);
    return false;
}

bool YouTubeOAuthSubscribe(const char *channelId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!channelId || strlen(channelId) < 10)
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid channel ID.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in to subscribe.");
        return false;
    }
    char body[256];
    snprintf(body, sizeof(body),
        "{\"snippet\":{\"resourceId\":{\"kind\":\"youtube#channel\",\"channelId\":\"%s\"}}}", channelId);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/subscriptions?part=snippet",
                          "WiiTube/" APPVERSION, "application/json", tok, body, resp, 8192, true, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && (status == 200 || status == 201)) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Subscribe failed (HTTP %u).", (unsigned)status);
    return false;
}


static int g_ytUnreadNotifs = 0;


int YouTubeFetchRecentReleases(YTReleaseItem *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;
    u32 status = 0;
    u32 n = http_get_auth(
        "https://api.github.com/repos/aidaninvents/WiiTube/releases?per_page=10",
        "WiiTube/" APPVERSION, NULL, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    int cnt = 0;
    const char *p = resp;
    const char *end = resp + n;
    while (cnt < max_out && (p = strstr(p, "\"tag_name\"")) != NULL && p < end)
    {
        const char *next = strstr(p + 10, "\"tag_name\"");
        const char *iend = next ? next : end;
        YTReleaseItem item;
        memset(&item, 0, sizeof(item));
        json_find_string(p, iend, "tag_name", item.tag, sizeof(item.tag));
        /* Find first .zip browser_download_url in this release */
        const char *ap = p;
        while ((ap = strstr(ap, "\"browser_download_url\"")) != NULL && ap < iend)
        {
            char u[256] = {0};
            json_find_string(ap, iend, "browser_download_url", u, sizeof(u));
            if (u[0] && strstr(u, ".zip"))
            {
                strncpy(item.dlUrl, u, sizeof(item.dlUrl) - 1);
                break;
            }
            ap += 22;
        }
        if (item.tag[0] && item.dlUrl[0] && strcmp(item.tag, "Pre-release") != 0)
        {
            item.isLatest = (cnt == 0);
            out[cnt++] = item;
        }
        p = iend;
    }
    mem2_free(resp, MEM2_OTHER);
    return cnt;
}

int YouTubeGetUnreadNotificationCount(void)
{
    return g_ytUnreadNotifs;
}

static bool wt_load_seen_video(const char *channelId, char *outVid, size_t outCap)
{
    if (!channelId || !channelId[0] || !outVid || outCap < 2) return false;
    outVid[0] = 0;
    const char *dir = wt_wiitube_dir();
    if (!dir) return false;
    char path[96];
    snprintf(path, sizeof(path), "%s/seen_subs.cfg", dir);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[128];
    bool found = false;
    while (fgets(line, sizeof(line), f))
    {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcmp(line, channelId) == 0)
        {
            char *v = eq + 1;
            size_t vl = strlen(v);
            while (vl > 0 && (v[vl - 1] == '\r' || v[vl - 1] == '\n' || v[vl - 1] == ' ')) v[--vl] = 0;
            strncpy(outVid, v, outCap - 1);
            outVid[outCap - 1] = 0;
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}

void YouTubeMarkChannelSeen(const char *channelId, const char *videoId)
{
    if (!channelId || !channelId[0] || !videoId || !videoId[0]) return;
    const char *dir = wt_wiitube_dir();
    if (!dir) return;
    wt_safe_mkdir(dir);
    char path[96];
    snprintf(path, sizeof(path), "%s/seen_subs.cfg", dir);

    char ids[32][32];
    char vids[32][16];
    int n = 0;
    FILE *f = fopen(path, "r");
    if (f)
    {
        char line[128];
        while (n < 32 && fgets(line, sizeof(line), f))
        {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char *v = eq + 1;
            size_t vl = strlen(v);
            while (vl > 0 && (v[vl - 1] == '\r' || v[vl - 1] == '\n' || v[vl - 1] == ' ')) v[--vl] = 0;
            strncpy(ids[n], line, 31); ids[n][31] = 0;
            strncpy(vids[n], v, 15); vids[n][15] = 0;
            n++;
        }
        fclose(f);
    }
    bool updated = false;
    for (int i = 0; i < n; i++)
    {
        if (strcmp(ids[i], channelId) == 0)
        {
            strncpy(vids[i], videoId, 15); vids[i][15] = 0;
            updated = true;
            break;
        }
    }
    if (!updated && n < 32)
    {
        strncpy(ids[n], channelId, 31); ids[n][31] = 0;
        strncpy(vids[n], videoId, 15); vids[n][15] = 0;
        n++;
    }
    f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < n; i++)
        fprintf(f, "%s=%s\n", ids[i], vids[i]);
    fclose(f);
    if (g_ytUnreadNotifs > 0) g_ytUnreadNotifs--;
}

int YouTubeOAuthGetSubscribedChannels(YTSubscriptionChannel *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) { g_ytUnreadNotifs = 0; return 0; }

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;
    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/subscriptions?part=snippet&mine=true&maxResults=12",
        "WiiTube/" APPVERSION, tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    int cnt = 0;
    const char *p = resp;
    const char *end = resp + n;
    while (cnt < max_out && cnt < 12 && (p = strstr(p, "\"snippet\"")) != NULL && p < end)
    {
        const char *next = strstr(p + 9, "\"snippet\"");
        const char *iend = next ? next : end;
        YTSubscriptionChannel *c = &out[cnt];
        memset(c, 0, sizeof(*c));
        json_find_string(p, iend, "title", c->title, sizeof(c->title));
        const char *rid = strstr(p, "\"resourceId\"");
        if (rid && rid < iend)
            json_find_string(rid, iend, "channelId", c->channelId, sizeof(c->channelId));
        const char *th = strstr(p, "\"thumbnails\"");
        if (th && th < iend)
            json_find_string(th, iend, "url", c->avatarUrl, sizeof(c->avatarUrl));
        if (c->channelId[0]) cnt++;
        p = iend;
    }
    mem2_free(resp, MEM2_OTHER);

    /* Check latest upload for each channel (first 8 to keep load fast) to set unread dot */
    int unread = 0;
    YTVideoCard tmp;
    YTChannelInfo dummy;
    for (int i = 0; i < cnt && i < 8; i++)
    {
        memset(&tmp, 0, sizeof(tmp));
        memset(&dummy, 0, sizeof(dummy));
        if (YouTubeGetChannelTabCards(&dummy, out[i].channelId, 1, &tmp, 1) > 0 && tmp.videoId[0])
        {
            strncpy(out[i].latestVideoId, tmp.videoId, sizeof(out[i].latestVideoId) - 1);
            strncpy(out[i].latestTitle, tmp.title, sizeof(out[i].latestTitle) - 1);
            char seen[16] = {0};
            wt_load_seen_video(out[i].channelId, seen, sizeof(seen));
            if (strcmp(seen, out[i].latestVideoId) != 0)
            {
                out[i].hasNew = true;
                unread++;
            }
        }
    }
    g_ytUnreadNotifs = unread;
    return cnt;
}

int YouTubeOAuthGetSubscriptionsFeed(YTVideoCard *out, int max_out)
{
    if (!out || max_out <= 0) return 0;
    const char *tok = oauth_active_token();
    if (!tok || !tok[0]) return 0;

    char *resp = (char *)mem2_malloc(65536, MEM2_OTHER);
    if (!resp) return 0;
    u32 status = 0;
    u32 n = http_get_auth(
        "https://www.googleapis.com/youtube/v3/subscriptions?part=snippet&mine=true&maxResults=20",
        "WiiTube/" APPVERSION, tok, resp, 65536, &status);
    if (n == 0 || status != 200)
    {
        mem2_free(resp, MEM2_OTHER);
        return 0;
    }

    char chIds[20][32];
    char chNames[20][64];
    int chCount = 0;
    const char *p = resp;
    const char *end = resp + n;
    while (chCount < 20 && (p = strstr(p, "\"snippet\"")) != NULL && p < end)
    {
        const char *next = strstr(p + 9, "\"snippet\"");
        const char *iend = next ? next : end;
        memset(chIds[chCount], 0, sizeof(chIds[0]));
        memset(chNames[chCount], 0, sizeof(chNames[0]));
        json_find_string(p, iend, "title", chNames[chCount], sizeof(chNames[0]));
        const char *rid = strstr(p, "\"resourceId\"");
        if (rid && rid < iend)
            json_find_string(rid, iend, "channelId", chIds[chCount], sizeof(chIds[0]));
        if (chIds[chCount][0]) chCount++;
        p = iend;
    }
    mem2_free(resp, MEM2_OTHER);

    /* v1.1.9: No 3-video cap! Pull up to 10 videos per subscribed channel. */
    int total = 0;
    for (int i = 0; i < chCount && total < max_out; i++)
    {
        YTChannelInfo dummy;
        memset(&dummy, 0, sizeof(dummy));
        int want = max_out - total;
        if (want > 10) want = 10;
        int got = YouTubeGetChannelTabCards(&dummy, chIds[i], 1, out + total, want);
        if (got > 0) total += got;
    }

    /* Mix in creators/videos you might like based on your subscriptions if room remains */
    if (total < max_out && chCount > 0 && chNames[0][0])
    {
        int rem = max_out - total;
        YTVideoCard *rec = (YTVideoCard *)mem2_malloc(sizeof(YTVideoCard) * (size_t)rem, MEM2_OTHER);
        if (rec)
        {
            char rq[96];
            snprintf(rq, sizeof(rq), "%s", chNames[total % chCount]);
            int rg = YouTubeSearchCards(rq, rec, rem);
            for (int r = 0; r < rg && total < max_out; r++)
            {
                if (!rec[r].videoId[0] || rec[r].isChannel) continue;
                bool dup = false;
                for (int j = 0; j < total; j++)
                    if (strcmp(out[j].videoId, rec[r].videoId) == 0) { dup = true; break; }
                if (!dup) out[total++] = rec[r];
            }
            mem2_free(rec, MEM2_OTHER);
        }
    }
    return total;
}


/* =========================================================================
 * v1.1.0-beta1 additions:
 *   - Chapters parser
 *   - Resume Watching persistence (sd:/wiitube/resume.cfg)
 *   - Playlist CRUD (Create / Rename / Delete / Remove item)
 *   - Comment Rating (best-effort)
 *   - Search Suggestions / Autocomplete
 *   - Backend Health Check (Railway / RiiTube / Live Tunnel)
 *   - Offline Metadata Cache (sd:/wiitube/cache_<tag>.dat)
 *   - Configurable Live Base URL (live.wiitube.org -> fallback tunnel)
 * ========================================================================= */

static int parse_ts_token(const char *s, int *consumed)
{
    if (!s || !isdigit((unsigned char)s[0])) return -1;
    int vals[3] = {0, 0, 0};
    int parts = 0;
    const char *p = s;
    while (parts < 3)
    {
        if (!isdigit((unsigned char)*p)) break;
        int v = 0;
        int d = 0;
        while (isdigit((unsigned char)*p) && d < 3)
        {
            v = v * 10 + (*p - '0');
            p++;
            d++;
        }
        vals[parts++] = v;
        if (*p == ':') p++;
        else break;
    }
    if (parts < 2) return -1;
    if (parts == 2 && vals[1] >= 60) return -1;
    if (parts == 3 && (vals[1] >= 60 || vals[2] >= 60)) return -1;
    if (consumed) *consumed = (int)(p - s);
    if (parts == 2) return vals[0] * 60 + vals[1];
    return vals[0] * 3600 + vals[1] * 60 + vals[2];
}

int YouTubeParseChapters(const char *desc, YTChapter *out, int max_out)
{
    if (!desc || !out || max_out <= 0) return 0;
    int count = 0;
    const char *p = desc;
    while (*p && count < max_out)
    {
        const char *lineEnd = strchr(p, '\n');
        if (!lineEnd) lineEnd = p + strlen(p);
        const char *q = p;
        while (q < lineEnd && (*q == ' ' || *q == '\t' || *q == '-' || *q == '[' || *q == '(')) q++;
        int used = 0;
        int secs = parse_ts_token(q, &used);
        if (secs >= 0 && used > 0)
        {
            const char *t = q + used;
            while (t < lineEnd && (*t == ' ' || *t == '\t' || *t == '-' || *t == ':' || *t == ']' || *t == ')')) t++;
            size_t len = (size_t)(lineEnd - t);
            while (len > 0 && (t[len - 1] == '\r' || t[len - 1] == ' ' || t[len - 1] == '\t')) len--;
            if (len > 0)
            {
                if (len >= sizeof(out[count].title)) len = sizeof(out[count].title) - 1;
                out[count].seconds = secs;
                memcpy(out[count].title, t, len);
                out[count].title[len] = 0;
                count++;
            }
        }
        p = (*lineEnd == '\n') ? (lineEnd + 1) : lineEnd;
    }
    return count;
}

static const char *wt_resume_path()
{
    const char *d = wt_wiitube_dir();
    if (d && d[0] == 's' && d[2] == '1') return "sd1:/wiitube/resume.cfg";
    if (d && d[0] == 'u') return "usb1:/wiitube/resume.cfg";
    return "sd:/wiitube/resume.cfg";
}

void YouTubeSaveResumePos(const char *videoId, int seconds)
{
    if (!videoId || strlen(videoId) != 11) return;
    const char *dir = wt_wiitube_dir();
    if (!dir) return;
    wt_safe_mkdir(dir);
    char ids[64][16];
    int secs[64];
    int n = 0;
    FILE *f = fopen(wt_resume_path(), "r");
    if (f)
    {
        char line[64];
        while (n < 64 && fgets(line, sizeof(line), f))
        {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            if (strlen(line) != 11) continue;
            strncpy(ids[n], line, 15);
            ids[n][15] = 0;
            secs[n] = atoi(eq + 1);
            n++;
        }
        fclose(f);
    }

    int found = -1;
    for (int i = 0; i < n; i++)
    {
        if (strcmp(ids[i], videoId) == 0) { found = i; break; }
    }
    if (seconds <= 10)
    {
        if (found >= 0)
        {
            for (int i = found; i < n - 1; i++) { strcpy(ids[i], ids[i + 1]); secs[i] = secs[i + 1]; }
            n--;
        }
    }
    else if (found >= 0)
    {
        secs[found] = seconds;
    }
    else if (n < 64)
    {
        strncpy(ids[n], videoId, 15);
        ids[n][15] = 0;
        secs[n] = seconds;
        n++;
    }
    else
    {
        for (int i = 0; i < 63; i++) { strcpy(ids[i], ids[i + 1]); secs[i] = secs[i + 1]; }
        strncpy(ids[63], videoId, 15);
        ids[63][15] = 0;
        secs[63] = seconds;
    }

    f = fopen(wt_resume_path(), "w");
    if (f)
    {
        for (int i = 0; i < n; i++) fprintf(f, "%s=%d\n", ids[i], secs[i]);
        fclose(f);
    }
}

int YouTubeGetResumePos(const char *videoId)
{
    if (!videoId || strlen(videoId) != 11) return 0;
    FILE *f = fopen(wt_resume_path(), "r");
    if (!f) return 0;
    char line[64];
    int res = 0;
    while (fgets(line, sizeof(line), f))
    {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcmp(line, videoId) == 0)
        {
            res = atoi(eq + 1);
            break;
        }
    }
    fclose(f);
    return res > 0 ? res : 0;
}

bool YouTubeOAuthCreatePlaylist(const char *title, char *outId, size_t idCap, char *outErr, size_t errCap)
{
    if (outId && idCap) outId[0] = 0;
    if (outErr && errCap) outErr[0] = 0;
    if (!title || !title[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Playlist title is empty.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in to manage playlists.");
        return false;
    }
    char esc[256];
    json_escape(title, esc, sizeof(esc));
    char body[384];
    snprintf(body, sizeof(body),
        "{\"snippet\":{\"title\":\"%s\"},\"status\":{\"privacyStatus\":\"private\"}}", esc);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_post_raw("https://www.googleapis.com/youtube/v3/playlists?part=snippet,status",
                          "WiiTube/" APPVERSION, "application/json", tok, body, resp, 8192, true, &status);
    if (n > 0 && (status == 200 || status == 201))
    {
        if (outId && idCap) json_find_string(resp, resp + n, "id", outId, idCap);
        mem2_free(resp, MEM2_OTHER);
        return true;
    }
    mem2_free(resp, MEM2_OTHER);
    if (outErr && errCap) snprintf(outErr, errCap, "Create failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthRenamePlaylist(const char *playlistId, const char *newTitle, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!playlistId || !playlistId[0] || !newTitle || !newTitle[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid playlist ID or title.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in to rename playlists.");
        return false;
    }
    char esc[256];
    json_escape(newTitle, esc, sizeof(esc));
    char body[384];
    snprintf(body, sizeof(body),
        "{\"id\":\"%s\",\"snippet\":{\"title\":\"%s\"}}", playlistId, esc);
    char *resp = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    u32 n = http_put_json_auth("https://www.googleapis.com/youtube/v3/playlists?part=snippet",
                               "WiiTube/" APPVERSION, tok, body, resp, 8192, &status);
    mem2_free(resp, MEM2_OTHER);
    if (n > 0 && status == 200) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Rename failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthDeletePlaylist(const char *playlistId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!playlistId || !playlistId[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid playlist ID.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in to delete playlists.");
        return false;
    }
    char url[256];
    snprintf(url, sizeof(url), "https://www.googleapis.com/youtube/v3/playlists?id=%s", playlistId);
    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    http_delete_auth(url, "WiiTube/" APPVERSION, tok, resp, 4096, &status);
    mem2_free(resp, MEM2_OTHER);
    if (status == 204 || status == 200) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Delete failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthRemoveFromPlaylist(const char *playlistItemId, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!playlistItemId || !playlistItemId[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Invalid item ID.");
        return false;
    }
    const char *tok = oauth_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Sign in to edit playlists.");
        return false;
    }
    char url[256];
    snprintf(url, sizeof(url), "https://www.googleapis.com/youtube/v3/playlistItems?id=%s", playlistItemId);
    char *resp = (char *)mem2_malloc(4096, MEM2_OTHER);
    if (!resp) return false;
    u32 status = 0;
    http_delete_auth(url, "WiiTube/" APPVERSION, tok, resp, 4096, &status);
    mem2_free(resp, MEM2_OTHER);
    if (status == 204 || status == 200) return true;
    if (outErr && errCap) snprintf(outErr, errCap, "Remove failed (HTTP %u).", (unsigned)status);
    return false;
}

bool YouTubeOAuthRateComment(const char *commentId, bool like, char *outErr, size_t errCap)
{
    if (outErr && errCap) outErr[0] = 0;
    if (!commentId || !commentId[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Missing comment ID.");
        return false;
    }
    const char *tok = comment_active_token();
    if (!tok || !tok[0])
    {
        if (outErr && errCap) snprintf(outErr, errCap, "Enable Comments sign-in first.");
        return false;
    }
    /* YouTube Data API v3 does not expose a public comment-like endpoint for third-party apps;
       keep a friendly response while preserving local UI toggle feedback. */
    (void)like;
    if (outErr && errCap) snprintf(outErr, errCap, "Liked locally (YouTube API limits remote comment likes).");
    return true;
}

int YouTubeFetchSearchSuggestions(const char *query, char out[][64], int max_out)
{
    if (!query || !query[0] || !out || max_out <= 0) return 0;
    char enc[192];
    url_encode(query, enc, sizeof(enc));
    char url[320];
    snprintf(url, sizeof(url),
        "https://suggestqueries.google.com/complete/search?client=firefox&ds=yt&q=%s", enc);
    char *buf = (char *)mem2_malloc(8192, MEM2_OTHER);
    if (!buf) return 0;
    u32 status = 0;
    u32 n = http_get_auth(url, "WiiTube/" APPVERSION, NULL, buf, 8192, &status);
    int cnt = 0;
    if (n > 0 && status == 200)
    {
        const char *arr = strstr(buf, ",[");
        if (arr)
        {
            const char *p = arr + 2;
            const char *end = strchr(p, ']');
            if (!end) end = buf + n;
            while (cnt < max_out && p < end)
            {
                const char *q1 = strchr(p, '"');
                if (!q1 || q1 >= end) break;
                const char *q2 = strchr(q1 + 1, '"');
                if (!q2 || q2 > end) break;
                size_t len = (size_t)(q2 - (q1 + 1));
                if (len > 0)
                {
                    if (len >= 63) len = 63;
                    memcpy(out[cnt], q1 + 1, len);
                    out[cnt][len] = 0;
                    cnt++;
                }
                p = q2 + 1;
            }
        }
    }
    mem2_free(buf, MEM2_OTHER);
    return cnt;
}

const char *YouTubeGetLiveBaseUrl()
{
    if (WiiSettings.ytLiveUrl[0])
        return WiiSettings.ytLiveUrl;
    return "https://live.wiitube.org";
}

void YouTubeCheckBackendHealth(YTBackendHealth *out)
{
    if (!out) return;
    out->railwayOk = false;
    out->riitubeOk = false;
    out->liveOk = false;
    char *buf = (char *)mem2_malloc(2048, MEM2_OTHER);
    if (!buf) return;
    u32 st = 0;
    char url[256];

    snprintf(url, sizeof(url), "%s/health",
        WiiSettings.ytProxyUrl[0] ? WiiSettings.ytProxyUrl : "https://wiitube-proxy-production.up.railway.app");
    if (http_get_auth(url, "WiiTube/" APPVERSION, NULL, buf, 2048, &st) > 0 && st == 200)
        out->railwayOk = true;

    st = 0;
    if (http_get_auth("http://riitube.rc24.xyz/", "WiiTube/" APPVERSION, NULL, buf, 2048, &st) > 0 && st > 0 && st < 500)
        out->riitubeOk = true;

    st = 0;
    snprintf(url, sizeof(url), "%s/health", YouTubeGetLiveBaseUrl());
    if (http_get_auth(url, "WiiTube/" APPVERSION, NULL, buf, 2048, &st) > 0 && st == 200)
        out->liveOk = true;

    mem2_free(buf, MEM2_OTHER);
}

void YouTubeSaveCardsCache(const char *tag, const YTVideoCard *cards, int count)
{
    if (!tag || !tag[0] || !cards || count <= 0) return;
    const char *dir = wt_wiitube_dir();
    if (!dir) return;
    wt_safe_mkdir(dir);
    char path[96];
    snprintf(path, sizeof(path), "%s/cache_%s.dat", dir, tag);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int magic = 0x57544331;
    fwrite(&magic, sizeof(int), 1, f);
    fwrite(&count, sizeof(int), 1, f);
    fwrite(cards, sizeof(YTVideoCard), (size_t)count, f);
    fclose(f);
}

int YouTubeLoadCardsCache(const char *tag, YTVideoCard *out, int max_out)
{
    if (!tag || !tag[0] || !out || max_out <= 0) return 0;
    const char *dir = wt_wiitube_dir();
    if (!dir) return 0;
    char path[96];
    snprintf(path, sizeof(path), "%s/cache_%s.dat", dir, tag);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    int magic = 0, count = 0;
    if (fread(&magic, sizeof(int), 1, f) != 1 || magic != 0x57544331) { fclose(f); return 0; }
    if (fread(&count, sizeof(int), 1, f) != 1 || count <= 0) { fclose(f); return 0; }
    if (count > max_out) count = max_out;
    int got = (int)fread(out, sizeof(YTVideoCard), (size_t)count, f);
    fclose(f);
    return got > 0 ? got : 0;
}

int YouTubeFetchCommentReplies(const char *parentId, YTComment *out, int max_out)
{
    if (!parentId || !parentId[0] || !out || max_out <= 0) return 0;
    const char *tok = comment_active_token();
    if (!tok || !tok[0]) tok = oauth_active_token();
    if (!tok || !tok[0]) return 0;

    char url[320];
    snprintf(url, sizeof(url),
        "https://www.googleapis.com/youtube/v3/comments?part=snippet&parentId=%s&maxResults=12&textFormat=plainText",
        parentId);
    char *buf = (char *)mem2_malloc(32768, MEM2_OTHER);
    if (!buf) return 0;
    u32 st = 0;
    u32 n = http_get_auth(url, "WiiTube/" APPVERSION, tok, buf, 32768, &st);
    int cnt = 0;
    if (n > 0 && st == 200)
    {
        const char *p = buf;
        const char *end = buf + n;
        while (cnt < max_out && (p = strstr(p, "\"youtube#comment\"")) != NULL && p < end)
        {
            const char *next = strstr(p + 18, "\"youtube#comment\"");
            const char *iend = next ? next : end;
            memset(&out[cnt], 0, sizeof(YTComment));
            json_find_string(p, iend, "id", out[cnt].commentId, sizeof(out[cnt].commentId));
            json_find_string(p, iend, "authorDisplayName", out[cnt].author, sizeof(out[cnt].author));
            json_find_string(p, iend, "textDisplay", out[cnt].text, sizeof(out[cnt].text));
            if (out[cnt].text[0]) cnt++;
            p = iend;
        }
    }
    mem2_free(buf, MEM2_OTHER);
    return cnt;
}
