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
u32 http_post_json (const char *url, const char *user_agent, const char *body, char *out_buf, u32 maxsize, bool silent);
const char *http_last_error();
void http_set_status_cb(void (*cb)(const char *));

#endif
