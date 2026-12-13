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
} lf_drug_t;

static const lf_drug_t lf_drugs[] = {
    { "Norepinephrine",   5.0f, 150.0f,  1.0f, 0.10f, LF_POL_RESUME, 1.5f },
    { "Epinephrine",      5.0f, 180.0f,  1.0f, 0.10f, LF_POL_RESUME, 1.5f },
    { "Epoprostenol",     2.0f, 300.0f,  1.0f, 0.05f, LF_POL_RESUME, 1.5f },
    { "Insulin",          3.0f, 300.0f, 30.0f, 0.05f, LF_POL_HOLD,   1.3f },
    { "Dexmedetomidine", 10.0f, 120.0f, 30.0f, 0.20f, LF_POL_HOLD,   1.3f },
};
#define LF_NDRUGS ((int)(sizeof(lf_drugs) / sizeof(lf_drugs[0])))

#endif
