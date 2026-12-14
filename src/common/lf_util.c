#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#ifdef __QNXNTO__
#include <sys/procmgr.h>
#include <grp.h>
#endif
#include <sys/stat.h>
#include <unistd.h>
#include "lf_util.h"

uint64_t lf_now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;
}

lf_shm_t *lf_shm_open(int create)
{
    int fd = shm_open(LF_SHM_NAME, create ? (O_RDWR | O_CREAT) : O_RDWR, 0664);
    if (fd < 0)
        return NULL;
#ifdef __QNXNTO__
    if (create) { (void)fchown(fd, 0, LF_GID_TELEM); (void)fchmod(fd, 0664); }   /* root writes, group telem writes, others read */
#else
    if (create) (void)fchmod(fd, 0664);
#endif
    if (create && ftruncate(fd, sizeof(lf_shm_t)) != 0) {
        close(fd);
        return NULL;
    }
    lf_shm_t *s = mmap(NULL, sizeof(lf_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (s == MAP_FAILED)
        return NULL;
    if (create && s->magic != LF_MAGIC) {
        memset(s, 0, sizeof(*s));
        s->version = 1;
        s->boot_us = lf_now_us();
        s->magic = LF_MAGIC;
    }
    return s;
}

const lf_shm_t *lf_shm_open_ro(void)
{
    int fd = shm_open(LF_SHM_NAME, O_RDONLY, 0);
    if (fd < 0)
        return NULL;
    const lf_shm_t *s = mmap(NULL, sizeof(lf_shm_t), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    return s == MAP_FAILED ? NULL : s;
}

void lf_event(lf_shm_t *s, uint16_t code, uint8_t src, int32_t a, int32_t b)
{
    if (!s)
        return;
    /* reserve a slot, fill it, then publish it: readers check seq so they never see a half written event */
    uint64_t i = __atomic_fetch_add(&s->event_head, 1, __ATOMIC_ACQ_REL);
    lf_event_t *e = &s->events[i % LF_EVRING];
    __atomic_store_n(&e->seq, 0u, __ATOMIC_RELAXED);
    e->t_us = lf_now_us() - s->boot_us;
    e->code = code;
    e->src = src;
    e->a = a;
    e->b = b;
    __atomic_store_n(&e->seq, (uint32_t)(i + 1), __ATOMIC_RELEASE);
}

void lf_set_sched(int prio, int policy)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio;
    if (pthread_setschedparam(pthread_self(), policy, &sp) != 0)
        fprintf(stderr, "infusion: pthread_setschedparam(%d,%d) failed: %s\n", prio, policy, strerror(errno));
}

void lf_proc_register(lf_shm_t *s, int idx, const char *name, pid_t pid, int prio, int policy)
{
    lf_proc_t *p = &s->procs[idx];
    strncpy(p->name, name, sizeof(p->name) - 1);
    p->pid = pid;
    p->alive = 1;
    p->prio = (uint8_t)prio;
    p->policy = (uint8_t)policy;
    p->started_us = lf_now_us() - s->boot_us;
}

float lf_clampf(float v, float lo, float hi)
{
    return !(v >= lo) ? lo : (v > hi ? hi : v);     /* NaN becomes lo */
}

#ifdef __QNXNTO__
/* Leave root for good. What the process may still do afterwards is decided here, per process:
 * LF_KEEP_SIGNAL for the fault injector (it kills processes of other users on request), LF_KEEP_PULSE for the
 * controller (its heartbeat pulse goes to the root supervisor), priority for all
 * (the real-time priorities stay fixed). Changing user id again is denied and locked. */
int lf_drop_to(int uid, int keep)
{
    int rc = procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PRIORITY,
        PROCMGR_ADN_NONROOT | ((keep & LF_KEEP_SIGNAL) ? PROCMGR_AOP_ALLOW : PROCMGR_AOP_DENY) | PROCMGR_AID_SIGNAL,
        PROCMGR_ADN_NONROOT | ((keep & LF_KEEP_PULSE) ? PROCMGR_AOP_ALLOW : PROCMGR_AOP_DENY) | PROCMGR_AID_CONNECTION,
        PROCMGR_AID_EOL);
    if (rc != EOK) { fprintf(stderr, "infusion: procmgr_ability: %s\n", strerror(rc)); return -1; }
    gid_t tg = LF_GID_TELEM;
    if ((keep & LF_KEEP_SHM) ? setgroups(1, &tg) != 0 : setgroups(0, NULL) != 0) { perror("infusion: setgroups"); return -1; }
    if (setgid((gid_t)uid) != 0 || setuid((uid_t)uid) != 0) { perror("infusion: setuid"); return -1; }
    rc = procmgr_ability(0,
        PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SETUID,
        PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN_SETUID,
        PROCMGR_AID_EOL);
    if (rc != EOK) fprintf(stderr, "infusion: ability lock: %s\n", strerror(rc));
    return 0;
}
#endif
