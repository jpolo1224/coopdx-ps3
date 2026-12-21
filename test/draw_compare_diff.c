// Compares two recordings from draw_compare.c, triangle by triangle
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
struct Tri { uint64_t state; uint32_t n; float f[78]; };
struct Rec { FILE *f; struct Tri ahead[8]; int have; };
static struct Tri *peek(struct Rec *r, int i) {
    while (r->have <= i) { struct Tri *t = &r->ahead[r->have]; if (fread(&t->state, 8, 1, r->f) != 1 || fread(&t->n, 4, 1, r->f) != 1 || t->n > 78 || fread(t->f, 4, t->n, r->f) != t->n) return NULL; r->have++; }
    return &r->ahead[i];
}
static void drop(struct Rec *r, int n) { memmove(r->ahead, r->ahead + n, sizeof(r->ahead[0]) * (r->have - n)); r->have -= n; }
static double worst(const struct Tri *a, const struct Tri *b, double limit) {
    if (a->state != b->state || a->n != b->n) return INFINITY;
    double w = 0;
    for (uint32_t i = 0; i < a->n && w <= limit; i++) { double d = fabs(a->f[i] - b->f[i]) / fmax(1, fabs(a->f[i])); if (!(d <= w)) w = isnan(d) ? INFINITY : d; }
    return w;
}
int main(int c, char **v) {
    static struct Rec a, b; a.f = fopen(v[1], "rb"); b.f = fopen(v[2], "rb"); if (!a.f || !b.f) { puts("FAIL: a recording is missing"); return 1; }
    double limit = atof(v[3]), most = 0; long n = 0, skipped = 0, off = 0, far = 0;
    for (;;) {
        struct Tri *x = peek(&a, 0), *y = peek(&b, 0);
        if (!x && !y) break;
        double w = x && y ? worst(x, y, limit) : INFINITY;
        if (w > limit) { // one side may leave out a triangle seen exactly edge on
            int found = 0;
            for (int s = 1; s < 8 && !found; s++) for (int i = 0; i <= s && !found; i++) { struct Tri *p = peek(&a, i), *q = peek(&b, s - i); if (p && q && worst(p, q, limit) <= limit) { drop(&a, i); drop(&b, s - i); skipped += s; found = 1; } }
            if (found) continue;
            printf("FAIL after %ld triangles%s\n", n, x && y ? x->state != y->state ? ": other state" : x->n != y->n ? ": other layout" : "" : ": one ends early");
            if (x && y && x->n == y->n) for (uint32_t i = 0; i < x->n; i++) if (fabs(x->f[i] - y->f[i]) > 1e-3) printf("  number %u of %u: %g against %g\n", i, x->n / 3, x->f[i], y->f[i]);
            return 1;
        }
        if (w > most) most = w;
        off += w > 1e-4; far += w > 0.0041; n++; drop(&a, 1); drop(&b, 1);
    }
    if (!n) { puts("FAIL: nothing was drawn"); return 1; }
    printf("same: %ld triangles, %ld with a rounding difference, %ld of them over one shade, largest %.2g, %ld edge-on ones left out by one side\n", n, off, far, most, skipped);
    return skipped > n / 2000 || far > n / 100;
}
