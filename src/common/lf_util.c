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

/* One mapping routine for both blocks. create: the supervisor only. The controller block belongs to inf-ctl (the
 * supervisor, as root, may still write it); the supervisor block stays root:root. Mode 0644 for both: every other
 * process can only map them read only. */
static void *map_block(const char *name, size_t size, int create, int rw, int owner)
{
    int fd = shm_open(name, create ? (O_RDWR | O_CREAT) : (rw ? O_RDWR : O_RDONLY), 0644);
    if (fd < 0)
        return NULL;
    if (create) {
#ifdef __QNXNTO__
        (void)fchown(fd, (uid_t)owner, (gid_t)owner);
#else
        (void)owner;
#endif
        (void)fchmod(fd, 0644);
        if (ftruncate(fd, (off_t)size) != 0) { close(fd); return NULL; }
    }
    struct stat st;
    if (!create && (fstat(fd, &st) != 0 || st.st_size < (off_t)size)) { close(fd); return NULL; }   /* a short file would fault on first touch */
    void *m = mmap(NULL, size, (create || rw) ? (PROT_READ | PROT_WRITE) : PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    return m == MAP_FAILED ? NULL : m;
}

lf_shm_t *lf_shm_open(int create)
{
    lf_shm_t *s = map_block(LF_SHM_NAME, sizeof(lf_shm_t), create, 1, LF_UID_CTL);
    if (s && create && s->magic != LF_MAGIC) {
        memset(s, 0, sizeof(*s));
        s->version = 2;
        s->boot_us = lf_now_us();
        s->magic = LF_MAGIC;
    }
    return s;
}

const lf_shm_t *lf_shm_open_ro(void)
{
    return map_block(LF_SHM_NAME, sizeof(lf_shm_t), 0, 0, 0);
}

lf_sup_t *lf_sup_open(int create)
{
    lf_sup_t *s = map_block(LF_SUP_NAME, sizeof(lf_sup_t), create, 1, 0);
    if (s && create && s->magic != LF_MAGIC) {
        memset(s, 0, sizeof(*s));
        s->version = 2;
        s->boot_us = lf_now_us();
        s->magic = LF_MAGIC;
    }
    return s;
}

const lf_sup_t *lf_sup_open_ro(void)
{
    return map_block(LF_SUP_NAME, sizeof(lf_sup_t), 0, 0, 0);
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

void lf_proc_register(lf_sup_t *s, int idx, const char *name, pid_t pid, int prio, int policy)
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
    if (setgroups(0, NULL) != 0) { perror("infusion: setgroups"); return -1; }
    if (setgid((gid_t)uid) != 0 || setuid((uid_t)uid) != 0) { perror("infusion: setuid"); return -1; }
    rc = procmgr_ability(0,
        PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SETUID,
        PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN_SETUID,
        PROCMGR_AID_EOL);
    if (rc != EOK) { fprintf(stderr, "infusion: ability lock: %s\n", strerror(rc)); return -1; }   /* a process that could change user again does not start */
    return 0;
}
#endif
