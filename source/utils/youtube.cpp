/*
 * Wii Tube - Direct YouTube InnerTube client (no computer proxy required).
 * Uses BearSSL TLS 1.2 via http_post_json() directly against www.youtube.com.
 */

#include "youtube.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <gccore.h>

#include "http.h"
#include "filebrowser.h"
#include "mem2_manager.h"
#include "menu.h"

#define YT_SEARCH_URL "https://www.youtube.com/youtubei/v1/search?prettyPrint=false"
#define YT_PLAYER_URL "https://www.youtube.com/youtubei/v1/player?prettyPrint=false"
#define YT_ANDROID_UA "com.google.android.youtube/20.10.38 (Linux; U; Android 14) gzip"
#define YT_WEB_UA     "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36"

#define YT_MAX_RESPONSE (1024 * 1024)
#define YT_MAX_RESULTS  25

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

    add_yt_entry("yt://feed/popular trending videos 2026", "Recommended", TYPE_FOLDER, ICON_FOLDER,
                 NULL, "Recommended videos from YouTube.", NULL);
    add_yt_entry("yt://feed/trending music videos", "Trending & Popular", TYPE_FOLDER, ICON_FOLDER,
                 NULL, "Popular videos on YouTube.", NULL);
    add_yt_entry("yt://feed/official music video", "Music", TYPE_FOLDER, ICON_FOLDER,
                 NULL, "Music videos and live performances.", NULL);
    add_yt_entry("yt://feed/nintendo gaming", "Gaming", TYPE_FOLDER, ICON_FOLDER,
                 NULL, "Gaming videos and highlights.", NULL);
    add_yt_entry("yt://feed/wii homebrew", "Tech & Wii Homebrew", TYPE_FOLDER, ICON_FOLDER,
                 NULL, "Wii homebrew demos and tech videos.", NULL);
    add_yt_entry("yt://watch/aqz-KE-bpKQ", "Big Buck Bunny (Test Stream)", TYPE_FILE, ICON_PLAY,
                 "https://i.ytimg.com/vi/aqz-KE-bpKQ/hqdefault.jpg",
                 "Quick H.264/AAC playback test (Blender Foundation).", "9:56");
    add_yt_entry("yt://watch/jNQXAC9IVRw", "Me at the zoo (Test Stream)", TYPE_FILE, ICON_PLAY,
                 "https://i.ytimg.com/vi/jNQXAC9IVRw/hqdefault.jpg",
                 "Short H.264/AAC playback test.", "0:19");
    browser.selIndex = browser.first;
    browser.pageIndex = 0;
}

int YouTubeSearch(const char *query)
{
    if (!query || !query[0])
        return 0;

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
    add_yt_entry("yt://home", " .. (YouTube Home)", TYPE_FOLDER, ICON_FOLDER, NULL, NULL, NULL);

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

        char uri[64];
        snprintf(uri, sizeof(uri), "yt://watch/%s", vid);
        char thumb[96];
        snprintf(thumb, sizeof(thumb), "https://i.ytimg.com/vi/%s/hqdefault.jpg", vid);

        add_yt_entry(uri, title, TYPE_FILE, ICON_PLAY, thumb,
                     author[0] ? author : "YouTube", dur[0] ? dur : NULL);
        added++;
    }

    mem2_free(resp, MEM2_OTHER);
    browser.selIndex = browser.first;
    browser.pageIndex = 0;
    return added;
}

static int video_itag_score(int itag)
{
    /* Prefer 360p H.264 (smooth on Wii CPU), then 240p, 480p, 144p */
    switch (itag)
    {
        case 18:  return 1000; /* progressive 360p H.264+AAC */
        case 22:  return 900;  /* progressive 720p H.264+AAC */
        case 134: return 800;  /* adaptive 360p H.264 */
        case 133: return 700;  /* adaptive 240p H.264 */
        case 135: return 650;  /* adaptive 480p H.264 */
        case 160: return 500;  /* adaptive 144p H.264 */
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
