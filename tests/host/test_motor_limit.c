/* host test: motor ceiling while the controller is silent, and the shared-memory fault recovery technique */
#include <assert.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdint.h>
#include "../../src/common/lf_common.h"

static char *g_p; static size_t g_n; static volatile sig_atomic_t g_hit;
static void h(int sig, siginfo_t *si, void *uc)
{
    (void)uc; (void)sig;
    char *a = si->si_addr;
    if (a >= g_p && a < g_p + g_n && mmap(g_p, g_n, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0) != MAP_FAILED) { g_hit = 1; return; }
    _exit(99);
}

int main(void)
{
    /* fresh command passes, stale one is capped at the order, never raised */
    assert(lf_motor_limit(0.30f, 10000, 100.0f, 600.0f) == 0.30f);
    float c = lf_motor_limit(0.90f, LF_MOTOR_STALE_US + 1, 120.0f, 600.0f);
    assert(c > 0.1999f && c < 0.2001f);
    assert(lf_motor_limit(0.05f, LF_MOTOR_STALE_US + 1, 120.0f, 600.0f) == 0.05f);
    assert(lf_motor_limit(0.90f, LF_MOTOR_STALE_US + 1, 0.0f, 600.0f) == 0.0f);   /* no order known: stop */

    /* a truncated shared file faults on touch; the handler turns it into zero pages and the code goes on */
    char name[] = "/tmp/lf_trunc_XXXXXX";
    int fd = mkstemp(name); assert(fd >= 0);
    g_n = 4096 * 2; assert(ftruncate(fd, (off_t)g_n) == 0);
    g_p = mmap(NULL, g_n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); assert(g_p != MAP_FAILED);
    memset(g_p, 7, g_n);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = h; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigemptyset(&sa.sa_mask);
    sigaction(SIGBUS, &sa, NULL); sigaction(SIGSEGV, &sa, NULL);
    assert(ftruncate(fd, 0) == 0);
    volatile char x = g_p[5000];
    assert(g_hit == 1 && x == 0);
    unlink(name); close(fd);
    printf("motor limit and truncation recovery: ok\n");
    return 0;
}
