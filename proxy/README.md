# Wii Tube Public Proxy Server

Lightweight HTTP/HTTPS streaming backend for **Wii Tube** (and WiiMC-compatible XML clients).

## Endpoints
- `GET /health` — health check JSON
- `GET /api/search?q=<query>&limit=20` — JSON search results
- `GET /api/stream?id=<videoId>&q=<0|1|2|3>` — prepares MP4 and returns `{streamUrl, contentLength, rangeSupported}`
- `GET /stream/<videoId>?q=<0|1|2|3>` — serves progressive H.264/AAC MP4 with full `206 Partial Content` byte-range support (`0=144p`, `1=240p`, `2=360p`, `3=480p`)
- `GET /wiimc/?q=<query>` — WiiMC-compatible XML listing

## Environment Variables
| Variable | Default | Purpose |
|---|---|---|
| `PORT` | `8080` | Listening port |
| `CACHE_DIR` | `/tmp/wiitube_cache` | Temp MP4 cache folder |
| `MAX_CACHE_MB` | `300` | Max temp cache size (oldest evicted) |
| `CACHE_TTL_SEC` | `900` | Auto-delete cached files after 15 minutes |
| `MAX_VIDEO_DURATION_SEC` | `1800` | Reject videos longer than 30 min |
| `RATE_LIMIT_PER_MIN` | `30` | Requests per minute per client IP |
