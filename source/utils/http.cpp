/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * http.cpp
 *
 * HTTP operations
 * Written by dhewg/bushing, modified by Tantric
 ***************************************************************************/

#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <ogcsys.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/errno.h>
#include <fcntl.h>
#include <ctype.h>


#include "menu.h"
#include "http.h"
#include "wiimc.h"

//#define http_malloc malloc
//#define http_free free
//#define http_memalign memalign

#include "mem2_manager.h"
#define http_malloc(x) mem2_malloc(x, MEM2_OTHER)
#define http_free(x) mem2_free(x, MEM2_OTHER)
#define http_memalign(x,y) mem2_memalign(x,y, MEM2_OTHER)

#define MAX_SIZE (1024*1024*15)

extern "C" {
#include "mplayer/stream/url.h"
#include "mplayer/stream/tls_socket.h"
}

#define TCP_CONNECT_TIMEOUT 	8   // 8 secs to make a connection
#define TCP_SEND_SIZE 			(32 * 1024)
#define TCP_RECV_SIZE 			(32 * 1024)
#define TCP_BLOCK_RECV_TIMEOUT 	10000 // 10 secs to receive
#define TCP_BLOCK_SEND_TIMEOUT 	10000 // 10 secs to send
#define TCP_BLOCK_SIZE 			2048
#define HTTP_TIMEOUT 			10000 // 10 secs to get an http response
#define IOS_O_NONBLOCK			0x04

static char g_http_last_error[128] = {0};
static void (*g_http_status_cb)(const char *) = NULL;
static u32 g_http_read_timeout_ms = 15000;

void http_set_read_timeout_ms(u32 ms)
{
	g_http_read_timeout_ms = (ms >= 5000 && ms <= 120000) ? ms : 15000;
	tls_set_recv_timeout_ms((int)g_http_read_timeout_ms);
}

const char *http_last_error()
{
	return g_http_last_error;
}

void http_set_status_cb(void (*cb)(const char *))
{
	g_http_status_cb = cb;
	tls_set_status_cb(cb);
}

static void http_status_msg(const char *msg)
{
	if (g_http_status_cb && msg)
		g_http_status_cb(msg);
}

/* Non-blocking RFC 1035 UDP DNS A-record lookup with 3s timeout per server.
 * Avoids Dolphin/libogc net_gethostbyname() blocking hangs. */
static bool dns_resolve_udp_server(const char *host, const char *dns_ip, struct in_addr *out_addr)
{
	static u8 pkt[512] ATTRIBUTE_ALIGN(32);
	static u8 resp[512] ATTRIBUTE_ALIGN(32);
	memset(pkt, 0, sizeof(pkt));
	pkt[0] = 0x57; pkt[1] = 0x54; /* ID "WT" */
	pkt[2] = 0x01; pkt[3] = 0x00; /* standard recursive query */
	pkt[4] = 0x00; pkt[5] = 0x01; /* QDCOUNT = 1 */

	size_t pos = 12;
	const char *p = host;
	while (*p && pos + 64 < sizeof(pkt))
	{
		const char *dot = strchr(p, '.');
		size_t llen = dot ? (size_t)(dot - p) : strlen(p);
		if (llen == 0 || llen > 63) return false;
		pkt[pos++] = (u8)llen;
		memcpy(pkt + pos, p, llen);
		pos += llen;
		if (!dot) break;
		p = dot + 1;
	}
	pkt[pos++] = 0x00; /* root label */
	pkt[pos++] = 0x00; pkt[pos++] = 0x01; /* QTYPE = A */
	pkt[pos++] = 0x00; pkt[pos++] = 0x01; /* QCLASS = IN */

	s32 fd = net_socket(PF_INET, SOCK_DGRAM, IPPROTO_IP);
	if (fd < 0)
		return false;

	s32 flags = net_fcntl(fd, F_GETFL, 0);
	if (flags >= 0)
		net_fcntl(fd, F_SETFL, flags | IOS_O_NONBLOCK);

	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = PF_INET;
	sa.sin_len = sizeof(sa);
	sa.sin_port = htons(53);
	inet_aton(dns_ip, &sa.sin_addr);

	if (net_sendto(fd, pkt, (s32)pos, 0, (struct sockaddr *)&sa, sizeof(sa)) < 0)
	{
		net_close(fd);
		return false;
	}

	u64 start = gettime();
	s32 r = -1;
	while (ticks_to_millisecs(gettime() - start) < 2500)
	{
		socklen_t slen = sizeof(sa);
		r = net_recvfrom(fd, resp, sizeof(resp), 0, (struct sockaddr *)&sa, &slen);
		if (r >= 12)
			break;
		if (r < 0 && r != -EAGAIN && r != -56)
			break;
		usleep(20 * 1000);
	}
	net_close(fd);

	if (r < 12 || resp[0] != 0x57 || resp[1] != 0x54)
		return false;
	u16 qd = (u16)((resp[4] << 8) | resp[5]);
	u16 an = (u16)((resp[6] << 8) | resp[7]);
	if (an == 0)
		return false;

	size_t off = 12;
	for (u16 i = 0; i < qd && off < (size_t)r; i++)
	{
		while (off < (size_t)r && resp[off] != 0)
		{
			if ((resp[off] & 0xC0) == 0xC0) { off += 2; goto q_done; }
			off += 1 + resp[off];
		}
		off++;
	q_done:
		off += 4;
	}

	for (u16 i = 0; i < an && off + 10 <= (size_t)r; i++)
	{
		if ((resp[off] & 0xC0) == 0xC0) off += 2;
		else
		{
			while (off < (size_t)r && resp[off] != 0) off += 1 + resp[off];
			off++;
		}
		if (off + 10 > (size_t)r) break;
		u16 rtype = (u16)((resp[off] << 8) | resp[off + 1]);
		u16 rdlen = (u16)((resp[off + 8] << 8) | resp[off + 9]);
		off += 10;
		if (rtype == 1 && rdlen == 4 && off + 4 <= (size_t)r)
		{
			memcpy(&out_addr->s_addr, resp + off, 4);
			return true;
		}
		off += rdlen;
	}
	return false;
}

static int _httoi(const char *value)
{
	struct CHexMap
	{
		char chr;
		int value;
	};
	const int HexMapL = 16;
	CHexMap HexMap[HexMapL] =
	{
		{'0', 0}, {'1', 1},
		{'2', 2}, {'3', 3},
		{'4', 4}, {'5', 5},
		{'6', 6}, {'7', 7},
		{'8', 8}, {'9', 9},
		{'A', 10}, {'B', 11},
		{'C', 12}, {'D', 13},
		{'E', 14}, {'F', 15}
	};

	char *s = (char *)value;
	int result = 0;
	if (*s == '0' && toupper(*(s + 1)) == 'X') s += 2;
	bool firsttime = true;
	while (*s != '\0')
	{
		bool found = false;
		for (int i = 0; i < HexMapL; i++)
		{
			if (toupper(*s) == HexMap[i].chr)
			{
				if (!firsttime) result <<= 4;
				result |= HexMap[i].value;
				found = true;
				break;
			}
		}
		if (!found) break;
		s++;
		firsttime = false;
	}

	return result;
}

static s32 tcp_socket(void)
{
	s32 s, res;

	s = net_socket(PF_INET, SOCK_STREAM, IPPROTO_IP);
	if (s < 0)
		return s;

	// Switch off Nagle with TCP_NODELAY
	u32 nodelay = 1;
	net_setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&nodelay,sizeof(nodelay));

	res = net_fcntl(s, F_GETFL, 0);
	if (res < 0)
	{
		tls_close(s);
		return res;
	}

	res = net_fcntl(s, F_SETFL, res | IOS_O_NONBLOCK);
	if (res < 0)
	{
		tls_close(s);
		return res;
	}

	return s;
}

static s32 tcp_connect(char *host, const u16 port)
{
	struct sockaddr_in sa;
	struct in_addr val;
	s32 s, res;
	u64 t1;
	char msg[96];

	memset(&sa, 0, sizeof(struct sockaddr_in));
	sa.sin_family= PF_INET;
	sa.sin_len = sizeof(struct sockaddr_in);
	sa.sin_port= htons(port);

	if(strlen(host) < 16 && inet_aton(host, &val))
	{
		sa.sin_addr.s_addr = val.s_addr;
	}
	else
	{
		snprintf(msg, sizeof(msg), "1/5 DNS %s...", host);
		http_status_msg(msg);
		if (!dns_resolve_udp_server(host, "8.8.8.8", &sa.sin_addr) &&
		    !dns_resolve_udp_server(host, "1.1.1.1", &sa.sin_addr) &&
		    !dns_resolve_udp_server(host, "9.9.9.9", &sa.sin_addr))
		{
			struct hostent *hp = net_gethostbyname(host);
			if (hp && hp->h_addr_list && hp->h_addr_list[0])
			{
				memcpy(&sa.sin_addr.s_addr, hp->h_addr_list[0], 4);
			}
			else
			{
				snprintf(g_http_last_error, sizeof(g_http_last_error), "DNS timeout for %s", host);
				return -1;
			}
		}
	}

	s = tcp_socket();
	if (s < 0)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "Socket create failed (%d)", s);
		return s;
	}

	snprintf(msg, sizeof(msg), "2/5 TCP %s:%u...", inet_ntoa(sa.sin_addr), (unsigned)port);
	http_status_msg(msg);
	t1 = gettime();
	res = -1;
	do 
	{
		res = net_connect(s,(struct sockaddr*) &sa, sizeof (sa));
		if(res == -EISCONN) break;
		if(res == 0 || res == -EINPROGRESS || res == -EALREADY || res == -120)
		{
			/* Confirm non-blocking connect completed via net_select write-ready */
			fd_set wfds;
			struct timeval tv = { 0, 200000 };
			FD_ZERO(&wfds);
			FD_SET(s, &wfds);
			if (net_select(s + 1, NULL, &wfds, NULL, &tv) > 0)
			{
				res = 0;
				break;
			}
		}
		if(ticks_to_millisecs(gettime() - t1) > (TCP_CONNECT_TIMEOUT * 1000)) break; 
		usleep(2000);
	} while(1);

	if(res != 0 && res != -EISCONN)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "TCP connect failed (%d)", res);
		tls_close(s);
		return -1;
	}

	return s;
}

static int tcp_readln(const s32 s, char *buf, const u16 max_length)
{
	s32 res = -1;
	s32 ret;
	u64 start_time = gettime();
	u16 c = 0;
	char prev = 0;
	char ch = 0;
	bool truncated = false;

	while (1)
	{
		if (ticks_to_millisecs(diff_ticks(start_time, gettime())) > HTTP_TIMEOUT)
			break;

		ret = tls_recv(s, &ch, 1, 0);

		if (ret == -EAGAIN || ret == -56 || ret == -11)
		{
			usleep(5 * 1000);
			continue;
		}

		if (ret <= 0)
			break;

		if (prev == '\r' && ch == '\n')
		{
			res = 0;
			if (!truncated && c > 0)
				buf[c - 1] = 0;
			else if (c < max_length)
				buf[c] = 0;
			else if (max_length > 0)
				buf[max_length - 1] = 0;
			break;
		}

		if (c + 1 < max_length)
			buf[c++] = ch;
		else
			truncated = true;

		prev = ch;
		start_time = gettime();
	}
	return res;
}

static u32 tcp_read(const s32 s, u8 *buffer, const u32 length)
{
	char *p;
	u32 left, block, received, step=0;
	u64 t;
	s32 res;

	p = (char *)buffer;
	left = length;
	received = 0;

	t = gettime();
	while (left)
	{
		if (ticks_to_millisecs(diff_ticks(t, gettime()))
				> TCP_BLOCK_RECV_TIMEOUT)
		{
			break;
		}

		block = left;
		if (block > TCP_RECV_SIZE)
			block = TCP_RECV_SIZE;

		res = tls_recv(s, p, block, 0);

		if (res == -EAGAIN)
		{
			usleep(20 * 1000);
			continue;
		}

		if(res<=0) break; 

		received += res;
		left -= res;
		p += res;
		usleep(1000);

		if ((received / TCP_BLOCK_SIZE) > step)
		{
			t = gettime ();
			step++;
		}
	}
	return received;
}

static u32 tcp_write(const s32 s, const u8 *buffer, const u32 length)
{
	const u8 *p;
	u32 left, block, sent, step=0;
	s64 t;
	s32 res;

	p = buffer;
	left = length;
	sent = 0;

	t = gettime();
	while (left)
	{
		if (ticks_to_millisecs(diff_ticks(t, gettime()))
				> TCP_BLOCK_SEND_TIMEOUT)
		{
			break;
		}

		block = left;
		if (block > TCP_SEND_SIZE)
			block = TCP_SEND_SIZE;

		res = tls_send(s, p, block, 0);

		if ((res == 0) || (res == -56))
		{
			usleep(20 * 1000);
			continue;
		}

		if (res < 0)
			break;

		sent += res;
		left -= res;
		p += res;
		usleep(100);

		if ((sent / TCP_BLOCK_SIZE) > step)
		{
			t = gettime ();
			step++;
		}
	}

	return left == 0;
}

/****************************************************************************
 * http_request
 * Retrieves the specified URL, and stores it in the specified file or buffer
 ***************************************************************************/
static u32 http_request(char *url, FILE *hfile, char *buffer, u32 maxsize, bool silent, int total_redirects)
{
	u32 res = 0;
	char *http_host=NULL;
	char *http_path=NULL;
	u16 http_port;
	URL_t *tmpurl;

	u32 http_status = 404;
	u32 sizeread = 0, content_length = 0;

	int linecount;
	g_http_last_error[0] = 0;

	if(buffer != NULL && maxsize > MAX_SIZE)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "Download too large for memory");
		return 0;
	}

	if (url == NULL || (hfile == NULL && buffer == NULL))
		return 0;

	tmpurl = url_new(url);

	if (tmpurl == NULL)
		return 0;

	if(strlen(tmpurl->hostname) >= 1024 || strlen(tmpurl->file) >= 2048)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "URL too long");
		url_free(tmpurl);
		return 0;
	}
	http_host = (char*) malloc(1024);
	http_path = (char*) malloc(2048);

	strcpy(http_host, tmpurl->hostname);
	strcpy(http_path, tmpurl->file);
	http_port = tmpurl->port;

	bool is_https = (tmpurl->protocol && strcasecmp(tmpurl->protocol, "https") == 0);
	if(http_port == 0)
		http_port = is_https ? 443 : 80;

	url_free(tmpurl);

	int s = tcp_connect(http_host, http_port);

	if (s < 0)
	{
		free(http_path);
		free(http_host);
		return 0;
	}
	if (is_https && tls_attach(s, http_host) < 0)
	{
		tls_close(s);
		free(http_path);
		free(http_host);
		return 0;
	}
	char *request = (char*) malloc(4096);
	int req_len;
	if ((is_https && http_port == 443) || (!is_https && http_port == 80))
		req_len = snprintf(request, 4096,
			"GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: %s/%s (IOS%d)\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n",
			http_path, http_host, APPNAME, APPVERSION, IOS_GetVersion());
	else
		req_len = snprintf(request, 4096,
			"GET %s HTTP/1.1\r\nHost: %s:%u\r\nUser-Agent: %s/%s (IOS%d)\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n",
			http_path, http_host, (unsigned)http_port, APPNAME, APPVERSION, IOS_GetVersion());

	res = (req_len > 0 && req_len < 4096) ? tcp_write(s, (u8 *) request, (u32)req_len) : 0;

	free(request);
	free(http_path);
	free(http_host);

	if(res == 0) // can't send request to server
	{
		tls_close(s);
		return 0;
	}

	char *line = NULL;
	char *redirect = NULL;
	char encoding[128] = { 0 };
	char content_type[128] = { 0 };
	bool chunked = false;
	redirect = (char*) malloc(2048);
	line = (char*) malloc(2055);
	for (linecount = 0; linecount < 64; linecount++)
	{
		memset(line,0,2055);
		if (tcp_readln(s, line, 2054) != 0)
		{
			snprintf(g_http_last_error, sizeof(g_http_last_error), "Header read failed");
			http_status = 404;
			break;
		}
		if (strlen(line) < 1)
			break;

		sscanf(line, "HTTP/1.%*u %u", &http_status);
		if (strncasecmp(line, "Content-Length:", 15) == 0)
			content_length = (u32)strtoul(line + 15, NULL, 10);
		else if (strncasecmp(line, "Location:", 9) == 0)
			sscanf(line + 9, " %2047s", redirect);
		else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0)
			sscanf(line + 18, " %127s", encoding);
		else if (strncasecmp(line, "Content-Type:", 13) == 0)
			sscanf(line + 13, " %127s", content_type);
	}

	if (http_status != 200)
	{
		free(line);
		tls_close(s);

		if((http_status == 301 || http_status == 302 || http_status == 303 || http_status == 307 || http_status == 308) && redirect[0] != 0 && total_redirects < 6)
		{
			u32 ret = http_request(redirect, hfile, buffer, maxsize, silent, total_redirects+1);
			free(redirect);
			return ret; 
		}
		if (g_http_last_error[0] == 0)
			snprintf(g_http_last_error, sizeof(g_http_last_error), "HTTP %u", (unsigned)http_status);
		free(redirect);
		return 0;
	}
	free(redirect);

	// Never try to download-to-file an endless live stream (MPEG-TS / HLS)
	if (hfile != NULL && (strncasecmp(content_type, "video/mp2t", 10) == 0 ||
	    strncasecmp(content_type, "application/vnd.apple.mpegurl", 29) == 0 ||
	    strncasecmp(content_type, "application/x-mpegurl", 21) == 0))
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "Live stream cannot be downloaded");
		free(line);
		tls_close(s);
		return 0;
	}

	// length unknown - just read as much as we can
	if(content_length == 0)
	{
		content_length = maxsize;
	}
	else if (content_length > maxsize)
	{
		free(line);
		tls_close(s);
		return 0;
	}

	chunked = !(strcasecmp("chunked",encoding));
	if (buffer != NULL)
	{
		if(!silent)
			ShowAction("Downloading...");

		if(chunked)
		{
			u32 ret;
			do
			{
				if (tcp_readln(s, line, 1054) != 0) // read chunk size
				{
					http_status = 404;
					free(line);
					tls_close(s);
					return sizeread;
				}

				content_length = _httoi(line);

				if(content_length > 0)
				{
					if(sizeread+content_length > maxsize) 
						break;

					ret = tcp_read(s, (u8 *)buffer+sizeread, content_length);
					if(ret<=0) break;
					sizeread += ret;
				}
				if (tcp_readln(s, line, 1054) != 0)  // read \r\n (chunk boundary)
				{
					http_status = 404;
					free(line);
					tls_close(s);
					return sizeread;
				}
			} while(content_length > 0);
			content_length = sizeread;
		}
		else 
		{
			free(line);
			sizeread = tcp_read(s, (u8 *)buffer, content_length);
		}
		if(!silent)
			CancelAction();
	}
	else
	{
		// read into file
		u32 bufSize = (1024 * 32);
		u32 bytesLeft = content_length;
		u32 readSize;
		free(line);

		if(!silent)
			ShowProgress("Downloading...", 0, content_length);
		u8 * fbuffer = (u8 *) http_malloc(bufSize);
		if(fbuffer)
		{
			int last_pct = -1;
			while (bytesLeft > 0)
			{
				if (bytesLeft < bufSize)
					readSize = bytesLeft;
				else
					readSize = bufSize;

				res = tcp_read(s, fbuffer, readSize);
				if (!res)
					break;

				sizeread += res;
				bytesLeft -= res;

				res = fwrite(fbuffer, 1, res, hfile);
				if (!res)
					break;

				if(!silent && content_length > 0)
				{
					int pct = (int)((u64)(content_length - bytesLeft) * 100ULL / (u64)content_length);
					if (pct != last_pct)
					{
						last_pct = pct;
						ShowProgress("Downloading...", (content_length - bytesLeft), content_length);
					}
				}
			}
			http_free(fbuffer);
		}
		if(!silent)
			CancelAction();
	}

	tls_close(s);

	if (content_length < maxsize && sizeread != content_length)
	{
		return 0;
	}

	return sizeread;
}

u32 http_request(char *url, FILE *hfile, char *buffer, u32 maxsize, bool silent)
{
	return http_request(url, hfile, buffer, maxsize, silent, 0);
}

static bool contains_ci(const char *hay, const char *needle)
{
	size_t nlen = strlen(needle);
	if (!nlen) return true;
	for (; *hay; hay++)
	{
		if (strncasecmp(hay, needle, nlen) == 0)
			return true;
	}
	return false;
}

static u32 http_do_request(const char *method, const char *url, const char *user_agent,
                           const char *content_type, const char *auth_bearer,
                           const char *body, char *out_buf, u32 maxsize,
                           bool silent, u32 *out_status)
{
	if (out_status) *out_status = 0;
	if (!method || !url || !out_buf || maxsize < 2)
		return 0;

	URL_t *tmpurl = url_new(url);
	if (!tmpurl)
		return 0;

	if (!tmpurl->hostname || !tmpurl->file ||
		strlen(tmpurl->hostname) >= 512 || strlen(tmpurl->file) >= 1024)
	{
		url_free(tmpurl);
		return 0;
	}

	char http_host[512];
	char http_path[1024];
	strcpy(http_host, tmpurl->hostname);
	strcpy(http_path, tmpurl->file);
	bool is_https = (tmpurl->protocol && strcasecmp(tmpurl->protocol, "https") == 0);
	u16 http_port = tmpurl->port ? tmpurl->port : (is_https ? 443 : 80);
	url_free(tmpurl);

	g_http_last_error[0] = 0;
	int s = tcp_connect(http_host, http_port);
	if (s < 0)
		return 0;

	if (is_https && tls_attach(s, http_host) < 0)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "TLS init failed");
		tls_close(s);
		return 0;
	}

	u32 body_len = body ? strlen(body) : 0;
	u32 auth_len = (auth_bearer && auth_bearer[0]) ? strlen(auth_bearer) + 32 : 0;
	u32 req_cap = 1024 + auth_len + body_len;
	char *req = (char *)http_malloc(req_cap);
	if (!req)
	{
		tls_close(s);
		return 0;
	}

	char host_hdr[540];
	if ((is_https && http_port != 443) || (!is_https && http_port != 80))
		snprintf(host_hdr, sizeof(host_hdr), "%s:%u", http_host, (unsigned)http_port);
	else
		snprintf(host_hdr, sizeof(host_hdr), "%s", http_host);

	const char *ua = (user_agent && user_agent[0]) ? user_agent : "WiiTube/0.1";
	const char *ct = (content_type && content_type[0]) ? content_type : "application/json";
	bool has_body = (body != NULL && strcasecmp(method, "GET") != 0);
	int req_len;
	if (has_body && auth_bearer && auth_bearer[0])
	{
		req_len = snprintf(req, req_cap,
			"%s %s HTTP/1.1\r\n"
			"Host: %s\r\n"
			"User-Agent: %s\r\n"
			"Authorization: Bearer %s\r\n"
			"Content-Type: %s\r\n"
			"Accept-Encoding: identity\r\n"
			"Content-Length: %u\r\n"
			"Connection: close\r\n\r\n%s",
			method, http_path, host_hdr, ua, auth_bearer, ct, (unsigned)body_len, body);
	}
	else if (has_body)
	{
		req_len = snprintf(req, req_cap,
			"%s %s HTTP/1.1\r\n"
			"Host: %s\r\n"
			"User-Agent: %s\r\n"
			"Content-Type: %s\r\n"
			"Accept-Encoding: identity\r\n"
			"Content-Length: %u\r\n"
			"Connection: close\r\n\r\n%s",
			method, http_path, host_hdr, ua, ct, (unsigned)body_len, body);
	}
	else if (auth_bearer && auth_bearer[0])
	{
		req_len = snprintf(req, req_cap,
			"%s %s HTTP/1.1\r\n"
			"Host: %s\r\n"
			"User-Agent: %s\r\n"
			"Authorization: Bearer %s\r\n"
			"Accept-Encoding: identity\r\n"
			"Connection: close\r\n\r\n",
			method, http_path, host_hdr, ua, auth_bearer);
	}
	else
	{
		req_len = snprintf(req, req_cap,
			"%s %s HTTP/1.1\r\n"
			"Host: %s\r\n"
			"User-Agent: %s\r\n"
			"Accept-Encoding: identity\r\n"
			"Connection: close\r\n\r\n",
			method, http_path, host_hdr, ua);
	}

	http_status_msg(is_https ? "3/5 TLS handshake..." : "3/5 Sending request...");
	u32 ok = (req_len > 0 && (u32)req_len < req_cap)
		? tcp_write(s, (u8 *)req, (u32)req_len)
		: 0;
	http_free(req);

	if (!ok)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "Send/TLS failed (%d)", tls_last_error());
		tls_close(s);
		return 0;
	}

	http_status_msg("4/5 Reading YouTube reply...");

	/* Fast buffered header + body reader (avoids 1-byte-at-a-time tcp_readln overhead) */
	u32 raw_cap = maxsize + 8192;
	int raw_area = (raw_cap > 512 * 1024) ? MEM2_BROWSER : MEM2_OTHER;
	char *raw = (char *)mem2_malloc(raw_cap, raw_area);
	if (!raw && raw_area != MEM2_OTHER) { raw_area = MEM2_OTHER; raw = (char *)mem2_malloc(raw_cap, MEM2_OTHER); }
	if (!raw)
	{
		snprintf(g_http_last_error, sizeof(g_http_last_error), "Out of memory");
		tls_close(s);
		return 0;
	}

	u32 raw_len = 0;
	char *hdr_end = NULL;
	u32 http_status = 0;
	u32 content_length = 0;
	bool chunked = false;
	bool headers_parsed = false;
	u64 read_start = gettime();
	u32 last_kb_report = 0;
	char smsg[80];

	while (raw_len < raw_cap - 1)
	{
		if (ticks_to_millisecs(gettime() - read_start) > g_http_read_timeout_ms)
			break;

		u32 want = raw_cap - 1 - raw_len;
		if (want > 4096) want = 4096;
		s32 got = tls_recv(s, raw + raw_len, (int)want, 0);
		if (got == -56 || got == -11)
		{
			usleep(10000);
			continue;
		}
		if (got <= 0)
			break;

		raw_len += (u32)got;
		raw[raw_len] = 0;

		if (!headers_parsed)
		{
			hdr_end = strstr(raw, "\r\n\r\n");
			if (hdr_end)
			{
				headers_parsed = true;
				*hdr_end = 0;
				sscanf(raw, "HTTP/1.%*u %u", &http_status);
				char *cl = raw;
				while ((cl = strchr(cl, '\n')) != NULL)
				{
					cl++;
					if (strncasecmp(cl, "Content-Length:", 15) == 0)
						content_length = (u32)strtoul(cl + 15, NULL, 10);
					else if (strncasecmp(cl, "Transfer-Encoding:", 18) == 0 && contains_ci(cl + 18, "chunked"))
						chunked = true;
				}
				if (out_status) *out_status = http_status;
				if (http_status != 200 && !(out_status && (http_status == 400 || http_status == 429 || http_status == 502 || http_status == 503)))
					break;
			}
		}

		u32 kb = raw_len / 1024;
		if (kb >= last_kb_report + 32)
		{
			last_kb_report = kb;
			snprintf(smsg, sizeof(smsg), "4/5 Downloading %u KB...", (unsigned)kb);
			http_status_msg(smsg);
		}

		if (headers_parsed && !chunked && content_length > 0)
		{
			u32 hdr_bytes = (u32)((hdr_end + 4) - raw);
			if (raw_len >= hdr_bytes + content_length)
				break;
		}
		if (headers_parsed && chunked)
		{
			char *body_start = hdr_end + 4;
			u32 body_now = raw_len - (u32)(body_start - raw);
			if (body_now >= 5)
			{
				u32 back = (u32)got + 16;
				char *scan = (body_now > back) ? (raw + raw_len - back) : body_start;
				if ((body_now == 5 && memcmp(body_start, "0\r\n\r\n", 5) == 0) ||
					strstr(scan, "\r\n0\r\n\r\n") != NULL)
					break;
			}
		}
	}

	tls_close(s);

	if (out_status) *out_status = http_status;
	bool allow_status = (http_status == 200) || (out_status && (http_status == 400 || http_status == 429 || http_status == 502 || http_status == 503));
	if (!headers_parsed || !allow_status)
	{
		if (raw_len == 0)
			snprintf(g_http_last_error, sizeof(g_http_last_error), "No HTTP reply (TLS err %d)", tls_last_error());
		else if (http_status != 0)
			snprintf(g_http_last_error, sizeof(g_http_last_error), "HTTP error %u", (unsigned)http_status);
		else
			snprintf(g_http_last_error, sizeof(g_http_last_error), "Bad HTTP headers (%uB)", (unsigned)raw_len);
		mem2_free(raw, raw_area);
		return 0;
	}

	http_status_msg("5/5 Parsing YouTube...");

	char *body_ptr = hdr_end + 4;
	u32 body_avail = raw_len - (u32)(body_ptr - raw);
	u32 sizeread = 0;
	u32 limit = maxsize - 1;

	if (chunked)
	{
		char *p = body_ptr;
		char *pend = body_ptr + body_avail;
		while (p < pend && sizeread < limit)
		{
			char *eol = strstr(p, "\r\n");
			if (!eol) break;
			u32 clen = (u32)_httoi(p);
			if (clen == 0) break;
			p = eol + 2;
			if (p + clen > pend) clen = (u32)(pend - p);
			if (sizeread + clen > limit) clen = limit - sizeread;
			memcpy(out_buf + sizeread, p, clen);
			sizeread += clen;
			p += clen;
			if (p + 2 <= pend && p[0] == '\r' && p[1] == '\n')
				p += 2;
		}
	}
	else
	{
		sizeread = (body_avail < limit) ? body_avail : limit;
		memcpy(out_buf, body_ptr, sizeread);
	}

	out_buf[sizeread] = 0;
	mem2_free(raw, raw_area);
	return sizeread;
}

u32 http_post_raw(const char *url, const char *user_agent, const char *content_type,
                  const char *auth_bearer, const char *body, char *out_buf,
                  u32 maxsize, bool silent, u32 *out_status)
{
	return http_do_request("POST", url, user_agent, content_type, auth_bearer, body ? body : "", out_buf, maxsize, silent, out_status);
}

u32 http_put_json_auth(const char *url, const char *user_agent, const char *auth_bearer,
                       const char *body, char *out_buf, u32 maxsize, u32 *out_status)
{
	return http_do_request("PUT", url, user_agent, "application/json", auth_bearer, body ? body : "", out_buf, maxsize, true, out_status);
}

bool http_upload_youtube_mp4(const char *init_url, const char *auth_bearer, const char *json_meta,
                             const char *file_path, char *out_resp, u32 resp_cap, u32 *out_status,
                             char *out_err, size_t err_cap, void (*status_cb)(const char *))
{
	if (out_status) *out_status = 0;
	if (out_err && err_cap) out_err[0] = 0;
	if (!init_url || !auth_bearer || !auth_bearer[0] || !json_meta || !file_path || !file_path[0])
	{
		if (out_err && err_cap) snprintf(out_err, err_cap, "Invalid upload parameters.");
		return false;
	}

	FILE *f = fopen(file_path, "rb");
	if (!f)
	{
		if (out_err && err_cap) snprintf(out_err, err_cap, "Could not open MP4 file.");
		return false;
	}
	fseek(f, 0, SEEK_END);
	long fsz_l = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fsz_l <= 0)
	{
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "MP4 file is empty.");
		return false;
	}
	u32 file_size = (u32)fsz_l;

	/* Step 1: Start resumable upload session and extract Location header */
	URL_t *tmp = url_new(init_url);
	if (!tmp || !tmp->hostname || !tmp->file)
	{
		if (tmp) url_free(tmp);
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Bad upload URL.");
		return false;
	}
	char host[512], path[1024];
	strncpy(host, tmp->hostname, sizeof(host) - 1); host[sizeof(host) - 1] = 0;
	strncpy(path, tmp->file, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
	u16 port = tmp->port ? tmp->port : 443;
	url_free(tmp);

	if (status_cb) status_cb("Starting upload session...");
	int s = tcp_connect(host, port);
	if (s < 0 || tls_attach(s, host) < 0)
	{
		if (s >= 0) tls_close(s);
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Could not connect to YouTube.");
		return false;
	}

	char *req = (char *)http_malloc(4096);
	if (!req) { tls_close(s); fclose(f); return false; }
	u32 mlen = strlen(json_meta);
	int rlen = snprintf(req, 4096,
		"POST %s HTTP/1.1\r\n"
		"Host: %s\r\n"
		"User-Agent: WiiTube/1.0.6\r\n"
		"Authorization: Bearer %s\r\n"
		"Content-Type: application/json; charset=UTF-8\r\n"
		"Content-Length: %u\r\n"
		"X-Upload-Content-Length: %u\r\n"
		"X-Upload-Content-Type: video/mp4\r\n"
		"Connection: close\r\n\r\n%s",
		path, host, auth_bearer, (unsigned)mlen, (unsigned)file_size, json_meta);
	bool sent = (rlen > 0 && rlen < 4096 && tcp_write(s, (u8 *)req, (u32)rlen));
	http_free(req);
	if (!sent)
	{
		tls_close(s);
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Failed sending upload metadata.");
		return false;
	}

	char location[1024] = {0};
	u32 st1 = 0;
	char line[2055];
	for (int i = 0; i < 64; i++)
	{
		memset(line, 0, sizeof(line));
		if (tcp_readln(s, line, 2054) != 0) break;
		if (strlen(line) < 1) break;
		if (i == 0) sscanf(line, "HTTP/1.%*u %u", &st1);
		if (strncasecmp(line, "Location:", 9) == 0)
		{
			const char *lv = line + 9;
			while (*lv == ' ' || *lv == '\t') lv++;
			strncpy(location, lv, sizeof(location) - 1);
			location[sizeof(location) - 1] = 0;
		}
	}
	tls_close(s);

	if ((st1 != 200 && st1 != 201) || !location[0])
	{
		fclose(f);
		if (out_status) *out_status = st1;
		if (out_err && err_cap)
		{
			if (st1 == 401 || st1 == 403)
				snprintf(out_err, err_cap, "Sign out and back in for upload permission.");
			else
				snprintf(out_err, err_cap, "Upload init failed (HTTP %u).", (unsigned)st1);
		}
		return false;
	}

	/* Step 2: Stream MP4 file in 16KB chunks to Google's resumable upload URL */
	URL_t *u2 = url_new(location);
	if (!u2 || !u2->hostname || !u2->file)
	{
		if (u2) url_free(u2);
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Bad upload Location URL.");
		return false;
	}
	char host2[512], path2[1024];
	strncpy(host2, u2->hostname, sizeof(host2) - 1); host2[sizeof(host2) - 1] = 0;
	strncpy(path2, u2->file, sizeof(path2) - 1); path2[sizeof(path2) - 1] = 0;
	u16 port2 = u2->port ? u2->port : 443;
	url_free(u2);

	int s2 = tcp_connect(host2, port2);
	if (s2 < 0 || tls_attach(s2, host2) < 0)
	{
		if (s2 >= 0) tls_close(s2);
		fclose(f);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Upload stream connect failed.");
		return false;
	}

	char *hdr = (char *)http_malloc(2048);
	u8 *chunk = (u8 *)http_malloc(16384);
	if (!hdr || !chunk)
	{
		if (hdr) http_free(hdr);
		if (chunk) http_free(chunk);
		tls_close(s2);
		fclose(f);
		return false;
	}
	int hlen = snprintf(hdr, 2048,
		"PUT %s HTTP/1.1\r\n"
		"Host: %s\r\n"
		"User-Agent: WiiTube/1.0.6\r\n"
		"Content-Type: video/mp4\r\n"
		"Content-Length: %u\r\n"
		"Connection: close\r\n\r\n",
		path2, host2, (unsigned)file_size);
	bool ok2 = (hlen > 0 && hlen < 2048 && tcp_write(s2, (u8 *)hdr, (u32)hlen));
	http_free(hdr);

	u32 total_sent = 0;
	int last_pct = -1;
	while (ok2 && total_sent < file_size)
	{
		size_t got = fread(chunk, 1, 16384, f);
		if (got == 0) break;
		if (!tcp_write(s2, chunk, (u32)got)) { ok2 = false; break; }
		total_sent += (u32)got;
		if (status_cb)
		{
			int pct = (int)((u64)total_sent * 100ULL / (u64)file_size);
			if (pct != last_pct)
			{
				last_pct = pct;
				char msg[64];
				snprintf(msg, sizeof(msg), "Uploading video... %d%%", pct);
				status_cb(msg);
			}
		}
	}
	http_free(chunk);
	fclose(f);

	if (!ok2)
	{
		tls_close(s2);
		if (out_err && err_cap) snprintf(out_err, err_cap, "Upload interrupted at %u KB.", (unsigned)(total_sent / 1024));
		return false;
	}

	if (status_cb) status_cb("Finalizing upload...");
	u32 st2 = 0;
	u32 rlen2 = 0;
	char *raw2 = (char *)http_malloc(16384);
	if (raw2)
	{
		u64 t0 = gettime();
		while (rlen2 < 16383 && ticks_to_millisecs(gettime() - t0) < 30000)
		{
			s32 g = tls_recv(s2, raw2 + rlen2, (int)(16383 - rlen2), 0);
			if (g == -56 || g == -11) { usleep(10000); continue; }
			if (g <= 0) break;
			rlen2 += (u32)g;
			raw2[rlen2] = 0;
		}
		sscanf(raw2, "HTTP/1.%*u %u", &st2);
		char *bp = strstr(raw2, "\r\n\r\n");
		if (bp && out_resp && resp_cap > 1)
		{
			bp += 4;
			strncpy(out_resp, bp, resp_cap - 1);
			out_resp[resp_cap - 1] = 0;
		}
		http_free(raw2);
	}
	tls_close(s2);

	if (out_status) *out_status = st2;
	if (st2 == 200 || st2 == 201)
		return true;
	if (out_err && err_cap)
		snprintf(out_err, err_cap, "Upload failed (HTTP %u).", (unsigned)st2);
	return false;
}

u32 http_post_json(const char *url, const char *user_agent, const char *body, char *out_buf, u32 maxsize, bool silent)
{
	return http_post_raw(url, user_agent, "application/json", NULL, body, out_buf, maxsize, silent, NULL);
}

u32 http_post_json_auth(const char *url, const char *user_agent, const char *auth_bearer, const char *body, char *out_buf, u32 maxsize, bool silent)
{
	return http_post_raw(url, user_agent, "application/json", auth_bearer, body, out_buf, maxsize, silent, NULL);
}

u32 http_post_form(const char *url, const char *user_agent, const char *body, char *out_buf, u32 maxsize, bool silent, u32 *out_status)
{
	return http_post_raw(url, user_agent, "application/x-www-form-urlencoded", NULL, body, out_buf, maxsize, silent, out_status);
}

u32 http_get_auth(const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status)
{
	return http_do_request("GET", url, user_agent, NULL, auth_bearer, NULL, out_buf, maxsize, true, out_status);
}

u32 http_delete_auth(const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status)
{
	return http_do_request("DELETE", url, user_agent, NULL, auth_bearer, NULL, out_buf, maxsize, true, out_status);
}

u32 http_delete_auth(const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status)
{
	return http_do_request("DELETE", url, user_agent, NULL, auth_bearer, NULL, out_buf, maxsize, true, out_status);
}

u32 http_get_fast(const char *url, char *out_buf, u32 maxsize)
{
	return http_do_request("GET", url, "WiiTube/0.1", NULL, NULL, NULL, out_buf, maxsize, true, NULL);
}
