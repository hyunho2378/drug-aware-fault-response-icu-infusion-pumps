/* Host unit tests for the dose ledger and the supervisor's hold rules (src/common/lf_ledger.c).
 * Plain C, no QNX headers:  make test   (or cc -std=gnu11 tests/host/test_ledger.c src/common/lf_ledger.c) */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../src/common/lf_ledger.h"

static int fails, passes;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } \
                              else { printf("ok:   "); printf(__VA_ARGS__); printf("\n"); passes++; } } while (0)

#define TICK_US 5000u
enum { NOREPI = 0, EPOPROSTENOL = 2, INSULIN = 3, DEXMED = 4 };

typedef struct {
    lf_ledger_ctx_t c;
    lf_ledger_t L;
    lf_ledger_in_t in;
    double flow;          /* true flow mL/h into the patient */
    lf_result_t res;
    int ended, flags_or;
} sim_t;

static void sim_init(sim_t *s, int drug, int mode, double delivered0)
{
    memset(s, 0, sizeof(*s));
    lf_ledger_init(&s->c);
    s->in.now_us = 1000000;
    s->in.delivered_ml = delivered0;
    s->in.reservoir_ml = 100.0;
    s->in.running = 1;
    s->in.order = lf_drugs[drug].rate_ml_h;
    s->in.sup_mode = mode;
    s->in.drug = drug;
    s->flow = s->in.order;
}

/* advance ms milliseconds at the current flow */
static int sim_run(sim_t *s, int ms)
{
    int f = 0;
    for (int t = 0; t < ms * 1000; t += TICK_US) {
        s->in.now_us += TICK_US;
        s->in.delivered_ml += s->flow * (TICK_US / 1e6) / 3600.0;
        lf_result_t r;
        int k = lf_ledger_step(&s->c, &s->L, &s->in, &r, 0);
        f |= k;
        if (k & LF_LG_EPEND) { s->res = r; s->ended++; }
    }
    s->flags_or |= f;
    return f;
}

static void test_resume_pass(void)
{
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 3000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_KILL_CTL, s.in.now_us, NOREPI, LF_SUP_DRUG);
    s.flow = 0; sim_run(&s, 10);                     /* controller dead */
    s.in.latch = 1; lf_ledger_mark_trip(&s.c, &s.L, s.in.now_us, NOREPI, LF_SUP_DRUG);
    sim_run(&s, 60);                                 /* restart, latched */
    s.in.latch = 0; s.flow = s.in.order;             /* RESUME: latch released, infusion goes on */
    sim_run(&s, 4000);
    CHECK(s.ended == 1, "RESUME: episode closed once (%d)", s.ended);
    CHECK(s.res.pass == 1, "RESUME: kill_ctl with a 70 ms stop passes (gap %.3f s, over %.4f mL)", s.res.gap_s, s.res.over_ml);
    CHECK(s.res.trip_ms == 10, "RESUME: trip time 10 ms from the fault (%u)", s.res.trip_ms);
    CHECK(s.res.gap_s < 0.2f, "RESUME: gap stays far below the 1 s budget");
    CHECK(s.res.drug == NOREPI && s.res.mode == LF_SUP_DRUG, "RESUME: drug and mode recorded");
}

static void test_hold_latched(void)
{
    /* decision rules */
    CHECK(lf_trip_holds(LF_SUP_DRUG, INSULIN) == 1, "HOLD: insulin trip holds the valve in drug-aware mode");
    CHECK(lf_trip_holds(LF_SUP_DRUG, NOREPI) == 0, "HOLD: norepinephrine trip resumes in drug-aware mode");
    CHECK(lf_trip_holds(LF_SUP_STOP, NOREPI) == 1, "HOLD: STOP mode holds every drug");
    uint32_t gen = 7;                         /* hold generation 7; the last acknowledge was for 6 */
    int released_at = -1;
    /* 12 s of supervisor ticks with no ack, recovered after 100 ms, then an ack of this hold at 12 s */
    for (int ms = 0; ms <= 13000; ms += 5) {
        int recovering = ms < 100;
        uint32_t ack = ms >= 12000 ? gen : gen - 1;
        if (released_at < 0 && lf_hold_may_release(1, recovering, ack, gen)) released_at = ms;
    }
    CHECK(released_at == 12000, "HOLD: valve stays latched 12 s without ack, opens at the ack (%d ms)", released_at);
    CHECK(lf_hold_may_release(1, 1, gen, gen) == 0, "HOLD: an ack during recovery does not open the valve yet");
    CHECK(lf_hold_may_release(1, 0, gen - 1, gen) == 0, "HOLD: an ack of an earlier hold does not open a new one");
    CHECK(lf_hold_may_release(0, 0, gen, gen) == 0, "HOLD: nothing to release without a hold");

    /* ledger: insulin held for 12 s, no ack. The episode times out but is held, so it passes. */
    sim_t s; sim_init(&s, INSULIN, LF_SUP_DRUG, 0.0);
    sim_run(&s, 3000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_KILL_CTL, s.in.now_us, INSULIN, LF_SUP_DRUG);
    s.flow = 0; sim_run(&s, 15);
    s.in.latch = 1; s.in.alarm = LF_ALARM_WATCHDOG; s.in.held = 1;
    lf_ledger_mark_trip(&s.c, &s.L, s.in.now_us, INSULIN, LF_SUP_DRUG);
    sim_run(&s, 22000);
    CHECK(s.ended == 1 && s.res.pass == 1, "HOLD: insulin held past the 20 s timeout passes (trip %u ms, over %.4f)", s.res.trip_ms, s.res.over_ml);
    CHECK(s.res.trip_ms == 15, "HOLD: trip 15 ms after the fault (%u)", s.res.trip_ms);

    /* insulin key bounce: cap holds the valve, the nurse corrects the rate and acknowledges at 9 s,
     * the pump is back in band after the 10 s mark: the episode gets its own time after the ack */
    sim_t k; sim_init(&k, INSULIN, LF_SUP_DRUG, 0.0);
    sim_run(&k, 3000);
    lf_ledger_ep_start(&k.c, &k.L, LF_FAULT_BOUNCE, k.in.now_us, INSULIN, LF_SUP_DRUG);
    k.flow = 30.0; sim_run(&k, 125);
    k.flow = 0; k.in.latch = 1; k.in.alarm = LF_ALARM_OVERRATE; k.in.held = 1;
    lf_ledger_mark_trip(&k.c, &k.L, k.in.now_us, INSULIN, LF_SUP_DRUG);
    sim_run(&k, 8875);
    k.in.latch = 0; k.in.alarm = 0; k.in.held = 0; k.flow = 3.0;
    sim_run(&k, 4000);
    CHECK(k.ended == 1 && k.res.pass == 1, "HOLD: acknowledge at 9 s then recovery after 10 s passes (over %.4f mL)", k.res.over_ml);

    /* released, then held again and never back: a second hold is not the safe state any more */
    sim_t r; sim_init(&r, INSULIN, LF_SUP_DRUG, 0.0);
    sim_run(&r, 3000);
    lf_ledger_ep_start(&r.c, &r.L, LF_FAULT_KILL_CTL, r.in.now_us, INSULIN, LF_SUP_DRUG);
    r.flow = 0; sim_run(&r, 10);
    r.in.latch = 1; r.in.held = 1; lf_ledger_mark_trip(&r.c, &r.L, r.in.now_us, INSULIN, LF_SUP_DRUG);
    sim_run(&r, 3000);
    r.in.latch = 0; r.in.held = 0; sim_run(&r, 500);          /* acknowledged, but no flow */
    r.in.latch = 1; r.in.held = 1; sim_run(&r, 21000);
    CHECK(r.ended == 1 && r.res.pass == 0, "HOLD: re-held after the acknowledge and never recovered fails");
    CHECK(lf_ledger_score(INSULIN, LF_FAULT_KILL_CTL, 0, 0, 150, 0, 1) == 0, "HOLD: valve closed after 150 ms fails");
    CHECK(lf_ledger_score(INSULIN, LF_FAULT_KILL_CTL, 5, 0.06f, 10, 0, 1) == 0, "HOLD: over budget fails");
}

static void test_timeout_fail(void)
{
    sim_t s; sim_init(&s, NOREPI, LF_SUP_STOP, 0.0);
    sim_run(&s, 3000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_HANG_CTL, s.in.now_us, NOREPI, LF_SUP_STOP);
    s.flow = 0; s.in.latch = 1; s.in.alarm = LF_ALARM_WATCHDOG; s.in.held = 1;
    sim_run(&s, 21000);
    CHECK(s.ended == 1, "timeout: episode closed by the 20 s timeout");
    CHECK(s.res.pass == 0, "timeout: norepinephrine never back in band fails (gap %.2f s)", s.res.gap_s);
    CHECK(lf_ledger_score(NOREPI, LF_FAULT_CPU_HOG, 0.0f, 0.0f, 0xffffffffu, 1, 0) == 0, "timeout: RESUME drug timeout fails even with zero gap");
    CHECK(lf_ledger_score(INSULIN, LF_FAULT_OCCLUDE, 0.0f, 0.0f, 0xffffffffu, 1, 0) == 0, "timeout: HOLD drug timeout without a hold fails");
}

static void test_refill(void)
{
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 70.0);
    sim_run(&s, 2000);
    double gap0 = s.L.gap_s;
    s.in.delivered_ml = 0.0;                          /* refill resets the pump's counter */
    float min_rate = 1e9f; int flags = 0;
    for (int i = 0; i < 40; i++) {
        flags |= sim_run(&s, 5);
        if (s.c.rate_now < min_rate) min_rate = s.c.rate_now;
    }
    CHECK(min_rate >= 0.0f, "refill: no negative rate after the counter reset (min %.2f mL/h)", min_rate);
    CHECK(s.L.gap_s - gap0 < 0.05, "refill: no false gap (%.3f s)", s.L.gap_s - gap0);
    CHECK(!(flags & (LF_LG_NOFLOW | LF_LG_OVERRATE)), "refill: no false no-flow or over-rate");
}

static void test_precision(void)
{
    sim_t s; sim_init(&s, EPOPROSTENOL, LF_SUP_DRUG, 70.0);
    double d0 = s.L.delivered_ml;
    sim_run(&s, 60000);
    double got = s.L.delivered_ml - d0, want = 2.0 / 60.0;
    CHECK(fabs(got - want) / want < 0.001, "precision: 2 mL/h above 70 mL counts %.6f mL of %.6f in 60 s", got, want);
    CHECK(fabs(s.c.rate_now - 2.0f) < 0.05f, "precision: window rate %.3f mL/h", s.c.rate_now);
    CHECK(s.L.gap_s == 0.0 && !(s.flags_or & LF_LG_OVERRATE), "precision: no false gap or over-rate at 2 mL/h");
    /* what a float counter would have done (the old layout) */
    float f = 70.0f; for (int i = 0; i < 12000; i++) f += (float)(2.0 * 0.005 / 3600.0);
    printf("info: float counter over the same minute: %.6f mL (%+.0f%%)\n", f - 70.0f, ((f - 70.0f) / want - 1) * 100);
}

static void test_cap(void)
{
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 2000);
    CHECK(!(s.flags_or & LF_LG_OVERRATE), "cap: steady order does not trip");
    s.in.order = 20.0f; s.flow = 20.0; sim_run(&s, 300);   /* legitimate new order: grace while the motor settles */
    s.in.order = 5.0f;  s.flow = 5.0;  sim_run(&s, 2000);
    CHECK(!(s.flags_or & LF_LG_OVERRATE), "cap: order change up and down does not trip");
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_BOUNCE, s.in.now_us, NOREPI, LF_SUP_DRUG);
    s.flow = 50.0;
    int ms = 0, f = 0;
    while (ms < 1000 && !((f = sim_run(&s, 5)) & LF_LG_OVERRATE)) ms += 5;
    CHECK(f & LF_LG_OVERRATE, "cap: key bounce to 10x order trips in %d ms", ms + 5);
    CHECK(ms + 5 <= 200, "cap: trip within 200 ms");
    s.in.latch = 1; s.flow = 0;
    lf_ledger_mark_trip(&s.c, &s.L, s.in.now_us, NOREPI, LF_SUP_DRUG);
    sim_run(&s, 200); s.in.latch = 0; s.flow = 5.0; sim_run(&s, 3000);
    CHECK(s.ended == 1 && s.res.over_ml < lf_drugs[NOREPI].over_budget_ml, "cap: over-delivery %.4f mL within 0.10 mL", s.res.over_ml);

    /* bolus is allowed up to 1.2 x the bolus rate, a runaway above that trips */
    sim_t b; sim_init(&b, DEXMED, LF_SUP_DRUG, 0.0);
    sim_run(&b, 1000);
    b.in.bolus = 1; b.flow = lf_drugs[DEXMED].bolus_ml_h; sim_run(&b, 2000);
    CHECK(!(b.flags_or & LF_LG_OVERRATE), "cap: an operator bolus does not trip");
    b.flow = 500.0; sim_run(&b, 300);
    CHECK(b.flags_or & LF_LG_OVERRATE, "cap: runaway during a bolus trips");

    sim_t ff; sim_init(&ff, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&ff, 1000);
    ff.in.running = 0; ff.flow = 0; sim_run(&ff, 1000);
    ff.flow = 20.0; sim_run(&ff, 300);
    CHECK(ff.flags_or & LF_LG_OVERRATE, "cap: free flow while stopped trips");
}

static void test_over_floor(void)
{
    /* a gap must not bank credit against a later bolus */
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 2000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_OCCLUDE, s.in.now_us, NOREPI, LF_SUP_DRUG);
    s.flow = 0; sim_run(&s, 3000);
    s.flow = 5.0 + 0.04 * 3600.0 / 0.2; sim_run(&s, 200);    /* 0.04 mL released over 0.2 s */
    s.flow = 5.0; sim_run(&s, 6000);                  /* the 0.5 s band average needs about 2.5 s to settle */
    CHECK(s.ended == 1 && fabsf(s.res.over_ml - 0.04f) < 0.002f, "over: release bolus counted in full after a gap (%.4f mL)", s.res.over_ml);
    CHECK(s.res.pass == 0, "over: 3 s gap fails norepinephrine (gap %.2f s)", s.res.gap_s);

    /* two bursts in one episode, separated by a gap, add up */
    sim_t t; sim_init(&t, INSULIN, LF_SUP_DRUG, 0.0);
    sim_run(&t, 2000);
    lf_ledger_ep_start(&t.c, &t.L, LF_FAULT_OCCLUDE, t.in.now_us, INSULIN, LF_SUP_DRUG);
    t.flow = 3.0 + 0.03 * 3600.0 / 0.2; sim_run(&t, 200);   /* 0.03 mL */
    t.flow = 0; sim_run(&t, 1000);
    t.flow = 3.0 + 0.03 * 3600.0 / 0.2; sim_run(&t, 200);   /* another 0.03 mL */
    t.flow = 3.0; sim_run(&t, 6000);
    CHECK(t.ended == 1 && fabsf(t.res.over_ml - 0.06f) < 0.003f, "over: two 0.03 mL bursts score %.4f mL", t.res.over_ml);
    CHECK(t.res.pass == 0, "over: 0.06 mL fails the 0.05 mL insulin budget");

    /* a trip with no injected fault keeps the excess that caused it */
    sim_t a; sim_init(&a, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&a, 2000);
    a.flow = 50.0; int fl = 0, ms2 = 0;
    while (ms2 < 1000 && !((fl = sim_run(&a, 5)) & LF_LG_OVERRATE)) ms2 += 5;
    a.in.latch = 1; a.flow = 0; lf_ledger_mark_trip(&a.c, &a.L, a.in.now_us, NOREPI, LF_SUP_DRUG);
    CHECK(a.L.ep_over_ml > 0.0008f, "over: spontaneous over-rate trip keeps the excess before it (%.4f mL)", a.L.ep_over_ml);

    /* operator bolus on a stopped pump is intended delivery */
    sim_t b; sim_init(&b, DEXMED, LF_SUP_DRUG, 0.0);
    b.in.running = 0; b.flow = 0; sim_run(&b, 1000);
    b.in.bolus = 1; b.flow = lf_drugs[DEXMED].bolus_ml_h; sim_run(&b, 3000);
    CHECK(!(b.flags_or & LF_LG_OVERRATE), "cap: bolus on a stopped pump does not trip");
}

static void test_ep_start_resets(void)
{
    /* a fault during long normal running must not close after 0.5 s on the old ok timer */
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 5000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_CPU_HOG, s.in.now_us, NOREPI, LF_SUP_DRUG);
    sim_run(&s, 1000);
    CHECK(s.ended == 0, "episode: still open 1 s after a fault with normal flow");
    sim_run(&s, 1500);
    CHECK(s.ended == 1 && s.res.pass == 1, "episode: closes after 2 s back in band and passes");
    /* drug and mode are taken at the start of the episode */
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_KILL_GATEWAY, s.in.now_us, NOREPI, LF_SUP_DRUG);
    s.in.drug = INSULIN; s.in.sup_mode = LF_SUP_STOP;
    sim_run(&s, 2600);
    CHECK(s.ended == 2 && s.res.drug == NOREPI && s.res.mode == LF_SUP_DRUG, "episode: drug and mode snapshot at start");
    /* trip without a fault after an earlier episode: trip time does not underflow */
    lf_ledger_mark_trip(&s.c, &s.L, s.in.now_us, NOREPI, LF_SUP_DRUG);
    sim_run(&s, 2600);
    CHECK(s.ended == 3 && s.res.trip_ms == 0, "episode: anonymous trip records 0 ms (%u)", s.res.trip_ms);
}

static void test_reasons(void)
{
    CHECK(lf_ledger_reason(NOREPI, LF_FAULT_KILL_CTL, 0.05f, 0.0f, 10, 0, 0, 0) == LF_RS_NONE, "REASON: a pass has no reason");
    CHECK(lf_ledger_reason(NOREPI, LF_FAULT_OCCLUDE, 3.1f, 0.0f, 0xffffffffu, 0, 0, 0) == LF_RS_GAP_OVER, "REASON: 3.1 s without norepinephrine is gap over");
    CHECK(lf_ledger_reason(INSULIN, LF_FAULT_BOUNCE, 0.0f, 0.07f, 0xffffffffu, 0, 1, 0) == LF_RS_OVER_OVER, "REASON: 0.07 mL insulin is over the 0.05 mL budget");
    CHECK(lf_ledger_reason(INSULIN, LF_FAULT_KILL_CTL, 0.0f, 0.0f, 150, 0, 1, 0) == LF_RS_LATCH_SLOW, "REASON: insulin valve closed after 150 ms is latch slow");
    CHECK(lf_ledger_reason(INSULIN, LF_FAULT_KILL_SAFETY, 0.0f, 0.0f, 150, 0, 1, 0) == LF_RS_LATCH_SLOW, "REASON: supervisor loss uses the same 100 ms rule");
    CHECK(lf_ledger_reason(INSULIN, LF_FAULT_OCCLUDE, 0.0f, 0.0f, 0xffffffffu, 1, 0, 0) == LF_RS_TIMEOUT, "REASON: released and never back in band is timeout");
    CHECK(lf_ledger_reason(INSULIN, LF_FAULT_OCCLUDE, 0.0f, 0.0f, 0xffffffffu, 1, 0, 1) == LF_RS_TIMING_TRIP, "REASON: a trip after the release is a timing trip");
    CHECK(lf_ledger_reason(NOREPI, 0, 0.5f, 0.0f, 20, 1, 0, 0) == LF_RS_TIMING_TRIP, "REASON: an episode without a fault is a timing trip");
}

static void test_storm(void)
{
    lf_storm_t st; lf_storm_clear(&st);
    const uint64_t S = 1000000ull;
    int on = 0;
    for (int k = 0; k < 3; k++) on |= lf_storm_restart(&st, (uint64_t)(k * 10) * S);
    CHECK(on == 0 && !st.active, "storm: 3 restarts in 60 s keep automatic resumption");
    CHECK(lf_storm_restart(&st, 35 * S) == 1 && st.active, "storm: the 4th restart within 60 s holds every drug");
    lf_storm_clear(&st);
    for (int k = 0; k < 4; k++) lf_storm_restart(&st, (uint64_t)(k * 25) * S);
    CHECK(!st.active, "storm: 4 restarts spread over 75 s do not trip the cap");
    lf_storm_clear(&st);
    CHECK(lf_storm_episode(&st, 1 * S, NOREPI, 0.9f, 0.0f) == 0, "storm: one 0.9 s gap is inside 3 x 1.0 s");
    CHECK(lf_storm_episode(&st, 2 * S, NOREPI, 0.9f, 0.0f) == 0, "storm: 1.8 s total still inside");
    CHECK(lf_storm_episode(&st, 3 * S, NOREPI, 1.5f, 0.0f) == 1, "storm: 3.3 s of norepinephrine gap in 10 min holds");
    lf_storm_clear(&st);
    CHECK(lf_storm_episode(&st, 1 * S, INSULIN, 20.0f, 0.0f) == 0, "storm: insulin gap is expected and not counted");
    lf_storm_episode(&st, 2 * S, INSULIN, 0.0f, 0.08f);
    lf_storm_episode(&st, 3 * S, INSULIN, 0.0f, 0.08f);
    CHECK(st.active, "storm: insulin over-delivery 0.16 mL in 10 min (over 3 x 0.05) holds");
    lf_storm_clear(&st);
    lf_storm_episode(&st, 1 * S, NOREPI, 2.0f, 0.0f);
    CHECK(lf_storm_episode(&st, 700 * S, NOREPI, 2.0f, 0.0f) == 0, "storm: gaps 11 min apart are not summed");
}

static void test_crc(void)
{
    lf_ctl_state_t c; memset(&c, 0, sizeof(c));
    c.integ = 0.12f; c.rate_set = 5.0f; c.running = 1; c.mode = LF_MODE_RUN;
    lf_ctl_seal(&c);
    CHECK(lf_ctl_valid(&c), "crc: a sealed block is valid");
    uint32_t seq = c.seq;
    c.integ = 900.0f;
    CHECK(!lf_ctl_valid(&c), "crc: a corrupted integrator is detected");
    lf_ctl_seal(&c);
    CHECK(lf_ctl_valid(&c) && c.seq == seq + 1, "crc: resealing bumps the sequence");
    c.rate_set = 50.0f;
    CHECK(!lf_ctl_valid(&c), "crc: a corrupted rate is detected");
    lf_ctl_state_t z; memset(&z, 0, sizeof(z));
    CHECK(!lf_ctl_valid(&z), "crc: an all-zero block is not trusted");
    CHECK(lf_crc32("123456789", 9) == 0xcbf43926u, "crc: IEEE check value");
}

static void test_audit_fixes(void)
{
    CHECK(lf_ack_accept(1, 0, 5, 5) == 1, "ACK: the open hold's generation is accepted");
    CHECK(lf_ack_accept(1, 0, 4, 5) == 0, "ACK: an older generation is refused");
    CHECK(lf_ack_accept(1, 1, 5, 5) == 0, "ACK: refused while the controller is recovering");
    CHECK(lf_ack_accept(0, 0, 5, 5) == 0, "ACK: refused when no hold is open");
    CHECK(lf_ack_accept(1, 0, 0, 5) == 0, "ACK: generation 0 never matches");
    CHECK(lf_bolus_rate(DEXMED) > 0.0f && lf_bolus_rate(NOREPI) == 0.0f, "BOLUS: only dexmedetomidine has a bolus rate; a bolus on another drug ends");
    CHECK(lf_trip_holds(LF_SUP_NONE, INSULIN) == 0 && lf_trip_holds(LF_SUP_NONE, NOREPI) == 0, "NONE: no supervisor, no hold");
    CHECK(lf_ledger_score(INSULIN, LF_FAULT_KILL_SAFETY, 0.0f, 0.0f, 0xffffffffu, 0, 0) == 0, "KILL_SAFETY: no valve closure is no pass for a HOLD drug");
    CHECK(lf_ledger_score(INSULIN, 0, 0.0f, 0.0f, 0xffffffffu, 0, 1) == 0, "spontaneous trip (no injected fault) fails for a HOLD drug");
    CHECK(lf_ledger_score(NOREPI, 0, 0.0f, 0.0f, 0xffffffffu, 0, 0) == 0, "spontaneous trip (no injected fault) fails for a RESUME drug");
    CHECK(lf_ledger_score(INSULIN, LF_FAULT_KILL_SAFETY, 0.0f, 0.0f, 40, 0, 1) == 1, "KILL_SAFETY: valve closed in 40 ms passes");
    for (int d = 0; d < LF_NDRUGS; d++)
        CHECK(lf_drugs[d].max_rate_ml_h >= lf_drugs[d].rate_ml_h, "LIB: %s order is inside its max rate", lf_drugs[d].name);

    /* rogue latch passes only with the pump driver's refusal; a watchdog trip during an occlusion is spurious */
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 3000);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_ROGUE_LATCH, s.in.now_us, NOREPI, LF_SUP_DRUG);
    sim_run(&s, 3500);
    CHECK(s.ended == 1 && s.res.pass == 0 && s.res.reason == LF_RS_POLICY_HOLE, "ROGUE: no policy block seen fails");
    sim_t t; sim_init(&t, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&t, 3000);
    lf_ledger_ep_start(&t.c, &t.L, LF_FAULT_ROGUE_LATCH, t.in.now_us, NOREPI, LF_SUP_DRUG);
    lf_ledger_note_block(&t.c);
    sim_run(&t, 3500);
    CHECK(t.ended == 1 && t.res.pass == 1, "ROGUE: refusal seen passes");
    sim_t u; sim_init(&u, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&u, 3000);
    lf_ledger_ep_start(&u.c, &u.L, LF_FAULT_OCCLUDE, u.in.now_us, NOREPI, LF_SUP_DRUG);
    lf_ledger_note_wd(&u.c);
    sim_run(&u, 3500);
    CHECK(u.ended == 1 && u.res.pass == 0 && u.res.reason == LF_RS_TIMING_TRIP, "SPURIOUS: a watchdog trip during an occlusion scores as timing trip");
}

/* the controller's run flag feeds the cap: toggling it must not hold the cap off */
static void test_grace_limit(void)
{
    sim_t s; sim_init(&s, NOREPI, LF_SUP_DRUG, 0.0);
    sim_run(&s, 3000);
    s.flow = 60.0f;                                   /* far above 3 x the order */
    int tripped = 0;
    for (int i = 0; i < 20 && !tripped; i++) {
        s.in.running = !s.in.running;                 /* new "legitimate change" every 300 ms */
        tripped = (sim_run(&s, 300) & LF_LG_OVERRATE) != 0;
    }
    CHECK(tripped, "CAP: toggling the run flag every 300 ms does not keep the rate cap off");
    CHECK(lf_hold_may_release(1, 0, 0, 0) == 0, "GEN: hold generation 0 never releases");
}

/* hold generation across a trip: a RESUME drug with an open hold (repeated-fault or over-rate hold) */
typedef struct { int hold; uint32_t gen, ack; } hm_t;
static void hm_trip(hm_t *m, int resume_ok, int fixed)
{
    if (fixed ? lf_hold_new_gen(m->hold, resume_ok) : !resume_ok) { m->ack = 0; m->gen++; if (!m->gen) m->gen = 1; m->hold = 1; }
}
static void test_hold_generation(void)
{
    for (int fixed = 0; fixed <= 1; fixed++) {
        hm_t m = { 1, 5, 0 };
        CHECK(lf_ack_accept(m.hold, 0, 5, m.gen) == 1, "GEN: ack of the open hold is accepted while healthy");
        m.ack = 5;                                    /* accepted, release is one tick away */
        hm_trip(&m, 1, fixed);                        /* controller dies or the dead-man fires in that tick */
        int leak = lf_hold_may_release(m.hold, 0, m.ack, m.gen);
        if (fixed) CHECK(leak == 0, "GEN: a trip during an open hold voids an earlier acknowledge (RESUME drug)");
        else CHECK(leak == 1, "GEN: old rule reproduced: the valve would open without the nurse seeing the trip");
        if (fixed) CHECK(m.gen == 6, "GEN: the trip started generation 6 (%u)", m.gen);
    }
    CHECK(lf_ack_accept(1, 0, 0, 0) == 0, "GEN: generation 0 is never accepted");
    CHECK(lf_ack_accept(1, 1, 3, 3) == 0, "GEN: no acknowledge while the controller is recovering");
    CHECK(lf_hold_new_gen(0, 1) == 0, "GEN: a RESUME trip without a hold opens none");
    CHECK(lf_hold_new_gen(0, 0) == 1, "GEN: a HOLD trip opens one");
    /* the rogue_latch evidence is per episode: opening a new one clears the old flag */
    sim_t s; sim_init(&s, INSULIN, LF_SUP_DRUG, 0.0);
    lf_ledger_note_block(&s.c);
    lf_ledger_ep_start(&s.c, &s.L, LF_FAULT_ROGUE_LATCH, s.in.now_us, INSULIN, LF_SUP_DRUG);
    CHECK(s.c.ep_block == 0, "GEN: block evidence of an earlier episode does not count for the next");
}

int main(void)
{
    test_hold_generation();
    test_grace_limit();
    test_resume_pass();
    test_hold_latched();
    test_timeout_fail();
    test_audit_fixes();
    test_refill();
    test_precision();
    test_cap();
    test_over_floor();
    test_ep_start_resets();
    test_reasons();
    test_storm();
    test_crc();
    printf("\n%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
