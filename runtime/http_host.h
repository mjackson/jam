#ifndef JAM_HTTP_HOST_H
#define JAM_HTTP_HOST_H

#include "zygote.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Serve HTTP/1.1 on 127.0.0.1:port forwarding requests to `worker` over IPC.
 * If `max_requests > 0`, exits cleanly after serving that many requests.
 * Returns 0 on clean shutdown, negative on bind/listen failure. */
int32_t jam_http_serve(JamWorkerHandle *worker, uint16_t port, uint32_t max_requests);

#ifdef __cplusplus
}
#endif

#endif /* JAM_HTTP_HOST_H */
