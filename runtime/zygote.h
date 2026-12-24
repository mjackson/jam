#ifndef JAM_ZYGOTE_H
#define JAM_ZYGOTE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Minimal C zygote fork-server bootstrap; all host IPC & lifecycle live in Blood. */
void jam_zygote_enable_reexec(void);
int32_t jam_zygote_run_reexec(void);
int32_t jam_zygote_start_fd(int32_t *out_ctrl_fd, size_t out_ctrl_cap, int32_t *out_pid, size_t out_pid_cap);

#ifdef __cplusplus
}
#endif

#endif /* JAM_ZYGOTE_H */
