/* Dose ledger: the scoring core of the drug-aware supervisor.
 * Plain C with no QNX headers, so the same code runs in inf-safety and in the host unit tests.
 * Every tick it compares what the patient received with the order and scores each fault
 * episode in seconds without drug (gap) and mL above the order (over-delivery). */
#ifndef LF_LEDGER_H
#define LF_LEDGER_H

#include <stdint.h>
#include "lf_common.h"
#include "lf_drugs.h"

#define LF_LG_WIN          10          /* rate window: 10 ticks of 5 ms = 50 ms           */
#define LF_LG_CAP_HOLD_US  100000u     /* over the cap this long closes the valve         */
#define LF_LG_GRACE_US     600000u     /* cap is not judged while the motor settles       */
#define LF_LG_OK_US        2000000u    /* 2 s back in band ends an episode                */
#define LF_LG_MIN_AGE_US   500000u
#define LF_LG_TIMEOUT_US   20000000u   /* no recovery 20 s after the fault, or 20 s after a hold was released (longer than the 9 s bounce wait) */

typedef struct {
    double   win_v[LF_LG_WIN];
    uint64_t win_t[LF_LG_WIN];
    int      win_i, win_n;
    int      have_prev;
    double   prev_deliv;
    uint64_t prev_tick_us;
    uint64_t ok_since_us, over_since_us, low_since_us, grace_until_us;
    int      under_n, noflow_sent;
    uint32_t noflow_ms;
    int      last_intended, last_bolus;
    float    last_order;
    uint64_t grace_win_us;      /* start of the 10 s window that counts grace renewals */
    uint32_t grace_n;
    float    last_limit;        /* rate limit of the previous step: grace follows only a lower limit */
    double   wdv, wexp;                /* delivered and expected in the current 50 ms block */
    int      wn;
    double   pre[4];                   /* excess of the last four blocks, for a trip that opens its own episode */
    int      pre_i;
    double   ep_over;                  /* sum of block excesses since episode start */
    uint64_t ep_trip_us, ep_resume_us;
    uint64_t ep_free_since_us;         /* start of the episode or the moment a hold was released */
    int      ep_was_held, ep_released;
    int      ep_late_trip;              /* a trip after the nurse released the hold: an emulation timing trip */
    uint8_t  ep_drug, ep_mode;
    int      ep_wd_trip;               /* the watchdog or dead-man fired during this episode */
    int      ep_block;                 /* the pump driver refused the rogue latch (policy block seen) */
    float    rate_now, rate_slow, rate_at_cap;
} lf_ledger_ctx_t;

typedef struct {
    uint64_t now_us;
    double   delivered_ml;
    double   reservoir_ml;
    int      latch, running, alarm, bolus, held;
    float    order;
    int      sup_mode, drug;
} lf_ledger_in_t;

enum { LF_LG_NOFLOW = 1, LF_LG_OVERRATE = 2, LF_LG_EPEND = 4 };

void    lf_ledger_init(lf_ledger_ctx_t *c);
void    lf_ledger_ep_start(lf_ledger_ctx_t *c, lf_ledger_t *L, int fault, uint64_t now, int drug, int mode);
/* the watchdog, the dead-man or a controller death fired: a fault that is not a timing fault must not cause one */
void    lf_ledger_note_wd(lf_ledger_ctx_t *c);
void    lf_ledger_note_block(lf_ledger_ctx_t *c);
void    lf_ledger_mark_trip(lf_ledger_ctx_t *c, lf_ledger_t *L, uint64_t now, int drug, int mode);
/* one tick; returns LF_LG_* flags. When LF_LG_EPEND is set *res holds the scored episode. */
int     lf_ledger_step(lf_ledger_ctx_t *c, lf_ledger_t *L, const lf_ledger_in_t *in, lf_result_t *res, uint64_t boot_us);
/* pass rule, scored against the drug's own budgets whatever the supervisor mode */
uint8_t lf_ledger_score(int drug, int fault, float gap_s, float over_ml, uint32_t trip_ms, int timed_out, int held);
/* why a run failed (LF_RS_*); LF_RS_NONE when it passed */
uint8_t lf_ledger_reason(int drug, int fault, float gap_s, float over_ml, uint32_t trip_ms, int timed_out, int held, int late_trip);

/* Supervisor decisions, kept here so the host tests cover them.
 * trip_holds: after a trip, does the valve stay latched until a nurse acknowledges?
 * hold_may_release: may a held valve open now? Only after the controller is healthy again and the
 * nurse acknowledged this very hold (ack_gen == hold_gen). */
int     lf_trip_holds(int sup_mode, int drug);
/* ack_accept: the supervisor takes an acknowledge only for the hold that is open now (gen == hold_gen) and only
 * while the controller is healthy (state 0). bolus_rate: rate of a running bolus, 0 when the drug has none. */
int     lf_hold_new_gen(int hold, int resume_ok);
int     lf_ack_accept(int hold, int state, uint32_t gen, uint32_t hold_gen);
float   lf_bolus_rate(int drug);
int     lf_hold_may_release(int sup_hold, int recovering, uint32_t ack_gen, uint32_t hold_gen);

/* Repeated-fault cap. Automatic resumption is only safe while faults are rare: more than
 * LF_STORM_RESTARTS controller restarts in LF_STORM_RESTART_WIN_US, or scored episodes whose gap (RESUME
 * drugs) or over-delivery (any drug) add up to more than LF_STORM_BUDGET_X times the drug budget within
 * LF_STORM_EP_WIN_US, switch every drug to HOLD until a nurse acknowledges. */
#define LF_STORM_RESTARTS       3
#define LF_STORM_RESTART_WIN_US 60000000ull
#define LF_STORM_EP_WIN_US      600000000ull
#define LF_STORM_BUDGET_X       3.0f
#define LF_STORM_EP_MAX         32
typedef struct {
    uint64_t rs[LF_STORM_RESTARTS + 1];
    int      rs_i, rs_n;
    uint64_t ep_t[LF_STORM_EP_MAX];
    float    ep_gap[LF_STORM_EP_MAX], ep_over[LF_STORM_EP_MAX];
    int      ep_i, ep_n;
    int      active;
} lf_storm_t;
void lf_storm_clear(lf_storm_t *s);
/* both return 1 when this call switched the cap on */
int  lf_storm_restart(lf_storm_t *s, uint64_t now);
int  lf_storm_episode(lf_storm_t *s, uint64_t now, int drug, float gap_s, float over_ml);

/* CRC-32 (IEEE) for the controller state handed over in shared memory */
uint32_t lf_crc32(const void *p, size_t n);
/* seal and check the controller block: the CRC covers every field before 'crc' */
void lf_ctl_seal(lf_ctl_state_t *c);
int  lf_ctl_valid(const lf_ctl_state_t *c);

#endif
