/*
 * inf-ctl: the dose controller.
 *
 * Hard real time loop: every 10 ms a timer pulse wakes it, it reads the pump
 * sensors through devctl(), runs a PID on flow rate, writes the motor, sends
 * a heartbeat pulse to the supervisor and appends one sample to the shared
 * telemetry ring. The control step must finish within 2 ms.
 *
 * Commands from the dashboard arrive as QNX messages on the name
 * "infusion/ctl", so rate changes and boluses are synchronous message passing
 * with a reply, never a shared variable.
 *
 * If the controller is killed and restarted by the supervisor it reloads its
 * state (integrator, rate, remaining bolus) from shared memory, so the
 * restart is bumpless.
 */
#include <devctl.h>
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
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
#include "pid.h"
#include "../common/lf_ledger.h"

#define LF_DCMD_READ   __DIOF(_DCMD_MISC, LF_DCMD_READ_NR, lf_plant_state_t)
#define LF_DCMD_MOTOR  __DIOT(_DCMD_MISC, LF_DCMD_MOTOR_NR, float)

#define FLOW_MAX_ML_H     600.0f
#define PRESSURE_ALARM    110.0f   /* kPa                                    */
#define OCCL_CONFIRM_N    6        /* consecutive cycles above the limit      */

static lf_shm_t *g_shm;            /* the controller's own block: this process writes it */
static const lf_sup_t *g_sup;      /* the supervisor's block, read only: drug, order, hold */
static int g_pump_fd = -1;
static lf_pid_t g_pid;
static lf_ctl_state_t *g_st;        /* lives in shared memory                  */
static uint64_t g_cps;              /* ClockCycles per second                  */
static int g_safety_coid = -1;
static uint32_t g_hb_seq;

static uint64_t cycles_to_us(uint64_t c) { return c * 1000000ull / g_cps; }

/* The tick pulse carries an explicit priority equal to the controller's own. A pulse that inherited the
 * creator's priority would keep waking the controller at 50 even after it was demoted to 9. */
static int g_tick_coid = -1;
static timer_t g_tick_timer;
static int g_tick_armed;
static uint64_t g_t_zero_us;

static int tick_start(int prio)
{
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, g_tick_coid, prio, LF_PULSE_TICK, 0);
    if (g_tick_armed) timer_delete(g_tick_timer);
    if (timer_create(CLOCK_MONOTONIC, &ev, &g_tick_timer) != 0) { perror("inf-ctl: timer_create"); return -1; }
    struct itimerspec it;
    it.it_value.tv_sec = 0;
    it.it_value.tv_nsec = LF_CTL_PERIOD_US * 1000L;
    it.it_interval = it.it_value;
    g_t_zero_us = lf_now_us();
    g_tick_armed = 1;
    if (timer_settime(g_tick_timer, 0, &it, NULL) != 0) { perror("inf-ctl: timer_settime"); return -1; }
    return 0;
}

static void apply_sched(int mode)
{
    if (mode == LF_SCHED_RT)
        lf_set_sched(LF_PRIO_CTL, SCHED_FIFO);
    else
        lf_set_sched(LF_PRIO_FAIR, SCHED_RR);
    g_st->sched = (uint8_t)mode;
    if (g_tick_coid >= 0 && tick_start(mode == LF_SCHED_RT ? LF_PRIO_CTL : LF_PRIO_FAIR) != 0)
        exit(1);                                      /* no timer, no control loop: let the supervisor restart us */
    lf_event(g_shm, LF_EV_SCHED, LF_P_CTL, mode, 0);
}

static void set_motor(float m)
{
    devctl(g_pump_fd, LF_DCMD_MOTOR, &m, sizeof(m), NULL);
}

/* held by the supervisor and nobody has acknowledged since */

static int held_unacked(void)
{
    return __atomic_load_n(&g_sup->sup_hold, __ATOMIC_ACQUIRE) != 0;   /* until the supervisor has opened the valve */
}

static int blocked(void)
{
    return g_st->alarm != LF_ALARM_NONE || g_st->mode == LF_MODE_ALARM || g_st->mode == LF_MODE_SAFE || held_unacked();
}

static float drug_max_rate(void)
{
    int d = g_sup->drug < LF_NDRUGS ? g_sup->drug : 0;
    return lf_drugs[d].max_rate_ml_h;
}

static float drug_bolus_rate(void)
{
    return lf_bolus_rate(g_sup->drug);
}

static int handle_cmd(const lf_cmd_t *c, lf_reply_t *r)
{
    memset(r, 0, sizeof(*r));
    switch (c->type) {
    case LF_CMD_SET_RATE:
        g_st->rate_set = lf_clampf(c->value, 0.0f, drug_max_rate());
        lf_event(g_shm, LF_EV_RATE, LF_P_CTL, (int32_t)(g_st->rate_set * 10), 0);
        break;
    case LF_CMD_BOLUS:
        if (blocked()) { r->status = -EBUSY; break; }
        if (drug_bolus_rate() <= 0.0f) { r->status = -ENOTSUP; break; }     /* this drug has no bolus in the library */
        g_st->bolus_left_ml = lf_clampf(c->value, 0.0f, 5.0f);
        g_st->mode = LF_MODE_BOLUS;
        break;
    case LF_CMD_START:
        if (blocked()) { r->status = -EBUSY; break; }
        g_st->running = 1;
        g_st->mode = LF_MODE_RUN;
        break;
    case LF_CMD_STOP:
        g_st->running = 0;
        g_st->mode = g_st->alarm != LF_ALARM_NONE ? LF_MODE_ALARM : LF_MODE_IDLE;   /* stop never hides an alarm */
        break;
    case LF_CMD_ACK_ALARM:
        /* acknowledges only the hold this controller already showed; a hold that starts after this point
         * has a new generation and needs its own acknowledge */
        if (held_unacked()) {
            /* the nurse's acknowledge goes from the dashboard server to the supervisor, with the generation the
             * nurse saw. This controller cannot acknowledge its own hold. */
            r->status = -EBUSY;
            break;
        }
        if (g_st->alarm != LF_ALARM_NONE) {
            g_st->alarm = LF_ALARM_NONE;
            g_st->mode = g_st->running ? LF_MODE_RUN : LF_MODE_IDLE;
            g_pid.integ = 0.0f;
            lf_event(g_shm, LF_EV_ALARM_CLEAR, LF_P_CTL, 0, 0);
        }
        break;
    case LF_CMD_CORRUPT:
        /* fault injection only: the command register takes a wrong value (key bounce, 10 -> 100 mL/h) */
        g_st->rate_set = lf_clampf(c->value, 0.0f, drug_max_rate());
        break;
    case LF_CMD_SCRIBBLE:
        /* fault injection only: a controller bug writes garbage over its own state and dies of it */
        g_st->integ = 512.0f;
        g_st->rate_set = g_sup->order_rate * 37.0f;
        kill(getpid(), SIGKILL);
        break;
    case LF_CMD_SET_SCHED:
        apply_sched(c->value > 0.5f ? LF_SCHED_FAIR : LF_SCHED_RT);
        break;
    case LF_CMD_REFILL: {
        /* operator refilled the reservoir; handled by the supervisor's latch call in the gateway */
        break;
    }
    default:
        r->status = -ENOSYS;
        break;
    }
    r->mode = g_st->mode;
    r->alarm = g_st->alarm;
    r->sched = g_st->sched;
    r->rate_set = g_st->rate_set;
    lf_ctl_seal(g_st);
    return r->status;
}

static void control_step(uint64_t t_start_cycles, int64_t jitter_us)
{
    lf_plant_state_t ps;
    if (devctl(g_pump_fd, LF_DCMD_READ, &ps, sizeof(ps), NULL) != EOK)
        return;

    const float dt = LF_CTL_PERIOD_US / 1e6f;
    float target = 0.0f;
    float motor = 0.0f;

    /* supervisor requests, read only: a hold shows as an alarm here, a rate fix reloads the order */
    if (held_unacked()) {
        if (g_st->alarm == LF_ALARM_NONE) {
            g_st->alarm = g_sup->sup_alarm ? g_sup->sup_alarm : LF_ALARM_WATCHDOG;
            g_st->mode = LF_MODE_ALARM;
        }
    }
    uint32_t fix = __atomic_load_n(&g_sup->rate_fix_seq, __ATOMIC_ACQUIRE);
    if (fix != g_st->rate_fix_seen) {
        g_st->rate_fix_seen = fix;
        g_st->rate_set = lf_clampf(g_sup->order_rate, 0.0f, drug_max_rate());
        lf_event(g_shm, LF_EV_RATE, LF_P_CTL, (int32_t)(g_st->rate_set * 10), 1);
    }

    if (g_st->mode == LF_MODE_RUN || g_st->mode == LF_MODE_BOLUS) {
        target = lf_clampf(g_st->rate_set, 0.0f, drug_max_rate());
        if (g_st->mode == LF_MODE_BOLUS) {
            float br = drug_bolus_rate();
            if (br <= 0.0f) {                    /* the drug changed to one without a bolus: end it, never hold 0 mL/h */
                g_st->bolus_left_ml = 0.0f;
                if (!g_st->running) target = 0.0f;
                g_st->mode = g_st->running ? LF_MODE_RUN : LF_MODE_IDLE;
            } else {
                target = br;                     /* the library's bolus rate is its own limit */
                g_st->bolus_left_ml -= target * dt / 3600.0f;
                if (g_st->bolus_left_ml <= 0.0f) {
                    g_st->bolus_left_ml = 0.0f;
                    g_st->mode = g_st->running ? LF_MODE_RUN : LF_MODE_IDLE;
                }
            }
        }
        /* feed forward plus PID on the measured flow */
        float ff = target / FLOW_MAX_ML_H;
        if (ps.latch || held_unacked()) {
            /* the supervisor has the valve shut: no flow can follow the command, so the integrator must not
             * wind up (it would open the valve at full speed the moment it is released) */
            g_pid.integ = 0.0f;
            g_pid.prev_err = 0.0f;
            motor = 0.0f;                        /* the valve is shut: the sample and the occlusion check see a stopped motor */
        } else {
            motor = lf_clampf(ff + lf_pid_step(&g_pid, target, ps.flow_ml_h, dt) / FLOW_MAX_ML_H, 0.0f, 1.0f);
        }
    } else {
        g_pid.integ = 0.0f;
    }

    /* occlusion: pressure stays high for N consecutive cycles */
    static int hi_count;
    if (ps.pressure_kpa > PRESSURE_ALARM && motor > 0.0005f) hi_count++; else hi_count = 0;
    if (hi_count >= OCCL_CONFIRM_N && g_st->alarm == LF_ALARM_NONE) {
        g_st->alarm = LF_ALARM_OCCLUSION;
        g_st->mode = LF_MODE_ALARM;
        lf_event(g_shm, LF_EV_OCCLUSION, LF_P_CTL, (int32_t)ps.pressure_kpa, 0);
        motor = 0.0f;
    }
    if (ps.reservoir_ml <= 0.0f && g_st->alarm == LF_ALARM_NONE) {
        g_st->alarm = LF_ALARM_EMPTY;
        g_st->mode = LF_MODE_ALARM;
        motor = 0.0f;
    }
    if (g_st->mode == LF_MODE_ALARM)
        motor = 0.0f;

    set_motor(motor);
    g_st->integ = g_pid.integ;
    lf_ctl_seal(g_st);                 /* a restarted controller trusts this block only if the CRC matches */

    /* telemetry sample */
    uint32_t cycle_us = (uint32_t)cycles_to_us(ClockCycles() - t_start_cycles);
    uint64_t i = g_shm->sample_head;
    lf_sample_t *s = &g_shm->samples[i % LF_RING];
    s->t_us = lf_now_us() - g_shm->boot_us;
    s->flow_set = target;
    s->flow_meas = ps.flow_ml_h;
    s->pressure = ps.pressure_kpa;
    s->motor = motor;
    s->cycle_us = cycle_us;
    s->jitter_us = (int32_t)jitter_us;
    s->mode = g_st->mode;
    s->alarm = g_st->alarm;
    s->latch = ps.latch;
    s->sched = g_st->sched;
    __atomic_store_n(&g_shm->sample_head, i + 1, __ATOMIC_RELEASE);   /* slot complete before the head moves */
    g_shm->cycles_total++;
    /* the image is still starting services for the first 30 s: count misses from there on */
    if (g_shm->cycles_total == 3000 && g_sup->trips == 0) { g_shm->deadline_misses = 0; g_shm->jitter_misses = 0; }
    if (cycle_us > LF_DEADLINE_US) { g_shm->deadline_misses++; lf_event(g_shm, LF_EV_DEADLINE, LF_P_CTL, (int32_t)cycle_us, 0); }
    if (llabs(jitter_us) > LF_JITTER_LIMIT_US) g_shm->jitter_misses++;

    /* heartbeat to the supervisor, carrying a sequence number */
    /* priority -1: the pulse carries the controller's own priority. A non-root process may not raise a pulse
     * above itself, and it does not need to: the supervisor's channel is _NTO_CHF_FIXED_PRIORITY, so the
     * watchdog thread runs at 58 whoever sends. */
    if (g_safety_coid >= 0 &&
        MsgSendPulse(g_safety_coid, -1, LF_PULSE_HEARTBEAT, ++g_hb_seq) == -1) {
        static int told;
        if (!told++) fprintf(stderr, "inf-ctl: heartbeat: %s\n", strerror(errno));
        name_close(g_safety_coid);                 /* the supervisor died: its restarted instance gets a new channel */
        g_safety_coid = -1;
    }
    if (g_safety_coid < 0) {                      /* try every cycle: the new supervisor's watchdog is waiting */
        g_safety_coid = name_open(LF_NAME_SAFETY, 0);
        if (g_safety_coid >= 0)
            MsgSendPulse(g_safety_coid, -1, LF_PULSE_READY, 1);
    }
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    g_cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;

    g_shm = lf_shm_open(0);
    if (!g_shm) { fprintf(stderr, "inf-ctl: telemetry block missing (is inf-safety running?)\n"); return 1; }
    g_st = &g_shm->ctl;
    for (int i = 0; i < 100 && !g_sup; i++) { g_sup = lf_sup_open_ro(); if (!g_sup) usleep(50000); }
    if (!g_sup) { fprintf(stderr, "inf-ctl: supervisor block missing\n"); return 1; }

    /* the pump may not exist yet right after boot; wait for it */
    for (int tries = 0; tries < 100 && g_pump_fd < 0; tries++) {
        g_pump_fd = open(LF_PUMP_PATH, O_RDWR);
        if (g_pump_fd < 0) usleep(50000);
    }
    if (g_pump_fd < 0) { perror("inf-ctl: open " LF_PUMP_PATH); return 1; }

    lf_pid_init(&g_pid, 1.0f, 8.0f, 0.0f, -FLOW_MAX_ML_H, FLOW_MAX_ML_H);
    /* whether an earlier controller ran is the supervisor's record, not a counter in a block this process can write */
    int warm = g_sup->ctl_started != 0;
    if (warm && (g_st->boots == 0 || !lf_ctl_valid(g_st))) {
        /* the dead instance left a corrupted block: nothing in it is trusted, not even the running flag. Start
         * cold from the prescribed order, idle, with an alarm: a nurse looks at the pump and starts it again. */
        lf_event(g_shm, LF_EV_SHM_BAD, LF_P_CTL, (int32_t)g_st->seq, 1);
        g_st->integ = 0.0f;
        g_st->rate_set = g_sup->order_rate > 0.0f ? lf_clampf(g_sup->order_rate, 0.0f, drug_max_rate()) : 0.0f;
        g_st->bolus_left_ml = 0.0f;
        /* a pressor goes on at the prescribed rate with the alarm showing; a drug that holds waits for a nurse */
        int keep_going = lf_drugs[g_sup->drug < LF_NDRUGS ? g_sup->drug : 0].policy == LF_POL_RESUME && g_st->rate_set > 0.0f &&
                         g_sup->sup_mode == LF_SUP_DRUG && g_sup->run_good && !g_sup->sup_hold && !g_sup->storm;   /* the supervisor's own record: it was running */
        g_st->running = keep_going ? 1 : 0;
        g_st->mode = keep_going ? LF_MODE_RUN : LF_MODE_ALARM;
        g_st->alarm = LF_ALARM_WATCHDOG;
        g_st->sched = LF_SCHED_RT;
        g_st->rate_fix_seen = __atomic_load_n(&g_sup->rate_fix_seq, __ATOMIC_ACQUIRE);
    }
    g_pid.integ = warm ? g_st->integ : 0.0f;
    if (!warm) { g_st->rate_set = g_sup->order_rate > 0.0f ? lf_clampf(g_sup->order_rate, 0.0f, drug_max_rate()) : 0.0f; g_st->mode = LF_MODE_IDLE; g_st->running = 0;
                 g_st->bolus_left_ml = 0.0f; g_st->integ = 0.0f; g_st->sched = LF_SCHED_RT; }
    g_st->boots++;
    if (!warm) g_st->rate_fix_seen = __atomic_load_n(&g_sup->rate_fix_seq, __ATOMIC_ACQUIRE);   /* warm: a pending fix still applies */
    lf_ctl_seal(g_st);

    name_attach_t *att = name_attach(NULL, LF_NAME_CTL, 0);
    if (!att) { perror("inf-ctl: name_attach"); return 1; }
    if (lf_drop_to(LF_UID_CTL, LF_KEEP_PULSE) != 0) return 1;   /* from here on the controller cannot touch the valve latch */

    apply_sched(g_st->sched == LF_SCHED_FAIR ? LF_SCHED_FAIR : LF_SCHED_RT);

    for (int tries = 0; tries < 100 && g_safety_coid < 0; tries++) {
        g_safety_coid = name_open(LF_NAME_SAFETY, 0);
        if (g_safety_coid < 0) usleep(50000);
    }

    /* 10 ms periodic timer delivering a pulse to our own channel */
    g_tick_coid = ConnectAttach(0, 0, att->chid, _NTO_SIDE_CHANNEL, 0);
    if (g_tick_coid < 0) { perror("inf-ctl: ConnectAttach"); return 1; }
    if (g_safety_coid < 0) { fprintf(stderr, "inf-ctl: supervisor not found\n"); return 1; }
    if (tick_start(g_st->sched == LF_SCHED_FAIR ? LF_PRIO_FAIR : LF_PRIO_CTL) != 0) return 1;

    /* tell the supervisor we are alive and, after a restart, that the state was reloaded */
    if (g_safety_coid >= 0)
        MsgSendPulse(g_safety_coid, -1, LF_PULSE_READY, warm ? 1 : 0);
    printf("inf-ctl: running (%s start), period %d us\n", warm ? "warm" : "cold", LF_CTL_PERIOD_US);
    fflush(stdout);

    double phase0 = 0;
    uint64_t seen_t0 = 0;
    int calib_n = 0;
    for (;;) {
        struct _pulse pulse;
        union { uint16_t type; lf_cmd_t cmd; struct _pulse p; uint8_t raw[256]; } rx;
        struct _msg_info info;
        int rcvid = MsgReceive(att->chid, &rx, sizeof(rx), &info);
        if (rcvid < 0) { if (errno == EINTR) continue; perror("inf-ctl: MsgReceive"); break; }

        if (rcvid == 0) {                     /* pulse */
            pulse = rx.p;
            if (pulse.code == LF_PULSE_TICK) {
                uint64_t c0 = ClockCycles();
                uint64_t now_us = lf_now_us();
                /* Start jitter = how far this wake-up is from the timer's own 10 ms grid.
                 * Wrapped into +-half a period so one long stall does not shift every later sample. */
                if (seen_t0 != g_t_zero_us) { seen_t0 = g_t_zero_us; calib_n = 0; }
                int64_t rel = (int64_t)(now_us - g_t_zero_us);
                int64_t ph = rel % LF_CTL_PERIOD_US;
                if (ph > LF_CTL_PERIOD_US / 2) ph -= LF_CTL_PERIOD_US;
                /* reference = earliest recent wake-up; it creeps up slowly so a one-off early tick cannot poison it */
                if (!calib_n) { phase0 = (double)ph; calib_n = 1; }
                else if ((double)ph < phase0) phase0 = (double)ph;
                else phase0 += ((double)ph - phase0) / 256.0;
                int64_t jitter = (int64_t)((double)ph - phase0);
                control_step(c0, jitter);
            } else if (pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(pulse.scoid);
            }
            continue;
        }
        if (rx.type == _IO_CONNECT) {           /* sent by name_open() of every client */
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        if (rx.type > _IO_BASE && rx.type <= _IO_MAX) {
            MsgError(rcvid, ENOSYS);
            continue;
        }
        {   /* the kernel names the sender: only the dashboard server and the fault injector command the controller */
            struct _client_info ci;
            if (ConnectClientInfo(info.scoid, &ci, 0) != 0 ||
                (ci.cred.euid != LF_UID_GATEWAY && ci.cred.euid != LF_UID_CHAOS) ||
                (ci.cred.euid == LF_UID_GATEWAY && (rx.type == LF_CMD_CORRUPT || rx.type == LF_CMD_SCRIBBLE))) {   /* fault commands: the injector only */
                lf_event(g_shm, LF_EV_POLICY_BLOCK, LF_P_CTL, EPERM, 4);
                MsgError(rcvid, EPERM);
                continue;
            }
        }
        if (info.msglen >= (int)sizeof(lf_cmd_t)) {
            lf_reply_t rep;
            handle_cmd(&rx.cmd, &rep);
            MsgReply(rcvid, EOK, &rep, sizeof(rep));
        } else {
            MsgError(rcvid, EINVAL);
        }
    }
    return 1;
}
