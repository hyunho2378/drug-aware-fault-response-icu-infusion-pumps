/* Pure C PID with anti windup. No OS calls, so it is unit tested on the host. */
#ifndef LF_PID_H
#define LF_PID_H

typedef struct {
    float kp, ki, kd;
    float integ;
    float prev_err;
    float out_min, out_max;
} lf_pid_t;

static inline void lf_pid_init(lf_pid_t *p, float kp, float ki, float kd, float lo, float hi)
{
    p->kp = kp; p->ki = ki; p->kd = kd;
    p->integ = 0.0f; p->prev_err = 0.0f;
    p->out_min = lo; p->out_max = hi;
}

static inline float lf_pid_step(lf_pid_t *p, float setpoint, float meas, float dt)
{
    float err = setpoint - meas;
    float d = (err - p->prev_err) / dt;
    float u_unsat = p->kp * err + p->integ + p->kd * d;
    float u = u_unsat < p->out_min ? p->out_min : (u_unsat > p->out_max ? p->out_max : u_unsat);
    /* integrate only when not pushing further into saturation */
    if (!((u_unsat > p->out_max && err > 0.0f) || (u_unsat < p->out_min && err < 0.0f)))
        p->integ += p->ki * err * dt;
    p->prev_err = err;
    return u;
}

#endif
