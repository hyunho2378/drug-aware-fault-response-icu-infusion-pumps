/*
 * inf-chaos: the fault injector.
 *
 * Receives a fault request as a QNX message and applies it to the running
 * system. It exists so that every claim made about the pump can be tested
 * live: kill the controller, freeze it, starve it of CPU, crash the UI,
 * kink the tube.
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>

#include "../common/lf_common.h"
#include "../common/lf_util.h"

/* the injector can kink the tube; it has no command that reaches the valve latch */
#define LF_DCMD_OCCLUDE __DIOT(_DCMD_MISC, LF_DCMD_OCCLUDE_NR, uint8_t)
/* used only by the rogue_latch fault, to show that the pump driver refuses it from this process */
#define LF_DCMD_LATCH   __DIOT(_DCMD_MISC, LF_DCMD_LATCH_NR, uint8_t)

static const lf_shm_t *g_shm;      /* the controller's samples, read only */
static const lf_sup_t *g_sup;      /* the supervisor's block, read only: the injector asks it by message */
static int g_suite_done_local, g_suite_total_local;
static volatile int g_suite_active, g_suite_stop;      /* the injector's own record: the supervisor's copy is for display */

/* one request to the supervisor; it checks that the sender is this process before it acts */
static int sup_send(uint16_t type, uint32_t u, uint64_t h)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    lf_gw_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = type; msg.u = u; msg.h = h;
    pthread_mutex_lock(&m);
    int rc = -1;
    for (int tries = 0; tries < 10 && rc < 0; tries++) {      /* a restarting supervisor is back within about a second */
        int coid = name_open(LF_NAME_SAFETY, 0);
        if (coid >= 0) { rc = MsgSend(coid, &msg, sizeof(msg), NULL, 0); name_close(coid); }
        if (rc < 0) usleep(100000);
    }
    pthread_mutex_unlock(&m);
    return rc < 0 ? -1 : 0;
}

static void ch_event(uint16_t code, int32_t a, int32_t b)
{
    sup_send(LF_CH_EVENT, code, (uint64_t)(uint32_t)a | ((uint64_t)(uint32_t)b << 32));
}

static void suite_report(int running)
{
    sup_send(LF_CH_SUITE, (uint32_t)(running && !g_suite_stop), (uint64_t)(uint32_t)g_suite_done_local | ((uint64_t)(uint32_t)g_suite_total_local << 32));
}
static volatile int g_hog_run;
static int g_pump_fd = -1;

static void *hog(void *arg)
{
    (void)arg;
    lf_set_sched(LF_PRIO_HOG, SCHED_FIFO);
    volatile unsigned long x = 0;
    while (g_hog_run)
        x++;
    return NULL;
}

static void *hog_timer(void *arg)
{
    int secs = (int)(intptr_t)arg;
    lf_set_sched(LF_PRIO_CHAOS, SCHED_FIFO);      /* above the hogs, so it always wakes up to stop them */
    int n = (int)_syspage_ptr->num_cpu;
    if (n < 1) n = 1;
    pthread_t th[16];
    if (n > 16) n = 16;
    g_hog_run = 1;
    int made = 0;
    for (int i = 0; i < n; i++)
        if (pthread_create(&th[made], NULL, hog, NULL) == 0) made++;
    ch_event(LF_EV_HOG_START, made, secs);
    sleep(secs);
    g_hog_run = 0;
    for (int i = 0; i < made; i++)
        pthread_join(th[i], NULL);
    ch_event(LF_EV_HOG_STOP, 0, 0);
    return NULL;
}

static int set_occlusion(int on)
{
    if (g_pump_fd < 0)
        g_pump_fd = open(LF_PUMP_PATH, O_RDWR);
    if (g_pump_fd < 0)
        return -1;
    uint8_t v = on ? 1 : 0;
    int rc = devctl(g_pump_fd, LF_DCMD_OCCLUDE, &v, sizeof(v), NULL);
    if (rc != EOK) { close(g_pump_fd); g_pump_fd = -1; }
    return rc;
}

/* A compromised or buggy non-supervisor process tries to close the valve. The pump driver must refuse it. */
static int rogue_latch(void)
{
    int fd = open(LF_PUMP_PATH, O_RDWR);
    if (fd < 0) {
        ch_event(LF_EV_POLICY_BLOCK, errno, 0);
        return 0;
    }
    uint8_t v = 1;
    int rc = devctl(fd, LF_DCMD_LATCH, &v, sizeof(v), NULL);
    close(fd);
    if (rc == EPERM || rc == EACCES) {
        ch_event(LF_EV_POLICY_BLOCK, rc, 1);
        printf("inf-chaos: rogue latch refused by the pump driver (%s)\n", strerror(rc));
        fflush(stdout);
        return 0;
    }
    ch_event(LF_EV_POLICY_HOLE, rc, 1);   /* must never happen */
    printf("inf-chaos: rogue latch NOT refused (rc %d)\n", rc);
    fflush(stdout);
    return -EACCES;
}

static int ctl_cmd(int type, float value)
{
    int coid = name_open(LF_NAME_CTL, 0);
    if (coid < 0) return -1;
    lf_cmd_t c;
    lf_reply_t r;
    memset(&c, 0, sizeof(c));
    c.type = (uint16_t)type;
    c.value = value;
    int rc = MsgSend(coid, &c, sizeof(c), &r, sizeof(r));
    name_close(coid);
    return rc < 0 ? -1 : r.status;
}

/* The scripted nurse of the experiment: acknowledges a hold the way the dashboard server does, with the generation
 * that is open now, then clears the controller's alarm. */
static int nurse_ack(void)
{
    if (g_sup->sup_hold) {
        int coid = name_open(LF_NAME_SAFETY, 0);
        if (coid >= 0) {
            lf_ack_t a = { LF_CMD_ACK_ALARM, 0, g_sup->sup_hold_gen };
            (void)MsgSend(coid, &a, sizeof(a), NULL, 0);
            name_close(coid);
            for (int i = 0; i < 40 && g_sup->sup_hold; i++) usleep(10000);
        }
    }
    return ctl_cmd(LF_CMD_ACK_ALARM, 0);
}

static int apply(const lf_fault_t *f);
static volatile int g_suite_runs;

/* Wait until the dose ledger has closed the current episode (or a timeout). */
static int wait_episode(uint64_t head0, int max_ms)
{
    for (int ms = 0; ms < max_ms; ms += 50) {
        if (g_sup->result_head > head0) return 0;
        usleep(50000);
    }
    return -1;
}

static int latched_now(void)
{
    uint64_t h = __atomic_load_n(&g_shm->sample_head, __ATOMIC_ACQUIRE);
    return h ? g_shm->samples[(h - 1) % LF_RING].latch != 0 : 0;
}

static void baseline(void)
{
    sup_send(LF_CH_STORM_RESET, 0, 0);  /* each run is an independent fault: the repeated-fault cap starts over */
    nurse_ack();
    ctl_cmd(LF_CMD_SET_RATE, g_sup->order_rate);
    ctl_cmd(LF_CMD_START, 0);
    /* every run starts from the same state: no hold open and the valve open, whatever mode is running */
    for (int w = 0; w < 400 && (g_sup->sup_hold || latched_now()); w++) {
        if (w % 20 == 19) { nurse_ack(); ctl_cmd(LF_CMD_START, 0); }
        usleep(50000);
    }
}

/* The repeatable experiment: every fault N times for the current drug and supervisor mode. It runs here,
 * not in the gateway, because one of the faults kills the gateway. */
static void *suite(void *arg)
{
    static const int faults[] = { LF_FAULT_KILL_CTL, LF_FAULT_HANG_CTL, LF_FAULT_CPU_HOG,
                                  LF_FAULT_KILL_GATEWAY, LF_FAULT_OCCLUDE, LF_FAULT_BOUNCE,
                                  LF_FAULT_KILL_SAFETY, LF_FAULT_ROGUE_LATCH };
    int n = (int)(intptr_t)arg;
    int nf = (int)(sizeof(faults) / sizeof(faults[0]));
    g_suite_total_local = n * nf;
    g_suite_done_local = 0;
    suite_report(1);
    for (int k = 0; k < nf && !g_suite_stop; k++) {
        for (int i = 0; i < n && !g_suite_stop; i++) {
            baseline();
            /* settle: no open episode and 2.5 s of normal running */
            for (int w = 0; w < 200 && g_sup->ledger.ep_active; w++) usleep(50000);
            usleep(2500000);
            uint64_t h0 = g_sup->result_head;
            lf_fault_t f;
            memset(&f, 0, sizeof(f));
            f.type = (uint16_t)faults[k];
            f.arg = f.type == LF_FAULT_CPU_HOG ? 3 : f.type == LF_FAULT_OCCLUDE ? 1 : 0;
            apply(&f);
            if (f.type == LF_FAULT_OCCLUDE || f.type == LF_FAULT_BOUNCE || f.type == LF_FAULT_HANG_CTL) {
                /* a mode that raises the alarm gets the same 3 s scripted response as a kink; with no alarm (mode None) the wrong rate stays 9 s */
                usleep(f.type == LF_FAULT_BOUNCE && g_sup->sup_mode == LF_SUP_NONE ? 9000000 : 3000000);
                if (f.type == LF_FAULT_OCCLUDE) { set_occlusion(0); usleep(1000000); }   /* nurse frees the line, pressure falls */
                if (f.type == LF_FAULT_BOUNCE) ctl_cmd(LF_CMD_SET_RATE, g_sup->order_rate); /* nurse re-enters the rate */
                if (f.type == LF_FAULT_HANG_CTL) {                                        /* unsupervised: nobody wakes it */
                    int pid = g_sup->procs[LF_P_CTL].pid;
                    if (pid > 0) kill(pid, SIGCONT);
                }
            } else {
                usleep(3000000);
            }
            nurse_ack();                                                                 /* nurse acknowledges */
            ctl_cmd(LF_CMD_START, 0);
            wait_episode(h0, 30000);
            g_suite_done_local++;
            suite_report(1);
        }
    }
    baseline();
    g_suite_active = 0;
    suite_report(0);
    return NULL;
}

static int apply(const lf_fault_t *f)
{
    int pid;
    ch_event(LF_EV_FAULT, f->type, f->arg);
    switch (f->type) {
    case LF_FAULT_KILL_CTL:
        pid = g_sup->procs[LF_P_CTL].pid;
        return pid > 0 ? kill(pid, SIGKILL) : -1;
    case LF_FAULT_HANG_CTL:
        pid = g_sup->procs[LF_P_CTL].pid;
        return pid > 0 ? kill(pid, SIGSTOP) : -1;
    case LF_FAULT_KILL_GATEWAY:
        pid = g_sup->procs[LF_P_GATEWAY].pid;
        return pid > 0 ? kill(pid, SIGKILL) : -1;
    case LF_FAULT_KILL_SAFETY:
        pid = g_sup->procs[LF_P_SAFETY].pid;
        return pid > 0 ? kill(pid, SIGKILL) : -1;
    case LF_FAULT_ROGUE_LATCH:
        return rogue_latch();
    case LF_FAULT_CORRUPT_STATE:
        /* a controller bug scribbles over its own state, then the controller dies of it: the controller does it itself on request */
        return ctl_cmd(LF_CMD_SCRIBBLE, 0);
    case LF_FAULT_CPU_HOG: {
        if (g_hog_run) return -EBUSY;
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        int secs = f->arg > 0 && f->arg <= 60 ? f->arg : 8;
        return pthread_create(&t, &a, hog_timer, (void *)(intptr_t)secs);
    }
    case LF_FAULT_OCCLUDE:
        return set_occlusion(f->arg);
    case LF_FAULT_CLEAR:
        g_hog_run = 0;
        return set_occlusion(0);
    case LF_FAULT_BOUNCE:
        /* key bounce: the controller's command register gets ten times the order (FDA example 10 -> 100 mL/h) */
        return ctl_cmd(LF_CMD_CORRUPT, g_sup->order_rate * 10.0f);
    case LF_FAULT_SUITE: {
        if (f->arg <= 0) { g_suite_stop = 1; return 0; }             /* arg 0 stops a running suite */
        if (g_suite_active) return -EBUSY;
        g_suite_active = 1;
        g_suite_stop = 0;
        g_suite_done_local = 0;
        g_suite_total_local = 0;
        suite_report(1);
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        int n = f->arg > 100 ? 100 : f->arg;
        int rc = pthread_create(&t, &a, suite, (void *)(intptr_t)n);
        if (rc != 0) { g_suite_active = 0; suite_report(0); }
        return rc;
    }
    default:
        return -ENOSYS;
    }
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    lf_set_sched(LF_PRIO_CHAOS, SCHED_FIFO);
    for (int i = 0; i < 100 && !(g_shm && g_sup); i++) {
        if (!g_shm) g_shm = lf_shm_open_ro();
        if (!g_sup) g_sup = lf_sup_open_ro();
        if (!(g_shm && g_sup)) usleep(50000);
    }
    if (!g_shm || !g_sup) { fprintf(stderr, "inf-chaos: no telemetry block\n"); return 1; }

    /* fixed priority: a request from the gateway (35) must not lower the injector below its own 40 */
    int chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT | _NTO_CHF_UNBLOCK | _NTO_CHF_FIXED_PRIORITY);
    dispatch_t *dpp = chid >= 0 ? dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK) : NULL;
    if (!dpp) { perror("inf-chaos: channel"); return 1; }
    name_attach_t *att = name_attach(dpp, LF_NAME_CHAOS, 0);
    if (!att) { perror("inf-chaos: name_attach"); return 1; }
    /* not root from here on: it may still signal other processes (that is its job) but not latch the valve */
    if (lf_drop_to(LF_UID_CHAOS, LF_KEEP_SIGNAL) != 0) return 1;
    printf("inf-chaos: ready\n");
    fflush(stdout);

    for (;;) {
        union { uint16_t type; lf_fault_t f; struct _pulse p; uint8_t raw[256]; } rx;
        struct _msg_info info;
        int rcvid = MsgReceive(att->chid, &rx, sizeof(rx), &info);
        if (rcvid < 0) { if (errno == EINTR) continue; break; }
        if (rcvid == 0) { if (rx.p.code == _PULSE_CODE_DISCONNECT) ConnectDetach(rx.p.scoid); continue; }
        if (rx.type == _IO_CONNECT) { MsgReply(rcvid, EOK, NULL, 0); continue; }
        if (rx.type > _IO_BASE && rx.type <= _IO_MAX) { MsgError(rcvid, ENOSYS); continue; }
        {   /* only the dashboard server may ask for a fault */
            struct _client_info ci;
            if (ConnectClientInfo(info.scoid, &ci, 0) != 0 || ci.cred.euid != LF_UID_GATEWAY) {
                ch_event(LF_EV_POLICY_BLOCK, EPERM, 5);
                MsgError(rcvid, EPERM);
                continue;
            }
        }
        if (info.msglen >= (int)sizeof(lf_fault_t)) {
            int32_t r = apply(&rx.f);
            MsgReply(rcvid, EOK, &r, sizeof(r));
        } else {
            MsgError(rcvid, EINVAL);
        }
    }
    return 1;
}
