# Wii Tube

A YouTube TV-inspired homebrew app that lets you browse and watch YouTube on a Nintendo Wii. It works right out of the box without needing a PC, though you can optionally pair it with a local computer proxy for smoother, full-length streaming.

## Screenshots

| Video Options (v1.0.7) | Split-Screen Comments (v1.0.7) | Zero-`oauth.cfg` Sign-In (v1.0.7) |
| :---: | :---: | :---: |
| ![Wii Tube 1.0.7 Video Options](docs/screenshots/v107_video_options.png) | ![Wii Tube 1.0.7 Split-Screen Comments](docs/screenshots/v107_comments_split.png) | ![Wii Tube 1.0.7 Sign-In Pairing](docs/screenshots/v107_pairing.png) |

| In-Player Options (v1.0.7) | Video Description (v1.0.7) | Like Confirmation (v1.0.7) |
| :---: | :---: | :---: |
| ![Wii Tube 1.0.7 Player Options](docs/screenshots/v107_player_options.png) | ![Wii Tube 1.0.7 Video Description](docs/screenshots/v107_description.png) | ![Wii Tube 1.0.7 Liked](docs/screenshots/v107_liked.png) |

| Home & Recommended (v1.0.6) | Player & Private Watch Later (v1.0.6) |
| :---: | :---: |
| ![Wii Tube 1.0.6 Home](docs/screenshots/v106_home.png) | ![Wii Tube 1.0.6 Watch Later](docs/screenshots/v106_watch_later.jpg) |

| Recommended Feed (v1.0.6.x) | Search & Channels (v1.0.6.x) |
| :---: | :---: |
| ![Wii Tube 1.0.6.x Recommended](docs/screenshots/v106x_recommended.jpg) | ![Wii Tube 1.0.6.x Search](docs/screenshots/v106x_search.jpg) |

| Channel Home (v1.0.6.x) | Channel Posts (v1.0.6.x) | Channel Bio (v1.0.6.x) |
| :---: | :---: | :---: |
| ![Wii Tube 1.0.6.x Channel Home](docs/screenshots/v106x_channel_home.jpg) | ![Wii Tube 1.0.6.x Channel Posts](docs/screenshots/v106x_channel_posts.jpg) | ![Wii Tube 1.0.6.x Channel Bio](docs/screenshots/v106x_channel_bio.png) |

## Key Highlights

* **Direct or Proxied Playback:** Connects directly to YouTube over TLS 1.2 with selectable quality (`144p`–`480p`), AAC audio support, and a temporary USB/SD video cache that cleans itself up. For full-length, uninterrupted streams (without 1 MB caps or cloud-IP bot blocks), you can run the included one-click local PC server (`proxy\Start-WiiTube-Server.bat`).
* **YouTube TV Interface:** Features a sleek dark layout with a left icon rail (Home, Trending, Music, Gaming), live 16:9 thumbnails, an on-screen search keyboard, and Wii Remote pointer controls.
* **Phone Remote ("Device Connect"):** Pairs with a web remote using a 4-digit TV code so you can send videos, pause/play, and seek right from your phone's browser.
* **Zero-`oauth.cfg` Sign-In & Direct Commenting:** Browse without an account, or tap **Sign In** on the Wii to pair once using a 6-letter code on your phone/PC — no `oauth.cfg` or Google Cloud project required!

## Getting Started

1. Download **`WiiTube.zip`** from the [v1.0.9 GitHub release](https://github.com/aidaninvents/WiiTube/releases/tag/v1.0.9).
2. Extract it to the root of your SD card or FAT32 USB drive (`apps/wiitube/`).
3. Launch it from the Homebrew Channel (or Dolphin Emulator). (we’re fixing the ai stuff and rewriting the mds)

## How to Sign In & Comment (No `oauth.cfg` Needed!)

1. Open **Wii Tube v1.0.9+** on your Wii or Dolphin.
2. Click the **Account / Profile** icon in the top-right corner (or **Comment → Enable Comments** on any video).
3. Your Wii displays a **6-letter pairing code** and link:
   `https://wiitube-proxy-production.up.railway.app/oauth/start?code=XXXXXX`
4. Open that link on your phone or PC (or go to `/oauth/start` and type the 6-letter code) and sign in with Google.
5. Wait a moment — your Wii automatically connects, saves your session token to `sd:/apps/wiitube/oauth.cfg` so you stay signed in across reboots, and enables **full account access + direct commenting with emojis**!

> *(Legacy users with a custom TV Device `oauth.cfg` are still supported as a fallback, and you can sign out anytime from the Account menu.)*

## Changelog

* **v1.0.9:** Added **SponsorBlock Auto-Skip hook** (when enabled in **Settings → Online Media**, automatically seeks past sponsor segments via `YouTubeFetchSponsorBlock()` + `wiiSeekPos()`), **Subscriptions Feed** (`YouTubeOAuthGetSubscriptionsFeed()`, accessible via **Hub → Subscriptions Feed**), **Live Chat mode** (click `<<` in comments panel to toggle 6s vs 12s polling), and applied persistent **Theme Accent** to the Channel Page **`Subscribe`** button.
* **v1.0.8:** Added full **Comment Management** (`New` | `Reply` | `Edit` | `Del` backed by `http_delete_auth` `DELETE`, `PUT`, `POST`, and `commentId`/`authorId` from `/api/comments`), **Channel Page `Subscribe` button** (`YouTubeOAuthSubscribe()`), **persistent `settings.xml` options** (**Theme Accent**, **SponsorBlock Auto-Skip**, **Auto-Play Next Video**), **disabled-comments notice** (`"Comments are disabled."`), **Wii Remote `-`/`+` page shortcuts**, and fixed the `CreditsWindow()` / `GuiButton::Draw()` use-after-free crash (`0x8006b090`) plus zero-initialized `OptionList` in Settings.
* **v1.0.7:** Major release! Zero-`oauth.cfg` unified Google Sign-In via Railway pairing (one login for account + direct commenting), **Emoji + Quick-Reply Comment Composer**, **Split-Screen Comments Panel** (PFPs, likes, Top/Refresh, D-pad scroll, playback keeps running), hardened `/api/comments` with retry & Railway fallback, transparent **`Live` broadcast** & **`Posts` pen-on-square** left-rail icons, **Real Community Posts feed** with **poll percentage bars** & **side-by-side dual photos**, multiline **Channel About** formatting, **Theme Accent** presets in Settings (`Classic Blue`, `YouTube Red`, `Emerald`, `Purple`, `Gold`), **Wii Tube 1.0.7 Hub**, **Watch & Search History Manager**, **Quick-Search Dialog**, **Paginated Multi-Playlist Picker**, **Video Info & Diagnostics**, and live streams routed through Cloudflare Tunnel.
* **v1.0.6.4:** Added horizontal slide animation (`SCROLL_HORIZONTAL`) for long YouTube card titles, added a top-right **`...`** menu on every video thumbnail box (**See Description** with title/views/likes/description, **See Comments**, **Like Video** on real YouTube via OAuth, and **Comment** via on-screen keyboard), added all 4 options to the in-player **`...`** menu, and updated the greyscale `icon.png`.
* **v1.0.6.3:** Switched normal VOD playback to RiiTube (`http://riitube.rc24.xyz/video/wii/?q=`) for fast plain-HTTP full-length streaming, kept live streams routed through your proxy/Railway with TwitchWii-inspired HLS settings (`avc1` 30fps preference, `-live_start_index -3`, continuous timestamps), switched the live proxy muxer from MPEG-TS to Matroska with AAC-LC audio re-encoding (`-c:v copy -c:a aac`) to fix empty-header EOF errors, and skipped Download-Then-Play fallback on live HLS/MPEG-TS streams.
* **v1.0.6.2:** Added optional in-app **Install Channel Installer** (`Settings → Online Media`, installs `WiiTubeChannelInstaller.zip` alongside Wii Tube), **Load Captions (CC)** in the in-player `...` menu backed by `/api/captions` (matching `en`, `en-*`, and fallback tracks), **Watch & Search History** dialog in Settings (`sd:/wiitube/`), **Device Connect** queue (`Add to Queue` / `Up Next`) at `https://wiitube.org/remote`, `/api/sponsorblock` endpoint, 1-click home-PC relay launcher (`proxy/Start-WiiTube-Relay.bat`), `WiiTube-Debug` (`wiimc.elf`) CI artifact, and `sync-community.yml` concurrency lock.
* **v1.0.6.1:** Removed **Download to Storage Media** from the in-player `...` menu, changed the default proxy URL to the public Railway proxy (`https://wiitube-proxy-production.up.railway.app`), updated **Device Connect** pairing codes to `NNNN-lLlL` with the remote hosted at `https://wiitube.org/remote` (plus CORS support), fixed `tcp_connect()` handling of non-blocking `-EINPROGRESS` / `-120` connects, fixed the 15 MB `MAX_SIZE` cap blocking file downloads, and fixed `proxy/server.py` (`import tempfile`, `nodejs` + `yt-dlp[default]`, DASH/HLS support, `/best` fallback).
* **v1.0.6:** Fixed real-Wii playback freezes (removed the `Buffering...` popup/overlay, kept direct `/stream/` RAM cache, restored stock `5 MB` `MEM2_OTHER` with `>512 KB` HTTP buffers in `MEM2_BROWSER`, added Download-Then-Play fallback, required H.264 `avc1` in proxy), fixed **Download to Storage Media**, added **Save to Other Playlist** in the `...` menu, added private/unlisted uploads + **Edit Title** on your own Videos tab, added a **`+`** upload button next to your name for resumable `.mp4` uploads from USB/SD, and added real Wii USB keyboard typing (`-lwiikeyboard`).
* **v1.0.5.4:** Removed the `Buffering...` popup from `cache2.c` and the buffering overlay from `mplayer.c` so starting a video does not stall `progressthread`/`guithread` on real Wii hardware.
* **v1.0.5.3:** Disabled `yt_cache` on proxy `/stream/` URLs (matching `v1.0.0` so streams play straight through RAM cache without dual-socket or FAT32 stalls) and added an automatic Download-Then-Play fallback inside `LoadNewFile()` if streaming fails.
* **v1.0.5.2:** Restored the `1.0.4.6` playback path (progressive SD/USB `yt_cache` downloading for proxy `/stream/` MP4s, `0.2%` initial prefill, and stock `cache2.c` read chunk/sleep timing) and added an 8-second stall timeout so buffering never hangs forever on real Wii hardware.
* **v1.0.5.1:** Restored the stock `5 MB` `MEM2` layout (moving large HTTP raw buffers into the unused browser pool) to fix playback freezes on real Wii hardware, required H.264 video in the proxy so `144p` never falls back to AV1, and added horizontal scrolling for long channel names, subscriber counts, and video counts after a short pause.
* **v1.0.5:** Added infinite YouTube Shorts (using `shortsLockupViewModel` with view counts and no `2/2` cap), redesigned the full-screen Channel Page with 6 inline tabs (**Home / Videos / Shorts / Live / Playlists / Posts**) strictly scoped per channel ID, added a scrollable channel bio dialog, fixed channel avatar & Post thumbnail loading, fixed the `MEM2_OTHER` memory squeeze (`5 MB` → `7 MB`), added an in-player **`...`** menu (**Download to Storage Media**, **Save for Watch Later** synced to a real private YouTube playlist, and **Exit Video**), lowered live MPEG-TS startup latency, expanded left-rail hitboxes with **`Q` (`-`)** Search and **`E` (`+`)** Shorts shortcuts, and fixed the dangling grid title pointer.
* **v1.0.4.11:** Fixed `"Error loading file"` right after `10% → 50%` on live proxy streams by serving `HTTP/1.0` raw unchunked bytes from `proxy/server.py` (MPlayer/WiiMC on Wii does not decode `Transfer-Encoding: chunked`, which was prepending ASCII `8000\r\n` before the Matroska header), and updated the logo Credits screen to feature **Wii Tube** / `aidaninvents` at the top with upstream WiiMC-SS / WiiMC engine attribution below.
* **v1.0.4.10:** Rewrote the in-app updater to stage downloads into a sibling `wiitube_new` folder, copy `oauth.cfg`, `settings.xml`, `onlinemedia.xml`, and `restore_points`, atomically swap `apps/wiitube` → `wiitube_old` and `wiitube_new` → `apps/wiitube` (with rollback and a verified file-copy fallback if USB/FAT32 blocks folder rename), verify the final `boot.dol` size on disk before reporting success, and clean up `wiitube_old` automatically on next launch. Also throttled download progress bar redraws to whole-percent changes.
* **v1.0.4.9:** Added instant live proxy streaming (`ffmpeg -c copy -f matroska` piping after a single `extract_info()` call instead of downloading the whole MP4 first), tuned online initial prefill to `3%` (~240 KB) with a 60s `Auto` proxy cooldown, auto-loaded the **Recommended** feed on startup, routed **Device Connect** through the public HTTPS Railway relay (`https://wiitube-proxy-production.up.railway.app`) so phones can connect from any network, and added a full-screen pure black **`Loading...`** + percentage screen.
* **v1.0.4.8:** Fixed in-app update downloads failing on GitHub's 4,203-byte `Content-Security-Policy` redirect header (`tcp_readln()` now drains oversized header lines cleanly instead of aborting as 404), widened `http_request()` path/request buffers (`2048`/`4096`) and header limit (`64`), added case-insensitive `Content-Length:` and `:port` `Host:` handling, and surfaced `http_last_error()` on download errors.
* **v1.0.4.7:** Enabled H.264 deblock skipping automatically for `http:`/`https:` streams (defaulting `skipLoop` to on), fixed missed `https:` online-cache and restore-point checks in MPlayer, raised online stream initial prefill from `0.2%` to `10%`, fixed `low_cache_loop()` exiting early at `0%`, bumped cache read chunks to 32 KB and USB/SD background cache buffers to 32 KB / 128 KB flush, lowered `IOS_EAGAIN` retry sleeps to `2ms`, and preferred `≤30 fps` H.264+AAC MP4 streams in the proxy.
* **v1.0.4.6:** Fixed the "No HTTP reply" bug on plain HTTP proxy requests by handling non-blocking `EAGAIN` reads and sending `:port` in the `Host:` header, and added in-app update downloading to **Settings → Check for Updates** (safely downloads and extracts `boot.dol`, `icon.png`, and `meta.xml` without touching `oauth.cfg`).
* **v1.0.4.5:** Removed the duplicate text folder list from YouTube Home (since categories now live on the left icon rail and Device Connect is the centered TV icon), shrunk the top-bar icon hitboxes to `24×24` so they do not overlap, and removed the remaining red pixels from the grey divider line.
* **v1.0.4.4:** Fixed the Home/Feeds crash and missing UI elements, stopped the **Check for Updates** button from hiding behind **Go back** in Settings, added a **Test Server** button for proxies, re-enabled **-10s / +10s** seeking on proxied streams, and fixed the Device Connect popup overlay.
* **v1.0.4.3:** Added a one-click local PC proxy launcher (`Start-WiiTube-Server.bat`) with auto `ffmpeg` detection, a 1 GB temp cache, and support for full-length residential-IP streaming. Switched the default **Proxy Mode** to `Auto (Proxy->Direct)`.
* **v1.0.4.2:** Added a GitHub **Check for Updates** tool, playback controls (**Pause/Play**, **-10s**, **+10s**, live status) to the phone web remote, a full-screen Channel Profile with clickable uploads, and a redesigned grey UI theme with compact navigation icons.
* **v1.0.4.1:** Added real YouTube account profile pictures and introduced **Device Connect**, letting you pair a phone browser via a 4-digit TV code to cast videos to the Wii.
* **v1.0.4:** Introduced the optional public Railway proxy server for streaming past the 1 MB cap, along with **Proxy Mode** / URL settings and extended USB/SD caching for proxied MP4s.
* **v1.0.3:** Added selectable video quality (**144p–480p**), a 3-section rolling USB/SD temp video cache that auto-cleans on exit, and extended cache fill settings to `https://` streams.
* **v1.0.2:** Fixed `oauth.cfg` detection across SD and USB drives, improved DNS reliability with `9.9.9.9` and router fallbacks, added **Settings → Version** console info, and displayed the signed-in channel name with **Profile** / **Sign Out** options.
* **v1.0.1:** Added DASH AAC audio routing (preferring original/default language tracks over auto-dubbed audio).
* **v1.0.0:** Initial release featuring direct BearSSL TLS 1.2 YouTube browsing and playback (no PC needed), 1 MB chunked H.264/AAC streaming, live thumbnails, Google OAuth TV sign-in, on-screen search, and the dark YouTube TV-style UI.
