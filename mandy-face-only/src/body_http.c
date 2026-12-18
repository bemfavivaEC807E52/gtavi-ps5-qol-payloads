/* Fixed JSON control surface. No allocations, pipelining, or worker threads. */
#include "body_http.h"
#include "mandy_patch_spec.h"
#include "../build/body_ui_html.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#if defined(_WIN32) && !defined(__CYGWIN__)
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif

enum route { UI, STATUS, BODY, RESET, SAVE, FACE };
static const struct {
    const char *method;
    const char *path;
    enum route route;
} routes[] = {
    {"GET",  "/",            UI},
    {"GET",  "/?mock=1",     UI},
    {"GET",  "/api/status",  STATUS},
    {"POST", "/api/body",    BODY},
    {"POST", "/api/reset",   RESET},
    {"POST", "/api/save",    SAVE},
    {"POST", "/api/face",    FACE},
};

static const char *json_bool(bool v) {
    return v ? "true" : "false";
}

static bool append(struct body_http_response *r, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
static bool append(struct body_http_response *r, const char *fmt, ...) {
    size_t room = sizeof(r->json) - r->length;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(r->json + r->length, room, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= room)
        return false;
    r->length += (size_t)n;
    return true;
}

static bool quoted(struct body_http_response *r, const char *s) {
    if (!append(r, "\""))
        return false;
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 0x20 || ch == '"' || ch == '\\') {
            if (!append(r, "\\u%04X", (unsigned)ch))
                return false;
        } else if (!append(r, "%c", ch)) {
            return false;
        }
    }
    return append(r, "\"");
}

static bool write_status(struct body_http_response *r, const struct body_http_api *api) {
    const struct body_status *s = api->status;
    const struct daemon_cfg *c = api->cfg;
    const struct body_values *v = &c->values;
    if (!append(r, "{\"version\":\"" MANDY_PATCH_VERSION "\",\"face_enabled\":%s,"
                   "\"body_enabled\":%s,\"body_lan\":%s,\"game_pid\":%d,"
                   "\"lucia_active\":%s,\"ped_state\":",
                json_bool(c->enabled), json_bool(c->body_enabled), json_bool(c->body_lan),
                s->game_pid, json_bool(s->lucia_active)) ||
        !quoted(r, s->ped_state ? s->ped_state : "waiting_game") ||
        !append(r, ",\"model_guid\":\"0x%016llX\",\"story_key\":\"0x%08X\","
                   "\"switch_busy\":%s,\"fullswap_conflict\":%s,\"comp_f0\":%u,\"comp_f1\":%u,"
                   "\"resolved_channels\":%u,\"missing_channels\":%u,"
                   "\"apply_count\":%llu,\"last_status\":",
                (unsigned long long)s->model_guid, (unsigned)s->story_key,
                json_bool(s->switch_busy), json_bool(s->fullswap_conflict), s->comp_f0, s->comp_f1,
                s->resolved_channels, BODY_COUNT - s->resolved_channels,
                (unsigned long long)s->apply_count) ||
        !quoted(r, s->last_status ? s->last_status : "idle") ||
        !append(r, ",\"config_dirty\":%s,\"values\":{\"body_size\":%d,\"body_fat\":%d,"
                   "\"body_muscle\":%d", json_bool(*api->dirty),
                v->body_size, v->body_fat, v->body_muscle))
        return false;
    for (int i = 0; i < BODY_COUNT; i++)
        if (!append(r, ",\"f%02d\":%d", i, v->fine[i]))
            return false;
    return append(r, "},\"avail_mask_lo\":\"0x%08X\",\"avail_mask_hi\":\"0x%08X\"}",
                  (unsigned)(s->avail_mask & UINT32_MAX), (unsigned)(s->avail_mask >> 32));
}

static int error_response(struct body_http_response *r, int status, const char *why) {
    r->content_type = "application/json";
    r->body = r->json;
    r->length = 0;
    (void)append(r, "{\"error\":\"%s\"}", why);
    return status;
}

/* Accept only the flat ASCII names and scalar types exposed by the UI.
 * The parser works on a terminated copy and commits only after full validation. */
static const char *skip_space(const char *p) {
    return p + strspn(p, " \t\r\n");
}

static bool read_bool(const char **p, bool *out) {
    if (strncmp(*p, "true", 4) == 0) {
        *p += 4;
        *out = true;
    } else if (strncmp(*p, "false", 5) == 0) {
        *p += 5;
        *out = false;
    } else {
        return false;
    }
    return true;
}

static bool read_int(const char **ptr, int *out) {
    const char *p = *ptr;
    bool negative = *p == '-';
    if (negative)
        p++;
    if (*p < '0' || *p > '9' || (*p == '0' && p[1] >= '0' && p[1] <= '9'))
        return false;
    int n = 0;
    do {
        n = 10 * n + (*p++ - '0');
        if (n > 200) /* largest magnitude in this API */
            return false;
    } while (*p >= '0' && *p <= '9');
    *out = negative ? -n : n;
    *ptr = p;
    return true;
}

static bool update_json(enum route route, const char *payload, struct daemon_cfg *cfg) {
    enum { SIZE = BODY_COUNT, FAT, MUSCLE, ENABLE_BODY, PROPAGATE, ENABLE_FACE };
    struct daemon_cfg next = *cfg;
    struct body_values *v = &next.values;
    bool propagate = false;
    uint64_t seen = 0;
    const char *p = skip_space(payload);
    if (*p != '{')
        return false;
    p = skip_space(p + 1);
    while (*p != '}') {
        if (*p != '"')
            return false;
        const char *end = strchr(++p, '"');
        char name[24];
        if (!end || (size_t)(end - p) >= sizeof(name))
            return false;
        memcpy(name, p, (size_t)(end - p));
        name[end - p] = '\0';
        p = skip_space(end + 1);
        if (*p != ':')
            return false;
        p = skip_space(p + 1);

        int key;
        int *dest = NULL;
        if (route == FACE && !strcmp(name, "enabled")) {
            key = ENABLE_FACE;
            dest = &next.enabled;
        } else if (route != BODY) {
            return false;
        } else if (!strcmp(name, "body_enabled")) {
            key = ENABLE_BODY;
            dest = &next.body_enabled;
        } else if (!strcmp(name, "body_size")) {
            key = SIZE;
            dest = &v->body_size;
        } else if (!strcmp(name, "body_fat")) {
            key = FAT;
            dest = &v->body_fat;
        } else if (!strcmp(name, "body_muscle")) {
            key = MUSCLE;
            dest = &v->body_muscle;
        } else if (!strcmp(name, "propagate_groups")) {
            key = PROPAGATE;
        } else if (strlen(name) == 3 && name[0] == 'f' && name[1] >= '0' &&
                   name[1] <= '9' && name[2] >= '0' && name[2] <= '9') {
            key = (name[1] - '0') * 10 + name[2] - '0';
            if (key >= BODY_COUNT)
                return false;
            dest = &v->fine[key];
        } else {
            return false;
        }
        uint64_t bit = UINT64_C(1) << key;
        if (seen & bit)
            return false;
        seen |= bit;
        if (key == PROPAGATE) {
            if (!read_bool(&p, &propagate))
                return false;
        } else if (key == ENABLE_BODY && (*p == 't' || *p == 'f')) {
            bool enabled;
            if (!read_bool(&p, &enabled))
                return false;
            next.body_enabled = enabled;
        } else if (!read_int(&p, dest)) {
            return false;
        }
        p = skip_space(p);
        if (*p == '}')
            break;
        if (*p != ',')
            return false;
        p = skip_space(p + 1);
        if (*p == '}')
            return false;
    }
    if (*skip_space(p + 1) || (route == FACE && !seen) ||
        (route == BODY && !(seen & ~(UINT64_C(1) << PROPAGATE))))
        return false;
    if (route == RESET)
        body_values_reset(v);
    if (propagate)
        body_propagate(v, v->body_fat != cfg->values.body_fat,
                       v->body_muscle != cfg->values.body_muscle,
                       seen & ((UINT64_C(1) << BODY_COUNT) - 1));
    if (!body_config_valid(&next))
        return false;
    *cfg = next;
    return true;
}

static bool json_type(const char *v) {
    const size_t n = sizeof("application/json") - 1;
    if (strncasecmp(v, "application/json", n))
        return false;
    v = skip_space(v + n);
    if (!*v)
        return true;
    if (*v != ';')
        return false;
    v = skip_space(v + 1);
    return !strcasecmp(v, "charset=utf-8") || !strcasecmp(v, "charset=\"utf-8\"");
}

int body_http_handle(const char *request, size_t len, const struct body_http_api *api,
                     struct body_http_response *r) {
    if (len > BODY_HTTP_LIMIT)
        return error_response(r, 413, "request too large");
    if (!len)
        return 0;
    if (memchr(request, '\0', len))
        return error_response(r, 400, "invalid request");

    char buf[BODY_HTTP_LIMIT + 1];
    memcpy(buf, request, len);
    buf[len] = 0;
    char *separator = strstr(buf, "\r\n\r\n");
    if (!separator)
        return len == BODY_HTTP_LIMIT ? error_response(r, 413, "headers too large") : 0;
    const char *payload = separator + 4;
    char *eol = strstr(buf, "\r\n");
    *eol = 0;
    char *target = strchr(buf, ' ');
    if (!target)
        return error_response(r, 400, "bad request line");
    *target++ = 0;
    char *version = strchr(target, ' ');
    if (!version)
        return error_response(r, 400, "bad request line");
    *version++ = 0;
    if (strcmp(version, "HTTP/1.1") && strcmp(version, "HTTP/1.0"))
        return error_response(r, 400, "unsupported HTTP version");
    size_t i = 0;
    while (i < sizeof(routes) / sizeof(routes[0]) && strcmp(target, routes[i].path))
        i++;
    if (i == sizeof(routes) / sizeof(routes[0]))
        return error_response(r, 404, "unknown endpoint");
    if (strcmp(buf, routes[i].method))
        return error_response(r, 405, "wrong method");
    enum route route = routes[i].route;
    bool post = !strcmp(buf, "POST");

    const char *host = NULL, *origin = NULL, *type = NULL;
    bool have_length = false;
    size_t size = 0;
    while (eol != separator) {
        char *line = eol + 2;
        eol = strstr(line, "\r\n");
        if (!eol)
            return error_response(r, 400, "invalid header");
        *eol = 0;
        char *value = strchr(line, ':');
        if (!value || value == line)
            return error_response(r, 400, "invalid header");
        *value++ = 0;
        for (const char *h = line; *h; h++) {
            if (!((*h >= 'A' && *h <= 'Z') || (*h >= 'a' && *h <= 'z') ||
                  (*h >= '0' && *h <= '9') || strchr("!#$%&'*+-.^_|~" "\x60", *h)))
                return error_response(r, 400, "invalid header name");
        }
        for (const unsigned char *h = (const unsigned char *)value; *h; h++)
            if ((*h < ' ' && *h != '\t') || *h == 0x7f)
                return error_response(r, 400, "invalid header value");
        value += strspn(value, " \t");
        char *end = eol;
        while (end > value && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;

        if (!strcasecmp(line, "Content-Length")) {
            if (have_length || !*value)
                return error_response(r, 400, "invalid length");
            have_length = true;
            for (const char *p = value; *p; p++) {
                if (*p < '0' || *p > '9')
                    return error_response(r, 400, "invalid length");
                size = size * 10 + (size_t)(*p - '0');
                if (size > BODY_HTTP_LIMIT - (size_t)(payload - buf))
                    return error_response(r, 413, "request too large");
            }
        } else if (!strcasecmp(line, "Transfer-Encoding") || !strcasecmp(line, "Content-Encoding")) {
            return error_response(r, 400, "unsupported encoding");
        } else if (!strcasecmp(line, "Content-Type")) {
            if (type)
                return error_response(r, 400, "duplicate content type");
            type = value;
        } else if (!strcasecmp(line, "Host")) {
            if (host || !*value || strpbrk(value, " \t,/@\\?#"))
                return error_response(r, 400, "invalid host");
            host = value;
        } else if (!strcasecmp(line, "Origin")) {
            if (origin)
                return error_response(r, 400, "duplicate origin");
            origin = value;
        }
    }
    if (!host && !strcmp(version, "HTTP/1.1"))
        return error_response(r, 400, "missing host");
    if (origin && (!host || strncasecmp(origin, "http://", 7) || strcasecmp(origin + 7, host)))
        return error_response(r, 403, "cross-origin request");
    if (post && !have_length)
        return error_response(r, 411, "length required");
    if (post && (!type || !json_type(type)))
        return error_response(r, 415, "expected application/json");
    if (!post && size)
        return error_response(r, 400, "unexpected content");
    size_t expected = (size_t)(payload - buf) + size;
    if (len < expected)
        return 0;
    if (len > expected)
        return error_response(r, 400, "extra bytes");

    if (route == UI) {
        r->content_type = "text/html; charset=utf-8";
        r->body = (const char *)body_ui_html;
        r->length = body_ui_html_len;
        return 200;
    }
    if (post) {
        if (!update_json(route, payload, api->cfg))
            return error_response(r, 400, "invalid JSON or value");
        if (route == SAVE) {
            if (!api->save || !api->save())
                return error_response(r, 500, "config save failed");
            *api->dirty = false;
        } else {
            *api->dirty = true;
            if (api->apply)
                api->apply();
        }
    }
    r->content_type = "application/json";
    r->body = r->json;
    r->length = 0;
    if (!write_status(r, api))
        return error_response(r, 500, "status too large");
    return 200;
}


#if !defined(_WIN32) || defined(__CYGWIN__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#define CLIENT_TIMEOUT_MS 500
struct client {
    int fd;
    uint64_t deadline;
    char request[BODY_HTTP_LIMIT + 1];
    size_t received;
    struct body_http_response response;
    char headers[320];
    size_t header_len, sent;
};

static int listener = -1, listen_port;
static struct client clients[BODY_HTTP_FDS - 1] = {{.fd = -1}, {.fd = -1}};

static void disconnect(struct client *c) {
    if (c->fd >= 0)
        close(c->fd);
    c->fd = -1;
}

static bool nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static bool transient_error(void) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

int body_http_listen(int port) {
    if (listen_port == port)
        return 0;
    for (int i = 0; i < BODY_HTTP_FDS - 1; i++)
        disconnect(&clients[i]);
    if (listener >= 0)
        close(listener);
    listener = -1;
    listen_port = 0;
    if (!port)
        return 0;
    if (port < 1024 || port > 65535) {
        errno = EINVAL;
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!nonblocking(fd) || bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        listen(fd, BODY_HTTP_FDS - 1) < 0) {
        int err = errno;
        close(fd);
        errno = err;
        return -1;
    }
    listen_port = port;
    listener = fd;
    return 0;
}

void body_http_prepare(struct pollfd fds[BODY_HTTP_FDS], uint64_t now_ms, int *timeout_ms) {
    fds[0] = (struct pollfd){-1, POLLIN, 0};
    for (int i = 0; i < BODY_HTTP_FDS - 1; i++) {
        const struct client *c = &clients[i];
        fds[i + 1] = (struct pollfd){c->fd, c->header_len ? POLLOUT : POLLIN, 0};
        if (c->fd < 0) {
            fds[0].fd = listener; /* Only accept while a slot is available. */
            continue;
        }
        int left = c->deadline > now_ms ? (int)(c->deadline - now_ms) : 0;
        if (*timeout_ms < 0 || left < *timeout_ms)
            *timeout_ms = left;
    }
}

static const char *reason(int code) {
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    default:  return "Internal Server Error";
    }
}

/* Return true only while there is more work for a later poll. At most
 * one recv and two nonblocking sends per client in each watcher turn. */
static bool serve(struct client *c, uint64_t now_ms, const struct body_http_api *api) {
    if (!c->header_len) {
        ssize_t n = recv(c->fd, c->request + c->received, sizeof(c->request) - c->received, 0);
        if (n <= 0)
            return n < 0 && transient_error();
        c->received += (size_t)n;
        c->deadline = now_ms + CLIENT_TIMEOUT_MS;
        int code = body_http_handle(c->request, c->received, api, &c->response);
        if (!code)
            return true;
        int len = snprintf(c->headers, sizeof(c->headers),
            "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
            "Connection: close\r\nCache-Control: no-store\r\n"
            "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n\r\n",
            code, reason(code), c->response.content_type, c->response.length);
        if (len <= 0 || (size_t)len >= sizeof(c->headers))
            return false;
        c->header_len = (size_t)len;
    }

    if (c->sent < c->header_len) {
        ssize_t n = send(c->fd, c->headers + c->sent, c->header_len - c->sent, 0);
        if (n <= 0)
            return n < 0 && transient_error();
        c->sent += (size_t)n;
        c->deadline = now_ms + CLIENT_TIMEOUT_MS;
        if (c->sent < c->header_len)
            return true;
    }
    size_t offset = c->sent - c->header_len;
    ssize_t n = send(c->fd, c->response.body + offset, c->response.length - offset, 0);
    if (n <= 0)
        return n < 0 && transient_error();
    c->sent += (size_t)n;
    c->deadline = now_ms + CLIENT_TIMEOUT_MS;
    return c->sent < c->header_len + c->response.length;
}

void body_http_dispatch(const struct pollfd fds[BODY_HTTP_FDS], uint64_t now_ms,
                        const struct body_http_api *api) {
    struct client *available = NULL;
    for (int i = 0; i < BODY_HTTP_FDS - 1; i++) {
        struct client *c = &clients[i];
        const struct pollfd *p = &fds[i + 1];
        if (c->fd >= 0 && c->fd == p->fd) {
            /* A long watcher turn can outlast the idle interval. Service
             * ready I/O first. Only bytes actually transferred extend it. */
            bool keep = !(p->revents & (POLLERR | POLLNVAL));
            if (keep && (p->revents & p->events))
                keep = serve(c, now_ms, api);
            else if (p->revents & POLLHUP)
                keep = false;
            if (!keep || now_ms >= c->deadline)
                disconnect(c);
        }
        if (c->fd < 0)
            available = c;
    }
    if (!available || listener < 0 || fds[0].fd != listener)
        return;
    if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
        (void)body_http_listen(0);
        return;
    }
    if (!(fds[0].revents & POLLIN))
        return;
    int fd = accept(listener, NULL, NULL);
    if (fd < 0) {
        if (!transient_error() && errno != ECONNABORTED)
            (void)body_http_listen(0);
        return;
    }
    if (!nonblocking(fd)) {
        close(fd);
        return;
    }
    available->fd = fd;
    available->received = available->header_len = available->sent = 0;
    available->deadline = now_ms + CLIENT_TIMEOUT_MS;
}
#endif

