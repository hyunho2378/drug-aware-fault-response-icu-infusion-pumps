/* Drug library: each drug carries the budgets every fault is scored against.
 * gap budget: seconds the patient may go without the drug (delivery below 50% of the order).
 * over budget: mL the patient may receive above the order.
 * policy RESUME: after a software fault the pump restarts its controller and keeps infusing.
 * policy HOLD:   after a software fault the pump stays stopped until a nurse acknowledges.
 * Team targets; mirrored in ui/src/lib/drugs.js. */
#ifndef LF_DRUGS_H
#define LF_DRUGS_H

enum { LF_POL_RESUME = 0, LF_POL_HOLD = 1 };

typedef struct {
    const char *name;
    float rate_ml_h;
    float half_life_s;
    float gap_budget_s;
    float over_budget_ml;
    int   policy;
    float cap_x;             /* rate cap: measured flow above order x cap trips */
    float max_rate_ml_h;     /* hard limit of the drug library: no order, controller command or key press goes above it */
    float bolus_ml_h;        /* rate of an operator bolus; 0 = this drug has no bolus */
} lf_drug_t;

static const lf_drug_t lf_drugs[] = {
    { "Norepinephrine",   5.0f, 150.0f,  1.0f, 0.10f, LF_POL_RESUME, 1.5f, 10.0f,  0.0f },
    { "Epinephrine",      5.0f, 180.0f,  1.0f, 0.10f, LF_POL_RESUME, 1.5f, 10.0f,  0.0f },
    { "Epoprostenol",     2.0f, 300.0f,  1.0f, 0.05f, LF_POL_RESUME, 1.5f,  4.0f,  0.0f },
    { "Insulin",          3.0f, 300.0f, 30.0f, 0.05f, LF_POL_HOLD,   1.3f,  6.0f,  0.0f },
    { "Dexmedetomidine", 10.0f, 360.0f, 30.0f, 0.20f, LF_POL_HOLD,   1.3f, 20.0f, 60.0f },
};
#define LF_NDRUGS ((int)(sizeof(lf_drugs) / sizeof(lf_drugs[0])))

#endif
