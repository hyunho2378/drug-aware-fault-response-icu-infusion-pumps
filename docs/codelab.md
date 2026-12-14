# Codelab: build a drug-aware watchdog on QNX in 30 minutes

You will build the core of Drug-Aware Fault Response for ICU Infusion Pumps: a supervisor process that notices a dead or frozen pump controller within 35 ms, closes the valve, restarts the controller, and then decides from the drug whether to reopen the valve on its own or wait for a nurse.

Every excerpt below is from this repository, shortened only where marked with `...`.

**You need**: QNX SDP 8.0 (`source ~/qnx800/qnxsdp-env.sh`), a QNX 8.0 target (QEMU image from `scripts/mkimage.sh` works), and a C compiler on your host for the unit tests.

**You will use**: pulses, fixed-priority channels, `name_attach`, a resource manager with devctl, `spawn` and `waitpid` in a helper thread, POSIX timers that deliver pulses, and two shared-memory blocks, one owned by the supervisor and one by the controller.

## Step 1 (3 min): put the decision in a table

Start with data, not code. Each drug carries two budgets and one policy. [`src/common/lf_drugs.h`](../src/common/lf_drugs.h):

```c
enum { LF_POL_RESUME = 0, LF_POL_HOLD = 1 };

typedef struct {
    const char *name;
    float rate_ml_h;
    float half_life_s;
    float gap_budget_s;
    float over_budget_ml;
    int   policy;
    float cap_x;             /* rate cap: measured flow above order x cap trips */
} lf_drug_t;

static const lf_drug_t lf_drugs[] = {
    { "Norepinephrine",   5.0f, 150.0f,  1.0f, 0.10f, LF_POL_RESUME, 1.5f },
    ...
    { "Insulin",          3.0f, 300.0f, 30.0f, 0.05f, LF_POL_HOLD,   1.3f },
    ...
};
```

The whole policy then fits in one line. [`src/common/lf_ledger.c`](../src/common/lf_ledger.c):

```c
int lf_trip_holds(int sup_mode, int drug)
{
    return !(sup_mode == LF_SUP_DRUG && drug_of(drug)->policy == LF_POL_RESUME);
}
```

A trip holds the valve unless the supervisor is in drug-aware mode and the drug is a Resume drug. Stop mode (the conventional pump) holds every drug.

## Step 2 (5 min): make the valve a device with one writer

The pump hardware is a resource manager at `/dev/infusion/pump`. Give every actuator its own devctl code, so you can reason about who can touch what. [`src/plant/plant.c`](../src/plant/plant.c):

```c
    /* one field per command: the fault injector can kink the tube but has no way to touch the latch */
    case LF_DCMD_LATCH: {
        uint8_t v = *(uint8_t *)data;
        pthread_mutex_lock(&g_mtx);
        g_st.latch = v ? 1 : 0;
        if (g_st.latch)
            g_st.motor = 0.0f;
        pthread_mutex_unlock(&g_mtx);
        break;
    }
```

The motor command is clamped by the latch in the same handler, so a closed valve wins over any controller output:

```c
    case LF_DCMD_MOTOR: {
        float m = lf_clampf(*(float *)data, 0.0f, 1.0f);
        pthread_mutex_lock(&g_mtx);
        g_st.motor = g_st.latch ? 0.0f : m;
        pthread_mutex_unlock(&g_mtx);
        break;
    }
```

The supervisor is the only process that sends LATCH. [`src/safety/safety.c`](../src/safety/safety.c):

```c
#define LF_DCMD_LATCH  __DIOT(_DCMD_MISC, LF_DCMD_LATCH_NR, uint8_t)
...
        if (devctl(g_pump_fd, LF_DCMD_LATCH, &v, sizeof(v), NULL) == EOK)
            return 0;
        pump_reset();
```

## Step 3 (5 min): a supervisor channel that cannot be dragged down

On QNX a server thread normally inherits the priority of the client whose message or pulse it receives. That is usually what you want, and it is exactly what you do not want in a watchdog: a starved controller would pull the supervisor down with it. Create the channel with `_NTO_CHF_FIXED_PRIORITY`:

```c
    int safety_chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT | _NTO_CHF_UNBLOCK | _NTO_CHF_FIXED_PRIORITY);
    if (safety_chid < 0) { perror("inf-safety: ChannelCreate"); return 1; }
    dispatch_t *safety_dpp = dispatch_create_channel(safety_chid, DISPATCH_FLAG_NOLOCK);
    if (!safety_dpp) { perror("inf-safety: dispatch_create_channel"); return 1; }
    name_attach_t *att = name_attach(safety_dpp, LF_NAME_SAFETY, 0);
```

Give the supervisor its own clock: a POSIX timer that delivers a pulse at the supervisor's priority.

```c
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, LF_PRIO_SAFETY, LF_PULSE_TICK, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) != 0) { perror("inf-safety: timer_create"); return 1; }
```

## Step 4 (4 min): heartbeat from the controller

At the end of every 10 ms control step the controller sends a pulse. Send it at the controller's own priority (-1): a non-root process may not raise a pulse above itself. The supervisor's channel is created with `_NTO_CHF_FIXED_PRIORITY`, so the thread that receives the pulse runs at 58 whoever sends it. [`src/ctl/ctl.c`](../src/ctl/ctl.c):

```c
    /* heartbeat to the supervisor, carrying a sequence number */
    if (g_safety_coid >= 0)
        MsgSendPulse(g_safety_coid, -1, LF_PULSE_HEARTBEAT, ++g_hb_seq);   /* -1: the sender's own priority */
```

The controller's own tick is a timer pulse too, with the controller's priority set on the pulse:

```c
    SIGEV_PULSE_INIT(&ev, g_tick_coid, prio, LF_PULSE_TICK, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &g_tick_timer) != 0) { perror("inf-ctl: timer_create"); return -1; }
```

## Step 5 (5 min): trip and restart

On every supervisor tick, check the time since the last heartbeat. [`src/safety/safety.c`](../src/safety/safety.c):

```c
    if (g_shm->sup_mode != LF_SUP_NONE && g_state == 0 && g_shm->procs[LF_P_CTL].alive && g_last_hb_us &&
        now - g_last_hb_us > LF_HB_TIMEOUT_US) {
        lf_event(g_shm, LF_EV_HB_LOST, LF_P_CTL, (int32_t)(now - g_last_hb_us), 0);
        trip("heartbeat lost", 0);
    }
```

The trip closes the valve first, kills a frozen controller, applies the drug policy and spawns a new controller:

```c
static void trip(const char *why, int ctl_dead)
{
    uint64_t t = lf_now_us();
    int latched = pump_latch(1) == 0;
    ...
    pid_t old_pid = 0;
    if (!ctl_dead && p->pid > 0) {
        kill(p->pid, SIGKILL);
        old_pid = p->pid;            /* a helper thread waits for it to disappear, this loop never blocks */
    }
    p->alive = 0;
    if (lf_hold_new_gen(g_hold, resume_allowed())) {   /* a HOLD drug, or a hold that is already open */
        g_shm->ctl.alarm = LF_ALARM_WATCHDOG;    /* the controller block is the supervisor's to write only while the controller is dead */
        g_shm->ctl.mode = LF_MODE_ALARM;
        hold_start(LF_ALARM_WATCHDOG);
    }
    ...
    start_child(c, old_pid);          /* sets a request flag and posts a semaphore; the helper thread calls spawn() */
}
```

A controller that crashes is reported through `waitpid` even sooner than the 35 ms timeout, which is why the experiment shows a median latch time of 0 ms for a killed controller and 29 ms for a frozen one.

## Step 6 (4 min): reopen only when the drug allows it

When the new controller has sent READY and 5 clean heartbeats, the supervisor decides:

```c
            case LF_PULSE_HEARTBEAT: {
                ...
                if (g_state == 1 && g_ready_seen && g_shm->procs[LF_P_CTL].alive && ++g_hb_clean >= 5) {
                    g_state = 0;
                    ...
                    if (!g_shm->sup_hold) {
                        /* RESUME drug: the controller kept its state and dosing goes on */
                        if (pump_latch(0) == 0)
                            lf_event(g_shm, LF_EV_LATCH_RELEASE, LF_P_SAFETY, 0, 0);
                    } else {
                        logf_("controller recovered in %u ms, valve stays latched until acknowledged", ...);
                    }
                }
```

For a held line the valve opens only when the nurse acknowledges this exact hold:

```c
int lf_hold_may_release(int sup_hold, int recovering, uint32_t ack_gen, uint32_t hold_gen)
{
    return sup_hold && !recovering && ack_gen == hold_gen;
}
```

## Step 7 (2 min): score it

Decide in code what "correct" means, so every fault gets a verdict. [`src/common/lf_ledger.c`](../src/common/lf_ledger.c):

```c
uint8_t lf_ledger_score(int drug, int fault, float gap_s, float over_ml, uint32_t trip_ms, int timed_out, int held)
{
    const lf_drug_t *d = drug_of(drug);
    if (d->policy == LF_POL_RESUME)
        return (!timed_out && gap_s <= d->gap_budget_s && over_ml <= d->over_budget_ml) ? 1 : 0;
    int ctl_fault = fault == LF_FAULT_KILL_CTL || fault == LF_FAULT_HANG_CTL;
    if (over_ml > d->over_budget_ml) return 0;
    if (ctl_fault && trip_ms > 100) return 0;
    if (timed_out && !held) return 0;
    return 1;
}
```

The ledger has no QNX headers, so you can test it on your laptop:

```sh
make test
```

## Step 8 (2 min): break it on purpose

Build, boot and open the dashboard (README, Quick start). Then:

```sh
B=http://127.0.0.1:8080
curl -X POST "$B/api/cmd?type=drug&value=0"      # Norepinephrine, Resume
curl -X POST "$B/api/fault?type=kill_ctl"         # valve latches, controller restarts, flow resumes
curl -X POST "$B/api/cmd?type=drug&value=3"      # Insulin, Hold
curl -X POST "$B/api/fault?type=kill_ctl"         # valve latches and stays latched
curl -X POST "$B/api/cmd?type=start"              # refused (status -16) until acknowledged
curl -X POST "$B/api/cmd?type=ack"                # valve opens, infusion continues
curl "$B/api/report.csv"                          # one scored row per fault
```

`tests/hold_proof.sh` runs the same sequence and logs the latch every second.

## Where to go next

- Run the full comparison: `tests/fault_suite.sh 20` (3 supervisor modes x 2 drugs x 8 faults).
- Add a drug: one row in `lf_drugs.h` and the same row in `ui/src/lib/drugs.js`.
- Read [DESIGN.md](DESIGN.md) for the rate cap and the dose ledger.
