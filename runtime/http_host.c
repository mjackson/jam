#include "http_host.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int write_all_tcp(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) {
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
    if (n < 0 && errno != EINTR) {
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

    uint32_t served = 0;
    uint32_t stream_id = 1;
    uint8_t req_buf[16384];
    uint8_t res_body[65536];

    while (max_requests == 0 || served < max_requests) {
        int client = accept(srv, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));

        /* Handle keep-alive requests on this TCP connection. */
        while (max_requests == 0 || served < max_requests) {
            ssize_t n = recv(client, req_buf, sizeof(req_buf) - 1, 0);
            if (n <= 0) {
                break;
            }
            req_buf[n] = '\0';

            /* Parse HTTP request line: METHOD SP TARGET SP HTTP/1.x */
            const char *line = (const char *)req_buf;
            const char *sp1 = strchr(line, ' ');
            if (!sp1) {
                break;
            }
            const char *sp2 = strchr(sp1 + 1, ' ');
            if (!sp2) {
                break;
            }
            size_t method_len = (size_t)(sp1 - line);
            const char *target = sp1 + 1;
            size_t target_len = (size_t)(sp2 - target);

            int keep_alive = strstr(line, "Connection: close") == NULL && strstr(line, "connection: close") == NULL;

            int32_t status = 200;
            size_t body_len = 0;
            int32_t rc = jam_worker_request(
                worker,
                stream_id++,
                (const uint8_t *)line, method_len,
                (const uint8_t *)target, target_len,
                NULL, 0,
                &status,
                res_body, sizeof(res_body), &body_len
            );
            if (rc != 0) {
                const char *err = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 11\r\nConnection: close\r\n\r\nBad Gateway";
                write_all_tcp(client, err, strlen(err));
                break;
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
            if (write_http_response(client, header, (size_t)hlen, res_body, body_len) != 0) {
                break;
            }
            served++;
            if (!keep_alive) {
                break;
            }
        }
        close(client);
    }

    close(srv);
    return 0;
}
