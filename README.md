# Wii Tube

A dark, `www.youtube.com/tv`-inspired YouTube player for the Nintendo Wii — **no computer proxy required**.

- **Latest Release:** [Wii Tube 1.0.4.4](https://github.com/aidaninvents/WiiTube/releases/tag/v1.0.4.4)
- **Local PC Server:** Run `proxy\Start-WiiTube-Server.bat` on your PC for **full-length, uninterrupted H.264/AAC MP4 streaming** (plain HTTP, zero 1 MB cap, zero cloud-IP bot blocks!)
- **Optional Proxy Server:** `https://wiitube-proxy-production.up.railway.app` *(hosted on Railway; **Proxy Mode** defaults to `Off (Direct)` so videos never dead-end on cloud-IP `502`/`429` errors — switch to `Auto (Proxy->Direct)` or `Proxy Only` with your own self-hosted `proxy/` URL in Settings)*
- **Homebrew Browser (OSC):** [Submission PR #238](https://github.com/OpenShopChannel/Apps/pull/238) *(pending maintainer review)*
- **Repository:** https://github.com/aidaninvents/WiiTube
- **License:** GPL

---

## Features

- **Direct YouTube browsing & playback (no PC proxy):** Connects directly over TLS 1.2 (BearSSL 0.6) with a fast buffered reader, UDP DNS (`8.8.8.8` / `1.1.1.1` / `9.9.9.9`) + `net_gethostbyname` fallback, selectable video quality (`144p` / `240p` / `360p` / `480p`), and a 3-section rolling USB/SD temp video cache with automatic cleanup.
- **AAC audio support:** Routes YouTube DASH AAC (`itag=140`) straight to FFmpeg's `lavf` demuxer (with `MOV` fallback) and prefers original/default language audio over auto-dubbed tracks.
- **YouTube TV-inspired dark UI:** Matte dark stage, vertical left navigation rail, custom Wii Tube logo and Homebrew Channel icon (`128×48`), and crisp white focus bar with inverted black text & icons.
- **Custom category icons:** Home (*Recommended*), Fire (*Trending & Popular*), 8th note (*Music*), Controller (*Gaming*), TV (*Tech & Wii Homebrew*), and Play (*videos*).
- **Live 16:9 thumbnails:** Displays `mqdefault.jpg` video thumbnails beside the list as you browse.
- **Top-left Search:** Magnifying glass button opens the on-screen keyboard (`#7D7D7D` typing text) from any tab.
- **Top-right Sign In & Channel Profile:** Official Google OAuth 2.0 TV Device-Code sign-in (`google.com/device`). Once signed in, your **channel name** appears beside the top-right profile icon with two options: **Profile** (subscribers, views, videos, handle, bio) and **Sign Out**.
- **Settings → Version:** Displays Wii Tube version, console type (`Wii U (vWii)`, `Wii (RVL-001)`, `Wii (RVL-101 / Mini)`), System Menu version (`4.3U`, `4.3E`, etc.), IOS version, and upstream credit.
- **SD & USB compatible:** Works from SD (`sd1:/apps/wiitube/`) or FAT32 USB (`usb1:/apps/wiitube/`) via Homebrew Channel / IOS 58.

---

## Installation

1. Download **`WiiTube.zip`** from the [v1.0.4.4 Release](https://github.com/aidaninvents/WiiTube/releases/tag/v1.0.4.4).
2. Extract it to the root of your SD card or FAT32 USB drive so the files are at `apps/wiitube/boot.dol`, `icon.png`, and `meta.xml`.
3. Launch **Wii Tube** from the Homebrew Channel (or open `apps/wiitube/boot.dol` in **Dolphin Emulator**).

---

## Controls (Wii Remote)

- **Point + `A`:** Select item / button
- **`B`:** Go back / return to YouTube Home
- **Top-left magnifying glass:** Search YouTube
- **Top-right profile icon / channel name:** Sign In / Profile / Sign Out
- **Gear icon (left rail):** Settings *(open **Version** for console & system info)*

---

## Optional: YouTube TV Sign-In (`oauth.cfg`)

Wii Tube can browse and play public YouTube videos without signing in. To enable **Sign In** via `google.com/device`:

1. In [Google Cloud Console](https://console.cloud.google.com/), enable **YouTube Data API v3**.
2. Open **Google Auth Platform → Branding** *(or **APIs & Services → OAuth consent screen**)* and set the **App name** to `Wii Tube`.
3. Open **Google Auth Platform → Audience** and either add your email under **Test users** or click **Publish App** so any Google account can sign in.
4. Create an **OAuth 2.0 Client ID** of type **TVs and Limited Input devices**.
5. Copy `apps/wiitube/oauth.cfg.example` to `apps/wiitube/oauth.cfg` on your SD card (`sd1:/apps/wiitube/oauth.cfg`) or FAT32 USB drive (`usb1:/apps/wiitube/oauth.cfg`) and fill in your credentials:
   ```ini
   client_id=YOUR_CLIENT_ID.apps.googleusercontent.com
   client_secret=YOUR_CLIENT_SECRET
   ```
6. Select the **top-right profile icon** in Wii Tube, go to **`google.com/device`** on your phone or PC, enter the code shown on screen, and click **I Signed In**. Your `refresh_token` is saved automatically to `oauth.cfg`.

> **Note:** Official Google Cloud OAuth tokens authenticate YouTube Data API v3 requests (search and channel profile stats). Direct stream playback on YouTube's `googlevideo.com` endpoints is subject to YouTube's own server-side client/IP limits. Never commit your personal `oauth.cfg` to GitHub.

---

## Building from Source

Wii builds run via GitHub Actions (`.github/workflows/build.yml`) using `ghcr.io/extremscorner/libogc2:latest` and produce `apps/wiitube/boot.dol` and `WiiTube.zip`.

To trigger a build from GitHub CLI:
```sh
gh workflow run build.yml --ref master
```

---

## Changelog

### 1.0.4.4
- **Fixed `1.0.4.2` crash & missing UI on Home/Feeds:** `ShowYouTubeCardGrid()` now renders inside the main content area (`x=64, y=88`) keeping the entire top bar, Wii Tube logo, Search, Device Connect TV icon, Account `pfp`, grey line, and left icon-only rail **100% visible** — and pre-fetches thumbnails safely before attaching to `mainWindow` (never swapping `mainWindow`!).
- **Fixed `Check for Updates` hidden behind `Go back`:** repositioned `MenuSettings()` (`titleTxt` at `y=92`, `forkTxt` beside title, `optionBrowser` at `y=124` showing all 9 rows cleanly above `Go back`!).
- **Added `Test Server` button** in **Settings → Online Media** to ping the configured proxy `/health` endpoint and confirm full-length playback readiness.
- **Re-enabled `-10s` / `+10s` seek buttons** during playback of `/stream/` proxy MP4s (which support full `206 Partial Content` byte ranges).
- **Verified combined H.264 + 44.1 kHz stereo AAC-LC audio** on the local PC proxy server (`http://192.168.1.11:8080`, full 30.4 MB *Big Buck Bunny*).
- **Fixed `ShowDeviceConnectDialog`** to overlay safely on `mainWindow` without swapping `mainWindow`.

### 1.0.4.3
- Added **one-click local PC proxy server launcher** (`proxy/Start-WiiTube-Server.bat`) with automatic `ffmpeg` detection (`imageio-ffmpeg` fallback), 1 GB temp cache, 2-hour max duration, and threaded HTTP/1.1 keep-alive connections for **full-length, smooth WiiMC-SS-style playback** over your residential IP (no 1 MB cap, no cloud-IP bot blocks, no BearSSL overhead on LAN).
- Defaulted **Proxy Mode** to `Auto (Proxy->Direct)` with default server `http://192.168.1.11:8080` (configurable in **Settings → Online Media → Proxy Server**; automatically falls back to Direct if the PC server is offline).

### 1.0.4.2
- **GitHub Updater** (**Settings → Check for Updates**): checks GitHub Releases API for the latest Wii Tube version and compares against installed version (also fixed inline `Version` display in Settings).
- **Device Connect Remote upgrades** (`https://wiitube-proxy-production.up.railway.app/remote`): added **Pause / Play**, **-10s**, **+10s** buttons and a live status badge (`Loading onto Wii...` → `Playing video` → `Buffering...` → `Playing video` → `Video complete`).
- **Fixed Device Connect dialog overflow:** replaced overflowing single-line action text with a clean centered multi-line dialog (`TV Code: XXXX`).
- **Full-screen Channel Profile:** clicking **Profile** opens a full-screen channel page with your avatar, stats, bio, and clickable uploaded video cards (16:9 thumbnail sitting on top of title).
- **Navigation redesign & grey theme:** moved Media/Videos/Music/DVD/Settings compact icons next to the Wii Tube logo, placed the **Device Connect TV icon** at middle top, replaced the left rail with icon-only **Home**, **Fire**, **8th Note**, and **Controller** buttons that open card grids with thumbnails on top + view count + section heading, and replaced the red divider line and rail highlight with grey.

### 1.0.4.1
- **Real YouTube account profile picture (`pfp`):** fetches `snippet.thumbnails.default.url` from your signed-in YouTube channel and displays it in the top-right account button (restoring the default icon on Sign Out).
- **Wii Tube Device Connect (`yt://remote`):** generates a 4-digit TV code on the Wii paired with `https://wiitube-proxy-production.up.railway.app/remote`. Open that page on any phone browser, enter the code, pick/paste a YouTube video, and your phone displays **"Playing YouTube on TV"** while Wii Tube plays it on the Wii. *(Note: the official YouTube mobile app's "Link with TV code" button is restricted by Google's private Lounge API to certified Smart TV apps.)*

### 1.0.4
- Added public **Wii Tube Proxy Server** (`proxy/`, deployed on Railway at `https://wiitube-proxy-production.up.railway.app`) with full `206 Partial Content` byte-range streaming past 1 MB and `ffmpeg` `+faststart` remuxing.
- Added **Proxy Mode** (`On (Full Videos)` / `Off (Direct)`) and **Proxy Server** URL editor in **Settings → Online Media**.
- Extended the **3-section USB/SD temp video cache** to cache `/stream/` MP4 URLs from the proxy while watching.
- Added configurable read timeout (`http_set_read_timeout_ms`) so uncached videos can finish preparing on the proxy without timing out prematurely.

### 1.0.3
- Added **Video Quality** setting in **Settings → Online Media** (`144p (Longest)`, `240p (Low)`, `360p (Balanced)`, `480p (High)`) to pick lower resolutions for smoother Wii decode and longer playback per MB.
- Added **Temp Video Cache** (`USB/SD (3-Section)` / `Off (RAM Stream)`) that downloads streams in 3 progressive sections to a temporary file on `usb1:/apps/wiitube/cache/` (or `sd1:/apps/wiitube/cache/` fallback) in the background while watching, and automatically deletes the temp file when playback stops or exits.
- Extended `Online Cache Fill %` to also apply to `https://` streams (not only `http://` / `mms://`).

### 1.0.2
- Fixed `Missing oauth.cfg` on real Wii & USB by adding `sd1:/`, `usb1:/`, and `usb2:/` mount path lookups.
- Added `9.9.9.9` UDP DNS and `net_gethostbyname` router/ISP fallback for DNS reliability.
- Added **Settings → Version** showing Wii Tube version, console type, System Menu version, and IOS.
- Added signed-in channel name beside top-right profile icon with **Profile** (subs, views, videos, bio) and **Sign Out** options.

### 1.0.1
- Added `audio/mp4`, `video/mp4`, `audio/x-m4a`, and `audio/aac` MIME routing (ignoring `; codecs=...`) and `DEMUXER_TYPE_LAVF_PREFERRED` / `MOV` fallback for YouTube DASH AAC (`itag=140`).
- Preferred original/default language audio (`audioIsDefault`) over auto-dubbed tracks.

### 1.0.0
- First full release of Wii Tube.
- Direct BearSSL TLS 1.2 YouTube InnerTube browsing & playback with zero computer proxy.
- Bounded 1 MB `Range 206` chunk streaming for `googlevideo.com` adaptive H.264/AAC streams.
- Live 16:9 `mqdefault.jpg` thumbnails beside video lists.
- Official Google OAuth 2.0 TV Device-Code sign-in (`google.com/device`) via top-right profile button.
- Top-left magnifying glass Search with `#7D7D7D` on-screen keyboard typing text.
- Custom Wii Tube branding, dark YouTube TV UI, custom category icons, and white inverted focus bar.
