/* Host unit test for the PID in src/ctl/pid.h: converges on a first order plant,
 * respects saturation and does not wind up. Plain C, no QNX headers. */
#include <math.h>
#include <stdio.h>
#include "../src/ctl/pid.h"

static int fails;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok:   %s\n", msg); } while (0)

int main(void)
{
    const float dt = 0.01f, tau = 0.12f, fmax = 600.0f;
    lf_pid_t pid;
    lf_pid_init(&pid, 1.0f, 8.0f, 0.0f, -fmax, fmax);

    /* 1. step to 120 mL/h, plant gain = motor * 600 with lag tau */
    float flow = 0.0f, motor = 0.0f, set = 120.0f;
    for (int i = 0; i < 300; i++) {
        float ff = set / fmax;
        motor = ff + lf_pid_step(&pid, set, flow, dt) / fmax;
        motor = motor < 0 ? 0 : (motor > 1 ? 1 : motor);
        flow += (motor * fmax - flow) * (dt / tau);
    }
    CHECK(fabsf(flow - set) < 1.0f, "settles within 1 mL/h of the setpoint in 3 s");

    /* 2. a stuck sensor (flow reads 0) must not wind the integrator up without bound */
    lf_pid_init(&pid, 1.0f, 8.0f, 0.0f, -fmax, fmax);
    for (int i = 0; i < 5000; i++)
        lf_pid_step(&pid, 300.0f, 0.0f, dt);
    CHECK(pid.integ <= fmax + 1.0f, "integrator stays bounded under saturation");

    /* 3. output clamp */
    float u = lf_pid_step(&pid, 1e6f, 0.0f, dt);
    CHECK(u <= fmax && u >= -fmax, "output clamped to limits");

    printf(fails ? "%d test(s) failed\n" : "all passed\n", fails);
    return fails != 0;
}
