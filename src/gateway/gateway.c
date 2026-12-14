/*
 * inf-gateway: the HTTP and Server-Sent-Events front end.
 *
 * Serves the dashboard (static files), streams telemetry at 20 Hz as SSE,
 * and turns dashboard clicks into QNX messages for the controller and the
 * fault injector. It has the lowest priority in the system and holds no
 * state the pump depends on. Kill it and the pump does not notice.
 *
 * Plain POSIX sockets and pthreads, no external libraries.
 */
#include <arpa/inet.h>
#include <math.h>
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "../common/lf_common.h"
#include "../common/lf_util.h"
#include "../common/lf_drugs.h"

#define LF_DCMD_READ   __DIOF(_DCMD_MISC, LF_DCMD_READ_NR, lf_plant_state_t)
#define LF_DCMD_REFILL __DIOT(_DCMD_MISC, LF_DCMD_REFILL_NR, uint8_t)

#define PORT 8080
#define MAX_CLIENTS 24

static const lf_shm_t *g_shm;      /* controller block, read only */
static const lf_sup_t *g_sup;      /* supervisor block, read only */      /* read only: every change goes to the supervisor as a message */
static const char *g_root = "/opt/infusion/ui";
static volatile int g_clients;
static pthread_mutex_t g_pump_mtx = PTHREAD_MUTEX_INITIALIZER;
static int g_pump_fd = -1;

/* ---------------------------------------------------------------- helpers */
typedef struct { char *p; size_t n, cap; } sbuf_t;

static void sb_init(sbuf_t *b, char *mem, size_t cap) { b->p = mem; b->n = 0; b->cap = cap; b->p[0] = 0; }
static void sb_add(sbuf_t *b, const char *fmt, ...)
{
    if (b->n >= b->cap - 1) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(b->p + b->n, b->cap - b->n, fmt, ap);
    va_end(ap);
    if (k > 0) b->n += ((size_t)k < b->cap - b->n) ? (size_t)k : (b->cap - b->n - 1);
}

static int send_all(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    while (len) {
        ssize_t k = send(fd, p, len, 0);
        if (k < 0) { if (errno == EINTR) continue; return -1; }
        p += k; len -= (size_t)k;
    }
    return 0;
}

static int plant_read(lf_plant_state_t *st)
{
    int rc = -1;
    pthread_mutex_lock(&g_pump_mtx);
    if (g_pump_fd < 0) g_pump_fd = open(LF_PUMP_PATH, O_RDWR);
    if (g_pump_fd >= 0) {
        rc = devctl(g_pump_fd, LF_DCMD_READ, st, sizeof(*st), NULL);
        if (rc != EOK) { close(g_pump_fd); g_pump_fd = -1; rc = -1; }
        else rc = 0;
    }
    pthread_mutex_unlock(&g_pump_mtx);
    return rc;
}

static int plant_refill(void)
{
    lf_plant_state_t st;
    uint8_t v = 1;
    int rc = -1;
    plant_read(&st);                               /* opens the device if needed */
    pthread_mutex_lock(&g_pump_mtx);
    if (g_pump_fd >= 0) rc = devctl(g_pump_fd, LF_DCMD_REFILL, &v, sizeof(v), NULL);
    pthread_mutex_unlock(&g_pump_mtx);
    return rc;
}

/* one coid to the supervisor, kept open; a restarted supervisor gets a new one */
static int gw_send(uint16_t type, uint32_t u, float f, uint64_t h)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static int coid = -1;
    lf_gw_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = type; msg.u = u; msg.f = f; msg.h = h;
    int rc = -ENOENT;
    pthread_mutex_lock(&m);
    for (int tries = 0; tries < 2; tries++) {
        if (coid < 0) coid = name_open(LF_NAME_SAFETY, 0);
        if (coid < 0) break;
        if (MsgSend(coid, &msg, sizeof(msg), NULL, 0) >= 0) { rc = 0; break; }
        rc = -errno;
        name_close(coid);
        coid = -1;
    }
    pthread_mutex_unlock(&m);
    return rc;
}

static int send_msg(const char *name, const void *msg, size_t n, void *rep, size_t rn)
{
    int coid = name_open(name, 0);
    if (coid < 0) return -ENOENT;
    int rc = MsgSend(coid, msg, n, rep, rn);
    name_close(coid);
    return rc < 0 ? -errno : 0;
}

/* ------------------------------------------------------------ JSON output */
static void json_state(sbuf_t *b, uint64_t *sample_cursor, uint64_t *event_cursor, int max_samples)
{
    lf_plant_state_t ps;
    int have_plant = plant_read(&ps) == 0;

    uint64_t head = __atomic_load_n(&g_shm->sample_head, __ATOMIC_ACQUIRE);
    uint64_t from = *sample_cursor;
    if (head - from > (uint64_t)max_samples) from = head - (uint64_t)max_samples;
    if (head - from > LF_RING - 8) from = head - (LF_RING - 8);

    sb_add(b, "{\"up_ms\":%llu,\"samples\":[", (unsigned long long)((lf_now_us() - g_sup->boot_us) / 1000));
    for (uint64_t i = from; i < head; i++) {
        const lf_sample_t *s = &g_shm->samples[i % LF_RING];
        sb_add(b, "%s[%llu,%.1f,%.1f,%.1f,%.3f,%u,%d,%u,%u,%u,%u]", i == from ? "" : ",",
               (unsigned long long)(s->t_us / 1000), s->flow_set, s->flow_meas, s->pressure, s->motor,
               s->cycle_us, s->jitter_us, s->mode, s->alarm, s->latch, s->sched);
    }
    *sample_cursor = head;

    sb_add(b, "],\"plant\":");
    if (have_plant)
        sb_add(b, "{\"reservoir\":%.2f,\"delivered\":%.3f,\"latch\":%u,\"occluded\":%u,\"motor\":%.3f,\"deadman\":%u,\"deadman_count\":%u,\"deadman_gap_us\":%u,\"denied\":%u}",
               ps.reservoir_ml, ps.delivered_ml, ps.latch, ps.occluded, ps.motor, ps.deadman, ps.deadman_count, ps.deadman_gap_us, ps.denied);
    else
        sb_add(b, "null");

    const lf_ctl_state_t *c = &g_shm->ctl;
    sb_add(b, ",\"ctl\":{\"rate\":%.1f,\"mode\":%u,\"alarm\":%u,\"sched\":%u,\"running\":%u,\"boots\":%u,\"bolus\":%.3f}",
           c->rate_set, c->mode, c->alarm, c->sched, c->running, c->boots, c->bolus_left_ml);
    sb_add(b, ",\"stat\":{\"cycles\":%u,\"dmiss\":%u,\"jmiss\":%u,\"trips\":%u,\"trip_us\":%u,\"recover_ms\":%u,\"hb_gap\":%u,\"stalls\":%u,\"storm\":%u,\"storm_count\":%u,\"shm_bad\":%u,\"hold\":%u,\"hold_gen\":%u}",
           g_shm->cycles_total, g_shm->deadline_misses, g_shm->jitter_misses, g_sup->trips,
           g_sup->last_trip_us, g_sup->last_recover_ms, g_sup->hb_last_gap_us, g_sup->stalls,
           (unsigned)g_sup->storm, g_sup->storm_count, g_sup->shm_bad,
           (unsigned)__atomic_load_n(&g_sup->sup_hold, __ATOMIC_ACQUIRE), __atomic_load_n(&g_sup->sup_hold_gen, __ATOMIC_ACQUIRE));

    sb_add(b, ",\"procs\":[");
    int first = 1;
    for (int i = 0; i < LF_MAX_PROCS; i++) {
        const lf_proc_t *p = &g_sup->procs[i];
        if (!p->name[0]) continue;
        sb_add(b, "%s{\"i\":%d,\"n\":\"%s\",\"pid\":%d,\"alive\":%u,\"prio\":%u,\"pol\":%u,\"restarts\":%u,\"since\":%llu}",
               first ? "" : ",", i, p->name, p->pid, p->alive, p->prio, p->policy, p->restarts,
               (unsigned long long)(p->started_us / 1000));
        first = 0;
    }
    sb_add(b, "]");
    {
        int di = g_sup->drug < LF_NDRUGS ? g_sup->drug : 0;
        const lf_drug_t *d = &lf_drugs[di];
        const lf_ledger_t *L = &g_sup->ledger;
        sb_add(b, ",\"drug\":{\"i\":%d,\"name\":\"%s\",\"policy\":%d,\"gap_budget\":%.2f,\"over_budget\":%.3f,\"order\":%.2f}",
               di, d->name, d->policy, d->gap_budget_s, d->over_budget_ml, g_sup->order_rate);
        sb_add(b, ",\"sup_mode\":%u", g_sup->sup_mode);
        sb_add(b, ",\"ledger\":{\"gap_s\":%.3f,\"over_ml\":%.4f,\"ep_active\":%u,\"ep_gap_s\":%.3f,\"ep_over_ml\":%.4f,\"total_expected_ml\":%.4f,\"total_delivered_ml\":%.4f}",
               L->gap_s, L->over_ml, L->ep_active, L->ep_gap_s, L->ep_over_ml, L->expected_ml, L->delivered_ml);
        sb_add(b, ",\"suite\":{\"running\":%u,\"done\":%u,\"total\":%u}", g_sup->suite_running, g_sup->suite_done, g_sup->suite_total);
        sb_add(b, ",\"results\":[");
        uint64_t rh = __atomic_load_n(&g_sup->result_head, __ATOMIC_ACQUIRE);
        uint64_t rf = rh > 16 ? rh - 16 : 0;
        for (uint64_t i = rf; i < rh; i++) {
            const lf_result_t *r = &g_sup->results[i % LF_RESULTS];
            sb_add(b, "%s[%llu,%u,%u,%u,%.3f,%.4f,%d,%d,%u,%u]", i == rf ? "" : ",", (unsigned long long)r->t_ms, r->fault, r->drug,
                   r->mode, r->gap_s, r->over_ml, r->trip_ms == 0xffffffffu ? -1 : (int)r->trip_ms,
                   r->resume_ms == 0xffffffffu ? -1 : (int)r->resume_ms, r->pass, r->reason);
        }
        sb_add(b, "]");
    }
    sb_add(b, ",\"events\":[");
    uint64_t eh = __atomic_load_n(&g_shm->event_head, __ATOMIC_ACQUIRE);
    uint64_t ef = *event_cursor;
    if (eh - ef > 40) ef = eh - 40;
    for (uint64_t i = ef; i < eh; i++) {
        const lf_event_t *e = &g_shm->events[i % LF_EVRING];
        if (__atomic_load_n(&e->seq, __ATOMIC_ACQUIRE) != (uint32_t)(i + 1)) { eh = i; break; }   /* not published yet */
        sb_add(b, "%s[%llu,%u,%u,%d,%d]", i == ef ? "" : ",", (unsigned long long)(e->t_us / 1000), e->code, e->src, e->a, e->b);
    }
    *event_cursor = eh;
    sb_add(b, "]}");
}

/* ------------------------------------------------------------ HTTP layer */
static const char *mime_of(const char *path)
{
    const char *e = strrchr(path, '.');
    if (!e) return "application/octet-stream";
    if (!strcmp(e, ".html")) return "text/html; charset=utf-8";
    if (!strcmp(e, ".js")) return "text/javascript; charset=utf-8";
    if (!strcmp(e, ".css")) return "text/css; charset=utf-8";
    if (!strcmp(e, ".svg")) return "image/svg+xml";
    if (!strcmp(e, ".json")) return "application/json";
    if (!strcmp(e, ".png")) return "image/png";
    if (!strcmp(e, ".woff2")) return "font/woff2";
    if (!strcmp(e, ".ico")) return "image/x-icon";
    return "application/octet-stream";
}

static void reply(int fd, int code, const char *ctype, const char *body, size_t len)
{
    char h[256];
    int n = snprintf(h, sizeof(h),
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                     "Connection: close\r\n\r\n",
                     code, code == 200 ? "OK" : (code == 404 ? "Not Found" : (code == 405 ? "Method Not Allowed" : (code == 403 ? "Forbidden" : "Bad Request"))), ctype, len);
    send_all(fd, h, (size_t)n);
    if (len) send_all(fd, body, len);
}

static void serve_file(int fd, const char *url)
{
    char path[768];
    if (strstr(url, "..")) { reply(fd, 400, "text/plain", "bad path", 8); return; }
    snprintf(path, sizeof(path), "%s%s%s", g_root, url, strcmp(url, "/") == 0 ? "index.html" : "");
    int f = open(path, O_RDONLY);
    struct stat st;
    if (f < 0 || fstat(f, &st) != 0 || S_ISDIR(st.st_mode)) {
        if (f >= 0) close(f);
        /* single page app: unknown paths fall back to index.html */
        snprintf(path, sizeof(path), "%s/index.html", g_root);
        f = open(path, O_RDONLY);
        if (f < 0 || fstat(f, &st) != 0) { if (f >= 0) close(f); reply(fd, 404, "text/plain", "no ui installed", 15); return; }
    }
    char h[256];
    int n = snprintf(h, sizeof(h), "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %lld\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n",
                     mime_of(path), (long long)st.st_size);
    send_all(fd, h, (size_t)n);
    char buf[16384];
    ssize_t k;
    while ((k = read(f, buf, sizeof(buf))) > 0)
        if (send_all(fd, buf, (size_t)k) != 0) break;
    close(f);
}

/* the nurse's acknowledge goes straight to the supervisor with the hold generation the nurse saw */
static int gw_ack(uint32_t gen)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static int coid = -1;
    lf_ack_t a = { LF_CMD_ACK_ALARM, 0, gen };
    int rc = -ENOENT;
    pthread_mutex_lock(&m);
    for (int tries = 0; tries < 2; tries++) {
        if (coid < 0) coid = name_open(LF_NAME_SAFETY, 0);
        if (coid < 0) break;
        if (MsgSend(coid, &a, sizeof(a), NULL, 0) >= 0) { rc = 0; break; }
        rc = -errno;
        if (rc == -EBUSY || rc == -EPERM) break;           /* answered: the supervisor refused this acknowledge */
        name_close(coid);
        coid = -1;
    }
    pthread_mutex_unlock(&m);
    return rc;
}

/* plain decimal digits only: no sign, no space, no 0x, no fraction */
static int parse_uint(const char *s, unsigned long max, unsigned long *out)
{
    if (!s || !*s) return -1;
    unsigned long v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        v = v * 10 + (unsigned long)(*p - '0');
        if (v > max) return -1;
    }
    *out = v;
    return 0;
}

static const char *qparam(const char *q, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    while (q && *q) {
        if (!strncmp(q, key, kl) && q[kl] == '=') {
            const char *v = q + kl + 1;
            size_t i = 0;
            while (*v && *v != '&' && i < cap - 1) out[i++] = *v++;
            out[i] = 0;
            return out;
        }
        q = strchr(q, '&');
        if (q) q++;
    }
    return NULL;
}

static void api_cmd(int fd, const char *q)
{
    char t[32] = "", v[32] = "0";
    qparam(q, "type", t, sizeof(t));
    lf_cmd_t c;
    memset(&c, 0, sizeof(c));
    int has_v = qparam(q, "value", v, sizeof(v)) != NULL;
    char *vend = NULL;
    errno = 0;
    c.value = strtof(v, &vend);
    int need_v = !strcmp(t, "drug") || !strcmp(t, "supmode") || !strcmp(t, "rate") || !strcmp(t, "bolus") || !strcmp(t, "sched");
    if (need_v && (!has_v || vend == v || *vend != 0 || errno == ERANGE)) { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"value\"}", sizeof("{\"ok\":0,\"err\":\"value\"}") - 1); return; }
    if (!(c.value == c.value) || c.value > 1e9f || c.value < -1e9f) { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"value\"}", sizeof("{\"ok\":0,\"err\":\"value\"}") - 1); return; }
    if (!strcmp(t, "drug")) {
        unsigned long pu = 0;
        int i = parse_uint(v, 1000, &pu) == 0 ? (int)pu : -1;
        if (i < 0 || i >= LF_NDRUGS) { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"drug\"}", sizeof("{\"ok\":0,\"err\":\"drug\"}") - 1); return; }
        if (gw_send(LF_GW_SET_DRUG, (uint32_t)i, 0, 0) != 0) { reply(fd, 503, "application/json", "{\"ok\":0,\"err\":\"supervisor\"}", sizeof("{\"ok\":0,\"err\":\"supervisor\"}") - 1); return; }
        c.type = LF_CMD_SET_RATE;
        c.value = lf_drugs[i].rate_ml_h;
    } else if (!strcmp(t, "supmode")) {
        unsigned long mu = 0;
        int m = parse_uint(v, 1000, &mu) == 0 ? (int)mu : -1;
        if (m < LF_SUP_NONE || m > LF_SUP_DRUG) { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"mode\"}", sizeof("{\"ok\":0,\"err\":\"mode\"}") - 1); return; }
        if (gw_send(LF_GW_SET_MODE, (uint32_t)m, 0, 0) != 0) { reply(fd, 503, "application/json", "{\"ok\":0,\"err\":\"supervisor\"}", sizeof("{\"ok\":0,\"err\":\"supervisor\"}") - 1); return; }
        char out[48];
        int n = snprintf(out, sizeof(out), "{\"ok\":1,\"sup_mode\":%d}", m);
        reply(fd, 200, "application/json", out, (size_t)n);
        return;
    } else if (!strcmp(t, "rate")) {
        c.type = LF_CMD_SET_RATE;
        if (gw_send(LF_GW_SET_RATE, 0, c.value, 0) != 0) { reply(fd, 503, "application/json", "{\"ok\":0,\"err\":\"supervisor\"}", sizeof("{\"ok\":0,\"err\":\"supervisor\"}") - 1); return; }   /* the operator's entry is the order, checked against the drug library */
        c.value = lf_clampf(c.value, 0.0f, lf_drugs[g_sup->drug < LF_NDRUGS ? g_sup->drug : 0].max_rate_ml_h);
    }
    else if (!strcmp(t, "bolus")) c.type = LF_CMD_BOLUS;
    else if (!strcmp(t, "start")) c.type = LF_CMD_START;
    else if (!strcmp(t, "stop")) c.type = LF_CMD_STOP;
    else if (!strcmp(t, "ack")) {
        c.type = LF_CMD_ACK_ALARM;
        if (__atomic_load_n(&g_sup->sup_hold, __ATOMIC_ACQUIRE)) {
            char gs[16] = "";
            unsigned long gu = 0;
            uint32_t gen = qparam(q, "gen", gs, sizeof(gs)) ? (parse_uint(gs, 0xffffffffUL, &gu) == 0 ? (uint32_t)gu : 0u) : __atomic_load_n(&g_sup->sup_hold_gen, __ATOMIC_ACQUIRE);
            if (gen == 0 || gw_ack(gen) != 0) { reply(fd, 200, "application/json", "{\"ok\":0,\"rc\":0,\"status\":-16}", sizeof("{\"ok\":0,\"rc\":0,\"status\":-16}") - 1); return; }
            for (int i = 0; i < 60 && __atomic_load_n(&g_sup->sup_hold, __ATOMIC_ACQUIRE) && __atomic_load_n(&g_sup->sup_ack_gen, __ATOMIC_ACQUIRE) == gen; i++) {
                if (__atomic_load_n(&g_sup->sup_hold_gen, __ATOMIC_ACQUIRE) != gen) break;
                usleep(10000);          /* the supervisor opens the valve on its next tick */
            }
            if (__atomic_load_n(&g_sup->sup_hold, __ATOMIC_ACQUIRE) && __atomic_load_n(&g_sup->sup_hold_gen, __ATOMIC_ACQUIRE) == gen) {
                reply(fd, 200, "application/json", "{\"ok\":0,\"rc\":0,\"status\":-16}", sizeof("{\"ok\":0,\"rc\":0,\"status\":-16}") - 1);   /* accepted but not yet released */
                return;
            }
        }
    }
    else if (!strcmp(t, "sched")) c.type = LF_CMD_SET_SCHED;
    else if (!strcmp(t, "resetstats")) {
        gw_send(LF_GW_RESET, 0, 0, 0);
        reply(fd, 200, "application/json", "{\"ok\":1}", sizeof("{\"ok\":1}") - 1);
        return;
    } else if (!strcmp(t, "refill")) {
        int rc = plant_refill();
        char out[64];
        int n = snprintf(out, sizeof(out), "{\"ok\":%d}", rc == 0);
        reply(fd, 200, "application/json", out, (size_t)n);
        return;
    } else { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"type\"}", sizeof("{\"ok\":0,\"err\":\"type\"}") - 1); return; }

    lf_reply_t r;
    memset(&r, 0, sizeof(r));
    int rc = send_msg(LF_NAME_CTL, &c, sizeof(c), &r, sizeof(r));
    char out[160];
    int n = snprintf(out, sizeof(out), "{\"ok\":%d,\"rc\":%d,\"status\":%d,\"mode\":%u,\"alarm\":%u,\"rate\":%.1f}",
                     rc == 0 && r.status == 0, rc, r.status, r.mode, r.alarm, r.rate_set);
    reply(fd, 200, "application/json", out, (size_t)n);
}

static void api_fault(int fd, const char *q)
{
    char t[32] = "", a[16] = "0";
    qparam(q, "type", t, sizeof(t));
    qparam(q, "arg", a, sizeof(a));
    lf_fault_t f;
    memset(&f, 0, sizeof(f));
    f.arg = atoi(a);
    if (!strcmp(t, "kill_ctl")) f.type = LF_FAULT_KILL_CTL;
    else if (!strcmp(t, "hang_ctl")) f.type = LF_FAULT_HANG_CTL;
    else if (!strcmp(t, "cpu_hog")) f.type = LF_FAULT_CPU_HOG;
    else if (!strcmp(t, "kill_gateway")) f.type = LF_FAULT_KILL_GATEWAY;
    else if (!strcmp(t, "occlude")) f.type = LF_FAULT_OCCLUDE;
    else if (!strcmp(t, "clear")) f.type = LF_FAULT_CLEAR;
    else if (!strcmp(t, "bounce")) f.type = LF_FAULT_BOUNCE;
    else if (!strcmp(t, "suite")) f.type = LF_FAULT_SUITE;
    else if (!strcmp(t, "kill_safety")) f.type = LF_FAULT_KILL_SAFETY;
    else if (!strcmp(t, "rogue_latch")) f.type = LF_FAULT_ROGUE_LATCH;
    else if (!strcmp(t, "corrupt_state")) f.type = LF_FAULT_CORRUPT_STATE;
    else { reply(fd, 400, "application/json", "{\"ok\":0,\"err\":\"type\"}", sizeof("{\"ok\":0,\"err\":\"type\"}") - 1); return; }
    int32_t res = -1;
    int rc = send_msg(LF_NAME_CHAOS, &f, sizeof(f), &res, sizeof(res));
    char out[96];
    int n = snprintf(out, sizeof(out), "{\"ok\":%d,\"rc\":%d,\"res\":%d}", rc == 0 && res >= 0, rc, res);
    reply(fd, 200, "application/json", out, (size_t)n);
}

/* ------------------------------------------------------------ journal and report */
#define JOURNAL_DIR  "/data/infusion/var"   /* owned by the gateway user */
#define JOURNAL      JOURNAL_DIR "/journal.jsonl"
#define JOURNAL_TMP  "/tmp/journal.jsonl"
static const char *g_journal = JOURNAL;
static pthread_mutex_t g_jmtx = PTHREAD_MUTEX_INITIALIZER;
static const char *fault_name(int f)
{
    static const char *n[] = { "none", "kill_ctl", "hang_ctl", "cpu_hog", "kill_gateway", "occlude", "clear", "bounce",
                               "kill_plant", "suite", "kill_safety", "rogue_latch", "corrupt_state" };
    return f >= 0 && f < (int)(sizeof(n) / sizeof(n[0])) ? n[f] : "other";
}

static const char *reason_name(int r)
{
    static const char *n[] = { "", "gap_over", "over_over", "latch_slow", "timeout", "timing_trip", "policy_hole" };
    return r >= 0 && r < 7 ? n[r] : "other";
}

static void *journal_thread(void *arg)
{
    (void)arg;
    for (;;) {
        uint64_t h = __atomic_load_n(&g_sup->result_head, __ATOMIC_ACQUIRE);
        uint64_t j = g_sup->journal_head;
        if (h - j > LF_RESULTS) j = h - LF_RESULTS;
        if (j < h) {
            pthread_mutex_lock(&g_jmtx);
            FILE *fp = fopen(g_journal, "a");
            if (!fp && g_journal != (const char *)JOURNAL_TMP) { g_journal = JOURNAL_TMP; fp = fopen(g_journal, "a"); }
            if (fp) {
                for (; j < h; j++) {
                    const lf_result_t *r = &g_sup->results[j % LF_RESULTS];
                    int di = r->drug < LF_NDRUGS ? r->drug : 0;
                    fprintf(fp, "{\"t_ms\":%llu,\"fault\":\"%s\",\"drug\":\"%s\",\"policy\":\"%s\",\"mode\":%u,\"gap_s\":%.3f,\"over_ml\":%.4f,\"trip_ms\":%d,\"resume_ms\":%d,\"pass\":%u,\"reason\":\"%s\"}\n",
                            (unsigned long long)r->t_ms, fault_name(r->fault), lf_drugs[di].name,
                            lf_drugs[di].policy == LF_POL_RESUME ? "RESUME" : "HOLD", r->mode, r->gap_s, r->over_ml,
                            r->trip_ms == 0xffffffffu ? -1 : (int)r->trip_ms, r->resume_ms == 0xffffffffu ? -1 : (int)r->resume_ms, r->pass, reason_name(r->reason));
                }
                int bad = ferror(fp);
                if (fclose(fp) == 0 && !bad) gw_send(LF_GW_JOURNAL, 0, 0, h);    /* retried next round on a write error */
            }
            pthread_mutex_unlock(&g_jmtx);
        }
        usleep(200000);
    }
    return NULL;
}

static void api_report(int fd, int csv)
{
    pthread_mutex_lock(&g_jmtx);
    FILE *fp = fopen(g_journal, "r");
    size_t cap = 1 << 20, n = 0;
    char *out = malloc(cap);
    if (!out) { pthread_mutex_unlock(&g_jmtx); if (fp) fclose(fp); reply(fd, 500, "text/plain", "", 0); return; }
    n += (size_t)snprintf(out, cap, csv ? "t_ms,fault,drug,policy,mode,gap_s,over_ml,trip_ms,resume_ms,pass,reason\n" : "{\"results\":[");
    char line[400];
    int first = 1;
    while (fp && fgets(line, sizeof(line), fp) && n + 512 < cap) {
        size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!L) continue;
        if (csv) {
            unsigned long long tm; char fa[24], dr[24], po[12], re[24] = ""; unsigned mo, pa; float g, o; int tr, rs;
            int k = sscanf(line, "{\"t_ms\":%llu,\"fault\":\"%23[^\"]\",\"drug\":\"%23[^\"]\",\"policy\":\"%11[^\"]\",\"mode\":%u,\"gap_s\":%f,\"over_ml\":%f,\"trip_ms\":%d,\"resume_ms\":%d,\"pass\":%u,\"reason\":\"%23[^\"]\"",
                       &tm, fa, dr, po, &mo, &g, &o, &tr, &rs, &pa, re);
            if (k >= 10)
                n += (size_t)snprintf(out + n, cap - n, "%llu,%s,%s,%s,%u,%.3f,%.4f,%d,%d,%u,%s\n", tm, fa, dr, po, mo, g, o, tr, rs, pa, k == 11 ? re : "");
        } else {
            n += (size_t)snprintf(out + n, cap - n, "%s%s", first ? "" : ",", line);
            first = 0;
        }
    }
    if (!csv) n += (size_t)snprintf(out + n, cap - n, "]}");
    if (fp) fclose(fp);
    pthread_mutex_unlock(&g_jmtx);
    reply(fd, 200, csv ? "text/csv; charset=utf-8" : "application/json", out, n);
    free(out);
}

static void api_suite(int fd, const char *q, int post)
{
    char rs[16] = "";
    qparam(q, "runs", rs, sizeof(rs));
    int rc = 0;
    int32_t res = 0;
    if (rs[0] && !post) { reply(fd, 405, "application/json", "{\"ok\":0,\"err\":\"POST\"}", sizeof("{\"ok\":0,\"err\":\"POST\"}") - 1); return; }
    if (rs[0]) {
        lf_fault_t f;
        memset(&f, 0, sizeof(f));
        f.type = LF_FAULT_SUITE;
        f.arg = atoi(rs);
        rc = send_msg(LF_NAME_CHAOS, &f, sizeof(f), &res, sizeof(res));
    }
    char out[120];
    int n = snprintf(out, sizeof(out), "{\"ok\":%d,\"running\":%u,\"done\":%u,\"total\":%u}", rc == 0 && res >= 0,
                     g_sup->suite_running, g_sup->suite_done, g_sup->suite_total);
    reply(fd, 200, "application/json", out, (size_t)n);
}

static void api_stream(int fd)
{
    const char *h = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
                    "Connection: keep-alive\r\nX-Accel-Buffering: no\r\n\r\n";
    if (send_all(fd, h, strlen(h)) != 0) return;
    if (send_all(fd, "retry: 500\n\n", 12) != 0) return;     /* browser reconnects within 0.5 s after a crash */
    uint64_t sc = g_shm->sample_head > 300 ? g_shm->sample_head - 300 : 0;   /* replay 3 s so a fresh page has a trace */
    uint64_t ec = g_shm->event_head > 40 ? g_shm->event_head - 40 : 0;
    static __thread char mem[65536];
    for (;;) {
        sbuf_t b;
        sb_init(&b, mem, sizeof(mem));
        sb_add(&b, "data: ");
        json_state(&b, &sc, &ec, 300);
        sb_add(&b, "\n\n");
        if (send_all(fd, b.p, b.n) != 0) return;
        usleep(50000);
    }
}

static void api_info(int fd)
{
    struct utsname u;
    uname(&u);
    char out[400];
    int n = snprintf(out, sizeof(out), "{\"os\":\"%s\",\"release\":\"%s\",\"machine\":\"%s\",\"cpus\":%u,\"period_us\":%d,\"deadline_us\":%d,\"hb_timeout_us\":%d,\"ring\":%d}",
                     u.sysname, u.release, u.machine, (unsigned)_syspage_ptr->num_cpu, LF_CTL_PERIOD_US, LF_DEADLINE_US, LF_HB_TIMEOUT_US, LF_RING);
    reply(fd, 200, "application/json", out, (size_t)n);
}

static void *client(void *arg)
{
    int fd = (int)(intptr_t)arg;
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    struct timeval tv = { 5, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    struct timeval tw = { 3, 0 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tw, sizeof(tw));   /* a client that stops reading cannot hold a slot for ever */

    char req[4096];
    size_t got = 0;
    while (got < sizeof(req) - 1) {
        ssize_t k = recv(fd, req + got, sizeof(req) - 1 - got, 0);
        if (k <= 0) goto done;
        got += (size_t)k;
        req[got] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    char *hend = strstr(req, "\r\n\r\n");
    if (!hend) { reply(fd, 400, "text/plain", "bad request", 11); goto done; }   /* header larger than the buffer */
    hend[2] = 0;                                      /* header fields are read up to here only, never into a body */
    char method[8], url[512];
    if (sscanf(req, "%7s %511s", method, url) != 2) goto done;
    char *q = strchr(url, '?');
    if (q) *q++ = 0;
    if (!strcmp(method, "OPTIONS")) { reply(fd, 405, "text/plain", "", 0); goto done; }
    int post = !strcmp(method, "POST");
    if (post) {
        /* a page on another origin can send a form POST to this port: when the browser names an origin, it must
         * be this server's own host name */
        const char *o = strcasestr(req, "\r\nOrigin:");
        if (o) {
            char org[160] = "", host[160] = "";
            const char *v = o + 9; while (*v == ' ') v++;
            size_t i = 0; while (v[i] && v[i] != '\r' && i < sizeof(org) - 1) { org[i] = v[i]; i++; } org[i] = 0;
            const char *h = strcasestr(req, "\r\nHost:");
            if (h) { h += 7; while (*h == ' ') h++; i = 0; while (h[i] && h[i] != '\r' && i < sizeof(host) - 1) { host[i] = h[i]; i++; } host[i] = 0; }
            const char *oh = strstr(org, "://");
            if (!oh || !host[0] || strcmp(oh + 3, host) != 0) { reply(fd, 403, "application/json", "{\"ok\":0,\"err\":\"origin\"}", sizeof("{\"ok\":0,\"err\":\"origin\"}") - 1); goto done; }
        }
    }

    if (!strcmp(url, "/api/stream")) api_stream(fd);
    else if (!strcmp(url, "/api/cmd") || !strcmp(url, "/api/fault")) {
        /* anything that changes the pump is a POST: a link or an image tag on another page cannot trigger it */
        if (!post) { reply(fd, 405, "application/json", "{\"ok\":0,\"err\":\"POST\"}", sizeof("{\"ok\":0,\"err\":\"POST\"}") - 1); goto done; }
        if (!strcmp(url, "/api/cmd")) api_cmd(fd, q ? q : ""); else api_fault(fd, q ? q : "");
    }
    else if (!strcmp(url, "/api/info")) api_info(fd);
    else if (!strcmp(url, "/api/suite")) api_suite(fd, q ? q : "", post);
    else if (!strcmp(url, "/api/report")) api_report(fd, 0);
    else if (!strcmp(url, "/api/report.csv")) api_report(fd, 1);
    else if (!strcmp(url, "/api/health")) reply(fd, 200, "application/json", "{\"ok\":1}", sizeof("{\"ok\":1}") - 1);
    else serve_file(fd, url);
done:
    close(fd);
    __atomic_fetch_sub(&g_clients, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc > 1) g_root = argv[1];
    signal(SIGPIPE, SIG_IGN);
    lf_set_sched(LF_PRIO_GATEWAY, SCHED_RR);

    for (int i = 0; i < 100 && !(g_shm && g_sup); i++) {
        if (!g_shm) g_shm = lf_shm_open_ro();
        if (!g_sup) g_sup = lf_sup_open_ro();
        if (!(g_shm && g_sup)) usleep(50000);
    }
    if (!g_shm || !g_sup) { fprintf(stderr, "inf-gateway: no telemetry block\n"); return 1; }

    /* still root here: hand the journal directory and file to the gateway user. Through file descriptors opened
     * with O_NOFOLLOW, so a link planted at either path cannot make root change the owner of another file. */
    mkdir(JOURNAL_DIR, 0755);
    int dfd = open(JOURNAL_DIR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (dfd >= 0) {
        (void)fchown(dfd, LF_UID_GATEWAY, LF_UID_GATEWAY);
        int jfd = openat(dfd, "journal.jsonl", O_RDWR | O_CREAT | O_APPEND | O_NOFOLLOW, 0644);   /* relative to the checked directory */
        struct stat jst;
        if (jfd >= 0 && fstat(jfd, &jst) == 0 && S_ISREG(jst.st_mode) && jst.st_nlink == 1)   /* not a hard link to another file */
            (void)fchown(jfd, LF_UID_GATEWAY, LF_UID_GATEWAY);
        if (jfd >= 0) close(jfd);
        close(dfd);
    }
    /* leave root before any thread or socket exists: the dashboard server cannot reach the valve latch (port 8080 needs no root) */
    if (lf_drop_to(LF_UID_GATEWAY, 0) != 0) return 1;
    {
        pthread_attr_t ja;
        pthread_attr_init(&ja);
        pthread_attr_setdetachstate(&ja, PTHREAD_CREATE_DETACHED);
        pthread_t jt;
        pthread_create(&jt, &ja, journal_thread, NULL);
    }
    int ls = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(PORT);
    for (int tries = 0; bind(ls, (struct sockaddr *)&a, sizeof(a)) != 0; tries++) {
        if (tries > 50) { perror("inf-gateway: bind"); return 1; }
        usleep(200000);
    }
    listen(ls, 16);
    printf("inf-gateway: http://0.0.0.0:%d  ui root %s\n", PORT, g_root);
    fflush(stdout);

    for (;;) {
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) { if (errno == EINTR) continue; usleep(10000); continue; }
        if (__atomic_load_n(&g_clients, __ATOMIC_SEQ_CST) >= MAX_CLIENTS) { close(fd); continue; }
        __atomic_fetch_add(&g_clients, 1, __ATOMIC_SEQ_CST);
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 192 * 1024);
        pthread_t t;
        if (pthread_create(&t, &at, client, (void *)(intptr_t)fd) != 0) {
            close(fd);
            __atomic_fetch_sub(&g_clients, 1, __ATOMIC_SEQ_CST);
        }
    }
}
