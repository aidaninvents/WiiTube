"""
Wii Tube Public Proxy Server

Lightweight HTTP/HTTPS backend for Wii Tube & WiiMC-compatible clients.
- Validates all video IDs strictly (no open URL relay / SSRF).
- Supports standard HTTP byte-range (206 Partial Content) streaming so
  Wii Tube's 3-section USB/SD temp cache can download full videos.
- Uses bounded temp disk caching + simple per-IP rate limiting to protect
  host bandwidth and storage.
- Does not include anti-bot bypasses, PO-token spoofing, or cookie scraping.
"""

import html
import os
import re
import subprocess
import threading
import time
from collections import defaultdict, deque
from pathlib import Path

from flask import Flask, Response, jsonify, request, send_file
import yt_dlp

app = Flask(__name__)

VIDEO_ID_RE = re.compile(r"^[A-Za-z0-9_-]{11}$")
QUALITY_MAX_HEIGHT = {
    "0": 144,
    "1": 240,
    "2": 360,
    "3": 480,
}

CACHE_DIR = Path(os.environ.get("CACHE_DIR", "/tmp/wiitube_cache"))
MAX_CACHE_BYTES = int(os.environ.get("MAX_CACHE_MB", "300")) * 1024 * 1024
CACHE_TTL_SEC = int(os.environ.get("CACHE_TTL_SEC", "900"))
MAX_VIDEO_DURATION_SEC = int(os.environ.get("MAX_VIDEO_DURATION_SEC", "1800"))
RATE_LIMIT_PER_MIN = int(os.environ.get("RATE_LIMIT_PER_MIN", "30"))

CACHE_DIR.mkdir(parents=True, exist_ok=True)

_cache_lock = threading.Lock()
_download_locks: dict[str, threading.Lock] = {}
_rate_lock = threading.Lock()
_rate_hits: dict[str, deque[float]] = defaultdict(deque)


def _client_ip() -> str:
    fwd = request.headers.get("X-Forwarded-For", "")
    if fwd:
        return fwd.split(",")[0].strip()
    return request.remote_addr or "unknown"


def _rate_limited(ip: str) -> bool:
    now = time.time()
    cutoff = now - 60.0
    with _rate_lock:
        q = _rate_hits[ip]
        while q and q[0] < cutoff:
            q.popleft()
        if len(q) >= RATE_LIMIT_PER_MIN:
            return True
        q.append(now)
    return False


def _cleanup_cache() -> None:
    now = time.time()
    with _cache_lock:
        files = []
        total = 0
        for p in CACHE_DIR.glob("*.mp4"):
            try:
                st = p.stat()
            except OSError:
                continue
            if now - st.st_mtime > CACHE_TTL_SEC:
                try:
                    p.unlink()
                except OSError:
                    pass
                continue
            files.append((st.st_mtime, st.st_size, p))
            total += st.st_size

        # Evict oldest if above MAX_CACHE_BYTES
        files.sort(key=lambda item: item[0])
        while total > MAX_CACHE_BYTES and files:
            _, sz, p = files.pop(0)
            try:
                p.unlink()
                total -= sz
            except OSError:
                pass


def _get_download_lock(key: str) -> threading.Lock:
    with _cache_lock:
        lock = _download_locks.get(key)
        if lock is None:
            lock = threading.Lock()
            _download_locks[key] = lock
        return lock


def _format_duration(seconds) -> str:
    if not seconds:
        return ""
    try:
        s = int(seconds)
    except (TypeError, ValueError):
        return ""
    h, rem = divmod(s, 3600)
    m, sec = divmod(rem, 60)
    if h:
        return f"{h}:{m:02d}:{sec:02d}"
    return f"{m}:{sec:02d}"


def _base_url() -> str:
    proto = request.headers.get("X-Forwarded-Proto", request.scheme)
    host = request.headers.get("X-Forwarded-Host", request.host)
    return f"{proto}://{host}"


def _search_videos(query: str, limit: int = 20) -> list[dict]:
    limit = max(1, min(limit, 25))
    ydl_opts = {
        "quiet": True,
        "no_warnings": True,
        "extract_flat": "in_playlist",
        "skip_download": True,
        "socket_timeout": 15,
    }
    with yt_dlp.YoutubeDL(ydl_opts) as ydl:
        info = ydl.extract_info(f"ytsearch{limit}:{query}", download=False)
    entries = info.get("entries") if isinstance(info, dict) else None
    results = []
    for e in entries or []:
        if not isinstance(e, dict):
            continue
        vid = e.get("id") or ""
        if not VIDEO_ID_RE.match(vid):
            continue
        results.append({
            "id": vid,
            "title": (e.get("title") or "Untitled")[:120],
            "author": (e.get("uploader") or e.get("channel") or "YouTube")[:60],
            "duration": _format_duration(e.get("duration")),
            "thumbnail": f"https://i.ytimg.com/vi/{vid}/mqdefault.jpg",
        })
    return results


def _ensure_cached_mp4(video_id: str, quality: str) -> tuple[Path | None, dict, str | None]:
    max_h = QUALITY_MAX_HEIGHT.get(quality, 360)
    key = f"{video_id}_{max_h}"
    out_path = CACHE_DIR / f"{key}.mp4"
    tmp_path = CACHE_DIR / f"{key}.part.mp4"

    _cleanup_cache()

    lock = _get_download_lock(key)
    with lock:
        if out_path.exists() and out_path.stat().st_size > 1024:
            os.utime(out_path, None)
            return out_path, {"id": video_id, "height": max_h}, None

        # Try format candidates in order (adaptive H.264+AAC merged to MP4 first,
        # then combined progressive MP4 fallbacks).
        format_candidates = [
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}]+bestaudio[ext=m4a]",
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}]",
            f"best[ext=mp4][height<={max_h}]",
            "bestvideo[ext=mp4][height<=360]+bestaudio[ext=m4a]",
            "best[ext=mp4]",
        ]

        # Quick metadata check to avoid excessively long downloads filling disk
        meta_opts = {
            "quiet": True,
            "no_warnings": True,
            "skip_download": True,
            "socket_timeout": 15,
        }
        try:
            with yt_dlp.YoutubeDL(meta_opts) as ydl:
                meta = ydl.extract_info(f"https://www.youtube.com/watch?v={video_id}", download=False)
        except Exception as exc:
            return None, {}, f"Failed to fetch video info: {str(exc)[:180]}"

        dur = meta.get("duration") or 0
        if MAX_VIDEO_DURATION_SEC > 0 and dur > MAX_VIDEO_DURATION_SEC:
            return None, {}, f"Video exceeds {MAX_VIDEO_DURATION_SEC // 60} min proxy limit."

        last_err = None
        for fmt in format_candidates:
            dl_opts = {
                "quiet": True,
                "no_warnings": True,
                "format": fmt,
                "outtmpl": str(tmp_path),
                "merge_output_format": "mp4",
                "overwrites": True,
                "socket_timeout": 20,
                "retries": 2,
                "postprocessor_args": {"ffmpeg": ["-movflags", "+faststart"]},
            }
            try:
                if tmp_path.exists():
                    tmp_path.unlink()
                with yt_dlp.YoutubeDL(dl_opts) as ydl:
                    ydl.download([f"https://www.youtube.com/watch?v={video_id}"])
                if tmp_path.exists() and tmp_path.stat().st_size > 1024:
                    last_err = None
                    break
            except Exception as exc:
                last_err = str(exc)[:180]
                try:
                    if tmp_path.exists():
                        tmp_path.unlink()
                except OSError:
                    pass

        if last_err is not None:
            return None, {}, f"Failed to download stream: {last_err}"

        if not tmp_path.exists() or tmp_path.stat().st_size == 0:
            return None, {}, "Downloaded file was empty."

        # Guarantee faststart moov atom if ffmpeg is available (cheap remux, no re-encode)
        fast_path = CACHE_DIR / f"{key}.fast.mp4"
        try:
            proc = subprocess.run(
                ["ffmpeg", "-y", "-i", str(tmp_path), "-c", "copy", "-movflags", "+faststart", str(fast_path)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=30,
            )
            if proc.returncode == 0 and fast_path.exists() and fast_path.stat().st_size > 0:
                tmp_path.unlink(missing_ok=True)
                fast_path.replace(out_path)
            else:
                fast_path.unlink(missing_ok=True)
                tmp_path.replace(out_path)
        except Exception:
            fast_path.unlink(missing_ok=True)
            tmp_path.replace(out_path)

        return out_path, {
            "id": video_id,
            "title": (meta.get("title") or "Untitled")[:128],
            "author": (meta.get("uploader") or "YouTube")[:60],
            "duration": _format_duration(dur),
            "height": max_h,
        }, None


@app.route("/health")
def health():
    return jsonify({
        "status": "ok",
        "service": "wiitube-proxy",
        "version": "1.0.0",
    })


@app.route("/")
def index():
    return jsonify({
        "service": "Wii Tube Proxy Server",
        "endpoints": {
            "health": "/health",
            "search": "/api/search?q=<query>&limit=20",
            "stream_info": "/api/stream?id=<videoId>&q=<0|1|2|3>",
            "stream_mp4": "/stream/<videoId>?q=<0|1|2|3>",
            "wiimc_xml": "/wiimc/?q=<query>",
        },
    })


@app.route("/api/search")
def api_search():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded. Try again in a minute."}), 429

    query = (request.args.get("q") or "").strip()
    if not query:
        return jsonify({"error": "Missing query parameter 'q'."}), 400
    try:
        limit = int(request.args.get("limit", "20"))
    except ValueError:
        limit = 20

    try:
        results = _search_videos(query, limit)
    except Exception as exc:
        return jsonify({"error": f"Search failed: {str(exc)[:180]}"}), 502

    return jsonify({"query": query, "results": results})


@app.route("/api/stream")
def api_stream():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded. Try again in a minute."}), 429

    video_id = (request.args.get("id") or "").strip()
    quality = (request.args.get("q") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    if not VIDEO_ID_RE.match(video_id):
        return jsonify({"error": "Invalid 11-character video ID."}), 400

    path, meta, err = _ensure_cached_mp4(video_id, quality)
    if err or not path:
        low = (err or "").lower()
        if "not a bot" in low or "sign in to confirm" in low:
            return jsonify({
                "error": "Proxy IP flagged by YouTube. Switch to Direct mode or self-host proxy/."
            }), 429
        return jsonify({"error": err or "Stream unavailable."}), 502

    size = path.stat().st_size
    return jsonify({
        "id": video_id,
        "title": meta.get("title", ""),
        "author": meta.get("author", ""),
        "duration": meta.get("duration", ""),
        "height": QUALITY_MAX_HEIGHT[quality],
        "contentLength": size,
        "rangeSupported": True,
        "streamUrl": f"{_base_url()}/stream/{video_id}?q={quality}",
    })


@app.route("/stream/<video_id>")
def stream_video(video_id: str):
    if _rate_limited(_client_ip()):
        return Response("Rate limit exceeded", status=429)

    quality = (request.args.get("q") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    if not VIDEO_ID_RE.match(video_id):
        return Response("Invalid video ID", status=400)

    path, _, err = _ensure_cached_mp4(video_id, quality)
    if err or not path:
        return Response(err or "Stream unavailable", status=502)

    # send_file with conditional=True provides full RFC 9110 Range / 206 support
    resp = send_file(
        path,
        mimetype="video/mp4",
        as_attachment=False,
        conditional=True,
    )
    resp.headers["Accept-Ranges"] = "bytes"
    resp.headers["Cache-Control"] = "public, max-age=300"
    return resp


@app.route("/wiimc/")
def wiimc_xml():
    if _rate_limited(_client_ip()):
        return Response("Rate limit exceeded", status=429)

    query = (request.args.get("q") or "trending").strip()
    quality = (request.args.get("quality") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    try:
        results = _search_videos(query, 20)
    except Exception as exc:
        return Response(f"Search failed: {exc}", status=502)

    base = _base_url()
    lines = ['<?xml version="1.0" encoding="utf-8" standalone="yes"?>', "<onlinemedia>"]
    for r in results:
        name = html.escape(r["title"], quote=True)
        addr = html.escape(f"{base}/stream/{r['id']}?q={quality}", quote=True)
        thumb = html.escape(r["thumbnail"], quote=True)
        lines.append(f'  <link name="{name}" addr="{addr}" image="{thumb}" />')
    lines.append("</onlinemedia>")
    return Response("\n".join(lines), mimetype="application/xml")


if __name__ == "__main__":
    port = int(os.environ.get("PORT", "8080"))
    app.run(host="0.0.0.0", port=port)
