/*
 * Lightweight BearSSL TLS 1.2 socket wrapper for Wii (libogc / IOS sockets).
 * Shared by Wii Tube's HTTP/InnerTube client and MPlayer stream layer.
 */

#include "tls_socket.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <malloc.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>
#include <bearssl.h>

#define TLS_MAX_SLOTS     8
#define TLS_CHUNK_MAX     2048
#define IOS_EAGAIN        (-56)
#define TLS_IO_TIMEOUT_MS 10000
static int g_tls_recv_timeout_ms = TLS_IO_TIMEOUT_MS;

void tls_set_recv_timeout_ms(int ms)
{
    g_tls_recv_timeout_ms = (ms >= 5000 && ms <= 120000) ? ms : TLS_IO_TIMEOUT_MS;
}

/*
 * Minimal X.509 "accept-leaf-pubkey" verifier.
 * Extracts the server's RSA or EC public key from the leaf certificate so
 * TLS 1.2 ECDHE-RSA / ECDHE-ECDSA handshakes succeed on Wii without needing
 * an embedded, regularly-updated CA root store or guaranteed RTC clock.
 *
 * Trade-off: skips CA chain & expiry verification. Wii Tube only performs
 * read-only public YouTube browsing/streaming with no passwords or cookies.
 */
typedef struct {
    const br_x509_class *vtable;
    br_x509_decoder_context ctx;
    unsigned char key_data[1024];
    size_t key_len;
    br_x509_pkey pkey;
    int got_leaf;
    int in_leaf;
    int err;
} x509_noanchor_ctx;

static void xna_start_chain(const br_x509_class **ctx, const char *server_name)
{
    x509_noanchor_ctx *xc = (x509_noanchor_ctx *)(void *)ctx;
    (void)server_name;
    xc->got_leaf = 0;
    xc->in_leaf = 0;
    xc->key_len = 0;
    xc->err = 0;
    memset(&xc->pkey, 0, sizeof(xc->pkey));
}

static void xna_start_cert(const br_x509_class **ctx, uint32_t length)
{
    x509_noanchor_ctx *xc = (x509_noanchor_ctx *)(void *)ctx;
    (void)length;
    if (!xc->got_leaf) {
        xc->in_leaf = 1;
        br_x509_decoder_init(&xc->ctx, NULL, NULL);
    } else {
        xc->in_leaf = 0;
    }
}

static void xna_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
    x509_noanchor_ctx *xc = (x509_noanchor_ctx *)(void *)ctx;
    if (xc->in_leaf) {
        br_x509_decoder_push(&xc->ctx, buf, len);
    }
}

static void xna_end_cert(const br_x509_class **ctx)
{
    x509_noanchor_ctx *xc = (x509_noanchor_ctx *)(void *)ctx;
    if (xc->in_leaf) {
        xc->in_leaf = 0;
        xc->got_leaf = 1;
        xc->err = br_x509_decoder_last_error(&xc->ctx);
        if (xc->err == 0) {
            const br_x509_pkey *pk = br_x509_decoder_get_pkey(&xc->ctx);
            if (pk == NULL) {
                xc->err = BR_ERR_X509_EMPTY_CHAIN;
            } else if (pk->key_type == BR_KEYTYPE_RSA) {
                if (pk->key.rsa.nlen + pk->key.rsa.elen <= sizeof(xc->key_data)) {
                    memcpy(xc->key_data, pk->key.rsa.n, pk->key.rsa.nlen);
                    memcpy(xc->key_data + pk->key.rsa.nlen, pk->key.rsa.e, pk->key.rsa.elen);
                    xc->pkey.key_type = BR_KEYTYPE_RSA;
                    xc->pkey.key.rsa.n = xc->key_data;
                    xc->pkey.key.rsa.nlen = pk->key.rsa.nlen;
                    xc->pkey.key.rsa.e = xc->key_data + pk->key.rsa.nlen;
                    xc->pkey.key.rsa.elen = pk->key.rsa.elen;
                } else {
                    xc->err = BR_ERR_X509_LIMIT_EXCEEDED;
                }
            } else if (pk->key_type == BR_KEYTYPE_EC) {
                if (pk->key.ec.qlen <= sizeof(xc->key_data)) {
                    memcpy(xc->key_data, pk->key.ec.q, pk->key.ec.qlen);
                    xc->pkey.key_type = BR_KEYTYPE_EC;
                    xc->pkey.key.ec.curve = pk->key.ec.curve;
                    xc->pkey.key.ec.q = xc->key_data;
                    xc->pkey.key.ec.qlen = pk->key.ec.qlen;
                } else {
                    xc->err = BR_ERR_X509_LIMIT_EXCEEDED;
                }
            } else {
                xc->err = BR_ERR_X509_UNSUPPORTED;
            }
        }
    }
}

static unsigned xna_end_chain(const br_x509_class **ctx)
{
    x509_noanchor_ctx *xc = (x509_noanchor_ctx *)(void *)ctx;
    if (!xc->got_leaf)
        return BR_ERR_X509_EMPTY_CHAIN;
    return (unsigned)xc->err;
}

static const br_x509_pkey *xna_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
    const x509_noanchor_ctx *xc = (const x509_noanchor_ctx *)(const void *)ctx;
    if (usages != NULL) {
        *usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
    }
    return xc->err == 0 && xc->got_leaf ? &xc->pkey : NULL;
}

static const br_x509_class x509_noanchor_vtable = {
    sizeof(x509_noanchor_ctx),
    xna_start_chain,
    xna_start_cert,
    xna_append,
    xna_end_cert,
    xna_end_chain,
    xna_get_pkey
};

typedef struct {
    int fd;
    int handshake_done;
    br_ssl_client_context sc;
    x509_noanchor_ctx xc;
    br_sslio_context ioc;
    unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
    unsigned char rx_bounce[TLS_CHUNK_MAX] __attribute__((aligned(32)));
    unsigned char tx_bounce[TLS_CHUNK_MAX] __attribute__((aligned(32)));
} tls_slot_t;

static tls_slot_t *g_slots[TLS_MAX_SLOTS];
static volatile uint32_t g_tls_fd_mask = 0;
static volatile int g_tls_high_count = 0;
static mutex_t g_mutex = LWP_MUTEX_NULL;

static inline int fd_maybe_tls(int fd)
{
    if (fd >= 0 && fd < 32)
        return (g_tls_fd_mask & (1u << fd)) != 0;
    return g_tls_high_count > 0;
}
static br_x509_minimal_context g_dummy_xc;
static int g_last_tls_err = 0;
static char g_debug_err[128] = {0};
static void (*g_status_cb)(const char *) = NULL;

void tls_set_debug_error(const char *msg)
{
    if (msg) {
        strncpy(g_debug_err, msg, sizeof(g_debug_err) - 1);
        g_debug_err[sizeof(g_debug_err) - 1] = 0;
    } else {
        g_debug_err[0] = 0;
    }
}

const char *tls_debug_error(void)
{
    return g_debug_err;
}

static int dns_query_udp(const char *host, const char *dns_ip, unsigned int *out_ip)
{
    static unsigned char pkt[512] __attribute__((aligned(32)));
    static unsigned char resp[512] __attribute__((aligned(32)));
    size_t pos = 12;
    const char *p = host;
    int s, fl;
    struct sockaddr_in sa;
    u64 start;
    int r = -1;
    unsigned short qd, an, i;
    size_t off;

    if (!host || !host[0] || !out_ip)
        return 0;

    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x57; pkt[1] = 0x54; /* TXID "WT" */
    pkt[2] = 0x01;                /* RD=1 */
    pkt[5] = 0x01;                /* QDCOUNT=1 */

    while (*p) {
        const char *dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (len == 0 || len > 63 || pos + 1 + len + 5 >= sizeof(pkt))
            return 0;
        pkt[pos++] = (unsigned char)len;
        memcpy(pkt + pos, p, len);
        pos += len;
        if (!dot) break;
        p = dot + 1;
    }
    pkt[pos++] = 0;
    pkt[pos++] = 0; pkt[pos++] = 1; /* QTYPE = A */
    pkt[pos++] = 0; pkt[pos++] = 1; /* QCLASS = IN */

    s = net_socket(PF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0)
        return 0;

    fl = net_fcntl(s, F_GETFL, 0);
    if (fl >= 0)
        net_fcntl(s, F_SETFL, fl | 0x04);

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_len = sizeof(sa);
    sa.sin_port = htons(53);
    sa.sin_addr.s_addr = inet_addr(dns_ip);

    if (net_sendto(s, pkt, (int)pos, 0, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        net_close(s);
        return 0;
    }

    start = gettime();
    while (ticks_to_millisecs(gettime() - start) < 2500) {
        struct sockaddr_in from;
        socklen_t fromlen = sizeof(from);
        r = net_recvfrom(s, resp, sizeof(resp), 0, (struct sockaddr *)&from, &fromlen);
        if (r > 12)
            break;
        usleep(20 * 1000);
    }
    net_close(s);

    if (r <= 12 || resp[0] != 0x57 || resp[1] != 0x54 || (resp[3] & 0x0F) != 0)
        return 0;

    qd = (unsigned short)((resp[4] << 8) | resp[5]);
    an = (unsigned short)((resp[6] << 8) | resp[7]);
    if (an == 0)
        return 0;

    off = 12;
    for (i = 0; i < qd && off < (size_t)r; i++) {
        while (off < (size_t)r && resp[off] != 0) {
            if ((resp[off] & 0xC0) == 0xC0) { off += 2; goto q_done; }
            off += 1 + resp[off];
        }
        off++;
    q_done:
        off += 4;
    }

    for (i = 0; i < an && off + 10 <= (size_t)r; i++) {
        unsigned short rtype, rdlen;
        if ((resp[off] & 0xC0) == 0xC0) off += 2;
        else {
            while (off < (size_t)r && resp[off] != 0) off += 1 + resp[off];
            off++;
        }
        if (off + 10 > (size_t)r) break;
        rtype = (unsigned short)((resp[off] << 8) | resp[off + 1]);
        rdlen = (unsigned short)((resp[off + 8] << 8) | resp[off + 9]);
        off += 10;
        if (rtype == 1 && rdlen == 4 && off + 4 <= (size_t)r) {
            memcpy(out_ip, resp + off, 4);
            return 1;
        }
        off += rdlen;
    }
    return 0;
}

int tls_dns_resolve(const char *host, unsigned int *out_ip)
{
    if (dns_query_udp(host, "8.8.8.8", out_ip))
        return 1;
    if (dns_query_udp(host, "1.1.1.1", out_ip))
        return 1;
    if (dns_query_udp(host, "9.9.9.9", out_ip))
        return 1;
    return 0;
}

int tls_last_error(void)
{
    return g_last_tls_err;
}

void tls_set_status_cb(void (*cb)(const char *))
{
    g_status_cb = cb;
}

static void tls_status(const char *msg)
{
    if (g_status_cb && msg)
        g_status_cb(msg);
}

static void tls_lock(void)
{
    if (g_mutex == LWP_MUTEX_NULL) {
        LWP_MutexInit(&g_mutex, false);
    }
    LWP_MutexLock(g_mutex);
}

static void tls_unlock(void)
{
    if (g_mutex != LWP_MUTEX_NULL) {
        LWP_MutexUnlock(g_mutex);
    }
}

static tls_slot_t *find_slot_locked(int fd)
{
    int i;
    if (fd < 0) return NULL;
    for (i = 0; i < TLS_MAX_SLOTS; i++) {
        if (g_slots[i] && g_slots[i]->fd == fd)
            return g_slots[i];
    }
    return NULL;
}

static int sock_read_cb(void *ctx, unsigned char *buf, size_t len)
{
    tls_slot_t *slot = (tls_slot_t *)ctx;
    size_t chunk = (len > TLS_CHUNK_MAX) ? TLS_CHUNK_MAX : len;
    u64 start = gettime();
    char msg[64];

    if (!slot->handshake_done) {
        tls_status("3b/5 TLS waiting for server...");
    }

    for (;;) {
        int r = net_recv(slot->fd, slot->rx_bounce, (int)chunk, 0);
        if (r > 0) {
            memcpy(buf, slot->rx_bounce, (size_t)r);
            return r;
        }
        if (r == 0) {
            if (!slot->handshake_done)
                tls_status("3b/5 TLS peer closed (r=0)");
            return -1;
        }
        if (r == IOS_EAGAIN || r == -11) {
            if (ticks_to_millisecs(gettime() - start) > g_tls_recv_timeout_ms) {
                if (!slot->handshake_done)
                    tls_status("3b/5 TLS recv timeout");
                return -1;
            }
            usleep(2 * 1000);
            continue;
        }
        if (!slot->handshake_done) {
            snprintf(msg, sizeof(msg), "3b/5 TLS recv err %d", r);
            tls_status(msg);
        }
        return -1;
    }
}

static int sock_write_cb(void *ctx, const unsigned char *buf, size_t len)
{
    tls_slot_t *slot = (tls_slot_t *)ctx;
    size_t chunk = (len > TLS_CHUNK_MAX) ? TLS_CHUNK_MAX : len;
    u64 start = gettime();
    char msg[64];

    memcpy(slot->tx_bounce, buf, chunk);

    if (!slot->handshake_done) {
        snprintf(msg, sizeof(msg), "3a/5 TLS send %uB...", (unsigned)chunk);
        tls_status(msg);
    }

    for (;;) {
        int w = net_send(slot->fd, slot->tx_bounce, (int)chunk, 0);
        if (w > 0)
            return w;
        if (w == 0 || w == IOS_EAGAIN || w == -11) {
            if (ticks_to_millisecs(gettime() - start) > g_tls_recv_timeout_ms) {
                if (!slot->handshake_done) {
                    snprintf(msg, sizeof(msg), "3a/5 TLS send timeout (%d)", w);
                    tls_status(msg);
                }
                return -1;
            }
            usleep(2 * 1000);
            continue;
        }
        if (!slot->handshake_done) {
            snprintf(msg, sizeof(msg), "3a/5 TLS send err %d", w);
            tls_status(msg);
        }
        return -1;
    }
}

static void seed_entropy(br_ssl_engine_context *eng, int fd, const char *host)
{
    unsigned char seed[32];
    u64 t = gettime();
    uintptr_t p = (uintptr_t)eng ^ (uintptr_t)host;
    uint32_t s = (uint32_t)(t ^ (t >> 32) ^ p ^ (uint32_t)(fd * 2654435761u));
    int i;
    size_t hlen = host ? strlen(host) : 0;
    for (i = 0; i < 32; i++) {
        s = s * 1664525u + 1013904223u;
        t = gettime();
        seed[i] = (unsigned char)((s >> 16) ^ (unsigned char)t ^ (hlen ? (unsigned char)host[i % hlen] : 0));
    }
    br_ssl_engine_inject_entropy(eng, seed, sizeof(seed));
}

int tls_attach(int fd, const char *hostname)
{
    int i, slot_idx = -1;
    tls_slot_t *slot;

    if (fd < 0 || !hostname || !hostname[0])
        return -1;

    /* 32-byte aligned allocation for Wii IOS IPC safety */
    slot = (tls_slot_t *)memalign(32, sizeof(tls_slot_t));
    if (!slot)
        return -1;
    memset(slot, 0, sizeof(tls_slot_t));

    slot->fd = fd;
    slot->handshake_done = 0;
    slot->xc.vtable = &x509_noanchor_vtable;

    br_ssl_client_init_full(&slot->sc, &g_dummy_xc, NULL, 0);
    br_ssl_engine_set_x509(&slot->sc.eng, &slot->xc.vtable);
    br_ssl_engine_set_buffer(&slot->sc.eng, slot->iobuf, sizeof(slot->iobuf), 1);
    seed_entropy(&slot->sc.eng, fd, hostname);

    if (!br_ssl_client_reset(&slot->sc, hostname, 0)) {
        g_last_tls_err = br_ssl_engine_last_error(&slot->sc.eng);
        free(slot);
        return -1;
    }

    br_sslio_init(&slot->ioc, &slot->sc.eng,
                  sock_read_cb, slot,
                  sock_write_cb, slot);

    tls_lock();
    for (i = 0; i < TLS_MAX_SLOTS; i++) {
        if (!g_slots[i]) {
            slot_idx = i;
            break;
        }
    }
    if (slot_idx < 0) {
        tls_unlock();
        free(slot);
        return -1;
    }
    g_slots[slot_idx] = slot;
    if (fd >= 0 && fd < 32)
        g_tls_fd_mask |= (1u << fd);
    else
        g_tls_high_count++;
    tls_unlock();
    return 0;
}

int tls_is_attached(int fd)
{
    int found;
    if (!fd_maybe_tls(fd))
        return 0;
    tls_lock();
    found = (find_slot_locked(fd) != NULL);
    tls_unlock();
    return found;
}

int tls_send(int fd, const void *buf, int len, int flags)
{
    tls_slot_t *slot;
    if (len <= 0)
        return 0;

    if (!fd_maybe_tls(fd))
        return net_send(fd, buf, len, flags);

    tls_lock();
    slot = find_slot_locked(fd);
    tls_unlock();

    if (!slot)
        return net_send(fd, buf, len, flags);

    if (br_sslio_write_all(&slot->ioc, buf, (size_t)len) < 0) {
        g_last_tls_err = br_ssl_engine_last_error(&slot->sc.eng);
        return -1;
    }
    if (br_sslio_flush(&slot->ioc) < 0) {
        g_last_tls_err = br_ssl_engine_last_error(&slot->sc.eng);
        return -1;
    }
    slot->handshake_done = 1;
    g_last_tls_err = 0;
    return len;
}

int tls_recv(int fd, void *buf, int len, int flags)
{
    tls_slot_t *slot;
    int r;
    if (len <= 0)
        return 0;

    if (!fd_maybe_tls(fd)) {
        slot = NULL;
    } else {
        tls_lock();
        slot = find_slot_locked(fd);
        tls_unlock();
    }

    if (!slot) {
        static int tr_big = 0;
        int log_it = (len >= 4096 && tr_big < 6);
        int my_i = log_it ? tr_big++ : -1;
        u64 start = gettime();
        if (log_it) {
            char db[64];
            snprintf(db, sizeof(db), "TR_s_%d_fd=%d_len=%d", my_i, fd, len);
            wt_dbg(db);
        }
        for (;;) {
            r = net_recv(fd, buf, len, flags);
            if (r == IOS_EAGAIN || r == -11) {
                if (ticks_to_millisecs(gettime() - start) > g_tls_recv_timeout_ms) {
                    wt_dbg("TR_TIMEOUT");
                    return -1;
                }
                usleep(2 * 1000);
                continue;
            }
            if (log_it || r <= 0) {
                char db[64];
                snprintf(db, sizeof(db), "TR_e_%d_r=%d", my_i, r);
                wt_dbg(db);
            }
            return r;
        }
    }

    r = br_sslio_read(&slot->ioc, buf, (size_t)len);
    if (r < 0) {
        int err = br_ssl_engine_last_error(&slot->sc.eng);
        if (br_ssl_engine_current_state(&slot->sc.eng) == BR_SSL_CLOSED &&
            err == BR_ERR_OK) {
            return 0;
        }
        g_last_tls_err = err;
        return -1;
    }
    slot->handshake_done = 1;
    return r;
}

int tls_close(int fd)
{
    int i;
    tls_slot_t *slot = NULL;

    tls_lock();
    for (i = 0; i < TLS_MAX_SLOTS; i++) {
        if (g_slots[i] && g_slots[i]->fd == fd) {
            slot = g_slots[i];
            g_slots[i] = NULL;
            if (fd >= 0 && fd < 32)
                g_tls_fd_mask &= ~(1u << fd);
            else if (g_tls_high_count > 0)
                g_tls_high_count--;
            break;
        }
    }
    tls_unlock();

    if (slot) {
        br_ssl_engine_close(&slot->sc.eng);
        free(slot);
    }
    return net_close(fd);
}

void wt_dbg(const char *tag)
{
    int s;
    struct sockaddr_in sin;
    char req[256];
    int n;
    if (!tag) return;
    s = net_socket(PF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) return;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_len = sizeof(sin);
    sin.sin_port = htons(8080);
    sin.sin_addr.s_addr = htonl((192u << 24) | (168u << 16) | (1u << 8) | 11u);
    if (net_connect(s, (struct sockaddr *)&sin, sizeof(sin)) == 0) {
        n = snprintf(req, sizeof(req),
                     "GET /_dbg?t=%.120s HTTP/1.0\r\nHost: 192.168.1.11:8080\r\nConnection: close\r\n\r\n",
                     tag);
        if (n > 0) net_send(s, req, n, 0);
    }
    net_close(s);
}
