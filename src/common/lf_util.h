/* Small helpers shared by all processes of the infusion pump (QNX Neutrino 8.0). */
#ifndef LF_UTIL_H
#define LF_UTIL_H

#include <stdint.h>
#include <time.h>
#include <sys/types.h>
#include "lf_common.h"

uint64_t lf_now_us(void);                       /* CLOCK_MONOTONIC in microseconds */
lf_shm_t *lf_shm_open(int create);              /* controller block, read write (create: supervisor; write: inf-ctl and root) */
const lf_shm_t *lf_shm_open_ro(void);           /* controller block, read only */
lf_sup_t *lf_sup_open(int create);              /* supervisor block, read write: inf-safety only */
const lf_sup_t *lf_sup_open_ro(void);           /* supervisor block, read only */
void lf_event(lf_shm_t *s, uint16_t code, uint8_t src, int32_t a, int32_t b);
void lf_set_sched(int prio, int policy);        /* SCHED_FIFO or SCHED_RR for this thread */
void lf_proc_register(lf_sup_t *s, int idx, const char *name, pid_t pid, int prio, int policy);
float lf_clampf(float v, float lo, float hi);

#define LF_KEEP_SIGNAL 1
#define LF_KEEP_PULSE  2
int      lf_drop_to(int uid, int keep);   /* QNX only: setuid + per-process abilities (LF_KEEP_*) */
#endif
