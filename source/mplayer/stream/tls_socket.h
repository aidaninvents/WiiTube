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

#ifdef __cplusplus
}
#endif

#endif /* _TLS_SOCKET_H_ */
