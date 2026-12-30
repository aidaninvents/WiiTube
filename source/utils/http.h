/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * http.h
 *
 * HTTP operations
 ***************************************************************************/

#ifndef _HTTP_H_
#define _HTTP_H_

#include <stdio.h>
#include <gctypes.h>

u32 http_request (char *url, FILE *hfile, char *buffer, u32 maxsize, bool silent);
u32 http_post_raw (const char *url, const char *user_agent, const char *content_type, const char *auth_bearer, const char *body, char *out_buf, u32 maxsize, bool silent, u32 *out_status);
u32 http_put_json_auth (const char *url, const char *user_agent, const char *auth_bearer, const char *body, char *out_buf, u32 maxsize, u32 *out_status);
bool http_upload_youtube_mp4 (const char *init_url, const char *auth_bearer, const char *json_meta, const char *file_path, char *out_resp, u32 resp_cap, u32 *out_status, char *out_err, size_t err_cap, void (*status_cb)(const char *));
u32 http_post_json (const char *url, const char *user_agent, const char *body, char *out_buf, u32 maxsize, bool silent);
u32 http_post_json_auth (const char *url, const char *user_agent, const char *auth_bearer, const char *body, char *out_buf, u32 maxsize, bool silent);
u32 http_post_form (const char *url, const char *user_agent, const char *body, char *out_buf, u32 maxsize, bool silent, u32 *out_status);
u32 http_get_auth (const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status);
u32 http_delete_auth (const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status);
u32 http_delete_auth (const char *url, const char *user_agent, const char *auth_bearer, char *out_buf, u32 maxsize, u32 *out_status);
u32 http_get_fast (const char *url, char *out_buf, u32 maxsize);
const char *http_last_error();
void http_set_status_cb(void (*cb)(const char *));
void http_set_read_timeout_ms(u32 ms);

#endif
