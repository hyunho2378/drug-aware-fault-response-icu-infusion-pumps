/*
 * inf-plant: the pump hardware, simulated.
 *
 * It is a QNX resource manager that appears as /dev/infusion/pump. A client
 * reads the sensors and writes the motor command with devctl(). The physical
 * model (motor lag, line pressure, tube occlusion, reservoir) advances every
 * 5 ms from a timer pulse. It runs above the controller so that a starved
 * controller cannot freeze the "physics": real hardware keeps moving too.
 *
 * Safety latch: once the supervisor sets the latch the valve is forced shut
 * and motor commands are ignored until the supervisor releases it.
 *
 * Who may touch the latch: the latch command is accepted only from a client running as root, and in this
 * system only inf-safety keeps root (controller, dashboard server and fault injector drop to their own
 * user ids at start). The check uses the client credentials the kernel attaches to every message.
 *
 * Dead-man: the supervisor refreshes the latch every 5 ms. If it stays silent for LF_DEADMAN_US the pump
 * shuts the valve by itself, so a dead supervisor can never leave a dosing pump unsupervised.
 *
 * Hold-on-death: with every latch command the supervisor also says whether the current drug must stop when
 * nobody supervises it (HOLD drugs, or the conventional STOP mode). When the supervisor process dies the
 * kernel closes its connection to this resource manager, and close_ocb latches the valve at once if that
 * flag was set. This does not depend on how fast the restart manager brings the supervisor back.
 */
#include <devctl.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/neutrino.h>
#include <sys/resmgr.h>
#include <unistd.h>

#include "../common/lf_common.h"
#include "../common/lf_util.h"

#define LF_DCMD_READ   __DIOF(_DCMD_MISC, LF_DCMD_READ_NR, lf_plant_state_t)
#define LF_DCMD_MOTOR  __DIOT(_DCMD_MISC, LF_DCMD_MOTOR_NR, float)
#define LF_DCMD_LATCH   __DIOT(_DCMD_MISC, LF_DCMD_LATCH_NR, uint8_t)
#define LF_DCMD_OCCLUDE __DIOT(_DCMD_MISC, LF_DCMD_OCCLUDE_NR, uint8_t)
#define LF_DCMD_REFILL  __DIOT(_DCMD_MISC, LF_DCMD_REFILL_NR, uint8_t)
#define LF_DCMD_ORDER   __DIOT(_DCMD_MISC, LF_DCMD_ORDER_NR, float)

#define FLOW_MAX_ML_H   600.0f   /* flow at motor = 1.0                    */
#define MOTOR_TAU_S     0.12f    /* first order motor and tube lag          */
#define RESERVOIR_ML    100.0f

static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static lf_plant_state_t g_st;
static uint64_t g_motor_us;      /* time of the controller's last motor command; 0 until the first */
static float g_order_ml_h;       /* prescribed rate from the supervisor: the ceiling while the controller is silent */
static float g_flow_true;        /* mL/h, no noise                          */
static float g_pressure_true;    /* kPa                                     */
static double g_stored_ml;        /* volume held in a kinked, stretched line */
#define COMPLIANCE_ML_PER_KPA 0.0001f
static uint32_t g_rng = 12345u;
static uint64_t g_last_kick_us;   /* last latch command from the supervisor; 0 until the first one */
static uint64_t g_last_step_us;
static iofunc_ocb_t *g_sup_ocb;   /* the supervisor's open of the pump: its close means the supervisor is gone */
static int g_hold_on_death;

static iofunc_attr_t g_attr;
static resmgr_connect_funcs_t g_connect;
static resmgr_io_funcs_t g_io;

static float noise(float amp)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return ((float)((g_rng >> 8) & 0xffff) / 32768.0f - 1.0f) * amp;
}

static void step(float dt)
{
    pthread_mutex_lock(&g_mtx);
    uint64_t now = lf_now_us();
    /* The dead-man measures supervisor silence while the pump itself was running. If this 5 ms step is
     * itself late, the whole machine stalled (seen under QEMU emulation): do not count that time. */
    if (g_last_step_us && g_last_kick_us) {
        uint64_t late = now - g_last_step_us > LF_PLANT_PERIOD_US ? now - g_last_step_us - LF_PLANT_PERIOD_US : 0;
        if (late > LF_STALL_US) { g_last_kick_us += late; if (g_last_kick_us > now) g_last_kick_us = now; }
    }
    g_last_step_us = now;
    if (g_last_kick_us && !g_st.latch && now - g_last_kick_us > LF_DEADMAN_US) {
        g_st.latch = 1;
        g_st.deadman = 1;
        g_st.motor = 0.0f;
        g_st.deadman_count++;
        g_st.deadman_us = now;
        g_st.deadman_gap_us = (uint32_t)(now - g_last_kick_us);
    }
    float motor = g_st.motor;
    if (g_motor_us) { motor = lf_motor_limit(motor, now - g_motor_us, g_order_ml_h, FLOW_MAX_ML_H); g_st.motor = motor; }
    int open = g_st.valve_open && !g_st.latch;
    float target = open ? motor * FLOW_MAX_ML_H : 0.0f;
    if (g_st.reservoir_ml <= 0.0f)
        target = 0.0f;
    g_flow_true += (target - g_flow_true) * (dt / MOTOR_TAU_S);

    /* Line model: a kinked tube stops delivery to the patient. The pump keeps pushing volume into the
     * tubing, which stretches (compliance), so pressure rises with the stored volume. When the kink is
     * released the stored volume drains into the patient as a bolus. */
    float flow_eff = g_flow_true;
    if (g_st.occluded) {
        g_stored_ml += g_flow_true * (dt / 3600.0);
        flow_eff = 0.0f;
    } else if (g_stored_ml > 0.0f) {
        double drain = g_stored_ml * (dt / 0.2);               /* stored volume empties in about 0.2 s */
        g_stored_ml -= drain;
        if (g_stored_ml < 1e-9) g_stored_ml = 0.0;
        flow_eff += (float)(drain * 3600.0 / dt);
    }
    float p_goal = 8.0f + g_flow_true * 0.04f + (float)(g_stored_ml / COMPLIANCE_ML_PER_KPA);
    g_pressure_true += (p_goal - g_pressure_true) * (dt / 0.05f);

    double dv = (double)flow_eff * (dt / 3600.0);
    double rv = g_st.reservoir_ml - dv;
    g_st.reservoir_ml = rv < 0.0 ? 0.0 : (rv > RESERVOIR_ML ? RESERVOIR_ML : rv);
    g_st.delivered_ml += dv;
    g_st.flow_ml_h = flow_eff + noise(1.5f);
    g_st.pressure_kpa = g_pressure_true + noise(0.4f);
    g_st.steps++;
    pthread_mutex_unlock(&g_mtx);
}

/* who is sending: the kernel's answer, not anything in the message */
static int caller_uid(resmgr_context_t *ctp)
{
    struct _client_info *ci = NULL;
    int uid = -1;
    if (iofunc_client_info_ext(ctp, 0, &ci, 0) == EOK && ci) uid = (int)ci->cred.euid;
    if (ci) iofunc_client_info_ext_free(&ci);
    return uid;
}

static int deny(void)
{
    pthread_mutex_lock(&g_mtx);
    g_st.denied++;
    pthread_mutex_unlock(&g_mtx);
    return EPERM;
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, void *vocb)
{
    iofunc_ocb_t *ocb = vocb;
    /* a combined message (several operations in one send) carries the caller's identity of the first one only:
     * the pump takes no combined devctl at all */
    if ((msg->i.combine_len & _IO_COMBINE_FLAG) || ctp->offset != 0) return ENOSYS;   /* first part or later part of a combined message */
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT)
        return status;
    void *data = _DEVCTL_DATA(msg->i);
    int nbytes = 0;

    switch (msg->i.dcmd) {
    case LF_DCMD_READ:
        if (msg->i.nbytes < (int)sizeof(g_st)) return EINVAL;
        pthread_mutex_lock(&g_mtx);
        memcpy(data, &g_st, sizeof(g_st));
        pthread_mutex_unlock(&g_mtx);
        nbytes = sizeof(g_st);
        break;
    case LF_DCMD_MOTOR: {
        if (caller_uid(ctp) != LF_UID_CTL) return deny();
        if (ctp->size < (int)(sizeof(msg->i) + sizeof(float))) return EINVAL;   /* only the controller drives the motor */
        float m = lf_clampf(*(float *)data, 0.0f, 1.0f);
        pthread_mutex_lock(&g_mtx);
        g_st.motor = g_st.latch ? 0.0f : m;
        g_motor_us = lf_now_us();
        pthread_mutex_unlock(&g_mtx);
        break;
    }
    /* one field per command: the fault injector can kink the tube but has no way to touch the latch */
    case LF_DCMD_LATCH: {
        if (caller_uid(ctp) != 0) return deny();      /* only the supervisor may open or close the valve */
        if (ctp->size < (int)(sizeof(msg->i) + 1)) return EINVAL;
        uint8_t raw = *(uint8_t *)data;
        uint8_t v = raw & LF_LATCH_CLOSE;
        pthread_mutex_lock(&g_mtx);
        g_last_kick_us = (raw & LF_LATCH_NO_DEADMAN) ? 0 : lf_now_us();   /* mode None: nothing supervises, so no dead-man */
        g_sup_ocb = ocb;
        g_hold_on_death = (raw & LF_LATCH_HOLD_ON_DEATH) != 0;
        if (!v) g_st.deadman = 0;
        g_st.latch = v ? 1 : 0;
        if (g_st.latch)
            g_st.motor = 0.0f;
        pthread_mutex_unlock(&g_mtx);
        break;
    }
    case LF_DCMD_OCCLUDE: {
        if (caller_uid(ctp) != LF_UID_CHAOS) return deny();
        if (ctp->size < (int)(sizeof(msg->i) + 1)) return EINVAL;   /* only the fault injector kinks the tube */
        uint8_t v = *(uint8_t *)data;
        pthread_mutex_lock(&g_mtx);
        g_st.occluded = v ? 1 : 0;
        pthread_mutex_unlock(&g_mtx);
        break;
    }
    case LF_DCMD_ORDER: {
        if (caller_uid(ctp) != 0) return deny();      /* only the supervisor tells the pump the prescribed rate */
        if (ctp->size < (int)(sizeof(msg->i) + sizeof(float))) return EINVAL;
        float o = *(float *)data;
        pthread_mutex_lock(&g_mtx);
        g_order_ml_h = lf_clampf(o, 0.0f, FLOW_MAX_ML_H);
        pthread_mutex_unlock(&g_mtx);
        break;
    }
    case LF_DCMD_REFILL:
        if (caller_uid(ctp) != LF_UID_GATEWAY) return deny();   /* operator refill, via the dashboard server */
        pthread_mutex_lock(&g_mtx);
        g_st.reservoir_ml = RESERVOIR_ML;
        g_st.delivered_ml = 0.0;
        pthread_mutex_unlock(&g_mtx);
        break;
    default:
        return ENOSYS;
    }
    memset(&msg->o, 0, sizeof(msg->o));
    msg->o.ret_val = 0;
    msg->o.nbytes = nbytes;
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + nbytes);
}

static int io_close_ocb(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *vocb)
{
    iofunc_ocb_t *ocb = vocb;
    pthread_mutex_lock(&g_mtx);
    if (ocb == g_sup_ocb) {
        g_sup_ocb = NULL;
        if (g_hold_on_death && !g_st.latch) {
            uint64_t now = lf_now_us();
            g_st.latch = 1;
            g_st.deadman = 1;
            g_st.motor = 0.0f;
            g_st.suplost_count++;
            g_st.suplost_us = now;
        }
    }
    pthread_mutex_unlock(&g_mtx);
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

static int on_tick(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)ctp; (void)code; (void)flags; (void)handle;
    step(LF_PLANT_PERIOD_US / 1e6f);
    return 0;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    lf_set_sched(LF_PRIO_PLANT, SCHED_FIFO);

    memset(&g_st, 0, sizeof(g_st));
    g_st.reservoir_ml = RESERVOIR_ML;
    g_st.valve_open = 1;
    g_st.latch = 1;              /* closed until the supervisor opens it; its first latch command arms the dead-man */

    /* Fixed-priority channel: a demoted controller (priority 9) reading the pump must not drag the pump's
     * own thread below the CPU hogs while it serves that read. */
    int chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_UNBLOCK | _NTO_CHF_FIXED_PRIORITY);
    if (chid < 0) { perror("inf-plant: ChannelCreate"); return 1; }
    dispatch_t *dpp = dispatch_create_channel(chid, 0);
    if (!dpp) { perror("inf-plant: dispatch_create_channel"); return 1; }

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &g_connect, _RESMGR_IO_NFUNCS, &g_io);
    g_io.devctl = io_devctl;
    g_io.close_ocb = io_close_ocb;
    iofunc_attr_init(&g_attr, S_IFCHR | 0666, NULL, NULL);

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048;
    if (resmgr_attach(dpp, &rattr, LF_PUMP_PATH, _FTYPE_ANY, 0, &g_connect, &g_io, &g_attr) < 0) {
        perror("inf-plant: resmgr_attach " LF_PUMP_PATH);
        return 1;
    }

    /* 5 ms physics tick delivered as a pulse into the same dispatch loop */
    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_tick, NULL);
    if (code < 0) { perror("inf-plant: pulse_attach"); return 1; }
    int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (coid < 0) { perror("inf-plant: message_connect"); return 1; }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, LF_PRIO_PLANT, code, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) != 0) { perror("inf-plant: timer_create"); return 1; }
    struct itimerspec it;
    it.it_value.tv_sec = 0;
    it.it_value.tv_nsec = LF_PLANT_PERIOD_US * 1000L;
    it.it_interval = it.it_value;
    if (timer_settime(tid, 0, &it, NULL) != 0) { perror("inf-plant: timer_settime"); return 1; }

    printf("inf-plant: %s ready\n", LF_PUMP_PATH);
    fflush(stdout);

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    if (!ctp) { perror("inf-plant: dispatch_context_alloc"); return 1; }
    if (lf_drop_to(LF_UID_PLANT, 0) != 0) return 1;     /* the pump model runs without root once its device exists */
    for (;;) {
        if ((ctp = dispatch_block(ctp)) == NULL) { perror("inf-plant: dispatch_block"); return 1; }
        dispatch_handler(ctp);
    }
}
