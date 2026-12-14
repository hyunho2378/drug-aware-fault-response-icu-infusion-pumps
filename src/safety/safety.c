/*
 * inf-safety: supervisor, watchdog and init process of the drug-aware infusion pump.
 *
 * It owns the shared telemetry block, starts every other process, and keeps
 * a heartbeat watchdog on the controller. The rules:
 *
 *   1. The controller sends a heartbeat pulse every 10 ms.
 *   2. If no heartbeat arrives for 35 ms, or the controller process dies,
 *      the supervisor closes the valve through the pump's safety latch
 *      before it does anything else. Time from the last good heartbeat to a
 *      closed valve is measured and shown on the dashboard.
 *   3. It then restarts the controller. The new instance reloads its state
 *      from shared memory, reports READY and must send 5 clean heartbeats.
 *   4. What happens next depends on the drug. RESUME drugs (vasopressors) get
 *      the latch released at once and keep infusing. HOLD drugs (insulin,
 *      sedatives) and every drug in STOP mode keep the valve latched until a
 *      nurse acknowledges: the latch itself is held, not only the alarm.
 *   5. Gateway and fault injector are restarted when they die, without
 *      touching the latch. A crashed UI never affects the pump.
 *   6. The supervisor itself runs under the QNX System Launch and Monitor
 *      (slm), which restarts it when it dies. While it is gone the pump's
 *      dead-man timer has already shut the valve (no latch refresh for
 *      50 ms). The new instance adopts the running processes and the shared
 *      state instead of starting over, scores the outage as a fault episode
 *      and then applies the drug rule: RESUME drugs reopen, HOLD drugs wait
 *      for a nurse.
 */
#include <devctl.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/slog2.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../common/lf_common.h"
#include "../common/lf_util.h"
#include "../common/lf_drugs.h"
#include "../common/lf_ledger.h"

#define LF_DCMD_READ   __DIOF(_DCMD_MISC, LF_DCMD_READ_NR, lf_plant_state_t)
#define LF_DCMD_LATCH  __DIOT(_DCMD_MISC, LF_DCMD_LATCH_NR, uint8_t)
#define LF_DCMD_ORDER  __DIOT(_DCMD_MISC, LF_DCMD_ORDER_NR, float)

extern char **environ;

typedef struct {
    const char *bin;
    int idx;
    int prio;
    uint64_t restart_at_us;     /* 0 when running */
    int adopted;                /* started by an earlier supervisor instance: not our child, polled for liveness */
    /* spawn helper hand-over: the 5 ms loop requests, the helper thread fills res_* and publishes the result */
    volatile int state;         /* 0 idle, 1 requested, 2 helper is working, 3 result ready: one atomic word, no gap between them */
    volatile int res_err;
    volatile pid_t wait_pid, res_pid;
} child_t;

static lf_shm_t *g_shm;                   /* controller block: events, samples, controller state */
static lf_sup_t *g_sup;                   /* supervisor block: only this process writes it */
static const char *g_bindir = "/opt/infusion/bin";
static const char *g_uidir  = "/opt/infusion/ui";
static int g_pump_fd = -1;
static uint64_t g_last_hb_us;
static uint32_t g_hb_clean;
static int g_state;            /* 0 normal, 1 recovering (latched) */
static uint64_t g_trip_start_us;
static uint64_t g_ctl_spawn_us;
static int g_latch_want;       /* the valve state the supervisor wants; re-applied if the pump disagrees */
static lf_ledger_ctx_t g_lg;
static uint64_t g_ev_seen;
static uint64_t g_cap_release_at_us;
static int g_ready_seen;       /* READY from the current controller instance; older heartbeats do not count */
static uint32_t g_deadman_seen;
static uint32_t g_suplost_seen;
static lf_storm_t g_storm;
static uint32_t g_storm_reset_seen;
static slog2_buffer_t g_slog;
static void storm_on(const char *why);

static void slog_init(void)
{
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.buffer_set_name = "inf-safety";
    cfg.num_buffers = 1;
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "supervisor";
    cfg.buffer_config[0].num_pages = 4;
    if (slog2_register(&cfg, &g_slog, 0) != 0) g_slog = NULL;
}
/* the hold decision lives here; sup_hold, sup_hold_gen and ack_gen in shared memory are copies for display */
static uint32_t g_denied_seen;
static int g_storm_skip_ep = 0;           /* the episode that was open when a nurse cleared a repeated-fault hold does not count again */
static int g_hold;
static uint32_t g_hold_gen, g_ack_gen;

static child_t g_children[] = {
    { "inf-plant",   LF_P_PLANT,   LF_PRIO_PLANT,   0, 0, 0, 0, 0, 0 },
    { "inf-ctl",     LF_P_CTL,     LF_PRIO_CTL,     0, 0, 0, 0, 0, 0 },
    { "inf-gateway", LF_P_GATEWAY, LF_PRIO_GATEWAY, 0, 0, 0, 0, 0, 0 },
    { "inf-chaos",   LF_P_CHAOS,   LF_PRIO_CHAOS,   0, 0, 0, 0, 0, 0 },
};
#define NCHILD ((int)(sizeof(g_children) / sizeof(g_children[0])))

static void logf_(const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    /* The serial console is slow under emulation and the write runs at this process's priority 58:
     * after boot, log to slog2 (memory) only, so logging never delays the controller's heartbeat. */
    if (!g_sup || lf_now_us() - g_sup->boot_us < 15000000ull) {
        printf("inf-safety: %s\n", buf);
        fflush(stdout);
    }
    if (g_slog) slog2f(g_slog, 0, SLOG2_INFO, "%s", buf);
}

/* The supervisor loop never blocks on process creation. spawn(), the wait for a killed process to disappear and
 * the retry sleeps run in a helper thread below the supervisor's priority; the loop only sets a request flag and
 * later picks up the result (a pulse wakes it at once). Before the loop starts (boot) the same work runs inline. */
static pid_t do_spawn(child_t *c)
{
    char path[128], arg1[160];
    snprintf(path, sizeof(path), "%s/%s", g_bindir, c->bin);
    char *argv[4] = { path, NULL, NULL, NULL };
    if (c->idx == LF_P_GATEWAY) {
        snprintf(arg1, sizeof(arg1), "%s", g_uidir);
        argv[1] = arg1;
    }
    return spawn(path, 0, NULL, NULL, argv, environ);
}

static pid_t adopt_new_pid(child_t *c, pid_t pid, int err);

static pid_t start_child_sync(child_t *c)
{
    pid_t pid = do_spawn(c);
    return adopt_new_pid(c, pid, errno);
}

/* bookkeeping of a freshly started child: runs in the supervisor loop only */
static pid_t adopt_new_pid(child_t *c, pid_t pid, int err)
{
    if (pid < 0) {
        logf_("cannot start %s: %s", c->bin, strerror(err));
        c->restart_at_us = lf_now_us() + 200000;      /* tick() retries, the controller included */
        return -1;
    }
    lf_proc_t *p = &g_sup->procs[c->idx];
    int restarts = p->restarts + (p->pid ? 1 : 0);
    lf_proc_register(g_sup, c->idx, c->bin, pid, c->prio, 0);
    p->restarts = restarts;
    c->restart_at_us = 0;
    c->adopted = 0;
    if (c->idx == LF_P_CTL) {
        g_ctl_spawn_us = lf_now_us();
        if (restarts > 0 && g_sup->sup_mode != LF_SUP_NONE && lf_storm_restart(&g_storm, g_ctl_spawn_us))
            storm_on("controller restarted 4 times in 60 s");
    }
    lf_event(g_shm, LF_EV_PROC_START, c->idx, pid, restarts);
    logf_("started %s pid %d", c->bin, pid);
    return pid;
}

static sem_t g_spawn_sem;
static int g_loop_running;     /* 0 during boot: start inline */
static int g_self_coid = -1;   /* the supervisor's own channel, for the helper's wake-up pulse */

static void *spawn_helper(void *arg)
{
    (void)arg;
    lf_set_sched(LF_PRIO_HELPER, SCHED_FIFO);
    static const int order[] = { 1, 0, 2, 3 };   /* controller first */
    for (;;) {
        while (sem_wait(&g_spawn_sem) != 0 && errno == EINTR) {}
        for (int k = 0; k < NCHILD; k++) {
            child_t *c = &g_children[order[k]];
            int want = 1;
            if (!__atomic_compare_exchange_n(&c->state, &want, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) continue;
            pid_t old = c->wait_pid;
            if (old > 0) {                       /* a killed process must be gone before its successor starts */
                if (waitpid(old, NULL, 0) < 0)
                    for (int i = 0; i < 200 && kill(old, 0) == 0; i++) usleep(1000);
            }
            pid_t pid = do_spawn(c);
            c->res_err = errno;
            c->res_pid = pid;
            __atomic_store_n(&c->state, 3, __ATOMIC_RELEASE);
            if (g_self_coid >= 0) MsgSendPulse(g_self_coid, LF_PRIO_HELPER, LF_PULSE_SPAWNED, order[k]);
        }
    }
    return NULL;
}

/* ask for a (re)start without waiting; wait_pid: a process that must have exited first, or 0 */
static void start_child(child_t *c, pid_t wait_pid)
{
    if (!g_loop_running) { start_child_sync(c); return; }
    if (__atomic_load_n(&c->state, __ATOMIC_ACQUIRE) != 0) return;   /* a result is waiting: collect_spawns() sees if it died */
    c->wait_pid = wait_pid;
    c->restart_at_us = 0;
    __atomic_store_n(&c->state, 1, __ATOMIC_RELEASE);
    sem_post(&g_spawn_sem);
}

static void child_died(int i, pid_t pid, int code);

static void collect_spawns(void)
{
    for (int i = 0; i < NCHILD; i++) {
        child_t *c = &g_children[i];
        if (__atomic_load_n(&c->state, __ATOMIC_ACQUIRE) != 3) continue;
        pid_t pid = c->res_pid;
        int err = c->res_err;
        __atomic_store_n(&c->state, 0, __ATOMIC_RELEASE);
        if (adopt_new_pid(c, pid, err) > 0 && kill(pid, 0) == -1 && errno == ESRCH)
            child_died(i, pid, -1);              /* it was gone before we could note it */
    }
}

static int pump_open(void)
{
    if (g_pump_fd < 0)
        /* close-on-exec: a spawned child must not inherit this open, or the pump would not see the
         * supervisor's connection close when it dies (hold-on-death) */
        g_pump_fd = open(LF_PUMP_PATH, O_RDWR | O_CLOEXEC);
    return g_pump_fd;
}

static void pump_reset(void)
{
    if (g_pump_fd >= 0) close(g_pump_fd);
    g_pump_fd = -1;                               /* the pump driver restarted: open it again */
}

static int hold_on_death(void);

/* Returns 0 only when the pump confirmed the new latch state. */
static int pump_latch(int latch)
{
    g_latch_want = latch;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (pump_open() < 0) return -1;
        uint8_t v = (uint8_t)(latch ? LF_LATCH_CLOSE : 0);
        if (g_sup->sup_mode == LF_SUP_NONE) v |= LF_LATCH_NO_DEADMAN;
        if (hold_on_death()) v |= LF_LATCH_HOLD_ON_DEATH;      /* the pump shuts the valve if this process dies */
        if (devctl(g_pump_fd, LF_DCMD_LATCH, &v, sizeof(v), NULL) == EOK)
            return 0;
        pump_reset();
    }
    return -1;
}

static int pump_read(lf_plant_state_t *st)
{
    if (pump_open() < 0) return -1;
    if (devctl(g_pump_fd, LF_DCMD_READ, st, sizeof(*st), NULL) != EOK) { pump_reset(); return -1; }
    return 0;
}

static int resume_allowed(void)
{
    return !g_storm.active && !lf_trip_holds(g_sup->sup_mode, g_sup->drug);
}

/* Without a supervisor nothing can score or hold the infusion: HOLD drugs, STOP mode, an open hold and the
 * repeated-fault cap all mean "stop". NONE mode has no supervision by definition. */
static int hold_on_death(void)
{
    if (!g_sup || g_sup->sup_mode == LF_SUP_NONE) return 0;
    return g_hold || !resume_allowed();
}

static void hold_start(int alarm);
static void storm_on(const char *why)
{
    g_sup->storm = 1;
    g_sup->storm_count++;
    lf_event(g_shm, LF_EV_STORM, LF_P_SAFETY, (int32_t)g_sup->storm_count, g_sup->drug);
    logf_("repeated faults (%s): every drug held until acknowledged", why);
    g_latch_want = 1;
    pump_latch(1);
    hold_start(LF_ALARM_REPEATED);
}

/* Keep the valve latched until a nurse acknowledges. The controller reads sup_hold, shows the alarm and
 * remembers the hold generation it showed; only an acknowledge of that generation opens the valve. */
static void hold_start(int alarm)
{
    g_sup->sup_alarm = (uint8_t)alarm;
    g_hold = 1;
    g_ack_gen = 0;                                                   /* an acknowledge of an older hold is void */
    g_hold_gen++;                                                    /* a new hold needs its own acknowledge */
    if (g_hold_gen == 0) g_hold_gen = 1;                             /* 0 is what a fresh instance's ack counter holds */
    __atomic_store_n(&g_sup->sup_hold_gen, g_hold_gen, __ATOMIC_RELEASE);
    __atomic_store_n(&g_sup->sup_hold, 1, __ATOMIC_RELEASE);
    g_cap_release_at_us = 0;
    logf_("valve held until acknowledged (alarm %d)", alarm);
}

static void publish_result(const lf_result_t *res)
{
    uint64_t h = g_sup->result_head;
    g_sup->results[h % LF_RESULTS] = *res;
    __atomic_store_n(&g_sup->result_head, h + 1, __ATOMIC_RELEASE);
    lf_event(g_shm, LF_EV_EPISODE_END, LF_P_SAFETY, (int32_t)(res->gap_s * 1000), (int32_t)(res->over_ml * 1e6f));
    logf_("episode fault %u drug %s mode %u: gap %.3f s over %.4f mL trip %d ms %s", res->fault,
          lf_drugs[res->drug < LF_NDRUGS ? res->drug : 0].name, res->mode, res->gap_s, res->over_ml,
          res->trip_ms == 0xffffffffu ? -1 : (int)res->trip_ms, res->pass ? "PASS" : "FAIL");
}

static uint64_t g_last_cap_us;           /* last rate-cap trip, to tell a one-off from a repeat */

static void ledger_tick(uint64_t now)
{
    lf_plant_state_t st;
    if (pump_read(&st) != 0) return;

    /* refresh the latch every tick: this is the pump's dead-man kick, and it also puts the wanted state
     * back if the pump driver restarted with the valve open */
    if (st.deadman_count != g_deadman_seen) {
        /* this supervisor was silent (frozen or starved) long enough for the pump to shut the valve itself.
         * Treat it like a controller trip: HOLD drugs stay shut for a nurse, RESUME drugs reopen now. */
        g_deadman_seen = st.deadman_count;
        lf_event(g_shm, LF_EV_DEADMAN, LF_P_PLANT, (int32_t)st.deadman_gap_us, (int32_t)st.deadman_count);
        lf_ledger_mark_trip(&g_lg, &g_sup->ledger, st.deadman_us, g_sup->drug, g_sup->sup_mode);
        lf_ledger_note_wd(&g_lg);
        if (lf_hold_new_gen(g_hold, resume_allowed())) { g_latch_want = 1; hold_start(LF_ALARM_WATCHDOG); }   /* a new trip is a new generation */
        else if (g_state == 0) {                     /* RESUME drug: reopen only after the controller shows 5 clean heartbeats */
            g_state = 1; g_hb_clean = 0; g_latch_want = 1; g_trip_start_us = now; g_ctl_spawn_us = now; g_cap_release_at_us = 0;
        }
        logf_("dead-man fired after %u us of supervisor silence", st.deadman_gap_us);
    }
    if (st.denied != g_denied_seen) {
        /* the pump driver itself refused a command from a process that may not give it: the evidence for rogue_latch */
        g_denied_seen = st.denied;
        lf_ledger_note_block(&g_lg);
    }
    if (st.suplost_count != g_suplost_seen) {
        g_suplost_seen = st.suplost_count;           /* our own connection to the pump was reset */
        lf_event(g_shm, LF_EV_SUP_LOST, LF_P_PLANT, 0, (int32_t)st.suplost_count);
        g_latch_want = 1; hold_start(LF_ALARM_WATCHDOG);        /* a new hold, or a new generation of the open one */
    }
    {   /* the pump caps the motor at the prescribed rate while the controller is silent */
        static float sent = -1.0f;
        static int sent_fd = -2;
        float o = g_sup->order_rate;
        if (g_pump_fd >= 0 && (o != sent || g_pump_fd != sent_fd) && devctl(g_pump_fd, LF_DCMD_ORDER, &o, sizeof(o), NULL) == EOK) { sent = o; sent_fd = g_pump_fd; }
    }
    if (g_state == 0 && lf_ctl_valid(&g_shm->ctl)) g_sup->run_good = g_shm->ctl.running ? 1u : 0u;   /* last known good intent */
    if (g_hold) g_latch_want = 1;                  /* a hold always means a shut valve, whatever released it before */
    int mismatch = st.latch != (uint8_t)g_latch_want;
    if (pump_latch(g_latch_want) == 0 && mismatch)
        logf_("latch re-applied (%d)", g_latch_want);

    lf_ledger_in_t in;
    memset(&in, 0, sizeof(in));
    in.now_us = now;
    in.delivered_ml = st.delivered_ml;
    in.reservoir_ml = st.reservoir_ml;
    in.latch = st.latch;
    in.running = g_shm->ctl.running;
    in.alarm = g_shm->ctl.alarm;
    in.bolus = g_shm->ctl.mode == LF_MODE_BOLUS;
    in.held = st.latch;                            /* held = valve confirmed latched by the pump */
    in.order = g_sup->order_rate;
    in.sup_mode = g_sup->sup_mode;
    in.drug = g_sup->drug;

    lf_result_t res;
    int f = lf_ledger_step(&g_lg, &g_sup->ledger, &in, &res, g_sup->boot_us);
    if (f & LF_LG_NOFLOW)
        lf_event(g_shm, LF_EV_NOFLOW, LF_P_SAFETY, (int32_t)g_lg.noflow_ms, g_sup->drug);
    if (f & LF_LG_OVERRATE) {
        /* the decision does not wait for the pump: if the latch cannot be confirmed now, tick re-applies it */
        int ok = pump_latch(1) == 0;
        __atomic_add_fetch(&g_sup->rate_fix_seq, 1, __ATOMIC_RELEASE);   /* controller reloads the order */
        lf_event(g_shm, LF_EV_OVERRATE, LF_P_SAFETY, (int32_t)(g_lg.rate_at_cap * 10), (int32_t)(in.order * 10));
        logf_("OVERRATE: %.1f mL/h against order %.1f, valve %s", g_lg.rate_at_cap, in.order, ok ? "closed" : "NOT CONFIRMED");
        lf_ledger_mark_trip(&g_lg, &g_sup->ledger, now, g_sup->drug, g_sup->sup_mode);
        /* a stopped pump that flows is a hardware fault: hold it for every drug */
        int repeat = g_last_cap_us && now - g_last_cap_us < 10000000u;
        g_last_cap_us = now;
        if (resume_allowed() && g_shm->ctl.running && !g_hold && !repeat) g_cap_release_at_us = now + 200000;
        else hold_start(LF_ALARM_OVERRATE);       /* a second cap trip within 10 s is not a one-off: the nurse decides */
    }
    if (f & LF_LG_EPEND) {
        publish_result(&res);
        if (g_storm_skip_ep) g_storm_skip_ep = 0;
        else if (g_sup->sup_mode != LF_SUP_NONE && lf_storm_episode(&g_storm, now, res.drug, res.gap_s, res.over_ml))
            storm_on("fault gap or over-delivery above 3 x the drug budget in 10 min");
    }

    if (g_cap_release_at_us && now >= g_cap_release_at_us && g_state == 0 && !g_hold) {
        if (!resume_allowed()) { hold_start(LF_ALARM_OVERRATE); }   /* drug or mode changed meanwhile */
        else if (pump_latch(0) == 0) {
            g_cap_release_at_us = 0;
            lf_event(g_shm, LF_EV_LATCH_RELEASE, LF_P_SAFETY, 1, 0);
        }
    }
    /* operator hold: open the valve only after an acknowledge that came after the hold started */
    if (lf_hold_may_release(g_hold, g_state != 0, g_ack_gen, g_hold_gen)) {
        g_hold = 0;                                  /* cleared before the valve opens: a restart in between keeps it shut */
        g_ack_gen = 0;
        __atomic_store_n(&g_sup->sup_hold, 0, __ATOMIC_RELEASE);
        if (g_storm.active) {                        /* the nurse has seen the pattern */
            lf_storm_clear(&g_storm); g_sup->storm = 0;
            g_storm_skip_ep = g_sup->ledger.ep_active;
        }
        if (pump_latch(0) == 0) {
            lf_event(g_shm, LF_EV_LATCH_RELEASE, LF_P_SAFETY, 2, 0);
            logf_("acknowledged: latch released");
        }
    }
}

static void scan_events(void)
{
    uint64_t h = __atomic_load_n(&g_shm->event_head, __ATOMIC_ACQUIRE);
    if (h - g_ev_seen > LF_EVRING) g_ev_seen = h - LF_EVRING;
    for (; g_ev_seen < h; g_ev_seen++) {
        const lf_event_t *e = &g_shm->events[g_ev_seen % LF_EVRING];
        if (__atomic_load_n(&e->seq, __ATOMIC_ACQUIRE) != (uint32_t)(g_ev_seen + 1)) {
            if (h - g_ev_seen <= 8) break;           /* writer still filling it: look again next tick */
            continue;                                /* writer was killed mid-event: skip the slot */
        }
        if (e->code == LF_EV_SCHED && e->src == LF_P_CTL) {      /* the controller announces its priority; only we write the table */
            g_sup->procs[LF_P_CTL].prio = (e->a == LF_SCHED_RT) ? LF_PRIO_CTL : LF_PRIO_FAIR;
            g_sup->procs[LF_P_CTL].policy = (e->a == LF_SCHED_RT) ? 0 : 1;
        }
    }
}

/* the valve must be closed first, everything else afterwards */
static void trip(const char *why, int ctl_dead)
{
    uint64_t t = lf_now_us();
    int latched = pump_latch(1) == 0;
    uint32_t to_safe = (uint32_t)(lf_now_us() - (g_last_hb_us ? g_last_hb_us : t));
    g_sup->trips++;
    g_sup->last_trip_us = to_safe;
    if (g_state == 0 || !g_trip_start_us) g_trip_start_us = g_last_hb_us ? g_last_hb_us : t;   /* the first trip of an outage keeps its start */
    g_state = 1;
    g_hb_clean = 0;
    g_cap_release_at_us = 0;                         /* a scheduled release belongs to the controller that just died */
    lf_event(g_shm, LF_EV_TRIP, LF_P_SAFETY, (int32_t)to_safe, ctl_dead);
    logf_("TRIP (%s): valve %s %u us after last good heartbeat", why, latched ? "closed" : "NOT CONFIRMED", to_safe);

    child_t *c = &g_children[1];
    lf_proc_t *p = &g_sup->procs[LF_P_CTL];
    pid_t old_pid = 0;
    if (!ctl_dead && p->pid > 0) {
        kill(p->pid, SIGKILL);
        old_pid = p->pid;                            /* the helper thread waits until it is gone, the loop does not */
    }
    p->alive = 0;
    if (lf_hold_new_gen(g_hold, resume_allowed())) {
        /* conventional pump, or a drug where stopping is the safe state, or a hold that is already open. The
         * controller block is not touched: its old instance may still be exiting, and the new one shows the
         * alarm itself from the hold flag and generation in the supervisor block. */
        hold_start(LF_ALARM_WATCHDOG);
    }
    (void)latched;                                  /* an unconfirmed latch is re-applied every tick */
    lf_ledger_mark_trip(&g_lg, &g_sup->ledger, t, g_sup->drug, g_sup->sup_mode);
    lf_ledger_note_wd(&g_lg);                       /* after the episode exists: opening one clears the flag */
    g_ready_seen = 0;
    start_child(c, old_pid);
}

static void child_died(int i, pid_t pid, int code)
{
    lf_proc_t *p = &g_sup->procs[g_children[i].idx];
    p->alive = 0;
    g_children[i].adopted = 0;
    lf_event(g_shm, LF_EV_PROC_DIED, g_children[i].idx, pid, code);
    logf_("%s (pid %d) died", g_children[i].bin, pid);
    if (g_children[i].idx == LF_P_CTL) {
        if (!lf_ctl_valid(&g_shm->ctl)) {
            /* the dead controller left a block that fails its CRC: the new one cold-starts from the order */
            g_sup->shm_bad++;
            lf_event(g_shm, LF_EV_SHM_BAD, LF_P_CTL, (int32_t)g_shm->ctl.seq, 0);
            logf_("controller state failed its CRC check: next controller cold-starts from the order");
        }
        if (g_sup->sup_mode == LF_SUP_NONE)
            start_child(&g_children[i], 0);       /* plain process restart, no valve action */
        else if (g_state == 0)
            trip("controller process died", 1);
        else {
            g_hb_clean = 0; g_ready_seen = 0;
            if (g_hold) hold_start(g_sup->sup_alarm ? g_sup->sup_alarm : LF_ALARM_WATCHDOG);   /* new generation */
            start_child(&g_children[i], 0);       /* died again while recovering: valve stays latched */
        }
    } else {
        g_children[i].restart_at_us = lf_now_us() + 400000;   /* visible UI outage of about half a second */
    }
}

static void reap(void)
{
    int st;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
        for (int i = 0; i < NCHILD; i++) {
            lf_proc_t *p = &g_sup->procs[g_children[i].idx];
            if (p->pid == pid && p->alive)
                child_died(i, pid, WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
        }
    }
    /* processes adopted from an earlier supervisor instance are not our children: poll them */
    for (int i = 0; i < NCHILD; i++) {
        lf_proc_t *p = &g_sup->procs[g_children[i].idx];
        if (g_children[i].adopted && p->alive && p->pid > 0 && kill(p->pid, 0) == -1 && errno == ESRCH)
            child_died(i, p->pid, -1);
    }
}

/* Restarted by slm after the supervisor died. The pump, controller, server and injector kept running and
 * the shared block holds the state; take them over instead of starting from scratch. */
static void adopt(void)
{
    uint64_t now = lf_now_us();
    lf_proc_t *me = &g_sup->procs[LF_P_SAFETY];
    uint32_t restarts = me->restarts + 1;
    lf_proc_register(g_sup, LF_P_SAFETY, "inf-safety", getpid(), LF_PRIO_SAFETY, 0);
    me->restarts = restarts;
    lf_event(g_shm, LF_EV_SUP_ADOPT, LF_P_SAFETY, getpid(), (int32_t)restarts);

    for (int i = 0; i < NCHILD; i++) {
        lf_proc_t *p = &g_sup->procs[g_children[i].idx];
        if (p->pid > 0 && kill(p->pid, 0) == 0) { g_children[i].adopted = 1; p->alive = 1; }
        else { p->alive = 0; g_children[i].restart_at_us = now; }
    }
    g_ctl_spawn_us = now;
    g_storm_skip_ep = 0;

    /* hold state carried over; an acknowledge must be sent again to this instance */
    g_hold = g_sup->sup_hold != 0;
    g_hold_gen = g_sup->sup_hold_gen;
    g_ack_gen = 0;
    if (g_hold) {                          /* a new instance is a new hold: an acknowledge shown earlier is void */
        g_hold_gen++;
        if (g_hold_gen == 0) g_hold_gen = 1;
        __atomic_store_n(&g_sup->sup_hold_gen, g_hold_gen, __ATOMIC_RELEASE);
    }

    lf_plant_state_t st;
    memset(&st, 0, sizeof(st));
    int pump_ok = 0;
    for (int i = 0; i < 40 && !(pump_ok = pump_read(&st) == 0); i++) usleep(5000);
    g_deadman_seen = st.deadman_count;
    g_suplost_seen = st.suplost_count;
    g_denied_seen = st.denied;
    if (g_sup->storm) g_storm.active = 1;
    g_storm_reset_seen = g_sup->storm_reset_seq;
    now = lf_now_us();
    /* the pump latched the valve the moment the previous instance died (hold-on-death): use that time */
    if (st.latch && st.suplost_us > st.deadman_us) {
        st.deadman_us = st.suplost_us;
        st.deadman_gap_us = 0;
        lf_event(g_shm, LF_EV_SUP_LOST, LF_P_PLANT, 0, (int32_t)st.suplost_count);
    }

    /* the outage is a fault episode: start it at the injected kill if there was one */
    lf_ledger_t *L = &g_sup->ledger;
    L->ep_active = 0;                  /* the previous instance's open episode cannot be finished */
    uint64_t h = __atomic_load_n(&g_shm->event_head, __ATOMIC_ACQUIRE);
    uint64_t start = 0;
    int fault = 0;
    {   /* the injector's last report lives in the supervisor block, which survives this restart */
        uint64_t t = g_sup->last_fault_us;
        if (g_sup->last_fault && now >= t && now - t < 3000000ull) { start = t; fault = (int)g_sup->last_fault; }
    }
    g_ev_seen = h;
    int closed = !pump_ok || st.latch;   /* valve shut (dead-man, or a trip of the dead instance) or unknown */
    /* A HOLD drug (or Stop mode, or the repeated-fault cap) never resumes unsupervised: even if the pump has
     * not processed the dead instance's connection close yet, this instance holds the valve itself. */
    if (g_sup->sup_mode != LF_SUP_NONE && (!resume_allowed() || g_hold)) closed = 1;
    if (fault || closed) {
        lf_ledger_ep_start(&g_lg, L, fault, start ? start : now, g_sup->drug, g_sup->sup_mode);
        if (st.deadman && st.latch) {
            lf_event(g_shm, LF_EV_DEADMAN, LF_P_PLANT, (int32_t)st.deadman_gap_us, (int32_t)st.deadman_count);
            lf_ledger_mark_trip(&g_lg, L, st.deadman_us > L->ep_start_us ? st.deadman_us : L->ep_start_us,
                                g_sup->drug, g_sup->sup_mode);
            double gap = now > st.deadman_us ? (now - st.deadman_us) / 1e6 : 0.0;
            if (g_shm->ctl.running) { L->gap_s += gap; L->ep_gap_s += (float)gap; }
        } else if (closed) {
            lf_ledger_mark_trip(&g_lg, L, now, g_sup->drug, g_sup->sup_mode);
        }
    }

    if (closed) {
        /* the valve stays shut until the controller proves itself again: READY and 5 clean heartbeats.
         * Then RESUME drugs reopen; HOLD drugs and STOP mode wait for a nurse. */
        g_latch_want = 1;
        g_state = 1;
        g_trip_start_us = now;
        g_hb_clean = 0;
        g_ready_seen = 0;
        if (!resume_allowed() && !g_hold) hold_start(LF_ALARM_WATCHDOG);
    } else {
        /* back before the dead-man fired: dosing never stopped. The 35 ms watchdog applies from now on;
         * the controller reconnects within one 10 ms cycle. */
        g_latch_want = g_hold ? 1 : 0;
        g_last_hb_us = now;
    }
    if (pump_latch(g_latch_want) != 0) logf_("adopt: latch not confirmed, re-applied every tick");
    logf_("restarted by slm: adopted running processes, valve %s, %s", closed ? "shut" : "open",
          g_latch_want ? "held until the controller is healthy" : "dosing continues");
}

/* ---- controller block integrity ------------------------------------------------------------------------
 * inf-ctl owns the block and could truncate it, unlink it or replace it. The supervisor reads it every tick:
 *  - a truncated file raises SIGBUS or SIGSEGV on the supervisor's own mapping. The handler maps zero pages over the block
 *    and flags it, the loop then rebuilds it. The instruction that faulted runs again on the zero page.
 *  - once every 100 ms the name is opened again and compared with the object the supervisor mapped (same inode,
 *    full size, still linked). A mismatch rebuilds the block as well. */
static volatile sig_atomic_t g_blk_fault;
static ino_t g_blk_ino;
static dev_t g_blk_dev;
static uint64_t g_blk_check_us;

static void sigbus_handler(int sig, siginfo_t *si, void *uc)
{
    (void)uc;
    int saved = errno;
    char *a = si ? (char *)si->si_addr : NULL;
    if (a && g_shm && a >= (char *)g_shm && a < (char *)g_shm + sizeof(lf_shm_t)) {
        if (mmap((void *)g_shm, sizeof(lf_shm_t), PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0) != MAP_FAILED) {
            g_blk_fault = 1;
            errno = saved;
            return;
        }
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void blk_remember(void)
{
    struct stat st;
    int fd = shm_open(LF_SHM_NAME, O_RDONLY, 0);
    if (fd < 0) return;
    if (fstat(fd, &st) == 0) { g_blk_ino = st.st_ino; g_blk_dev = st.st_dev; }
    close(fd);
}

static int blk_sound(void)
{
    struct stat st;
    int fd = shm_open(LF_SHM_NAME, O_RDONLY, 0);
    if (fd < 0) return 0;                                   /* unlinked */
    int ok = fstat(fd, &st) == 0 && st.st_nlink > 0 && st.st_size >= (off_t)sizeof(lf_shm_t) &&
             st.st_ino == g_blk_ino && st.st_dev == g_blk_dev;
    close(fd);
    return ok;
}

/* a fresh block: zeroed, so the next controller finds no valid state and starts idle with the alarm */
static void blk_rebuild(const char *why)
{
    (void)pump_latch(1);                                    /* the valve first, nothing waits before it */
    g_latch_want = 1;
    lf_proc_t *cpr = &g_sup->procs[LF_P_CTL];
    if (cpr->alive && cpr->pid > 0) kill(cpr->pid, SIGKILL);   /* trip() below makes the new controller wait for it */
    lf_shm_t *old = g_shm;
    shm_unlink(LF_SHM_NAME);
    lf_shm_t *n = lf_shm_open(1);
    if (!n) { g_blk_fault = 0; logf_("controller block rebuild failed (%s)", why); return; }
    n->boot_us = g_sup->boot_us;
    g_shm = n;
    g_ev_seen = 0;
    if (old) munmap(old, sizeof(*old));
    blk_remember();
    g_blk_fault = 0;
    g_sup->shm_bad++;
    lf_event(g_shm, LF_EV_SHM_BAD, LF_P_SAFETY, 0, 2);
    logf_("controller block damaged (%s): rebuilt, the next controller starts idle with the alarm", why);
    /* readers hold the old object: the server and the injector start again and map the new one */
    for (int k = 0; k < NCHILD; k++) {
        int idx = g_children[k].idx;
        lf_proc_t *rp_ = &g_sup->procs[idx];
        if ((idx == LF_P_GATEWAY || idx == LF_P_CHAOS) && rp_->alive && rp_->pid > 0) kill(rp_->pid, SIGKILL);
    }
    trip("controller block damaged", 0);
}

static void blk_watch(uint64_t now)
{
    if (!g_blk_fault && now - g_blk_check_us < 100000) return;
    g_blk_check_us = now;
    if (g_blk_fault) blk_rebuild("truncated, SIGBUS");
    else if (!blk_sound()) blk_rebuild("replaced, unlinked or shortened");
}

static void tick(void)
{
    uint64_t now = lf_now_us();
    /* the ledger and the watchdog count time between ticks: a tick that comes less than 3 ms after the last one
     * (a forged pulse, or a backlog after a stall) is not a new 5 ms step */
    static uint64_t last_run;
    if (last_run && now - last_run < 3000) return;
    last_run = now;
    /* Same rule as the pump's dead-man: the watchdog counts controller silence only while the supervisor
     * itself was running. A 5 ms tick that arrives more than 10 ms late means the whole machine stalled
     * (QEMU emulation pauses the guest), so that time does not count against the controller. */
    static uint64_t last_tick;
    if (last_tick && g_last_hb_us && now - last_tick > 5000 + LF_STALL_US) {
        uint64_t moved = g_last_hb_us + (now - last_tick - 5000);
        g_last_hb_us = moved < now ? moved : now;
        g_sup->stalls++;
    }
    last_tick = now;
    if (g_sup->storm_reset_seq != g_storm_reset_seen) {
        /* test harness: each suite run is an independent fault, so restart and episode counts start over */
        g_storm_reset_seen = g_sup->storm_reset_seq;
        g_last_cap_us = 0;               /* a new independent run */
        g_storm_skip_ep = 0;
        int was = g_storm.active;
        lf_storm_clear(&g_storm);
        g_storm.active = was && g_hold;          /* an open repeated-fault hold still needs its acknowledge */
        if (!g_storm.active) g_sup->storm = 0;
    }
    collect_spawns();
    blk_watch(now);                 /* before anything reads the block or restarts a child */
    scan_events();                  /* open the fault episode before a trip can open an anonymous one */
    reap();

    for (int i = 0; i < NCHILD; i++)
        if (g_children[i].restart_at_us && now >= g_children[i].restart_at_us)
            start_child(&g_children[i], 0);

    /* a restarted controller that never becomes healthy is killed and started again, valve still latched */
    lf_proc_t *cp = &g_sup->procs[LF_P_CTL];
    now = lf_now_us();                 /* reap() may have just started the controller: never compare backwards */
    uint64_t ctl_age = now > g_ctl_spawn_us ? now - g_ctl_spawn_us : 0;
    if (g_state == 1 && g_hb_clean < 5 && cp->alive && cp->pid > 0 && ctl_age > 2000000) {
        logf_("restarted controller not healthy after 2 s: restarting it again");
        kill(cp->pid, SIGKILL);
        g_ctl_spawn_us = now;
    }
    /* a controller that never sends its first heartbeat at all */
    if (g_sup->sup_mode != LF_SUP_NONE && g_state == 0 && !g_last_hb_us && cp->alive && g_ctl_spawn_us &&
        ctl_age > 8000000)
        trip("no first heartbeat", 0);

    /* the controller has been gone too long: every drug stops, pressors included, and the alarm shows */
    now = lf_now_us();
    if (g_sup->sup_mode != LF_SUP_NONE && g_state == 1 && !g_hold && g_trip_start_us && now > g_trip_start_us &&
        now - g_trip_start_us > LF_CTL_GAP_MAX_US) {
        lf_event(g_shm, LF_EV_CTL_GAP, LF_P_SAFETY, (int32_t)((now - g_trip_start_us) / 1000), g_sup->drug);
        logf_("no healthy controller %u ms after the trip: valve latched until acknowledged", (unsigned)((now - g_trip_start_us) / 1000));
        g_latch_want = 1;
        pump_latch(1);
        hold_start(LF_ALARM_WATCHDOG);
    }

    ledger_tick(lf_now_us());

    if (g_sup->sup_mode != LF_SUP_NONE && g_state == 0 && g_sup->procs[LF_P_CTL].alive && g_last_hb_us &&
        now - g_last_hb_us > LF_HB_TIMEOUT_US) {
        lf_event(g_shm, LF_EV_HB_LOST, LF_P_CTL, (int32_t)(now - g_last_hb_us), 0);
        trip("heartbeat lost", 0);
    }
}

int main(int argc, char **argv)
{
    if (argc > 1) g_bindir = argv[1];
    if (argc > 2) g_uidir = argv[2];
    signal(SIGPIPE, SIG_IGN);
    lf_set_sched(LF_PRIO_SAFETY, SCHED_FIFO);
    slog_init();
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = sigbus_handler;
        sa.sa_flags = SA_SIGINFO;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGSEGV, &sa, NULL);               /* QNX reports a page beyond a shortened file as SIGSEGV */
    }

    /* a telemetry block with a dead supervisor in it means slm restarted us: adopt instead of rebooting */
    int adopting = 0;
    lf_sup_t *old = lf_sup_open(0);
    if (old && old->magic == LF_MAGIC && old->procs[LF_P_SAFETY].pid > 0 && old->procs[LF_P_SAFETY].pid != getpid()) {
        if (kill(old->procs[LF_P_SAFETY].pid, 0) == 0) { fprintf(stderr, "inf-safety: already running\n"); return 1; }
        /* the supervisor block says a supervisor lived and died: adopt. Whether the controller's block is still
         * sound is a separate question that must not depend on a block the controller can write. */
        g_sup = old;
        adopting = 1;
        g_shm = lf_shm_open(0);
        int rebuilt = 0;
        if (!g_shm) { g_shm = lf_shm_open(1); rebuilt = 1; }      /* file gone or short: lf_shm_open(1) stamps the magic itself */
        if (g_shm && (rebuilt || g_shm->magic != LF_MAGIC)) {      /* damaged controller block: start a fresh one, keep the supervisor state */
            /* the running controller and the readers still map the old object: stop them all, they restart on the new one */
            pid_t cp = g_sup->procs[LF_P_CTL].pid;
            if (cp > 0 && kill(cp, SIGKILL) == 0)
                for (int i = 0; i < 200 && kill(cp, 0) == 0; i++) usleep(1000);
            for (int idx = 0; idx < LF_MAX_PROCS; idx++)
                if ((idx == LF_P_GATEWAY || idx == LF_P_CHAOS) && g_sup->procs[idx].pid > 0) kill(g_sup->procs[idx].pid, SIGKILL);
            g_sup->procs[LF_P_CTL].alive = 0;
            g_latch_want = 1;                          /* the valve stays shut until a healthy controller is back */
            memset(g_shm, 0, sizeof(*g_shm));
            g_shm->version = 2;
            g_shm->boot_us = g_sup->boot_us;
            g_shm->magic = LF_MAGIC;
            g_shm->ctl.boots = 1;                      /* with a bad CRC: the next controller starts idle with the alarm, not silently stopped */
            g_sup->shm_bad++;
        }
    }
    if (!adopting) {
        shm_unlink(LF_SUP_NAME);              /* fresh blocks on every boot */
        shm_unlink(LF_SHM_NAME);
        g_shm = lf_shm_open(1);
        g_sup = lf_sup_open(1);
        if (g_shm && g_sup) g_sup->boot_us = g_shm->boot_us;
    }
    if (!g_shm || !g_sup) { perror("inf-safety: shared memory"); return 1; }
    lf_ledger_init(&g_lg);
    blk_remember();
    if (!adopting) {
        lf_proc_register(g_sup, LF_P_SAFETY, "inf-safety", getpid(), LF_PRIO_SAFETY, 0);
        lf_event(g_shm, LF_EV_BOOT, LF_P_SAFETY, 0, 0);
        g_sup->sup_mode = LF_SUP_DRUG;
        g_sup->drug = 0;
        g_sup->order_rate = lf_drugs[0].rate_ml_h;
    }
    mkdir("/data/infusion/var", 0755);

    /* Fixed-priority channel: whoever sends a message or pulse, the supervisor's thread keeps running at
     * its own priority. Without this a heartbeat from a demoted controller would drag the watchdog down. */
    int safety_chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT | _NTO_CHF_UNBLOCK | _NTO_CHF_FIXED_PRIORITY);
    if (safety_chid < 0) { perror("inf-safety: ChannelCreate"); return 1; }
    dispatch_t *safety_dpp = dispatch_create_channel(safety_chid, DISPATCH_FLAG_NOLOCK);
    if (!safety_dpp) { perror("inf-safety: dispatch_create_channel"); return 1; }
    name_attach_t *att = name_attach(safety_dpp, LF_NAME_SAFETY, 0);
    if (!att) { perror("inf-safety: name_attach"); return 1; }

    if (adopting) {
        adopt();
    } else {
        start_child_sync(&g_children[0]);     /* plant first, so the device exists */
        for (int i = 0; i < 100 && g_pump_fd < 0; i++) {
            g_pump_fd = open(LF_PUMP_PATH, O_RDWR | O_CLOEXEC);
            if (g_pump_fd < 0) usleep(50000);
        }
        start_child_sync(&g_children[1]);
        start_child_sync(&g_children[2]);
        start_child_sync(&g_children[3]);
        /* first latch command arms the pump's dead-man timer: from now on the supervisor refreshes it every 5 ms */
        if (pump_latch(0) != 0) logf_("pump not reachable at boot; the latch is re-applied once it appears");
    }

    int coid = ConnectAttach(0, 0, att->chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) { perror("inf-safety: ConnectAttach"); return 1; }
    g_self_coid = coid;
    sem_init(&g_spawn_sem, 0, 0);
    {
        pthread_attr_t ha;
        pthread_attr_init(&ha);
        pthread_attr_setdetachstate(&ha, PTHREAD_CREATE_DETACHED);
        pthread_t ht;
        if (pthread_create(&ht, &ha, spawn_helper, NULL) != 0) { perror("inf-safety: spawn helper"); return 1; }
    }
    g_loop_running = 1;
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, LF_PRIO_SAFETY, LF_PULSE_TICK, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) != 0) { perror("inf-safety: timer_create"); return 1; }
    struct itimerspec it;
    it.it_value.tv_sec = 0;
    it.it_value.tv_nsec = 5000000L;
    it.it_interval = it.it_value;
    if (timer_settime(tid, 0, &it, NULL) != 0) { perror("inf-safety: timer_settime"); return 1; }

    for (;;) {
        union { uint16_t type; struct _pulse p; uint8_t raw[256]; } rx;
        struct _msg_info info;
        int rcvid = MsgReceive(att->chid, &rx, sizeof(rx), &info);
        if (rcvid < 0) { if (errno == EINTR) continue; break; }
        if (rcvid == 0) {
            /* a pulse carries the sender's connection: only the controller may send its heartbeat and READY,
             * only this process (the spawn helper) may announce a started child */
            if (rx.p.code == LF_PULSE_HEARTBEAT || rx.p.code == LF_PULSE_READY || rx.p.code == LF_PULSE_SPAWNED ||
                rx.p.code == LF_PULSE_TICK) {
                struct _client_info pci;
                memset(&pci, 0, sizeof(pci));
                pci.cred.euid = 0xffff;
                int crc = ConnectClientInfo(rx.p.scoid, &pci, 0);
                int bad;
                if (rx.p.code == LF_PULSE_TICK)          /* the timer is ours: a tick from another process is a forgery */
                    bad = crc == 0 && pci.pid != getpid();
                else if (rx.p.code == LF_PULSE_SPAWNED)  /* only the helper thread of this process */
                    bad = crc != 0 || pci.pid != getpid();
                else                                     /* heartbeat and READY: only the controller's user id */
                    bad = crc != 0 || pci.cred.euid != LF_UID_CTL || (g_sup->procs[LF_P_CTL].pid > 0 && pci.pid != g_sup->procs[LF_P_CTL].pid && __atomic_load_n(&g_children[1].state, __ATOMIC_ACQUIRE) == 0);   /* only the current controller instance (a spawn in flight is picked up first) */
                if (bad) {
                    /* a pulse whose sender cannot be looked up is stale (it was queued while this process was
                     * stopped and its connection is gone): dropped without a log entry. A sender that can be
                     * looked up and is not allowed is logged: b = pulse code and the sender's user id. */
                    if (crc == 0)
                        lf_event(g_shm, LF_EV_POLICY_BLOCK, LF_P_SAFETY, EPERM, (rx.p.code << 16) | (int)(pci.cred.euid & 0xffff));
                    continue;
                }
            }
            switch (rx.p.code) {
            case LF_PULSE_TICK:
                tick();
                break;
            case LF_PULSE_HEARTBEAT: {
                uint64_t now = lf_now_us();
                if (g_last_hb_us)
                    g_sup->hb_last_gap_us = (uint32_t)(now - g_last_hb_us);
                g_last_hb_us = now;
                if (g_state == 1 && g_ready_seen && g_sup->procs[LF_P_CTL].alive && ++g_hb_clean >= 5) {
                    g_state = 0;
                    g_sup->last_recover_ms = (uint32_t)((now - g_trip_start_us) / 1000);
                    lf_event(g_shm, LF_EV_RECOVERED, LF_P_SAFETY, (int32_t)g_sup->last_recover_ms, 0);
                    if (!g_hold && !resume_allowed()) {
                        hold_start(LF_ALARM_WATCHDOG);    /* drug or mode changed to HOLD while recovering */
                        logf_("controller recovered in %u ms, drug now holds: valve stays latched", g_sup->last_recover_ms);
                    } else if (!g_hold) {
                        /* RESUME drug: the controller kept its state and dosing goes on */
                        if (pump_latch(0) == 0)
                            lf_event(g_shm, LF_EV_LATCH_RELEASE, LF_P_SAFETY, 0, 0);
                        logf_("controller recovered in %u ms, latch released, infusion resumed", g_sup->last_recover_ms);
                    } else {
                        logf_("controller recovered in %u ms, valve stays latched until acknowledged", g_sup->last_recover_ms);
                    }
                }
                break;
            }
            case LF_PULSE_SPAWNED:
                collect_spawns();
                break;
            case LF_PULSE_READY:
                g_sup->ctl_started = 1;
                g_last_hb_us = lf_now_us();
                g_hb_clean = 0;
                g_ready_seen = 1;
                break;
            case _PULSE_CODE_DISCONNECT:
                ConnectDetach(rx.p.scoid);
                break;
            }
            continue;
        }
        if (rx.type == _IO_CONNECT) { MsgReply(rcvid, EOK, NULL, 0); continue; }
        if (rx.type >= LF_GW_SET_DRUG && rx.type <= LF_CH_SUITE) {
            /* the dashboard server maps the block read only: it asks, the supervisor checks the sender and the
             * drug library, then writes */
            struct _client_info ci;
            int from_chaos = rx.type >= LF_CH_EVENT;       /* these three come from the fault injector only */
            int ok = info.msglen >= (int)sizeof(lf_gw_msg_t) && ConnectClientInfo(info.scoid, &ci, 0) == 0 &&
                     ci.cred.euid == (from_chaos ? LF_UID_CHAOS : LF_UID_GATEWAY);
            if (!ok) {
                lf_event(g_shm, LF_EV_POLICY_BLOCK, LF_P_SAFETY, EPERM, 3);
                MsgError(rcvid, EPERM);
                continue;
            }
            const lf_gw_msg_t *m = (const lf_gw_msg_t *)rx.raw;
            int err = 0;
            switch (m->type) {
            case LF_GW_SET_DRUG:
                if (m->u >= (uint32_t)LF_NDRUGS) { err = EINVAL; break; }
                g_sup->drug = (uint8_t)m->u;
                g_sup->order_rate = lf_drugs[m->u].rate_ml_h;
                lf_event(g_shm, LF_EV_DRUG, LF_P_GATEWAY, (int32_t)m->u, (int32_t)(lf_drugs[m->u].rate_ml_h * 10));
                break;
            case LF_GW_SET_MODE:
                if (m->u > LF_SUP_DRUG) { err = EINVAL; break; }
                g_sup->sup_mode = (uint8_t)m->u;
                lf_event(g_shm, LF_EV_SUPMODE, LF_P_GATEWAY, (int32_t)m->u, 0);
                break;
            case LF_GW_SET_RATE:
                if (!(m->f == m->f)) { err = EINVAL; break; }
                g_sup->order_rate = lf_clampf(m->f, 0.0f, lf_drugs[g_sup->drug < LF_NDRUGS ? g_sup->drug : 0].max_rate_ml_h);
                break;
            case LF_GW_JOURNAL:
                if (m->h <= g_sup->result_head) g_sup->journal_head = m->h;
                break;
            case LF_GW_RESET:
                g_shm->deadline_misses = 0;
                g_shm->jitter_misses = 0;
                break;
            case LF_CH_EVENT: {
                /* the injector reports what it did; the supervisor writes the entry, so the log has one writer
                 * per source and the injector needs no write access to any block */
                uint16_t code = (uint16_t)m->u;
                if (code != LF_EV_FAULT && code != LF_EV_HOG_START && code != LF_EV_HOG_STOP &&
                    code != LF_EV_POLICY_BLOCK && code != LF_EV_POLICY_HOLE) { err = EINVAL; break; }
                int32_t ea = (int32_t)(uint32_t)m->h;
                lf_event(g_shm, code, LF_P_CHAOS, ea, (int32_t)(uint32_t)(m->h >> 32));
                if (code == LF_EV_FAULT && ea != LF_FAULT_CLEAR && ea != LF_FAULT_SUITE) {
                    /* a fault episode opens from the injector's message, not from a ring the controller can write */
                    uint64_t tnow = lf_now_us();
                    g_sup->last_fault = (uint32_t)ea;
                    g_sup->last_fault_us = tnow;
                    lf_ledger_ep_start(&g_lg, &g_sup->ledger, ea, tnow, g_sup->drug, g_sup->sup_mode);
                }
                break;
            }
            case LF_CH_STORM_RESET:
                g_sup->storm_reset_seq++;
                break;
            case LF_CH_SUITE:
                g_sup->suite_total = (uint32_t)(m->h >> 32);
                g_sup->suite_done = (uint32_t)m->h;
                g_sup->suite_running = m->u ? 1u : 0u;
                break;
            }
            if (err) MsgError(rcvid, err); else MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        if (rx.type == LF_CMD_ACK_ALARM && info.msglen >= (int)sizeof(lf_ack_t)) {
            /* only the dashboard server may acknowledge, with the generation the nurse saw; the kernel tells us who sent the message */
            struct _client_info ci;
            int ok = ConnectClientInfo(info.scoid, &ci, 0) == 0 && (ci.cred.euid == LF_UID_GATEWAY || ci.cred.euid == LF_UID_CHAOS);   /* the operator path (the experiment's scripted nurse too), never the controller */
            if (!ok) {
                lf_event(g_shm, LF_EV_POLICY_BLOCK, LF_P_SAFETY, EPERM, 2);
                MsgError(rcvid, EPERM);
                continue;
            }
            const lf_ack_t *a = (const lf_ack_t *)rx.raw;
            /* only the acknowledge of the hold that is open now, and only while the controller is healthy */
            if (!lf_ack_accept(g_hold, g_state, a->gen, g_hold_gen)) {
                lf_event(g_shm, LF_EV_POLICY_BLOCK, LF_P_SAFETY, EBUSY, 2);
                MsgError(rcvid, EBUSY);
                continue;
            }
            g_ack_gen = a->gen;
            __atomic_store_n(&g_sup->sup_ack_gen, a->gen, __ATOMIC_RELEASE);
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        MsgError(rcvid, ENOSYS);
    }
    return 1;
}
