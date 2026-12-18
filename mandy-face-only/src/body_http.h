#ifndef MANDY_BODY_HTTP_H
#define MANDY_BODY_HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "body_morph.h"

#define BODY_HTTP_LIMIT 4096

/* The watcher owns this state. All callbacks run inline on its poll thread. */
struct body_http_api {
    struct daemon_cfg *cfg;
    const struct body_status *status;
    bool *dirty;
    bool (*save)(void);
    void (*apply)(void);
};

struct body_http_response {
    const char *content_type;
    const char *body; /* points into json, or at the immutable embedded UI */
    size_t length;
    char json[2048];
};

/* Parse one complete request. Zero means more bytes required. Otherwise
 * return the HTTP status and populate response. Input need not end in NUL. */
int body_http_handle(const char *request, size_t len, const struct body_http_api *api,
                     struct body_http_response *response);

#if !defined(_WIN32) || defined(__CYGWIN__)
#include <poll.h>
#define BODY_HTTP_FDS 3

/* One listener, two clients. Passing port zero closes all three sockets. */
int body_http_listen(int port);
void body_http_prepare(struct pollfd fds[BODY_HTTP_FDS], uint64_t now_ms, int *timeout_ms);
void body_http_dispatch(const struct pollfd fds[BODY_HTTP_FDS], uint64_t now_ms,
                        const struct body_http_api *api);
#endif

#endif
