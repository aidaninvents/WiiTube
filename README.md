# Wii Tube

A dark, `www.youtube.com/tv`-inspired YouTube player for the Nintendo Wii — **no computer proxy required**.

- **Latest Release:** [Wii Tube 1.0.0](https://github.com/aidaninvents/WiiTube/releases/tag/v1.0.0)
- **Repository:** https://github.com/aidaninvents/WiiTube
- **License:** GPL

---

## Features

- **Direct YouTube browsing & playback (no PC proxy):** Connects directly over TLS 1.2 (BearSSL 0.6) with a fast buffered reader and bounded `Range 206` streaming for `googlevideo.com` adaptive H.264 video + AAC audio.
- **YouTube TV-inspired dark UI:** Matte dark stage, vertical left navigation rail, custom Wii Tube logo and Homebrew Channel icon, and crisp white focus bar with inverted black text & icons.
- **Custom category icons:** Home (*Recommended*), Fire (*Trending & Popular*), 8th note (*Music*), Controller (*Gaming*), TV (*Tech & Wii Homebrew*), and Play (*videos*).
- **Live 16:9 thumbnails:** Displays `mqdefault.jpg` video thumbnails beside the list as you browse.
- **Top-left Search:** Magnifying glass button opens the on-screen keyboard (`#7D7D7D` typing text) from any tab.
- **Top-right Sign In:** Official Google OAuth 2.0 TV Device-Code sign-in button (`google.com/device`) with a green signed-in indicator dot.

---

## Installation

1. Download **`WiiTube.zip`** from the [v1.0.0 Release](https://github.com/aidaninvents/WiiTube/releases/tag/v1.0.0).
2. Extract it to the root of your SD card or USB drive so the files are at `apps/wiitube/boot.dol`, `icon.png`, and `meta.xml`.
3. Launch **Wii Tube** from the Homebrew Channel (or open `apps/wiitube/boot.dol` in **Dolphin Emulator**).

---

## Controls (Wii Remote)

- **Point + `A`:** Select item / button
- **`B`:** Go back / return to YouTube Home
- **Top-left magnifying glass:** Search YouTube
- **Top-right profile icon:** Sign In / Sign Out
- **Gear icon (left rail):** Settings

---

## Optional: YouTube TV Sign-In (`oauth.cfg`)

Wii Tube can browse and play public YouTube videos without signing in. To enable **Sign In** via `google.com/device`:

1. In [Google Cloud Console](https://console.cloud.google.com/), enable **YouTube Data API v3**.
2. Open **Google Auth Platform → Branding** *(or **APIs & Services → OAuth consent screen**)* and set the **App name** to `Wii Tube`.
3. Open **Google Auth Platform → Audience** and either add your email under **Test users** or click **Publish App** so any Google account can sign in.
4. Create an **OAuth 2.0 Client ID** of type **TVs and Limited Input devices**.
5. Copy `apps/wiitube/oauth.cfg.example` to `sd:/apps/wiitube/oauth.cfg` (or `usb:/apps/wiitube/oauth.cfg`) and fill in your credentials:
   ```ini
   client_id=YOUR_CLIENT_ID.apps.googleusercontent.com
   client_secret=YOUR_CLIENT_SECRET
   ```
6. Select the **top-right profile icon** in Wii Tube, go to **`google.com/device`** on your phone or PC, enter the code shown on screen, and click **I Signed In**. Your `refresh_token` is saved automatically to `oauth.cfg`.

> **Note:** Official Google Cloud OAuth tokens authenticate YouTube Data API v3 requests (search/metadata). Direct stream availability on YouTube's playback endpoints may still depend on YouTube's own client and network/IP policies. Never commit your personal `oauth.cfg` to GitHub.

---

## Building from Source

Wii builds run via GitHub Actions (`.github/workflows/build.yml`) using `ghcr.io/extremscorner/libogc2:latest` and produce `apps/wiitube/boot.dol` and `WiiTube.zip`.

To trigger a build from GitHub CLI:
```sh
gh workflow run build.yml --ref master
```

---

## Changelog

### 1.0.0
- First full release of Wii Tube.
- Direct BearSSL TLS 1.2 YouTube InnerTube browsing & playback with zero computer proxy.
- Bounded 1 MB `Range 206` chunk streaming for `googlevideo.com` adaptive H.264/AAC streams.
- Live 16:9 `mqdefault.jpg` thumbnails beside video lists.
- Official Google OAuth 2.0 TV Device-Code sign-in (`google.com/device`) via top-right profile button.
- Top-left magnifying glass Search with `#7D7D7D` on-screen keyboard typing text.
- Custom Wii Tube branding, dark YouTube TV UI, custom category icons, and white inverted focus bar.
