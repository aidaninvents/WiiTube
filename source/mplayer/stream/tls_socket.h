#ifndef _TLS_SOCKET_H_
#define _TLS_SOCKET_H_

#ifdef __cplusplus
extern "C" {
#endif

/* Attach a TLS 1.2 client session (BearSSL) to an already-connected TCP fd.
 * Returns 0 on success, -1 on error (leaves fd open for caller to close). */
int tls_attach(int fd, const char *hostname);

/* Drop-in replacements for net_send / net_recv / net_close.
 * Transparently use BearSSL for attached TLS fds, plain TCP otherwise. */
int tls_send(int fd, const void *buf, int len, int flags);
int tls_recv(int fd, void *buf, int len, int flags);
int tls_close(int fd);

/* Returns 1 if fd currently has an active TLS session attached. */
int tls_is_attached(int fd);

/* Returns last BearSSL error code from the most recent TLS failure (0 if none). */
int tls_last_error(void);

/* Optional live status callback for handshake/IO progress. */
void tls_set_status_cb(void (*cb)(const char *));

/* Adjust recv timeout in milliseconds (default 10000 ms). */
void tls_set_recv_timeout_ms(int ms);

/* Non-blocking UDP DNS A-record resolver (8.8.8.8 / 1.1.1.1).
 * Writes IPv4 address in network byte order to *out_ip. Returns 1 on success, 0 on failure. */
int tls_dns_resolve(const char *host, unsigned int *out_ip);

/* Diagnostic error string for MPlayer/Wii Tube playback errors. */
void tls_set_debug_error(const char *msg);
const char *tls_debug_error(void);

/* Temporary LAN diagnostic breadcrumb (prints on local proxy /_dbg). */
void wt_dbg(const char *tag);

#ifdef __cplusplus
}
#endif

#endif /* _TLS_SOCKET_H_ */
