/*
 * Drug-Aware Fault Response for ICU Infusion Pumps: shared definitions.
 * Every process in the system includes this header. It defines the wire
 * format of messages, the devctl interface of the pump hardware simulator,
 * and the layout of the telemetry block in shared memory.
 */
#ifndef LF_COMMON_H
#define LF_COMMON_H

#include <stdint.h>
#include <stddef.h>

/* ---- names ---------------------------------------------------------- */
#define LF_NAME_CTL      "infusion/ctl"       /* name_attach() of controller   */
#define LF_NAME_SAFETY   "infusion/safety"    /* name_attach() of supervisor   */
#define LF_NAME_CHAOS    "infusion/chaos"     /* name_attach() of fault injector */
#define LF_PUMP_PATH     "/dev/infusion/pump" /* resource manager of the pump  */
#define LF_SHM_NAME      "/infusion_telem"    /* controller output block, owner inf-ctl */

#define LF_FREEFLOW_ML_H   1.0f     /* any flow above this while stopped is free flow */

/* ---- scheduling priorities (QNX priorities, 1..63 for user code) ----- */
#define LF_PRIO_SAFETY   58   /* supervisor and watchdog                       */
#define LF_PRIO_PLANT    56   /* simulated hardware, must never be starved     */
#define LF_PRIO_CTL      50   /* dose controller, hard 10 ms deadline          */
#define LF_PRIO_CHAOS    40   /* fault injector, above the hogs so it can always stop them */
#define LF_PRIO_HOG      30   /* CPU hog used by the fault injector            */
#define LF_PRIO_GATEWAY  35   /* HTTP server, above the hogs so the dashboard stays reachable */
#define LF_PRIO_HELPER   54   /* supervisor's spawn helper thread: below the supervisor and the pump model */
#define LF_PRIO_FAIR      9   /* what the controller gets when "demoted"       */

#define LF_CTL_PERIOD_US 10000      /* controller period: 10 ms (100 Hz)       */
#define LF_PLANT_PERIOD_US 5000     /* hardware simulator step: 5 ms           */
#define LF_HB_TIMEOUT_US 35000      /* watchdog: 3 missed beats plus margin    */
#define LF_DEADLINE_US   2000       /* control step must finish within 2 ms    */
#define LF_JITTER_LIMIT_US 3000     /* start-time error above this is a miss   */

/* ---- pulse codes (all small, user range starts at _PULSE_CODE_MINAVAIL) -- */
#define LF_PULSE_TICK       (_PULSE_CODE_MINAVAIL + 1)
#define LF_PULSE_HEARTBEAT  (_PULSE_CODE_MINAVAIL + 2)
#define LF_PULSE_READY      (_PULSE_CODE_MINAVAIL + 3)
#define LF_PULSE_SPAWNED    (_PULSE_CODE_MINAVAIL + 4)   /* spawn helper to supervisor: a child was started */

/* ---- pump modes and alarms -------------------------------------------- */
enum { LF_MODE_IDLE = 0, LF_MODE_RUN = 1, LF_MODE_BOLUS = 2, LF_MODE_ALARM = 3, LF_MODE_SAFE = 4 };
enum { LF_ALARM_NONE = 0, LF_ALARM_OCCLUSION = 1, LF_ALARM_EMPTY = 2, LF_ALARM_WATCHDOG = 3, LF_ALARM_OVERRATE = 4, LF_ALARM_NOFLOW = 5, LF_ALARM_REPEATED = 6 };
/* supervisor modes = experiment arms */
enum { LF_SUP_NONE = 0, LF_SUP_STOP = 1, LF_SUP_DRUG = 2 };
enum { LF_SCHED_RT = 0, LF_SCHED_FAIR = 1 };

/* ---- devctl interface of the pump simulator --------------------------- */
typedef struct {
    float   motor;          /* commanded motor 0..1                          */
    float   flow_ml_h;      /* measured flow (with sensor noise)             */
    float   pressure_kpa;   /* measured line pressure                        */
    double  reservoir_ml;   /* remaining volume (double: 2 mL/h steps are below float resolution above 64 mL) */
    double  delivered_ml;   /* total delivered since reservoir fill          */
    uint8_t valve_open;     /* 1 when the safety latch is released           */
    uint8_t latch;          /* 1 when the safety latch forces the valve shut */
    uint8_t occluded;       /* injected fault: tube kinked                   */
    uint8_t deadman;        /* 1 while the valve is shut by the dead-man timer */
    uint64_t steps;         /* number of physics steps so far                */
    uint32_t deadman_count; /* times the supervisor went silent for LF_DEADMAN_US */
    uint32_t denied;        /* latch commands refused because the sender is not the supervisor */
    uint64_t deadman_us;    /* CLOCK_MONOTONIC (us) of the last dead-man latch */
    uint32_t deadman_gap_us;/* supervisor silence when the dead-man fired (us) */
    uint32_t suplost_count; /* supervisor connection closed (process died) while hold-on-death was armed */
    uint64_t suplost_us;    /* CLOCK_MONOTONIC (us) of the last such latch */
} lf_plant_state_t;

/* Dead-man: the pump shuts the valve by itself when the supervisor has not refreshed the latch for this long. */
#define LF_DEADMAN_US 45000   /* plus one 5 ms pump step: the valve is shut within 50 ms */
#define LF_STALL_US   10000   /* a periodic task this late means the whole machine stalled, not one process */

/* Process identities. Only the supervisor (and the pump driver itself) keep root; the pump driver refuses
 * the latch command from any other user id. */
#define LF_UID_PLANT    2000
#define LF_UID_CTL      2010
#define LF_UID_GATEWAY  2020
#define LF_UID_CHAOS    2030

/* devctl codes are built in the source files with __DIOT/__DIOF so that
 * this header stays free of QNX headers (host unit tests include it too). */
#define LF_DCMD_READ_NR    1     /* any user id                                           */
#define LF_DCMD_MOTOR_NR   2     /* motor command: only inf-ctl                           */
#define LF_DCMD_LATCH_NR   3    /* uint8: bit0 closes the valve, bit1 arms hold-on-death. Only inf-safety sends it. */
#define LF_LATCH_CLOSE     0x01
#define LF_LATCH_NO_DEADMAN    0x04  /* mode None: no supervision exists, so the pump arms no dead-man either */
#define LF_LATCH_HOLD_ON_DEATH 0x02  /* the pump closes the valve the instant the supervisor's connection closes */
#define LF_DCMD_OCCLUDE_NR 4    /* uint8: injected tube kink. Only inf-chaos sends it.   */
#define LF_DCMD_REFILL_NR  5    /* uint8 (ignored): operator refill. Only inf-gateway sends it. */
#define LF_DCMD_ORDER_NR   6    /* float: prescribed rate mL/h. Only inf-safety sends it; caps the motor while the controller is silent. */

/* Controller silence. The controller writes the motor every 10 ms. After LF_MOTOR_STALE_US without a write the pump
 * drives the motor at no more than the prescribed rate. If no healthy controller is back LF_CTL_GAP_MAX_US after
 * the trip, the supervisor latches the valve and raises the alarm, for every drug. */
#define LF_MOTOR_STALE_US  150000u
#define LF_CTL_GAP_MAX_US  3000000u

/* motor fraction the pump may drive: the last command while it is fresh, at most the prescribed rate once it is stale */
static inline float lf_motor_limit(float motor, uint64_t age_us, float order_ml_h, float flow_max_ml_h)
{
    if (age_us <= LF_MOTOR_STALE_US) return motor;
    float cap = (order_ml_h > 0.0f && flow_max_ml_h > 0.0f) ? order_ml_h / flow_max_ml_h : 0.0f;
    return motor < cap ? motor : cap;
}

/* ---- messages to the controller ---------------------------------------- */
enum { LF_CMD_SET_RATE = 1, LF_CMD_BOLUS, LF_CMD_ACK_ALARM, LF_CMD_SET_SCHED,
       LF_CMD_STATUS, LF_CMD_START, LF_CMD_STOP, LF_CMD_REFILL, LF_CMD_CORRUPT, LF_CMD_SCRIBBLE };

typedef struct {
    uint16_t type;
    uint16_t pad;
    float    value;     /* rate mL/h, bolus mL or sched mode                */
} lf_cmd_t;

/* acknowledge, sent by inf-gateway to inf-safety over QNX message passing with the hold generation the nurse saw;
 * the supervisor checks the sender's user id, so the controller cannot acknowledge its own hold */
typedef struct {
    uint16_t type;      /* LF_CMD_ACK_ALARM                                  */
    uint16_t pad;
    uint32_t gen;       /* hold generation the controller showed             */
} lf_ack_t;

typedef struct {
    int32_t status;     /* 0 ok, negative errno style                       */
    uint8_t mode, alarm, sched, pad;
    float   rate_set;
} lf_reply_t;

/* ---- messages from the dashboard server to the supervisor ------------------
 * The dashboard server maps the telemetry block read only. Every change of drug, supervisor mode or order
 * reaches the supervisor as a message; the supervisor checks the sender's user id and the drug library limits
 * before it writes the block. */
enum { LF_GW_SET_DRUG = 32, LF_GW_SET_MODE, LF_GW_SET_RATE, LF_GW_JOURNAL, LF_GW_RESET,
       LF_CH_EVENT, LF_CH_STORM_RESET, LF_CH_SUITE };   /* the last three: only the fault injector may send them */
typedef struct {
    uint16_t type;
    uint16_t pad;
    uint32_t u;         /* drug index or supervisor mode                     */
    float    f;         /* order rate, mL/h                                   */
    uint64_t h;         /* journal position                                   */
} lf_gw_msg_t;

/* ---- messages to the fault injector ------------------------------------ */
enum { LF_FAULT_KILL_CTL = 1, LF_FAULT_HANG_CTL, LF_FAULT_CPU_HOG, LF_FAULT_KILL_GATEWAY,
       LF_FAULT_OCCLUDE, LF_FAULT_CLEAR, LF_FAULT_BOUNCE, LF_FAULT_KILL_PLANT, LF_FAULT_SUITE,
       LF_FAULT_KILL_SAFETY, LF_FAULT_ROGUE_LATCH, LF_FAULT_CORRUPT_STATE };

typedef struct {
    uint16_t type;
    uint16_t pad;
    int32_t  arg;       /* hog: seconds; occlude: 1 on / 0 off              */
} lf_fault_t;

/* ---- telemetry block ----------------------------------------------------- */
/* Two shared blocks with two owners.
 *  lf_sup_t  "/infusion_sup":   written only by inf-safety (root, mode 0644). Everything the supervisor decides:
 *                               drug, supervisor mode, order, process table, hold, repeated-fault cap, ledger.
 *                               All other processes map it read only and ask for a change with a message.
 *  lf_shm_t  "/infusion_telem": the controller's output. Owner inf-ctl (mode 0644), the supervisor (root) also
 *                               writes events into it; the dashboard server and the fault injector map it read only. */
#define LF_MAGIC    0x494e4634u
#define LF_SUP_NAME "/infusion_sup"
#define LF_RING     1024            /* 10.24 s of history at 100 Hz          */
#define LF_EVRING   256
#define LF_MAX_PROCS 6

typedef struct {
    uint64_t t_us;
    float    flow_set, flow_meas, pressure, motor;
    uint32_t cycle_us;      /* execution time of the control step            */
    int32_t  jitter_us;     /* start time minus ideal start time             */
    uint8_t  mode, alarm, latch, sched;
} lf_sample_t;

enum {
    LF_EV_BOOT = 1, LF_EV_PROC_START, LF_EV_PROC_DIED, LF_EV_HB_LOST, LF_EV_TRIP,
    LF_EV_RECOVERED, LF_EV_FAULT, LF_EV_OCCLUSION, LF_EV_ALARM_CLEAR, LF_EV_SCHED,
    LF_EV_DEADLINE, LF_EV_HOG_START, LF_EV_HOG_STOP, LF_EV_LATCH_RELEASE, LF_EV_RATE,
    LF_EV_OVERRATE, LF_EV_EPISODE_END, LF_EV_DRUG, LF_EV_SUPMODE, LF_EV_NOFLOW,
    LF_EV_POLICY_BLOCK, LF_EV_POLICY_HOLE, LF_EV_DEADMAN, LF_EV_SUP_ADOPT,
    LF_EV_STORM, LF_EV_SHM_BAD, LF_EV_SUP_LOST, LF_EV_CTL_GAP
};

typedef struct {
    uint64_t t_us;
    uint16_t code;
    uint8_t  src;           /* index into procs[]                            */
    uint8_t  pad;
    int32_t  a, b;
    volatile uint32_t seq;  /* low 32 bits of (index + 1), stored last with release order */
} lf_event_t;

enum { LF_P_PLANT = 0, LF_P_CTL, LF_P_SAFETY, LF_P_GATEWAY, LF_P_CHAOS };

typedef struct {
    char     name[16];
    int32_t  pid;
    uint8_t  alive, prio, policy, pad;
    uint32_t restarts;
    uint64_t started_us;
} lf_proc_t;

typedef struct {
    float    integ;         /* PID integrator, kept so a restart is bumpless */
    float    rate_set;      /* mL/h                                          */
    float    bolus_left_ml;
    uint8_t  mode, alarm, sched, running;
    uint32_t boots;
    uint32_t rate_fix_seen;  /* last supervisor rate fix applied; survives a warm restart */
    uint32_t seq;            /* bumped on every seal                          */
    uint32_t crc;            /* CRC-32 of every field above; checked before a warm restart trusts the block */
} lf_ctl_state_t;

#define LF_RESULTS 64
typedef struct {
    double   gap_s, over_ml, expected_ml, delivered_ml;     /* whole run      */
    uint8_t  ep_active, ep_fault, ep_tripped, pad;
    float    ep_gap_s, ep_over_ml;
    uint64_t ep_start_us;
} lf_ledger_t;

typedef struct {
    uint64_t t_ms;
    uint8_t  fault, drug, mode, pass;
    float    gap_s, over_ml;
    uint32_t trip_ms, resume_ms;     /* 0xffffffff when it did not happen     */
    uint8_t  reason, pad[3];         /* LF_RS_*: why a run failed, 0 when it passed */
} lf_result_t;

enum { LF_RS_NONE = 0, LF_RS_GAP_OVER, LF_RS_OVER_OVER, LF_RS_LATCH_SLOW, LF_RS_TIMEOUT, LF_RS_TIMING_TRIP, LF_RS_POLICY_HOLE };

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint64_t boot_us;               /* CLOCK_MONOTONIC at creation (us)      */
    volatile uint64_t sample_head;  /* number of samples ever written        */
    lf_sample_t samples[LF_RING];
    volatile uint64_t event_head;
    lf_event_t events[LF_EVRING];
    lf_ctl_state_t ctl;
    /* statistics owned by the controller */
    uint32_t deadline_misses, jitter_misses;
    uint32_t cycles_total;
    volatile uint32_t ack_gen;      /* hold generation the nurse acknowledged: only a hold the
                                       controller has already shown can be acknowledged */
} lf_shm_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint64_t boot_us;
    lf_proc_t  procs[LF_MAX_PROCS];
    uint32_t trips;
    uint32_t last_trip_us;          /* detection to valve closed             */
    uint32_t last_recover_ms;       /* detection to latch released           */
    uint32_t hb_last_gap_us;
    volatile uint32_t stalls;       /* machine stalls the supervisor discounted (emulation) */

    /* ---- drug-aware fault response ---- */
    volatile uint8_t sup_mode;      /* LF_SUP_*                                */
    volatile uint8_t drug;          /* index into lf_drugs[]                   */
    uint8_t  pad2[2];
    volatile float order_rate;      /* prescribed rate mL/h (the order)        */
    lf_ledger_t ledger;
    volatile uint64_t result_head;  /* results ever written                    */
    lf_result_t results[LF_RESULTS];
    volatile uint64_t journal_head; /* results already appended to the journal by the gateway */
    volatile uint32_t suite_running, suite_done, suite_total;   /* reported by the fault injector over a message */

    /* ---- operator hold; the controller only reads it ---- */
    volatile uint8_t  sup_hold;     /* 1: valve latched until a nurse acknowledges     */
    volatile uint8_t  sup_alarm;    /* alarm code the controller must show while held  */
    uint8_t  pad3[2];
    volatile uint32_t sup_hold_gen; /* bumped for every new hold                        */
    volatile uint32_t rate_fix_seq; /* bumped: controller reloads the order             */
    /* ---- repeated-fault cap ---- */
    volatile uint8_t  storm;        /* 1: repeated faults, every drug is held until acknowledged */
    uint8_t  pad4[3];
    volatile uint32_t storm_count;  /* times the cap fired                              */
    volatile uint32_t storm_reset_seq; /* test harness: each suite run is an independent fault */
    volatile uint32_t shm_bad;      /* controller blocks that failed the CRC check      */
    volatile uint32_t last_fault;   /* last injected fault the injector reported (LF_FAULT_*)  */
    volatile uint32_t ctl_started;  /* set by the supervisor at the first controller READY: later controllers must find a valid block */
    volatile uint32_t sup_ack_gen;  /* hold generation a nurse acknowledged; written by the supervisor only */
    volatile uint32_t run_good;     /* the controller's run flag, copied by the supervisor while the controller block is valid */
    volatile uint64_t last_fault_us;/* CLOCK_MONOTONIC (us) of that report, kept for a restarted supervisor */
} lf_sup_t;

#endif
