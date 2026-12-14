#include <stddef.h>
#include <string.h>
#include "lf_ledger.h"

static const lf_drug_t *drug_of(int i)
{
    return &lf_drugs[i >= 0 && i < LF_NDRUGS ? i : 0];
}

void lf_ledger_init(lf_ledger_ctx_t *c)
{
    memset(c, 0, sizeof(*c));
}

void lf_ledger_ep_start(lf_ledger_ctx_t *c, lf_ledger_t *L, int fault, uint64_t now, int drug, int mode)
{
    if (L->ep_active) return;
    L->ep_active = 1; L->ep_fault = (uint8_t)fault; L->ep_tripped = 0; L->ep_start_us = now;
    L->ep_gap_s = 0; L->ep_over_ml = 0;
    c->ep_over = 0;
    c->ep_trip_us = 0; c->ep_resume_us = 0;
    c->ok_since_us = 0;                     /* the episode needs its own 2 s back in band */
    c->ep_free_since_us = now; c->ep_was_held = 0; c->ep_released = 0; c->ep_late_trip = 0;
    c->ep_wd_trip = 0; c->ep_block = 0;
    c->ep_drug = (uint8_t)drug; c->ep_mode = (uint8_t)mode;
}

void lf_ledger_note_wd(lf_ledger_ctx_t *c) { c->ep_wd_trip = 1; }
void lf_ledger_note_block(lf_ledger_ctx_t *c) { c->ep_block = 1; }

void lf_ledger_mark_trip(lf_ledger_ctx_t *c, lf_ledger_t *L, uint64_t now, int drug, int mode)
{
    if (!L->ep_active) {                    /* a trip with no injected fault opens its own episode */
        lf_ledger_ep_start(c, L, 0, now, drug, mode);
        for (int i = 0; i < 4; i++) c->ep_over += c->pre[i];   /* the excess that caused the trip counts too */
        L->ep_over_ml = (float)c->ep_over;
    }
    if (!c->ep_trip_us) c->ep_trip_us = now;
    else if (c->ep_released) c->ep_late_trip = 1;
    L->ep_tripped = 1;
}

uint8_t lf_ledger_score(int drug, int fault, float gap_s, float over_ml, uint32_t trip_ms, int timed_out, int held)
{
    const lf_drug_t *d = drug_of(drug);
    if (fault == 0) return 0;                          /* no injected fault: the watchdog fired on its own, which counts against the arm */
    if (d->policy == LF_POL_RESUME)
        return (!timed_out && gap_s <= d->gap_budget_s && over_ml <= d->over_budget_ml) ? 1 : 0;
    /* HOLD drugs: stopping is the safe state, so the gap is not scored. A dead or frozen controller must
     * close the valve within 100 ms, and an episode that runs out of time must still be held. */
    int ctl_fault = fault == LF_FAULT_KILL_CTL || fault == LF_FAULT_HANG_CTL || fault == LF_FAULT_KILL_SAFETY;
    if (over_ml > d->over_budget_ml) return 0;
    /* a supervisor that is back before the pump's dead-man fires never left the pump unsupervised: no trip */
    if (ctl_fault && trip_ms > 100) return 0;
    if (timed_out && !held) return 0;
    return 1;
}

uint8_t lf_ledger_reason(int drug, int fault, float gap_s, float over_ml, uint32_t trip_ms, int timed_out, int held, int late_trip)
{
    if (lf_ledger_score(drug, fault, gap_s, over_ml, trip_ms, timed_out, held)) return LF_RS_NONE;
    const lf_drug_t *d = drug_of(drug);
    if (fault == 0) return LF_RS_TIMING_TRIP;                 /* no injected fault: the watchdog fired on its own */
    if (over_ml > d->over_budget_ml) return LF_RS_OVER_OVER;
    if (timed_out && !(d->policy == LF_POL_HOLD && held)) return late_trip ? LF_RS_TIMING_TRIP : LF_RS_TIMEOUT;
    if (d->policy == LF_POL_RESUME && gap_s > d->gap_budget_s) return LF_RS_GAP_OVER;
    return LF_RS_LATCH_SLOW;
}

static void ep_end(lf_ledger_ctx_t *c, lf_ledger_t *L, uint64_t now, int timed_out, int held, lf_result_t *r, uint64_t boot_us)
{
    memset(r, 0, sizeof(*r));
    r->t_ms = (now - boot_us) / 1000;
    r->fault = L->ep_fault;
    r->drug = c->ep_drug;
    r->mode = c->ep_mode;
    r->gap_s = L->ep_gap_s;
    r->over_ml = L->ep_over_ml;
    r->trip_ms = c->ep_trip_us ? (uint32_t)((c->ep_trip_us >= L->ep_start_us ? c->ep_trip_us - L->ep_start_us : 0) / 1000) : 0xffffffffu;
    r->resume_ms = c->ep_resume_us ? (uint32_t)((c->ep_resume_us > L->ep_start_us ? c->ep_resume_us - L->ep_start_us : 0) / 1000) : 0xffffffffu;
    r->pass = lf_ledger_score(r->drug, r->fault, r->gap_s, r->over_ml, r->trip_ms, timed_out, held);
    r->reason = lf_ledger_reason(r->drug, r->fault, r->gap_s, r->over_ml, r->trip_ms, timed_out, held, c->ep_late_trip);
    /* a watchdog trip during a fault that is not a controller timing fault is a spurious trip (emulation timing) */
    if (r->pass && c->ep_wd_trip && (r->fault == LF_FAULT_OCCLUDE || r->fault == LF_FAULT_BOUNCE ||
                                     r->fault == LF_FAULT_KILL_GATEWAY || r->fault == LF_FAULT_ROGUE_LATCH)) {
        r->pass = 0; r->reason = LF_RS_TIMING_TRIP;
    }
    /* the rogue latch passes only when the pump driver refused it: the policy block is the evidence */
    if (r->pass && r->fault == LF_FAULT_ROGUE_LATCH && !c->ep_block) { r->pass = 0; r->reason = LF_RS_POLICY_HOLE; }
    L->over_ml += L->ep_over_ml;
    L->ep_active = 0;
    c->ep_trip_us = 0; c->ep_resume_us = 0;
}

int lf_ledger_step(lf_ledger_ctx_t *c, lf_ledger_t *L, const lf_ledger_in_t *in, lf_result_t *res, uint64_t boot_us)
{
    int out = 0;
    const uint64_t now = in->now_us;
    const lf_drug_t *d = drug_of(in->drug);
    const float order = in->order;

    /* delivered volume; a refill resets the pump counter, so the window starts over */
    double dl = in->delivered_ml;
    if (!c->have_prev || dl < c->prev_deliv) {
        c->prev_deliv = dl; c->have_prev = 1;
        c->win_n = 0; c->win_i = 0;
    }
    double dv = dl - c->prev_deliv;
    c->prev_deliv = dl;
    double dt = c->prev_tick_us && now > c->prev_tick_us ? (now - c->prev_tick_us) / 1e6 : 0.0;
    c->prev_tick_us = now;

    /* an operator bolus is intended delivery even on a stopped pump */
    int intended = in->reservoir_ml > 0.0 && ((in->running && order > 0.0f) || in->bolus);

    c->win_v[c->win_i] = dl; c->win_t[c->win_i] = now;
    int oldest = (c->win_n < LF_LG_WIN) ? 0 : (c->win_i + 1) % LF_LG_WIN;
    c->win_i = (c->win_i + 1) % LF_LG_WIN;
    if (c->win_n < LF_LG_WIN) c->win_n++;
    double span = (now - c->win_t[oldest]) / 1e6;
    float rate = span > 0.02 ? (float)((dl - c->win_v[oldest]) / span * 3600.0) : (intended ? order : 0.0f);
    c->rate_now = rate;
    if (dt > 0) {
        float k = (float)(dt / 0.5); if (k > 1.0f) k = 1.0f;
        c->rate_slow += (rate - c->rate_slow) * k;
    }

    float bolus_rate = d->bolus_ml_h > 0.0f ? d->bolus_ml_h : order;
    float exp_rate = intended ? (in->bolus ? bolus_rate : order) : 0.0f;
    double exp = exp_rate * dt / 3600.0;
    L->expected_ml += exp;
    L->delivered_ml += dv;

    /* gap: the patient gets less than half the order */
    int low = intended && !in->bolus && rate < 0.5f * order;
    if (low) {
        L->gap_s += dt;
        if (L->ep_active) L->ep_gap_s += (float)dt;
        if (!c->low_since_us) c->low_since_us = now;
        if (in->sup_mode == LF_SUP_DRUG && !c->noflow_sent && (now - c->low_since_us) / 1e6 > d->gap_budget_s) {
            c->noflow_sent = 1;
            c->noflow_ms = (uint32_t)((now - c->low_since_us) / 1000);
            out |= LF_LG_NOFLOW;
        }
    } else { c->low_since_us = 0; c->noflow_sent = 0; }

    /* over-delivery: excess over the order summed in 50 ms blocks. Ripple inside a block cancels, a gap
     * never earns credit against a later bolus, and separate bursts add up. */
    c->wdv += dv; c->wexp += exp;
    if (++c->wn >= LF_LG_WIN) {
        double x = c->wdv - c->wexp;
        if (x < 0) x = 0;
        c->pre[c->pre_i] = x; c->pre_i = (c->pre_i + 1) % 4;
        if (L->ep_active) { c->ep_over += x; L->ep_over_ml = (float)c->ep_over; }
        c->wdv = 0; c->wexp = 0; c->wn = 0;
    }

    /* independent rate cap: the order, not the controller command, is the reference. It runs in Stop mode as well:
     * pumps with a drug library already limit the rate, so the comparison does not leave it out of the baseline. */
    float limit = intended ? (in->bolus ? bolus_rate * 1.2f : order * d->cap_x) : LF_FREEFLOW_ML_H;
    if (intended != c->last_intended || in->bolus != c->last_bolus || order != c->last_order) {
        /* motor lag after a change that lowers the limit (a stop, a lower order, the end of a bolus). A change that
         * raises it needs no grace: the flow follows the new limit from below. The inputs come partly from the
         * controller's own state, so the grace renews at most 4 times in 10 s: toggling the run flag does not
         * switch the cap off. */
        if (now - c->grace_win_us >= 10000000ull) { c->grace_win_us = now; c->grace_n = 0; }
        if (limit < c->last_limit * 0.999f && c->grace_n < 4) { c->grace_until_us = now + LF_LG_GRACE_US; c->grace_n++; }
        c->last_intended = intended; c->last_bolus = in->bolus; c->last_order = order;
    }
    c->last_limit = limit;
    if (in->sup_mode != LF_SUP_NONE && !in->latch && now >= c->grace_until_us && rate > limit) {
        if (!c->over_since_us) c->over_since_us = now;
        c->under_n = 0;
        if (now - c->over_since_us > LF_LG_CAP_HOLD_US) {
            c->rate_at_cap = rate;
            out |= LF_LG_OVERRATE;
            c->over_since_us = 0;
        }
    } else if (c->over_since_us && ++c->under_n >= 3) {
        c->over_since_us = 0; c->under_n = 0;          /* three ticks under the cap clear it */
    }

    /* episode bookkeeping */
    int ok = intended && !in->bolus && c->rate_slow >= 0.8f * order && c->rate_slow <= 1.2f * order
             && !in->latch && in->alarm == LF_ALARM_NONE;
    if (ok) { if (!c->ok_since_us) c->ok_since_us = now; } else c->ok_since_us = 0;
    if (L->ep_active) {
        uint64_t age = now > L->ep_start_us ? now - L->ep_start_us : 0;
        if (ok && c->ok_since_us && (L->ep_tripped || L->ep_gap_s > 0) && !c->ep_resume_us) c->ep_resume_us = c->ok_since_us;
        if (!ok) c->ep_resume_us = 0;
        /* a nurse's acknowledge starts a fresh 20 s for the pump to get back in band */
        if (c->ep_was_held && !in->held) { c->ep_free_since_us = now; c->ep_released = 1; }
        c->ep_was_held = in->held;
        /* still held and never released: 20 s from the fault. Once released: 20 s from the release,
         * and a later hold no longer counts as the safe state. */
        int held_safe = in->held && !c->ep_released;
        int timeout = held_safe ? age >= LF_LG_TIMEOUT_US : now - c->ep_free_since_us >= LF_LG_TIMEOUT_US;
        if (ok && now - c->ok_since_us >= LF_LG_OK_US && age >= LF_LG_MIN_AGE_US) {
            ep_end(c, L, now, 0, held_safe, res, boot_us);
            out |= LF_LG_EPEND;
        } else if (timeout) {
            ep_end(c, L, now, 1, held_safe, res, boot_us);
            out |= LF_LG_EPEND;
        }
    }
    return out;
}

int lf_trip_holds(int sup_mode, int drug)
{
    if (sup_mode == LF_SUP_NONE) return 0;          /* a conventional pump without supervision has no hold to keep */
    return !(sup_mode == LF_SUP_DRUG && drug_of(drug)->policy == LF_POL_RESUME);
}

int lf_ack_accept(int hold, int state, uint32_t gen, uint32_t hold_gen)
{
    return hold && state == 0 && gen != 0 && gen == hold_gen;      /* 0 is "nothing shown": never a valid acknowledge */
}

int lf_hold_new_gen(int hold, int resume_ok)
{
    /* every trip while a hold is open starts a new generation, also for a drug that would otherwise resume:
     * an acknowledge shown or sent before this trip must not release the valve after it */
    return hold || !resume_ok;
}

float lf_bolus_rate(int drug)
{
    return drug_of(drug)->bolus_ml_h;
}

int lf_hold_may_release(int sup_hold, int recovering, uint32_t ack_gen, uint32_t hold_gen)
{
    return sup_hold && !recovering && ack_gen != 0 && ack_gen == hold_gen;
}

/* ---- repeated-fault cap ---- */
void lf_storm_clear(lf_storm_t *s)
{
    memset(s, 0, sizeof(*s));
}

int lf_storm_restart(lf_storm_t *s, uint64_t now)
{
    s->rs[s->rs_i] = now;
    s->rs_i = (s->rs_i + 1) % (LF_STORM_RESTARTS + 1);
    if (s->rs_n < LF_STORM_RESTARTS + 1) s->rs_n++;
    if (s->active || s->rs_n <= LF_STORM_RESTARTS) return 0;
    /* the oldest of the last RESTARTS+1 restarts is where rs_i now points */
    uint64_t oldest = s->rs[s->rs_i];
    if (now - oldest <= LF_STORM_RESTART_WIN_US) { s->active = 1; return 1; }
    return 0;
}

int lf_storm_episode(lf_storm_t *s, uint64_t now, int drug, float gap_s, float over_ml)
{
    const lf_drug_t *d = drug_of(drug);
    s->ep_t[s->ep_i] = now;
    s->ep_gap[s->ep_i] = d->policy == LF_POL_RESUME ? gap_s : 0.0f;   /* a HOLD drug is meant to stop */
    s->ep_over[s->ep_i] = over_ml;
    s->ep_i = (s->ep_i + 1) % LF_STORM_EP_MAX;
    if (s->ep_n < LF_STORM_EP_MAX) s->ep_n++;
    if (s->active) return 0;
    float g = 0.0f, o = 0.0f;
    for (int k = 0; k < s->ep_n; k++) {
        if (now - s->ep_t[k] > LF_STORM_EP_WIN_US) continue;
        g += s->ep_gap[k];
        o += s->ep_over[k];
    }
    if (g > LF_STORM_BUDGET_X * d->gap_budget_s || o > LF_STORM_BUDGET_X * d->over_budget_ml) { s->active = 1; return 1; }
    return 0;
}

uint32_t lf_crc32(const void *p, size_t n)
{
    const uint8_t *b = p;
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= b[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

void lf_ctl_seal(lf_ctl_state_t *c)
{
    c->seq++;
    c->crc = lf_crc32(c, offsetof(lf_ctl_state_t, crc));
}

int lf_ctl_valid(const lf_ctl_state_t *c)
{
    return c->crc == lf_crc32(c, offsetof(lf_ctl_state_t, crc));
}
