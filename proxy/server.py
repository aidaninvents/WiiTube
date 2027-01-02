import json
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

import hmac
import html
import os
import random
import string
import re
import shutil
import subprocess
import tempfile
import threading
import time
from collections import defaultdict, deque
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from flask import Flask, Response, jsonify, request, send_file
import requests
import yt_dlp

def _find_ffmpeg() -> str | None:
    exe = shutil.which("ffmpeg")
    if exe:
        return exe
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        return None

FFMPEG_EXE = _find_ffmpeg()

app = Flask(__name__)

REMOTE_CORS_ORIGINS = {"https://wiitube.org", "https://www.wiitube.org"}


@app.after_request
def _add_remote_cors(response):
    if request.path.startswith("/api/remote/"):
        origin = request.headers.get("Origin", "")
        if origin in REMOTE_CORS_ORIGINS:
            response.headers["Access-Control-Allow-Origin"] = origin
            response.headers["Vary"] = "Origin"
        else:
            response.headers["Access-Control-Allow-Origin"] = "https://wiitube.org"
        response.headers["Access-Control-Allow-Methods"] = "GET, POST, OPTIONS"
        response.headers["Access-Control-Allow-Headers"] = "Content-Type"
    return response

VIDEO_ID_RE = re.compile(r"^[A-Za-z0-9_-]{11}$")
YT_URL_ID_RE = re.compile(
    r"(?:v=|youtu\.be/|/shorts/|/embed/|/live/)([A-Za-z0-9_-]{11})"
)
ROOM_CODE_RE = re.compile(r"^\d{4}-[a-z][A-Z][a-z][A-Z]$")
ROOM_TTL_SEC = 7200
MAX_ROOMS = 500
_rooms_lock = threading.Lock()
_rooms: dict[str, dict] = {}
QUALITY_MAX_HEIGHT = {
    "0": 144,
    "1": 240,
    "2": 360,
    "3": 480,
}

CACHE_DIR = Path(os.environ.get("CACHE_DIR", "/tmp/wiitube_cache"))
MAX_CACHE_BYTES = int(os.environ.get("MAX_CACHE_MB", "1024")) * 1024 * 1024
CACHE_TTL_SEC = int(os.environ.get("CACHE_TTL_SEC", "1800"))
MAX_VIDEO_DURATION_SEC = int(os.environ.get("MAX_VIDEO_DURATION_SEC", "7200"))
RATE_LIMIT_PER_MIN = int(os.environ.get("RATE_LIMIT_PER_MIN", "300"))
RELAY_TOKEN = (os.environ.get("RELAY_TOKEN") or "").strip()
RELAY_URL = (os.environ.get("RELAY_URL") or "").strip().rstrip("/")
RELAY_WAIT_SEC = int(os.environ.get("RELAY_WAIT_SEC", "45"))
RELAY_WORKER_TTL_SEC = int(os.environ.get("RELAY_WORKER_TTL_SEC", "15"))
MAX_UPLOAD_BYTES = int(os.environ.get("MAX_UPLOAD_MB", "250")) * 1024 * 1024

_relay_lock = threading.Lock()
_relay_last_worker_seen = 0.0
_relay_queue: deque[tuple[str, str]] = deque()
_relay_jobs: dict[str, dict] = {}

CACHE_DIR.mkdir(parents=True, exist_ok=True)

_cache_lock = threading.Lock()
_download_locks: dict[str, threading.Lock] = {}
_live_cache_lock = threading.Lock()
_live_info_cache: dict[str, dict] = {}
LIVE_INFO_TTL_SEC = 600
_rate_lock = threading.Lock()
_rate_hits: dict[str, deque[float]] = defaultdict(deque)
_ydl_local = threading.local()
_http_local = threading.local()

FAST_RANGE_CHUNK_BYTES = 4 * 1024 * 1024  # 4 MB avoids YouTube single-GET throttle
FAST_RANGE_WORKERS = 4


def _get_http_session() -> requests.Session:
    sess = getattr(_http_local, "session", None)
    if sess is None:
        sess = requests.Session()
        adapter = requests.adapters.HTTPAdapter(pool_connections=16, pool_maxsize=16)
        sess.mount("https://", adapter)
        sess.mount("http://", adapter)
        _http_local.session = sess
    return sess


def _init_cookiefile() -> str | None:
    raw = os.environ.get("YOUTUBE_COOKIES") or os.environ.get("YTDLP_COOKIES") or ""
    raw = raw.strip()
    if not raw:
        return None
    cookie_path = Path(tempfile.gettempdir()) / "wiitube_yt_cookies.txt"
    try:
        cookie_path.write_text(raw + "\n", encoding="utf-8")
        try:
            os.chmod(cookie_path, 0o600)
        except Exception:
            pass
        print("[auth] Loaded YouTube cookies from environment variable.")
        return str(cookie_path)
    except Exception as exc:
        print(f"[auth] Failed to write cookiefile: {exc}")
        return None


_COOKIEFILE = _init_cookiefile()


def _with_cookies(opts: dict) -> dict:
    opts = dict(opts)
    opts.setdefault("js_runtimes", {"node": {}})
    if _COOKIEFILE:
        opts["cookiefile"] = _COOKIEFILE
    return opts


def _get_fast_ydl(max_h: int) -> yt_dlp.YoutubeDL:
    cache = getattr(_ydl_local, "fast_ydls", None)
    if cache is None:
        cache = {}
        _ydl_local.fast_ydls = cache
    ydl = cache.get(max_h)
    if ydl is None:
        format_candidates = (
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}][fps<=30]+bestaudio[ext=m4a]/"
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}][fps<=30]/"
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}]+bestaudio[ext=m4a]/"
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}]/"
            f"best[ext=mp4][height<={max_h}]/"
            f"bestvideo[ext=mp4][vcodec^=avc1][height<=360]+bestaudio[ext=m4a]/best[ext=mp4][vcodec^=avc1]"
        )
        ydl = yt_dlp.YoutubeDL(_with_cookies({
            "quiet": True,
            "no_warnings": True,
            "noplaylist": True,
            "skip_download": True,
            "socket_timeout": 15,
            "extractor_args": {"youtube": {"skip": ["translated_subs"], "player_client": ["visionos", "web"]}},
            "format": format_candidates,
        }))
        cache[max_h] = ydl
    return ydl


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
    with yt_dlp.YoutubeDL(_with_cookies(ydl_opts)) as ydl:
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


def _download_url_to_file(
    url: str,
    headers: dict,
    dst: Path,
    filesize: int | None = None,
    timeout_sec: int = 30,
) -> bool:
    """Download a googlevideo/HTTP media URL using 4 MB Range chunks.

    Plain un-ranged GETs on adaptive YouTube streams are throttled to ~30-45 KB/s;
    4 MB HTTP Range requests sustain ~4+ MB/s on a single connection and scale
    cleanly across parallel workers.
    """
    try:
        base_hdrs = {
            k: str(v)
            for k, v in (headers or {}).items()
            if k.lower() not in ("range", "host", "content-length", "connection")
        }
        if not any(k.lower() == "user-agent" for k in base_hdrs):
            base_hdrs["User-Agent"] = "Mozilla/5.0"

        # Probe total length if yt-dlp didn't supply filesize
        total = int(filesize) if filesize and int(filesize) > 0 else 0
        if total <= 0:
            sess = _get_http_session()
            probe_hdrs = dict(base_hdrs)
            probe_hdrs["Range"] = "bytes=0-0"
            with sess.get(url, headers=probe_hdrs, stream=True, timeout=timeout_sec) as pr:
                if pr.status_code == 206:
                    cr = pr.headers.get("Content-Range", "")
                    if "/" in cr:
                        tail = cr.rsplit("/", 1)[1].strip()
                        if tail.isdigit():
                            total = int(tail)
                elif pr.status_code == 200:
                    cl = pr.headers.get("Content-Length", "")
                    if cl.isdigit():
                        total = int(cl)

        # Single-shot ranged GET for small files (<= 4 MB) or unknown size
        if total <= 0 or total <= FAST_RANGE_CHUNK_BYTES:
            sess = _get_http_session()
            hdrs = dict(base_hdrs)
            if total > 0:
                hdrs["Range"] = f"bytes=0-{total - 1}"
            with sess.get(url, headers=hdrs, stream=True, timeout=timeout_sec) as r:
                if r.status_code not in (200, 206):
                    print(f"[fast_dl] single GET HTTP {r.status_code} for {dst.name}")
                    return False
                with open(dst, "wb") as fp:
                    for chunk in r.iter_content(chunk_size=131072):
                        if chunk:
                            fp.write(chunk)
            return dst.exists() and dst.stat().st_size > 1024

        # Parallel 4 MB Range chunks written into pre-allocated file under a write lock
        ranges = []
        pos = 0
        while pos < total:
            end = min(pos + FAST_RANGE_CHUNK_BYTES - 1, total - 1)
            ranges.append((pos, end))
            pos = end + 1

        write_lock = threading.Lock()
        with open(dst, "wb") as fp:
            fp.truncate(total)

        def _fetch_chunk(rng: tuple[int, int]) -> bool:
            start, end = rng
            expected = end - start + 1
            for attempt in range(2):
                try:
                    sess = _get_http_session()
                    hdrs = dict(base_hdrs)
                    hdrs["Range"] = f"bytes={start}-{end}"
                    with sess.get(url, headers=hdrs, stream=True, timeout=timeout_sec) as r:
                        if r.status_code != 206:
                            print(f"[fast_dl] chunk {start}-{end} HTTP {r.status_code} for {dst.name}")
                            return False
                        buf = bytearray()
                        for piece in r.iter_content(chunk_size=131072):
                            if piece:
                                buf.extend(piece)
                        if len(buf) != expected:
                            if attempt == 0:
                                continue
                            print(f"[fast_dl] chunk {start}-{end} short read {len(buf)}/{expected} for {dst.name}")
                            return False
                        with write_lock:
                            with open(dst, "r+b") as wfp:
                                wfp.seek(start)
                                wfp.write(buf)
                        return True
                except Exception as exc:
                    if attempt == 1:
                        print(f"[fast_dl] chunk {start}-{end} err for {dst.name}: {exc}")
                        return False
            return False

        workers = min(FAST_RANGE_WORKERS, len(ranges))
        with ThreadPoolExecutor(max_workers=workers) as ex:
            ok_all = all(ex.map(_fetch_chunk, ranges))
        if not ok_all:
            dst.unlink(missing_ok=True)
            return False
        return dst.exists() and dst.stat().st_size == total
    except Exception as exc:
        print(f"[fast_dl] exception for {dst.name}: {exc}")
        try:
            dst.unlink(missing_ok=True)
        except OSError:
            pass
        return False


def _ensure_cached_mp4(video_id: str, quality: str, pre_entry: dict | None = None) -> tuple[Path | None, dict, str | None]:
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

        # Fast path: reuse already-extracted stream URLs (eliminates 2 redundant
        # yt-dlp extract_info calls -> cuts cold-cache latency from ~11s to ~3s!)
        if pre_entry and pre_entry.get("video_url") and FFMPEG_EXE:
            v_tmp = CACHE_DIR / f"{key}.v.mp4"
            a_tmp = CACHE_DIR / f"{key}.a.m4a"
            fast_path = CACHE_DIR / f"{key}.fast.mp4"
            try:
                results = {"v": False, "a": not bool(pre_entry.get("audio_url"))}
                def _dl_v():
                    results["v"] = _download_url_to_file(
                        pre_entry["video_url"],
                        pre_entry.get("video_headers") or {},
                        v_tmp,
                        filesize=pre_entry.get("video_size"),
                    )
                def _dl_a():
                    results["a"] = _download_url_to_file(
                        pre_entry["audio_url"],
                        pre_entry.get("audio_headers") or {},
                        a_tmp,
                        filesize=pre_entry.get("audio_size"),
                    )
                tv = threading.Thread(target=_dl_v)
                tv.start()
                if pre_entry.get("audio_url"):
                    ta = threading.Thread(target=_dl_a)
                    ta.start()
                    ta.join()
                tv.join()

                if results["v"] and results["a"]:
                    t_ff = time.time()
                    cmd = [FFMPEG_EXE, "-y", "-loglevel", "error", "-i", str(v_tmp)]
                    if pre_entry.get("audio_url"):
                        cmd += ["-i", str(a_tmp)]
                    cmd += ["-c", "copy", "-movflags", "+faststart", str(fast_path)]
                    proc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
                    if proc.returncode == 0 and fast_path.exists() and fast_path.stat().st_size > 1024:
                        fast_path.replace(out_path)
                        v_tmp.unlink(missing_ok=True)
                        a_tmp.unlink(missing_ok=True)
                        print(f"[cache] {key} FAST path ok (ffmpeg {time.time()-t_ff:.2f}s, {out_path.stat().st_size} B)")
                        return out_path, {
                            "id": video_id,
                            "title": pre_entry.get("title", ""),
                            "author": pre_entry.get("author", ""),
                            "duration": pre_entry.get("duration", ""),
                            "height": max_h,
                        }, None
                else:
                    print(f"[cache] {key} FAST path failed (v={results['v']}, a={results['a']}), falling back to yt-dlp")
            except Exception as exc:
                print(f"[cache] {key} FAST path exc: {exc}")
            finally:
                v_tmp.unlink(missing_ok=True)
                a_tmp.unlink(missing_ok=True)
                fast_path.unlink(missing_ok=True)

        # Fallback: standard yt-dlp format candidates (always prefer H.264 avc1 — Wii has no AV1/VP9 decoder!)
        format_candidates = [
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}][fps<=30]+bestaudio[ext=m4a]",
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}][fps<=30]",
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}]+bestaudio[ext=m4a]",
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}]",
            "bestvideo[ext=mp4][vcodec^=avc1][height<=360][fps<=30]+bestaudio[ext=m4a]",
            "bestvideo[ext=mp4][vcodec^=avc1][height<=360]+bestaudio[ext=m4a]",
            "best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<=360]",
            "bestvideo[ext=mp4][vcodec^=avc1][height<=480]+bestaudio[ext=m4a]",
            "best[ext=mp4][vcodec^=avc1]",
        ]

        # Reuse pre_entry metadata if available so we never repeat extract_info()
        if pre_entry:
            meta = pre_entry
            dur = 0
        else:
            meta_opts = {
                "quiet": True,
                "no_warnings": True,
                "noplaylist": True,
                "skip_download": True,
                "socket_timeout": 15,
            }
            try:
                with yt_dlp.YoutubeDL(_with_cookies(meta_opts)) as ydl:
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
                "noplaylist": True,
                "format": fmt,
                "outtmpl": str(tmp_path),
                "merge_output_format": "mp4",
                "overwrites": True,
                "socket_timeout": 30,
                "retries": 3,
                "concurrent_fragment_downloads": 8,
                "postprocessor_args": {"ffmpeg": ["-movflags", "+faststart"]},
            }
            if FFMPEG_EXE:
                dl_opts["ffmpeg_location"] = FFMPEG_EXE
            try:
                if tmp_path.exists():
                    tmp_path.unlink()
                with yt_dlp.YoutubeDL(_with_cookies(dl_opts)) as ydl:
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

        # yt-dlp postprocessor_args already applied +faststart; skip double remux!
        tmp_path.replace(out_path)

        return out_path, {
            "id": video_id,
            "title": (meta.get("title") or "Untitled")[:128],
            "author": (meta.get("author") or meta.get("uploader") or "YouTube")[:60],
            "duration": meta.get("duration") if isinstance(meta.get("duration"), str) else _format_duration(dur),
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
    if (request.headers.get("Host") or "").lower().startswith("oauth."):
        return Response(status=302, headers={"Location": "/oauth/start"})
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


def _extract_live_streams(video_id: str, quality: str) -> tuple[dict | None, str | None]:
    max_h = QUALITY_MAX_HEIGHT.get(quality, 360)
    key = f"{video_id}_{max_h}"
    now = time.time()
    with _live_cache_lock:
        cached = _live_info_cache.get(key)
        if cached and (now - cached["ts"]) < LIVE_INFO_TTL_SEC:
            return cached, None

    # Fast path: thread-local reused YoutubeDL skipping HLS/DASH/translated_subs (~3.4s vs ~11s)
    info = None
    try:
        info = _get_fast_ydl(max_h).extract_info(
            f"https://www.youtube.com/watch?v={video_id}", download=False
        )
    except Exception as fast_exc:
        low_fast = str(fast_exc).lower()
        if "not a bot" in low_fast or "sign in to confirm" in low_fast:
            return None, f"Failed to fetch video info: {str(fast_exc)[:180]}"

    # Fallback: full extractor (needed for live streams / m3u8-only videos)
    if info is None:
        format_candidates = (
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}][fps<=30]+bestaudio[ext=m4a]/"
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}][fps<=30]/"
            f"best[protocol*=m3u8][vcodec^=avc1][height<={max_h}][fps<=30]/"
            f"best[protocol*=m3u8][height<={max_h}][fps<=30]/"
            f"best[protocol*=m3u8][height<={max_h}]/"
            f"bestvideo[ext=mp4][vcodec^=avc1][height<={max_h}]+bestaudio[ext=m4a]/"
            f"best[ext=mp4][vcodec^=avc1][acodec^=mp4a][height<={max_h}]/"
            f"best[ext=mp4][height<={max_h}]/"
            f"best[protocol*=m3u8][vcodec^=avc1][fps<=30]/"
            f"best[protocol*=m3u8][fps<=30]/"
            f"best[protocol*=m3u8]/"
            f"bestvideo[ext=mp4][vcodec^=avc1][height<=360]+bestaudio[ext=m4a]/best[ext=mp4][vcodec^=avc1]"
        )
        ydl_opts = {
            "quiet": True,
            "no_warnings": True,
            "noplaylist": True,
            "format": format_candidates,
            "skip_download": True,
            "socket_timeout": 15,
            "extractor_args": {"youtube": {"player_client": ["visionos", "tv_embedded", "web"]}},
        }
        try:
            with yt_dlp.YoutubeDL(_with_cookies(ydl_opts)) as ydl:
                info = ydl.extract_info(f"https://www.youtube.com/watch?v={video_id}", download=False)
        except Exception as exc:
            return None, f"Failed to fetch video info: {str(exc)[:180]}"

    dur = info.get("duration") or 0
    is_live = bool(info.get("is_live"))
    if not is_live and MAX_VIDEO_DURATION_SEC > 0 and dur > MAX_VIDEO_DURATION_SEC:
        return None, f"Video exceeds {MAX_VIDEO_DURATION_SEC // 60} min proxy limit."

    rf = info.get("requested_formats") or []
    v_size = None
    a_size = None
    if len(rf) == 2 and rf[0].get("url") and rf[1].get("url"):
        v_url, a_url = rf[0]["url"], rf[1]["url"]
        v_hdr = rf[0].get("http_headers") or {}
        a_hdr = rf[1].get("http_headers") or {}
        v_size = rf[0].get("filesize") or rf[0].get("filesize_approx")
        a_size = rf[1].get("filesize") or rf[1].get("filesize_approx")
    elif info.get("url"):
        v_url, a_url = info["url"], ""
        v_hdr = info.get("http_headers") or {}
        a_hdr = {}
        v_size = info.get("filesize") or info.get("filesize_approx")
    else:
        return None, "No playable stream URL found."

    entry = {
        "ts": now,
        "id": video_id,
        "title": (info.get("title") or "Untitled")[:128],
        "author": (info.get("uploader") or info.get("channel") or "YouTube")[:60],
        "duration": "LIVE" if is_live else _format_duration(dur),
        "is_live": is_live,
        "height": max_h,
        "video_url": v_url,
        "audio_url": a_url,
        "video_headers": v_hdr,
        "audio_headers": a_hdr,
        "video_size": v_size,
        "audio_size": a_size,
    }
    with _live_cache_lock:
        if len(_live_info_cache) > 128:
            oldest = sorted(_live_info_cache.items(), key=lambda kv: kv[1]["ts"])[:32]
            for k, _ in oldest:
                _live_info_cache.pop(k, None)
        _live_info_cache[key] = entry
    return entry, None


def _build_ffmpeg_header_args(headers: dict) -> list[str]:
    if not headers:
        return []
    ua = headers.get("User-Agent")
    if ua:
        return ["-user_agent", ua]
    return []



def _relay_auth_ok() -> bool:
    if not RELAY_TOKEN:
        return False
    tok = request.headers.get("X-Relay-Token") or ""
    if not tok:
        auth = request.headers.get("Authorization") or ""
        if auth.lower().startswith("bearer "):
            tok = auth[7:].strip()
    return bool(tok) and hmac.compare_digest(tok, RELAY_TOKEN)


def _relay_worker_online() -> bool:
    if not RELAY_TOKEN:
        return False
    with _relay_lock:
        return (time.time() - _relay_last_worker_seen) <= RELAY_WORKER_TTL_SEC


def _relay_wait_for_video(video_id: str, quality: str, max_h: int) -> tuple[Path | None, str | None, bool]:
    """Queue an uncached video for the home PC cache worker and wait for upload.

    Returns (path, err, handled). If handled is False, caller should fall back
    to the proxy's normal extraction path (e.g. worker offline or timed out).
    """
    if not _relay_worker_online():
        return None, None, False
    key = f"{video_id}_{max_h}"
    with _relay_lock:
        job = _relay_jobs.get(key)
        if not job or (time.time() - job["created"]) > 120:
            job = {
                "id": video_id,
                "q": quality,
                "max_h": max_h,
                "status": "pending",
                "error": None,
                "event": threading.Event(),
                "created": time.time(),
            }
            _relay_jobs[key] = job
            _relay_queue.append((video_id, quality))
    if not job["event"].wait(timeout=RELAY_WAIT_SEC):
        return None, None, False
    cached_path = CACHE_DIR / f"{key}.mp4"
    if job["status"] == "ready" and cached_path.exists() and cached_path.stat().st_size > 1024:
        os.utime(cached_path, None)
        return cached_path, None, True
    if job["error"]:
        return None, job["error"], True
    return None, None, False


@app.route("/api/cache/status")
def api_cache_status():
    with _relay_lock:
        online = bool(RELAY_TOKEN) and (time.time() - _relay_last_worker_seen) <= RELAY_WORKER_TTL_SEC
        pending = len(_relay_queue)
    return jsonify({"workerOnline": online, "pendingJobs": pending, "relayConfigured": bool(RELAY_TOKEN)})


@app.route("/api/cache/next")
def api_cache_next():
    global _relay_last_worker_seen
    if not _relay_auth_ok():
        return jsonify({"error": "Unauthorized"}), 401
    with _relay_lock:
        _relay_last_worker_seen = time.time()
        while _relay_queue:
            vid, q = _relay_queue.popleft()
            max_h = QUALITY_MAX_HEIGHT.get(q, 360)
            key = f"{vid}_{max_h}"
            job = _relay_jobs.get(key)
            if not job or job["status"] != "pending":
                continue
            cached_path = CACHE_DIR / f"{key}.mp4"
            if cached_path.exists() and cached_path.stat().st_size > 1024:
                job["status"] = "ready"
                job["event"].set()
                continue
            job["status"] = "working"
            return jsonify({"id": vid, "q": q, "maxHeight": max_h})
    return Response("", status=204)


@app.route("/api/cache/upload", methods=["POST"])
def api_cache_upload():
    global _relay_last_worker_seen
    if not _relay_auth_ok():
        return jsonify({"error": "Unauthorized"}), 401
    video_id = (request.args.get("id") or "").strip()
    quality = (request.args.get("q") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    if not VIDEO_ID_RE.match(video_id):
        return jsonify({"error": "Invalid video ID"}), 400
    max_h = QUALITY_MAX_HEIGHT[quality]
    key = f"{video_id}_{max_h}"
    tmp_path = CACHE_DIR / f"{key}.upload.part"
    out_path = CACHE_DIR / f"{key}.mp4"
    total = 0
    first_chunk = b""
    try:
        with open(tmp_path, "wb") as f:
            while True:
                chunk = request.stream.read(65536)
                if not chunk:
                    break
                if not first_chunk:
                    first_chunk = chunk[:32]
                total += len(chunk)
                if total > MAX_UPLOAD_BYTES:
                    raise ValueError("Upload exceeds MAX_UPLOAD_MB")
                f.write(chunk)
        if total <= 1024 or b"ftyp" not in first_chunk:
            raise ValueError("Uploaded file is not a valid MP4")
        os.replace(tmp_path, out_path)
        _cleanup_cache()
    except Exception as exc:
        try:
            if tmp_path.exists():
                tmp_path.unlink()
        except OSError:
            pass
        with _relay_lock:
            job = _relay_jobs.get(key)
            if job:
                job["status"] = "error"
                job["error"] = str(exc)
                job["event"].set()
        return jsonify({"error": str(exc)}), 400
    with _relay_lock:
        _relay_last_worker_seen = time.time()
        job = _relay_jobs.get(key)
        if job:
            job["status"] = "ready"
            job["error"] = None
            job["event"].set()
    print(f"[relay] uploaded {key}.mp4 ({total} B)", flush=True)
    return jsonify({"ok": True, "id": video_id, "bytes": total})


@app.route("/api/cache/fail", methods=["POST"])
def api_cache_fail():
    global _relay_last_worker_seen
    if not _relay_auth_ok():
        return jsonify({"error": "Unauthorized"}), 401
    video_id = (request.args.get("id") or "").strip()
    quality = (request.args.get("q") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    if not VIDEO_ID_RE.match(video_id):
        return jsonify({"error": "Invalid video ID"}), 400
    max_h = QUALITY_MAX_HEIGHT[quality]
    key = f"{video_id}_{max_h}"
    payload = request.get_json(silent=True) or {}
    err_msg = str(payload.get("error") or "Worker failed to cache video.")[:200]
    with _relay_lock:
        _relay_last_worker_seen = time.time()
        job = _relay_jobs.get(key)
        if job:
            job["status"] = "error"
            job["error"] = err_msg
            job["event"].set()
    return jsonify({"ok": True})


def _relay_worker_loop() -> None:
    """Home PC outbound worker: polls Railway for uncached jobs, caches locally, uploads MP4."""
    headers = {"X-Relay-Token": RELAY_TOKEN}
    sess = requests.Session()
    print(f"[relay-worker] started -> polling {RELAY_URL}/api/cache/next", flush=True)
    while True:
        try:
            r = sess.get(f"{RELAY_URL}/api/cache/next", headers=headers, timeout=15)
            if r.status_code == 204:
                time.sleep(2.0)
                continue
            if r.status_code != 200:
                time.sleep(5.0)
                continue
            job = r.json()
            vid = (job.get("id") or "").strip()
            q = (job.get("q") or "2").strip()
            if not VIDEO_ID_RE.match(vid) or q not in QUALITY_MAX_HEIGHT:
                continue
            print(f"[relay-worker] caching {vid} q={q}", flush=True)
            path, _, err = _ensure_cached_mp4(vid, q)
            if err or not path:
                sess.post(
                    f"{RELAY_URL}/api/cache/fail",
                    params={"id": vid, "q": q},
                    json={"error": err or "Stream unavailable."},
                    headers=headers,
                    timeout=15,
                )
                print(f"[relay-worker] fail {vid}: {err}", flush=True)
                continue
            size = path.stat().st_size
            if size > MAX_UPLOAD_BYTES:
                sess.post(
                    f"{RELAY_URL}/api/cache/fail",
                    params={"id": vid, "q": q},
                    json={"error": "Cached video exceeds relay upload limit."},
                    headers=headers,
                    timeout=15,
                )
                continue
            with open(path, "rb") as f:
                ur = sess.post(
                    f"{RELAY_URL}/api/cache/upload",
                    params={"id": vid, "q": q},
                    data=f,
                    headers={**headers, "Content-Type": "video/mp4", "Content-Length": str(size)},
                    timeout=120,
                )
            print(f"[relay-worker] uploaded {vid} -> HTTP {ur.status_code} ({size} B)", flush=True)
        except Exception as exc:
            print(f"[relay-worker] err: {exc}", flush=True)
            time.sleep(4.0)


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

    # Fast path 1: already cached on disk (instant + full HTTP Range seeking)
    max_h = QUALITY_MAX_HEIGHT[quality]
    cached_path = CACHE_DIR / f"{video_id}_{max_h}.mp4"
    if cached_path.exists() and cached_path.stat().st_size > 1024:
        os.utime(cached_path, None)
        return jsonify({
            "id": video_id,
            "title": "",
            "author": "",
            "duration": "",
            "height": max_h,
            "contentLength": cached_path.stat().st_size,
            "rangeSupported": True,
            "streamUrl": f"{_base_url()}/stream/{video_id}?q={quality}",
        })

    # Fast path 2: forward uncached VOD request to online home PC cache-relay worker
    r_path, r_err, r_handled = _relay_wait_for_video(video_id, quality, max_h)
    if r_handled:
        if r_err or not r_path:
            low = (r_err or "").lower()
            if "not a bot" in low or "sign in to confirm" in low:
                return jsonify({"error": r_err}), 429
            return jsonify({"error": r_err or "Stream unavailable."}), 502
        return jsonify({
            "id": video_id,
            "title": "",
            "author": "",
            "duration": "",
            "height": max_h,
            "contentLength": r_path.stat().st_size,
            "rangeSupported": True,
            "relayed": True,
            "streamUrl": f"{_base_url()}/stream/{video_id}?q={quality}",
        })

    # For VOD videos, serve a complete seekable H.264+AAC MP4 (full LAN speed,
    # real Content-Length, HTTP 206 seeking — avoids live Matroska throttle/0.5s stalls).
    # Only use live ffmpeg Matroska piping for true live streams (is_live == True).
    pre_entry = None
    if FFMPEG_EXE:
        pre_entry, err = _extract_live_streams(video_id, quality)
        if pre_entry and not err and pre_entry.get("is_live"):
            return jsonify({
                "id": video_id,
                "title": pre_entry["title"],
                "author": pre_entry["author"],
                "duration": "LIVE",
                "height": max_h,
                "contentLength": 0,
                "rangeSupported": False,
                "liveStream": True,
                "streamUrl": f"{_base_url()}/stream/{video_id}?q={quality}",
            })
        if err:
            low = err.lower()
            if "not a bot" in low or "sign in to confirm" in low:
                return jsonify({
                    "error": "Proxy IP flagged by YouTube. Switch to Direct mode or self-host proxy/."
                }), 429

    # Fast concurrent cached MP4 download (reuses pre_entry -> zero duplicate extract_info!)
    path, meta, err = _ensure_cached_mp4(video_id, quality, pre_entry=pre_entry)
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
        "height": max_h,
        "contentLength": size,
        "rangeSupported": True,
        "streamUrl": f"{_base_url()}/stream/{video_id}?q={quality}",
    })


@app.route("/api/info")
def api_video_info():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded"}), 429
    video_id = (request.args.get("id") or "").strip()
    if not VIDEO_ID_RE.match(video_id):
        return jsonify({"error": "Invalid video ID"}), 400
    try:
        opts = _with_cookies({"quiet": True, "no_warnings": True, "skip_download": True, "extract_flat": False})
        with yt_dlp.YoutubeDL(opts) as ydl:
            info = ydl.extract_info(f"https://www.youtube.com/watch?v={video_id}", download=False)
        return jsonify({
            "id": video_id,
            "title": (info.get("title") or "")[:160],
            "author": (info.get("uploader") or info.get("channel") or "")[:80],
            "views": str(info.get("view_count") if info.get("view_count") is not None else "N/A"),
            "likes": str(info.get("like_count") if info.get("like_count") is not None else "N/A"),
            "description": (info.get("description") or "")[:1200],
            "isLive": bool(info.get("is_live")),
        })
    except Exception as e:
        return jsonify({"error": str(e)[:140]}), 502


_EMOJI_MAP = {
    "\U0001f602": "[laugh]", "\U0001f923": "[rofl]", "\U0001f60d": "[love]",
    "\U0001f525": "[fire]",  "\U0001f44d": "[+1]",   "\U0001f44e": "[-1]",
    "\U0001f62d": "[cry]",   "\U0001f622": "[sad]",  "\U0001f64f": "[pray]",
    "\U0001f480": "[skull]", "\U0001f389": "[party]","\U0001f4af": "[100]",
    "\U0001f60e": "[cool]",  "\U0001f60a": ":)",     "\U0001f600": ":D",
    "\U0001f601": ":D",      "\U0001f609": ";)",     "\U0001f621": "[angry]",
    "\U0001f631": "[shock]", "\U0001f914": "[think]","\U0001f44f": "[clap]",
    "\U0001f440": "[eyes]",  "\U0001f49c": "<3",     "\U0001f499": "<3",
    "\U0001f49a": "<3",      "\U0001f49b": "<3",     "\U0001f9e1": "<3",
    "\U0001f5a4": "<3",      "\U0001f90d": "<3",     "\u2764": "<3",
    "\U0001f494": "</3",     "\u2b50": "*",          "\U0001f31f": "*",
    "\u2705": "[ok]",        "\u274c": "[x]",        "\u26a0": "[!]",
    "\U0001f3b5": "[music]", "\U0001f3b6": "[music]","\U0001f3ae": "[game]",
    "\U0001f451": "[crown]", "\U0001f410": "[goat]", "\U0001f680": "[rocket]",
    "\ufe0f": "", "\ufe0e": "", "\u200d": "",
}

def _clean_emoji_text(s: str) -> str:
    if not s:
        return ""
    for emo, rep in _EMOJI_MAP.items():
        if emo in s:
            s = s.replace(emo, f" {rep} " if rep else "")
    # Collapse excess spaces
    return " ".join(s.replace("\n", " ").split())


@app.route("/api/comments")
def api_video_comments():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded"}), 429
    video_id = (request.args.get("id") or "").strip()
    if not VIDEO_ID_RE.match(video_id):
        return jsonify({"error": "Invalid video ID"}), 400
    try:
        max_c = min(int(request.args.get("max") or 12), 25)
    except ValueError:
        max_c = 12
    try:
        opts = _with_cookies({
            "quiet": True,
            "no_warnings": True,
            "skip_download": True,
            "ignore_no_formats_error": True,
            "noplaylist": True,
            "getcomments": True,
            "socket_timeout": 15,
            "extractor_args": {"youtube": {"max_comments": [str(max_c), str(max_c), "0", "0"]}},
        })
        info = None
        last_err = ""
        for _att in range(2):
            try:
                with yt_dlp.YoutubeDL(opts) as ydl:
                    info = ydl.extract_info(f"https://www.youtube.com/watch?v={video_id}", download=False)
                break
            except Exception as ex:
                last_err = str(ex)
                if "disabled" in last_err.lower() or "unavailable" in last_err.lower():
                    break
        if not info:
            low = last_err.lower()
            if "disabled" in low:
                return jsonify({"id": video_id, "comments": [], "note": "Comments are disabled."})
            return jsonify({"id": video_id, "comments": [], "error": last_err[:140]}), 502
        raw = info.get("comments") or []
        out = []
        for c in raw[:max_c]:
            out.append({
                "author": _clean_emoji_text(c.get("author") or "user")[:44],
                "authorAvatarUrl": (c.get("author_thumbnail") or "")[:190],
                "text": _clean_emoji_text(c.get("text") or "")[:230],
                "likes": str(c.get("like_count") if c.get("like_count") is not None else ""),
                "commentId": (c.get("id") or "")[:60],
                "authorId": (c.get("author_id") or "")[:40],
            })
        return jsonify({"id": video_id, "comments": out})
    except Exception as e:
        return jsonify({"error": str(e)[:140], "comments": []}), 502


@app.route("/api/comment", methods=["POST", "OPTIONS"])
def api_post_comment():
    if request.method == "OPTIONS":
        return ("", 204)
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded"}), 429
    data = request.get_json(silent=True) or {}
    video_id = (data.get("videoId") or "").strip()
    text = (data.get("text") or "").strip()
    access_token = (data.get("accessToken") or "").strip()
    if not VIDEO_ID_RE.match(video_id) or not text or not access_token:
        return jsonify({"error": "Missing videoId, text, or accessToken"}), 400
    try:
        import urllib.request as _ur
        payload = json.dumps({
            "snippet": {
                "videoId": video_id,
                "topLevelComment": {"snippet": {"textOriginal": text}},
            }
        }).encode("utf-8")
        req = _ur.Request(
            "https://www.googleapis.com/youtube/v3/commentThreads?part=snippet",
            data=payload,
            headers={
                "Authorization": f"Bearer {access_token}",
                "Content-Type": "application/json",
            },
            method="POST",
        )
        with _ur.urlopen(req, timeout=15) as r:
            return jsonify({"ok": True, "status": r.status})
    except Exception as e:
        return jsonify({"error": str(e)[:160]}), 502


# --- Secure one-time Railway force-ssl OAuth pairing for Wii commenting ---
# Flow: Wii -> /api/oauth/begin (server issues short user code + private device secret)
#       phone/PC -> /oauth/start?code=XXXXXX -> Google -> /oauth/callback
#       Wii -> /api/oauth/poll?code=XXXXXX&secret=... (only the secret holder can collect tokens)
#       Wii -> POST /api/oauth/refresh (rt=...) keeps the client secret server-side.
import secrets as _secrets
import html as _html

_OAUTH_PENDING = {}  # code -> {"secret", "ts", "tokens"}
_OAUTH_TTL_SEC = 600
_OAUTH_MAX_PENDING = 200
_OAUTH_ALPHABET = "BCDFGHJKLMNPQRSTVWXZ"


def _oauth_gc():
    now = time.time()
    for k in [k for k, v in _OAUTH_PENDING.items() if now - v["ts"] > _OAUTH_TTL_SEC]:
        _OAUTH_PENDING.pop(k, None)
    while len(_OAUTH_PENDING) > _OAUTH_MAX_PENDING:
        oldest = min(_OAUTH_PENDING, key=lambda k: _OAUTH_PENDING[k]["ts"])
        _OAUTH_PENDING.pop(oldest, None)


def _oauth_page(title: str, body: str, status: int = 200) -> Response:
    page = (
        "<html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
        f"<title>{_html.escape(title)}</title></head>"
        "<body style='background:#141414;color:#eee;font-family:system-ui;text-align:center;padding:48px 20px'>"
        f"<h2>{_html.escape(title)}</h2>{body}</body></html>"
    )
    return Response(page, status=status, mimetype="text/html")


def _oauth_norm_code(raw: str) -> str:
    return re.sub(r"[^A-Z0-9]", "", (raw or "").upper())[:12]


@app.route("/api/oauth/begin")
def api_oauth_begin():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "rate limited"}), 429
    _oauth_gc()
    code = ""
    for _ in range(20):
        code = "".join(_secrets.choice(_OAUTH_ALPHABET) for _ in range(6))
        if code not in _OAUTH_PENDING:
            break
    secret = _secrets.token_urlsafe(18)
    _OAUTH_PENDING[code] = {"secret": secret, "ts": time.time(), "tokens": None}
    return jsonify({"code": code, "secret": secret, "ttl": _OAUTH_TTL_SEC})


@app.route("/oauth/start")
def oauth_start():
    import urllib.parse as _up
    _oauth_gc()
    code = _oauth_norm_code(request.args.get("code") or "")
    client_id = (os.environ.get("WEB_OAUTH_CLIENT_ID") or "").strip()
    if not client_id:
        return _oauth_page("Server not configured", "<p>WEB_OAUTH_CLIENT_ID is not set on the server.</p>", 500)
    if not code:
        return _oauth_page(
            "Wii Tube - Enter your Wii code",
            "<p>Type the 6-letter code shown on your Wii.</p>"
            "<form method='get' action='/oauth/start'>"
            "<input name='code' maxlength='12' autofocus autocapitalize='characters' "
            "style='font-size:28px;letter-spacing:6px;text-transform:uppercase;text-align:center;width:11em;padding:8px'>"
            "<p><button style='font-size:20px;padding:10px 28px'>Continue</button></p></form>")
    if code not in _OAUTH_PENDING:
        return _oauth_page(
            "Invalid or expired code",
            "<p>That code is not valid (or it expired after 10 minutes).</p>"
            "<p>On your Wii open <b>Enable Comments</b> again to get a fresh code, then "
            "<a style='color:#8cf' href='/oauth/start'>enter it here</a>.</p>", 400)
    redir = f"{_base_url()}/oauth/callback"
    qs = _up.urlencode({
        "client_id": client_id,
        "redirect_uri": redir,
        "response_type": "code",
        "scope": "https://www.googleapis.com/auth/youtube.force-ssl",
        "access_type": "offline",
        "prompt": "consent",
        "state": code,
    })
    return Response(status=302, headers={"Location": f"https://accounts.google.com/o/oauth2/v2/auth?{qs}"})


@app.route("/oauth/callback")
def oauth_callback():
    import urllib.request as _ur, urllib.parse as _up, urllib.error as _ue
    _oauth_gc()
    auth_code = (request.args.get("code") or "").strip()
    state = _oauth_norm_code(request.args.get("state") or "")
    gerr = (request.args.get("error") or "").strip()
    if gerr:
        return _oauth_page("Sign-in cancelled", f"<p>Google returned: {_html.escape(gerr)}</p>"
                           "<p>Go back to your Wii and try Enable Comments again.</p>", 400)
    if not auth_code or not state:
        return _oauth_page(
            "Start from your Wii",
            "<p>This page is only the return point after Google sign-in.</p>"
            "<p>On your Wii choose <b>Enable Comments</b>, then open the link it shows "
            "(or <a style='color:#8cf' href='/oauth/start'>enter the code here</a>).</p>", 400)
    sess = _OAUTH_PENDING.get(state)
    if not sess:
        return _oauth_page("Invalid or expired code",
                           "<p>This sign-in session expired. Get a new code on your Wii and try again.</p>", 400)
    client_id = (os.environ.get("WEB_OAUTH_CLIENT_ID") or "").strip()
    client_secret = (os.environ.get("WEB_OAUTH_CLIENT_SECRET") or "").strip()
    if not client_id or not client_secret:
        return _oauth_page("Server not configured", "<p>OAuth client env vars are missing.</p>", 500)
    body = _up.urlencode({
        "code": auth_code,
        "client_id": client_id,
        "client_secret": client_secret,
        "redirect_uri": f"{_base_url()}/oauth/callback",
        "grant_type": "authorization_code",
    }).encode("utf-8")
    try:
        req = _ur.Request("https://oauth2.googleapis.com/token", data=body, method="POST")
        with _ur.urlopen(req, timeout=15) as r:
            tok = json.loads(r.read().decode("utf-8"))
    except _ue.HTTPError as e:
        try:
            detail = json.loads(e.read().decode("utf-8")).get("error_description") or str(e)
        except Exception:
            detail = str(e)
        return _oauth_page("Google rejected the sign-in", f"<p>{_html.escape(detail[:200])}</p>", 502)
    except Exception as e:
        return _oauth_page("Token exchange failed", f"<p>{_html.escape(str(e)[:200])}</p>", 502)
    sess["tokens"] = {
        "access_token": tok.get("access_token", ""),
        "refresh_token": tok.get("refresh_token", ""),
        "expires_in": int(tok.get("expires_in") or 3000),
    }
    sess["ts"] = time.time()
    return _oauth_page("Wii Tube connected!", "<p>Return to your Wii - commenting is now enabled.</p>")


@app.route("/api/oauth/poll")
def api_oauth_poll():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "rate limited"}), 429
    _oauth_gc()
    code = _oauth_norm_code(request.args.get("code") or "")
    secret = (request.args.get("secret") or "").strip()
    sess = _OAUTH_PENDING.get(code)
    if not sess:
        return jsonify({"ready": False, "expired": True, "error": "invalid or expired code"})
    if not secret or not _secrets.compare_digest(secret, sess["secret"]):
        return jsonify({"ready": False, "error": "invalid code"}), 403
    if not sess["tokens"]:
        return jsonify({"ready": False})
    toks = sess["tokens"]
    _OAUTH_PENDING.pop(code, None)
    return jsonify({"ready": True, **toks})


@app.route("/api/oauth/refresh", methods=["POST"])
def api_oauth_refresh():
    import urllib.request as _ur, urllib.parse as _up, urllib.error as _ue
    if _rate_limited(_client_ip()):
        return jsonify({"error": "rate limited"}), 429
    rt = (request.form.get("rt") or "").strip()
    client_id = (os.environ.get("WEB_OAUTH_CLIENT_ID") or "").strip()
    client_secret = (os.environ.get("WEB_OAUTH_CLIENT_SECRET") or "").strip()
    if not rt or not client_id or not client_secret:
        return jsonify({"error": "missing refresh token or server config"}), 400
    body = _up.urlencode({
        "refresh_token": rt, "client_id": client_id,
        "client_secret": client_secret, "grant_type": "refresh_token",
    }).encode("utf-8")
    try:
        req = _ur.Request("https://oauth2.googleapis.com/token", data=body, method="POST")
        with _ur.urlopen(req, timeout=15) as r:
            tok = json.loads(r.read().decode("utf-8"))
        return jsonify({"access_token": tok.get("access_token", ""),
                        "expires_in": int(tok.get("expires_in") or 3000)})
    except _ue.HTTPError as e:
        return jsonify({"error": "refresh rejected"}), 401
    except Exception as e:
        return jsonify({"error": str(e)[:120]}), 502


@app.route("/stream/<video_id>")
def stream_video(video_id: str):
    if _rate_limited(_client_ip()):
        return Response("Rate limit exceeded", status=429)

    quality = (request.args.get("q") or "2").strip()
    if quality not in QUALITY_MAX_HEIGHT:
        quality = "2"
    if not VIDEO_ID_RE.match(video_id):
        return Response("Invalid video ID", status=400)

    max_h = QUALITY_MAX_HEIGHT[quality]
    cached_path = CACHE_DIR / f"{video_id}_{max_h}.mp4"
    if cached_path.exists() and cached_path.stat().st_size > 1024:
        os.utime(cached_path, None)
        resp = send_file(
            cached_path,
            mimetype="video/mp4",
            as_attachment=False,
            conditional=True,
        )
        resp.headers["Accept-Ranges"] = "bytes"
        resp.headers["Cache-Control"] = "public, max-age=300"
        return resp

    if FFMPEG_EXE:
        entry, err = _extract_live_streams(video_id, quality)
        if entry and not err and entry.get("is_live"):
            cmd = [
                FFMPEG_EXE, "-loglevel", "error",
                "-reconnect", "1", "-reconnect_streamed", "1", "-reconnect_delay_max", "2",
                "-rw_timeout", "10000000",
                "-live_start_index", "-3",
            ]
            cmd += _build_ffmpeg_header_args(entry.get("video_headers") or {})
            cmd += ["-i", entry["video_url"]]
            if entry.get("audio_url"):
                cmd += [
                    "-reconnect", "1", "-reconnect_streamed", "1", "-reconnect_delay_max", "2",
                    "-rw_timeout", "10000000",
                    "-live_start_index", "-3",
                ]
                cmd += _build_ffmpeg_header_args(entry.get("audio_headers") or {})
                cmd += ["-i", entry["audio_url"]]
            cmd += [
                "-fflags", "+genpts+discardcorrupt",
                "-avoid_negative_ts", "make_zero",
                "-c:v", "copy",
                "-c:a", "aac", "-b:a", "128k", "-ar", "44100", "-ac", "2",
                "-f", "matroska", "pipe:1",
            ]

            def generate():
                proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=None, bufsize=65536)
                try:
                    while True:
                        chunk = proc.stdout.read(4096)
                        if not chunk:
                            break
                        yield chunk
                finally:
                    try:
                        proc.kill()
                    except Exception:
                        pass
                    try:
                        proc.wait(timeout=2)
                    except Exception:
                        pass

            return Response(generate(), mimetype="video/x-matroska", headers={
                "Cache-Control": "no-store",
                "X-Accel-Buffering": "no",
            })

    path, _, err = _ensure_cached_mp4(video_id, quality)
    if err or not path:
        return Response(err or "Stream unavailable", status=502)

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


# ---------------------------------------------------------------------------
# Wii Tube Device Connect (4-digit TV Code web remote)
# ---------------------------------------------------------------------------
def _cleanup_rooms() -> None:
    now = time.time()
    stale = [c for c, r in _rooms.items() if now - r["ts"] > ROOM_TTL_SEC]
    for c in stale:
        _rooms.pop(c, None)


def _extract_video_id(text: str) -> str | None:
    text = (text or "").strip()
    if VIDEO_ID_RE.match(text):
        return text
    m = YT_URL_ID_RE.search(text)
    if m:
        return m.group(1)
    return None


STATE_LABELS = {
    "idle": "Waiting for video...",
    "loading": "Loading onto Wii...",
    "playing": "Playing video",
    "buffering": "Buffering...",
    "paused": "Paused",
    "complete": "Video complete",
    "stopped": "Stopped",
}


@app.route("/api/remote/create", methods=["GET", "POST"])
def remote_create():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded."}), 429
    with _rooms_lock:
        _cleanup_rooms()
        if len(_rooms) >= MAX_ROOMS:
            oldest = min(_rooms.items(), key=lambda kv: kv[1]["ts"])[0]
            _rooms.pop(oldest, None)
        code = None
        for _ in range(50):
            cand = (
                f"{random.randint(1000, 9999)}-"
                f"{random.choice(string.ascii_lowercase)}"
                f"{random.choice(string.ascii_uppercase)}"
                f"{random.choice(string.ascii_lowercase)}"
                f"{random.choice(string.ascii_uppercase)}"
            )
            if cand not in _rooms:
                code = cand
                break
        if not code:
            return jsonify({"error": "No pairing codes available."}), 503
        _rooms[code] = {
            "ts": time.time(),
            "queue": deque(maxlen=20),
            "now": None,
            "status": "idle",
        }
    return jsonify({
        "code": code,
        "remoteUrl": "https://wiitube.org/remote",
    })


@app.route("/api/remote/send", methods=["POST"])
def remote_send():
    if _rate_limited(_client_ip()):
        return jsonify({"error": "Rate limit exceeded."}), 429
    data = request.get_json(silent=True) or {}
    code = str(data.get("code") or "").strip()
    if not ROOM_CODE_RE.match(code):
        return jsonify({"error": "Enter the TV code shown on Wii Tube (e.g. 1234-aBcD)."}), 400
    action = str(data.get("action") or "play").strip().lower()

    with _rooms_lock:
        _cleanup_rooms()
        room = _rooms.get(code)
        if not room:
            return jsonify({"error": "TV code not found or expired. Open Device Connect on Wii Tube."}), 404
        room["ts"] = time.time()

    if action in ("stop", "pause", "seek_back", "seek_fwd"):
        with _rooms_lock:
            if code in _rooms:
                _rooms[code]["queue"].append({"action": action})
                if action == "stop":
                    _rooms[code]["status"] = "stopped"
                    _rooms[code]["now"] = None
                elif action == "pause":
                    cur = _rooms[code].get("status", "playing")
                    _rooms[code]["status"] = "playing" if cur == "paused" else "paused"
                st = _rooms[code]["status"]
        return jsonify({"status": st, "label": STATE_LABELS.get(st, st)})

    is_queue = (action == "queue")
    raw_input = str(data.get("input") or "").strip()
    if not raw_input:
        return jsonify({"error": "Paste a YouTube link/ID or search query."}), 400

    vid = _extract_video_id(raw_input)
    title = str(data.get("title") or "").strip()[:120]
    if not vid:
        try:
            hits = _search_videos(raw_input, 1)
        except Exception as exc:
            return jsonify({"error": f"Search failed: {str(exc)[:120]}"}), 502
        if not hits:
            return jsonify({"error": "No matching YouTube video found."}), 404
        vid = hits[0]["id"]
        title = hits[0]["title"]
    elif not title:
        title = f"Video {vid}"

    thumb = f"https://i.ytimg.com/vi/{vid}/mqdefault.jpg"
    cmd = {"action": "play", "videoId": vid, "title": title, "thumbnail": thumb}
    with _rooms_lock:
        if code in _rooms:
            _rooms[code]["queue"].append(cmd)
            if not is_queue:
                _rooms[code]["now"] = cmd
                _rooms[code]["status"] = "loading"
            _rooms[code]["ts"] = time.time()
            q_list = [{"videoId": c.get("videoId", ""), "title": c.get("title", "")} for c in _rooms[code]["queue"] if c.get("action") == "play"]

    if is_queue:
        return jsonify({
            "status": "queued",
            "label": "Added to Queue",
            "message": "Added to Wii Tube queue",
            "videoId": vid,
            "title": title,
            "thumbnail": thumb,
            "queue": q_list,
        })

    return jsonify({
        "status": "loading",
        "label": STATE_LABELS["loading"],
        "message": "Playing YouTube on TV",
        "videoId": vid,
        "title": title,
        "thumbnail": thumb,
        "queue": q_list,
    })


@app.route("/api/remote/state", methods=["POST"])
def remote_state():
    data = request.get_json(silent=True) or {}
    code = str(data.get("code") or "").strip()
    state = str(data.get("state") or "").strip().lower()
    if not ROOM_CODE_RE.match(code) or state not in STATE_LABELS:
        return jsonify({"error": "Invalid code or state"}), 400
    with _rooms_lock:
        room = _rooms.get(code)
        if not room:
            return jsonify({"error": "Room not found"}), 404
        room["status"] = state
        room["ts"] = time.time()
        title = str(data.get("title") or "").strip()[:120]
        vid = str(data.get("videoId") or "").strip()
        if title and room.get("now") is not None:
            room["now"]["title"] = title
        elif title and VIDEO_ID_RE.match(vid):
            room["now"] = {
                "videoId": vid,
                "title": title,
                "thumbnail": f"https://i.ytimg.com/vi/{vid}/mqdefault.jpg",
            }
    return jsonify({"ok": True, "status": state, "label": STATE_LABELS[state]})


@app.route("/api/remote/status")
def remote_status():
    code = str(request.args.get("code") or "").strip()
    if not ROOM_CODE_RE.match(code):
        return jsonify({"error": "Invalid code"}), 400
    with _rooms_lock:
        _cleanup_rooms()
        room = _rooms.get(code)
        if not room:
            return jsonify({"status": "expired", "label": "TV code expired"})
        st = room.get("status", "idle")
        now = room.get("now") or {}
        q_list = [{"videoId": c.get("videoId", ""), "title": c.get("title", "")} for c in room["queue"] if c.get("action") == "play"]
    return jsonify({
        "status": st,
        "label": STATE_LABELS.get(st, st),
        "title": now.get("title", ""),
        "thumbnail": now.get("thumbnail", ""),
        "videoId": now.get("videoId", ""),
        "queue": q_list,
    })


_sb_cache: dict[str, tuple[float, list]] = {}


@app.route("/api/sponsorblock")
def api_sponsorblock():
    vid = (request.args.get("id") or "").strip()
    if not VIDEO_ID_RE.match(vid):
        return jsonify({"segments": []}), 400
    now = time.time()
    cached = _sb_cache.get(vid)
    if cached and (now - cached[0]) < 3600:
        return jsonify({"videoId": vid, "segments": cached[1]})
    segments = []
    try:
        r = requests.get(
            "https://sponsor.ajay.app/api/skipSegments",
            params={"videoID": vid, "categories": '["sponsor","intro","outro","selfpromo"]'},
            timeout=4,
        )
        if r.status_code == 200:
            for item in (r.json() or []):
                seg = item.get("segment")
                if isinstance(seg, list) and len(seg) == 2:
                    segments.append({
                        "start": float(seg[0]),
                        "end": float(seg[1]),
                        "category": str(item.get("category") or "sponsor"),
                    })
    except Exception:
        pass
    _sb_cache[vid] = (now, segments)
    return jsonify({"videoId": vid, "segments": segments})


@app.route("/api/captions")
def api_captions():
    vid = (request.args.get("id") or "").strip()
    lang = (request.args.get("lang") or "en").strip()[:12]
    if not VIDEO_ID_RE.match(vid):
        return jsonify({"error": "Invalid video ID"}), 400
    try:
        with yt_dlp.YoutubeDL(_with_cookies({
            "quiet": True,
            "no_warnings": True,
            "noplaylist": True,
            "skip_download": True,
            "socket_timeout": 12,
        })) as ydl:
            info = ydl.extract_info(f"https://www.youtube.com/watch?v={vid}", download=False)
        subs = (info or {}).get("subtitles") or {}
        auto = (info or {}).get("automatic_captions") or {}
        tracks = []
        matched_lang = lang
        for src in (subs, auto):
            if src.get(lang):
                tracks = src[lang]
                matched_lang = lang
                break
            for k in src:
                if k.lower() == lang.lower() or k.lower().startswith(lang.lower() + "-"):
                    tracks = src[k]
                    matched_lang = k
                    break
            if tracks:
                break
        if not tracks:
            for src in (subs, auto):
                for k, v in src.items():
                    if k != "live_chat" and v:
                        tracks = v
                        matched_lang = k
                        break
                if tracks:
                    break
        chosen = None
        for ext in ("vtt", "srv1", "json3", "ttml"):
            for t in tracks:
                if t.get("ext") == ext and t.get("url"):
                    chosen = {"lang": matched_lang, "ext": ext, "url": t["url"]}
                    break
            if chosen:
                break
        if not chosen:
            return jsonify({"videoId": vid, "available": False, "track": None})
        if (request.args.get("raw") or "").strip().lower() in ("1", "srt", "vtt"):
            try:
                cand_urls = []
                orig_url = chosen["url"]
                cand_urls.append(orig_url)
                if "fmt=vtt" in orig_url:
                    cand_urls.append(orig_url.replace("fmt=vtt", "fmt=srt"))
                for t in tracks:
                    tu = t.get("url")
                    if tu and tu not in cand_urls:
                        cand_urls.append(tu)
                raw_bytes = None
                last_err = None
                with yt_dlp.YoutubeDL(_with_cookies({"quiet": True, "no_warnings": True, "socket_timeout": 12})) as ydl2:
                    for tu in cand_urls[:4]:
                        try:
                            raw_bytes = ydl2.urlopen(tu).read()
                            if raw_bytes and len(raw_bytes) > 8:
                                break
                        except Exception as e1:
                            last_err = e1
                if not raw_bytes:
                    return (f"Caption download failed: {str(last_err)[:120]}", 502)
                text = raw_bytes.decode("utf-8", errors="replace")
                if text.strip().startswith("{"):
                    # Convert YouTube json3 timedtext to SRT
                    data = json.loads(text)
                    out_lines = []
                    cue = 1
                    for ev in data.get("events", []):
                        segs = ev.get("segs")
                        if not segs:
                            continue
                        line = "".join(sg.get("utf8", "") for sg in segs).replace("\n", " ").strip()
                        if not line:
                            continue
                        t0 = int(ev.get("tStartMs", 0))
                        dur = int(ev.get("dDurationMs", 2000))
                        t1 = t0 + max(dur, 500)
                        def _fmt_ms(ms):
                            s, r = divmod(ms, 1000)
                            m, s = divmod(s, 60)
                            h, m = divmod(m, 60)
                            return f"{h:02d}:{m:02d}:{s:02d},{r:03d}"
                        out_lines.append(f"{cue}\n{_fmt_ms(t0)} --> {_fmt_ms(t1)}\n{line}\n")
                        cue += 1
                    text = "\n".join(out_lines)
                elif text.startswith("WEBVTT"):
                    out_lines = []
                    cue = 1
                    expect_text = False
                    for line in text.splitlines():
                        if line.startswith(("WEBVTT", "Kind:", "Language:")):
                            continue
                        if "-->" in line:
                            parts = line.replace(".", ",").split("-->")
                            t0 = parts[0].strip().split()[0]
                            t1 = parts[1].strip().split()[0]
                            if out_lines and out_lines[-1] != "":
                                out_lines.append("")
                            out_lines.append(str(cue))
                            cue += 1
                            out_lines.append(f"{t0} --> {t1}")
                            expect_text = True
                        else:
                            cleaned = re.sub(r"<[^>]+>", "", line).strip()
                            if cleaned:
                                out_lines.append(cleaned)
                                expect_text = False
                            elif not expect_text and out_lines and out_lines[-1] != "":
                                out_lines.append("")
                    text = "\n".join(out_lines) + "\n"
                if len(text.strip()) < 8:
                    return ("", 404)
                return Response(text, mimetype="text/plain; charset=utf-8")
            except Exception as sub_exc:
                return (f"Caption download failed: {str(sub_exc)[:120]}", 502)
        return jsonify({"videoId": vid, "available": True, "track": chosen})
    except Exception as exc:
        return jsonify({"videoId": vid, "available": False, "error": str(exc)[:140]}), 502


@app.route("/api/remote/poll")
def remote_poll():
    code = str(request.args.get("code") or "").strip()
    if not ROOM_CODE_RE.match(code):
        return jsonify({"action": "error", "error": "Invalid code"}), 400
    with _rooms_lock:
        _cleanup_rooms()
        room = _rooms.get(code)
        if not room:
            return jsonify({"action": "expired"})
        room["ts"] = time.time()
        if room["queue"]:
            return jsonify(room["queue"].popleft())
    return jsonify({"action": "none"})


REMOTE_HTML = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Wii Tube — Device Connect</title>
<style>
  * { box-sizing: border-box; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }
  body { margin: 0; background: #0f0f0f; color: #f1f1f1; min-height: 100vh; display: flex; align-items: center; justify-content: center; padding: 20px; }
  .card { width: 100%; max-width: 420px; background: #1a1a1a; border: 1px solid #303030; border-radius: 16px; padding: 24px; }
  h1 { margin: 0 0 6px; font-size: 21px; }
  p { margin: 0 0 16px; color: #aaa; font-size: 14px; line-height: 1.4; }
  label { display: block; font-size: 12px; color: #bbb; margin: 12px 0 6px; text-transform: uppercase; letter-spacing: .04em; }
  input { width: 100%; padding: 12px 14px; border-radius: 10px; border: 1px solid #3a3a3a; background: #0f0f0f; color: #fff; font-size: 16px; outline: none; }
  input:focus { border-color: #9e9e9e; }
  button { width: 100%; margin-top: 14px; padding: 13px; border: none; border-radius: 999px; background: #fff; color: #0f0f0f; font-size: 15px; font-weight: 700; cursor: pointer; }
  button.secondary { background: #2c2c2c; color: #fff; margin-top: 10px; }
  .controls { display: grid; grid-template-columns: 1fr 1.2fr 1fr; gap: 8px; margin-top: 12px; }
  .controls button { margin-top: 0; padding: 12px 6px; font-size: 14px; border-radius: 12px; background: #2e2e2e; color: #fff; }
  .controls button.main { background: #fff; color: #0f0f0f; }
  #now { display: none; text-align: center; }
  #now img { width: 100%; border-radius: 10px; margin: 12px 0 6px; background: #111; }
  .badge { display: inline-block; background: #262626; color: #d8d8d8; border: 1px solid #444; font-size: 12px; font-weight: 600; padding: 6px 14px; border-radius: 999px; margin-bottom: 10px; }
  .badge.playing { background: #1f3d28; color: #6ef08f; border-color: #2f6b41; }
  .badge.loading, .badge.buffering { background: #3b321b; color: #ffd479; border-color: #6b592c; }
  .badge.complete { background: #243347; color: #8fc3ff; border-color: #3a5578; }
  .sub { font-size: 12px; color: #888; margin-bottom: 8px; }
  .err { color: #ff7b7b; font-size: 13px; margin-top: 10px; min-height: 18px; }
</style>
</head>
<body>
<div class="card">
  <div id="form-view">
    <h1>Wii Tube Device Connect</h1>
    <p>Enter the TV code shown on your Wii (e.g. 1234-aBcD), then paste a YouTube link or search for a video.</p>
    <label for="code">TV Code</label>
    <input id="code" type="text" maxlength="9" placeholder="1234-aBcD" autocomplete="off">
    <label for="q">YouTube Link, Video ID, or Search</label>
    <input id="q" type="text" placeholder="https://youtu.be/... or search terms">
    <button onclick="sendPlay()">Play on TV</button>
    <div id="err" class="err"></div>
  </div>
  <div id="now">
    <div id="status-badge" class="badge loading">Loading onto Wii...</div>
    <div class="sub">Playing YouTube on TV</div>
    <h1 id="now-title">Video</h1>
    <img id="now-thumb" src="" alt="">
    <div class="controls">
      <button onclick="sendCmd('seek_back')">&#9194; -10s</button>
      <button class="main" id="pp-btn" onclick="sendCmd('pause')">Pause / Play</button>
      <button onclick="sendCmd('seek_fwd')">+10s &#9193;</button>
    </div>
    <button class="secondary" onclick="showForm()">Play Another Video</button>
    <button class="secondary" onclick="sendCmd('stop')">Stop TV</button>
  </div>
</div>
<script>
const codeEl = document.getElementById('code');
const qEl = document.getElementById('q');
const errEl = document.getElementById('err');
const formView = document.getElementById('form-view');
const nowView = document.getElementById('now');
const badgeEl = document.getElementById('status-badge');
const ppBtn = document.getElementById('pp-btn');
let pollTimer = null;

codeEl.value = localStorage.getItem('wt_code') || '';

function setBadge(status, label) {
  badgeEl.className = 'badge ' + (status || 'idle');
  badgeEl.textContent = label || status || 'Waiting...';
  if (status === 'paused') ppBtn.textContent = 'Play';
  else if (status === 'playing') ppBtn.textContent = 'Pause';
  else ppBtn.textContent = 'Pause / Play';
}

function startPolling() {
  stopPolling();
  pollTimer = setInterval(async () => {
    const code = codeEl.value.trim();
    if (!/^\\d{4}-[a-z][A-Z][a-z][A-Z]$/.test(code)) return;
    try {
      const r = await fetch('/api/remote/status?code=' + encodeURIComponent(code));
      const d = await r.json();
      setBadge(d.status, d.label);
      if (d.title) document.getElementById('now-title').textContent = d.title;
      if (d.thumbnail) document.getElementById('now-thumb').src = d.thumbnail;
    } catch (e) {}
  }, 1500);
}

function stopPolling() {
  if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
}

async function sendPlay() {
  errEl.textContent = '';
  const code = codeEl.value.trim();
  const input = qEl.value.trim();
  localStorage.setItem('wt_code', code);
  try {
    const r = await fetch('/api/remote/send', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({code, input})
    });
    const d = await r.json();
    if (!r.ok) { errEl.textContent = d.error || 'Could not send video.'; return; }
    document.getElementById('now-title').textContent = d.title || 'YouTube Video';
    document.getElementById('now-thumb').src = d.thumbnail || '';
    setBadge('loading', 'Loading onto Wii...');
    formView.style.display = 'none';
    nowView.style.display = 'block';
    startPolling();
  } catch (e) { errEl.textContent = 'Connection failed.'; }
}

async function sendCmd(action) {
  const code = codeEl.value.trim();
  try {
    const r = await fetch('/api/remote/send', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({code, action})
    });
    const d = await r.json();
    if (d.status) setBadge(d.status, d.label);
    if (action === 'stop') { stopPolling(); showForm(); }
  } catch (e) {}
}

function showForm() { stopPolling(); nowView.style.display = 'none'; formView.style.display = 'block'; }
</script>
</body>
</html>
"""


@app.route("/remote")
def remote_ui():
    return Response(REMOTE_HTML, mimetype="text/html")


if __name__ == "__main__":
    from werkzeug.serving import WSGIRequestHandler

    class NoChunkedHandler(WSGIRequestHandler):
        # MPlayer/WiiMC on Wii does not decode HTTP/1.1 Transfer-Encoding: chunked.
        # Serving HTTP/1.0 guarantees raw unchunked stream bytes straight from byte 0.
        protocol_version = "HTTP/1.0"

    if RELAY_URL and RELAY_TOKEN:
        threading.Thread(target=_relay_worker_loop, daemon=True).start()
    port = int(os.environ.get("PORT", "8080"))
    print(f"Wii Tube Proxy Server running on http://0.0.0.0:{port} (ffmpeg={FFMPEG_EXE or 'missing'}, HTTP/1.0 raw streams)")
    app.run(host="0.0.0.0", port=port, threaded=True, request_handler=NoChunkedHandler)
