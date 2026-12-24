#include "http_host.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define JAM_HTTP_MAX_CLIENTS 64
#define JAM_HTTP_REQ_BUF_CAP 16384
#define JAM_HTTP_RES_BODY_CAP 65536

typedef struct JamHttpClient {
    int fd;
    size_t buf_len;
    uint8_t buf[JAM_HTTP_REQ_BUF_CAP];
} JamHttpClient;

static void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

static int write_all_tcp(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
                if (poll(&pfd, 1, 5000) <= 0) {
                    return -1;
                }
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static int write_http_response(int fd, const char *hdr, size_t hlen, const uint8_t *body, size_t blen) {
    struct iovec iov[2];
    iov[0].iov_base = (void *)hdr;
    iov[0].iov_len = hlen;
    iov[1].iov_base = (void *)body;
    iov[1].iov_len = blen;
    int iovcnt = blen > 0 ? 2 : 1;
    size_t total = hlen + blen;
    ssize_t n = writev(fd, iov, iovcnt);
    if (n == (ssize_t)total) {
        return 0;
    }
    if (n < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
        return -1;
    }
    size_t written = n > 0 ? (size_t)n : 0;
    if (written < hlen) {
        if (write_all_tcp(fd, hdr + written, hlen - written) != 0) {
            return -1;
        }
        written = hlen;
    }
    size_t body_off = written - hlen;
    if (body_off < blen) {
        return write_all_tcp(fd, body + body_off, blen - body_off);
    }
    return 0;
}

static const char *status_text(int32_t status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 500: return "Internal Server Error";
    default:  return "OK";
    }
}

static size_t parse_content_length(const char *headers, size_t headers_len) {
    const char *p = headers;
    const char *end = headers + headers_len;
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t line_len = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (line_len > 15 && strncasecmp(p, "content-length:", 15) == 0) {
            const char *v = p + 15;
            while (v < p + line_len && (*v == ' ' || *v == '\t')) {
                v++;
            }
            return (size_t)strtoull(v, NULL, 10);
        }
        if (!nl) {
            break;
        }
        p = nl + 1;
    }
    return 0;
}

/* Process as many complete HTTP/1.1 requests as are currently buffered on `c`.
 * Returns 0 to keep connection open, -1 to close connection. */
static int handle_client_readable(
    JamWorkerHandle *worker,
    JamHttpClient *c,
    uint8_t *res_body,
    uint32_t *stream_id,
    uint32_t *served,
    uint32_t max_requests
) {
    if (c->buf_len >= JAM_HTTP_REQ_BUF_CAP - 1) {
        return -1;
    }
    ssize_t n = recv(c->fd, c->buf + c->buf_len, JAM_HTTP_REQ_BUF_CAP - 1 - c->buf_len, 0);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return 0;
        }
        return -1;
    }
    if (n == 0) {
        return -1;
    }
    c->buf_len += (size_t)n;
    c->buf[c->buf_len] = '\0';

    while (c->buf_len > 0 && (max_requests == 0 || *served < max_requests)) {
        const char *line = (const char *)c->buf;
        const char *hdr_end = strstr(line, "\r\n\r\n");
        if (!hdr_end) {
            /* Wait for the rest of the HTTP header block. */
            return 0;
        }
        size_t hdr_bytes = (size_t)(hdr_end - line) + 4;
        size_t content_len = parse_content_length(line, hdr_bytes);
        if (hdr_bytes + content_len > JAM_HTTP_REQ_BUF_CAP - 1) {
            return -1;
        }
        if (c->buf_len < hdr_bytes + content_len) {
            /* Wait for the full request body. */
            return 0;
        }

        const char *sp1 = strchr(line, ' ');
        if (!sp1 || sp1 >= hdr_end) {
            return -1;
        }
        const char *sp2 = strchr(sp1 + 1, ' ');
        if (!sp2 || sp2 >= hdr_end) {
            return -1;
        }
        size_t method_len = (size_t)(sp1 - line);
        const char *target = sp1 + 1;
        size_t target_len = (size_t)(sp2 - target);

        /* Check Connection: close strictly inside this request's header slice. */
        int keep_alive = 1;
        for (const char *hp = line; hp < hdr_end; ) {
            const char *nl = (const char *)memchr(hp, '\n', (size_t)(hdr_end - hp));
            size_t ll = nl ? (size_t)(nl - hp) : (size_t)(hdr_end - hp);
            if (ll > 11 && strncasecmp(hp, "connection:", 11) == 0) {
                if (memmem(hp + 11, ll - 11, "close", 5) != NULL ||
                    memmem(hp + 11, ll - 11, "Close", 5) != NULL) {
                    keep_alive = 0;
                }
            }
            if (!nl) {
                break;
            }
            hp = nl + 1;
        }

        const uint8_t *req_body = content_len > 0 ? (c->buf + hdr_bytes) : NULL;
        int32_t status = 200;
        size_t body_len = 0;
        int32_t rc = jam_worker_request(
            worker,
            (*stream_id)++,
            (const uint8_t *)line, method_len,
            (const uint8_t *)target, target_len,
            req_body, content_len,
            &status,
            res_body, JAM_HTTP_RES_BODY_CAP, &body_len
        );
        if (rc != 0) {
            const char *err = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 11\r\nConnection: close\r\n\r\nBad Gateway";
            (void)write_all_tcp(c->fd, err, strlen(err));
            return -1;
        }

        char header[256];
        int hlen = snprintf(
            header, sizeof(header),
            "HTTP/1.1 %d %s\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: %zu\r\nConnection: %s\r\n\r\n",
            (int)status,
            status_text(status),
            body_len,
            keep_alive ? "keep-alive" : "close"
        );
        if (write_http_response(c->fd, header, (size_t)hlen, res_body, body_len) != 0) {
            return -1;
        }
        (*served)++;

        size_t consumed = hdr_bytes + content_len;
        if (consumed < c->buf_len) {
            memmove(c->buf, c->buf + consumed, c->buf_len - consumed);
            c->buf_len -= consumed;
            c->buf[c->buf_len] = '\0';
        } else {
            c->buf_len = 0;
        }
        if (!keep_alive) {
            return -1;
        }
    }
    return 0;
}

int32_t jam_http_serve(JamWorkerHandle *worker, uint16_t port, uint32_t max_requests) {
    if (!worker) {
        return -1;
    }
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        return -2;
    }
    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(srv);
        return -3;
    }
    if (listen(srv, 128) != 0) {
        close(srv);
        return -4;
    }
    set_nonblocking(srv);

    JamHttpClient *clients[JAM_HTTP_MAX_CLIENTS];
    memset(clients, 0, sizeof(clients));
    uint8_t *res_body = (uint8_t *)malloc(JAM_HTTP_RES_BODY_CAP);
    if (!res_body) {
        close(srv);
        return -5;
    }

    uint32_t served = 0;
    uint32_t stream_id = 1;
    struct pollfd pfds[1 + JAM_HTTP_MAX_CLIENTS];
    int slot_for_pfd[1 + JAM_HTTP_MAX_CLIENTS];

    while (max_requests == 0 || served < max_requests) {
        nfds_t nfds = 0;
        pfds[nfds].fd = srv;
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        slot_for_pfd[nfds] = -1;
        nfds++;

        for (int i = 0; i < JAM_HTTP_MAX_CLIENTS; i++) {
            if (clients[i]) {
                pfds[nfds].fd = clients[i]->fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                slot_for_pfd[nfds] = i;
                nfds++;
            }
        }

        int ready = poll(pfds, nfds, -1);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        /* Accept any waiting TCP connections non-blockingly. */
        if ((pfds[0].revents & POLLIN) != 0) {
            for (;;) {
                int cfd = accept(srv, NULL, NULL);
                if (cfd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                        break;
                    }
                    break;
                }
                int slot = -1;
                for (int i = 0; i < JAM_HTTP_MAX_CLIENTS; i++) {
                    if (!clients[i]) {
                        slot = i;
                        break;
                    }
                }
                if (slot < 0) {
                    close(cfd);
                    continue;
                }
                JamHttpClient *c = (JamHttpClient *)calloc(1, sizeof(JamHttpClient));
                if (!c) {
                    close(cfd);
                    continue;
                }
                setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
                set_nonblocking(cfd);
                c->fd = cfd;
                clients[slot] = c;
            }
        }

        /* Service readable keep-alive connections without head-of-line blocking across clients. */
        for (nfds_t p = 1; p < nfds && (max_requests == 0 || served < max_requests); p++) {
            if (pfds[p].revents == 0) {
                continue;
            }
            int slot = slot_for_pfd[p];
            JamHttpClient *c = clients[slot];
            if (!c) {
                continue;
            }
            int close_it = 0;
            if ((pfds[p].revents & (POLLERR | POLLNVAL)) != 0) {
                close_it = 1;
            } else if ((pfds[p].revents & (POLLIN | POLLHUP)) != 0) {
                if (handle_client_readable(worker, c, res_body, &stream_id, &served, max_requests) != 0) {
                    close_it = 1;
                }
            }
            if (close_it) {
                close(c->fd);
                free(c);
                clients[slot] = NULL;
            }
        }
    }

    for (int i = 0; i < JAM_HTTP_MAX_CLIENTS; i++) {
        if (clients[i]) {
            close(clients[i]->fd);
            free(clients[i]);
            clients[i] = NULL;
        }
    }
    free(res_body);
    close(srv);
    return 0;
}
