// Takes what your speakers play back out of your microphone. A LADSPA plugin for PipeWire.
//
// It learns the path from speakers to mic: two filters of about 100 ms, one per speaker, kept in the
// frequency domain in blocks of 256 samples and corrected after every block (a Kalman filter; the step
// size of each frequency follows how unsure it still is). Then it subtracts, and does nothing else to
// the voice. There is no added delay: a sample goes out in the same call it came in, whatever the size.

#include <complex.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SSE__
#include <immintrin.h>
#endif

typedef float complex cf;
enum { B = 256, N = 2 * B, K = B + 1, PARTS = 20, EACH = 4 };
// How much the room may change from one block to the next. Lower learns faster and is less exact.
// What was learned fades by as much, and it has to: web audio has next to nothing above 16 kHz, so nothing
// corrects the filter there. Without the fading it grows for minutes, unheard, and blasts at the next sound.
#define KEEP 0.999f
// No room makes the speakers this loud in the mic. A filter that says so is broken.
#define BROKEN 10.0f
#define PI 3.14159265f

typedef struct {
    float *port[5];
    cf turn[N];
    unsigned short flip[N];
    cf x[2][PARTS][K], w[2][PARTS][K], rest[K];
    float p[2][PARTS][K], noise[K];
    float ref[2][N], err[B];
    float in_power, out_power, wet, mic_now, gone_now;
    int at, pos, tidy, broken;
} Bleed;

static void fft(const Bleed *b, cf *restrict x, int back) {
    for (int i = 0; i < N; i++) if (i < b->flip[i]) { cf t = x[i]; x[i] = x[b->flip[i]]; x[b->flip[i]] = t; }
    for (int len = 2; len <= N; len <<= 1) for (int i = 0; i < N; i += len) for (int k = 0; k < len / 2; k++) {
        cf w = b->turn[k * (N / len)], u = x[i + k], v = x[i + k + len / 2] * (back ? conjf(w) : w);
        x[i + k] = u + v;
        x[i + k + len / 2] = u - v;
    }
    if (back) for (int i = 0; i < N; i++) x[i] *= 1.0f / N;
}

// Two real signals at once: one travels as the real part, the other as the imaginary part.
static void split(const cf *t, cf *a, cf *c) {
    for (int k = 0; k < K; k++) {
        cf u = t[k], v = conjf(t[(N - k) % N]);
        a[k] = 0.5f * (u + v);
        c[k] = -0.5f * I * (u - v);
    }
}
static void join(cf *t, const cf *a, const cf *c) {
    for (int k = 0; k < K; k++) t[k] = a[k] + I * c[k];
    for (int k = 1; k < B; k++) t[N - k] = conjf(a[k]) + I * conjf(c[k]);
}

static float power(cf v) { return crealf(v) * crealf(v) + cimagf(v) * cimagf(v); }

// Only what was learned; what the speakers are playing stays.
static void unlearn(Bleed *b) {
    memset(b->w, 0, sizeof b->w); memset(b->noise, 0, sizeof b->noise);
    for (int h = 0; h < 2; h++) for (int l = 0; l < PARTS; l++) for (int k = 0; k < K; k++) b->p[h][l][k] = 1e-2f;
    b->in_power = b->out_power = b->mic_now = b->gone_now = 0; b->wet = 1; b->broken = 0;
}
static void forget(Bleed *b) {
    unlearn(b);
    memset(b->x, 0, sizeof b->x); memset(b->rest, 0, sizeof b->rest); memset(b->ref, 0, sizeof b->ref);
    b->at = b->pos = b->tidy = 0;
}

static void learn(Bleed *b) {
    cf t[N], e[K];
    float heard = 0;
    for (int i = 0; i < B; i++) { t[i] = 0; t[B + i] = b->err[i]; }
    fft(b, t, 0);
    memcpy(e, t, sizeof e);
    for (int k = 0; k < K; k++) heard += power(b->x[0][b->at][k]) + power(b->x[1][b->at][k]);
    if (heard < 1e-6f) return; // Nothing is playing, so there is nothing to learn.
    float den[K];
    for (int k = 0; k < K; k++) {
        float now = power(e[k]);
        b->noise[k] = 0.9f * b->noise[k] + 0.1f * now;
        den[k] = 1e-9f + 2 * fmaxf(b->noise[k], 0.5f * now);
    }
    for (int h = 0; h < 2; h++) for (int l = 0; l < PARTS; l++) {
        const cf *x = b->x[h][(b->at + l) % PARTS];
        for (int k = 0; k < K; k++) den[k] += b->p[h][l][k] * power(x[k]);
    }
    for (int h = 0; h < 2; h++) for (int l = 0; l < PARTS; l++) {
        const cf *x = b->x[h][(b->at + l) % PARTS];
        cf *w = b->w[h][l];
        float *p = b->p[h][l];
        for (int k = 0; k < K; k++) {
            float g = p[k] / den[k];
            w[k] = KEEP * (w[k] + g * conjf(x[k]) * e[k]);
            p[k] = KEEP * KEEP * (1 - 0.5f * g * power(x[k])) * p[k] + (1 - KEEP * KEEP) * power(w[k]) + 1e-12f;
        }
    }
    // Each piece of the path must stay inside its own 256 samples. A few pieces per block is enough.
    for (int i = 0; i < EACH; i++) {
        int l = b->tidy = (b->tidy + 1) % PARTS;
        join(t, b->w[0][l], b->w[1][l]);
        fft(b, t, 1);
        memset(t + B, 0, B * sizeof(cf));
        fft(b, t, 0);
        split(t, b->w[0][l], b->w[1][l]);
    }
}

static void next_block(Bleed *b) {
    if (b->broken) unlearn(b); else learn(b);
    b->at = (b->at + PARTS - 1) % PARTS;
    for (int h = 0; h < 2; h++) { memcpy(b->ref[h], b->ref[h] + B, B * 4); memset(b->ref[h] + B, 0, B * 4); }
    memset(b->rest, 0, sizeof b->rest);
    for (int h = 0; h < 2; h++) for (int l = 1; l < PARTS; l++) {
        const cf *x = b->x[h][(b->at + l) % PARTS], *w = b->w[h][l];
        for (int k = 0; k < K; k++) b->rest[k] += x[k] * w[k];
    }
    b->pos = 0;
}

static void run(void *self, unsigned long count) {
    Bleed *b = self;
    const float *mic = b->port[0], *left = b->port[1], *right = b->port[2];
    float *out = b->port[3];
    if (*b->port[4] < 0.5f) {
        if (b->wet >= 0) { forget(b); b->wet = -1; }
        if (out != mic) memmove(out, mic, count * 4);
        return;
    }
    if (b->wet < 0) b->wet = 1;
#ifdef __SSE__
    unsigned mode = _mm_getcsr();
    _mm_setcsr(mode | 0x8040); // Tiny numbers count as zero; they are very slow otherwise.
#endif
    while (count > 0) {
        int n = count < (unsigned long)(B - b->pos) ? (int)count : B - b->pos;
        memcpy(b->ref[0] + B + b->pos, left, (size_t)n * 4);
        memcpy(b->ref[1] + B + b->pos, right, (size_t)n * 4);
        cf t[N], sum[K], none[K] = {0};
        for (int i = 0; i < N; i++) t[i] = b->ref[0][i] + I * b->ref[1][i];
        fft(b, t, 0);
        split(t, b->x[0][b->at], b->x[1][b->at]);
        for (int k = 0; k < K; k++) sum[k] = b->rest[k] + b->x[0][b->at][k] * b->w[0][0][k] + b->x[1][b->at][k] * b->w[1][0][k];
        join(t, sum, none);
        fft(b, t, 1);
        for (int i = 0; i < n; i++) {
            float m = mic[i], gone = crealf(t[B + b->pos + i]);
            if (!isfinite(m)) m = 0;
            if (!(fabsf(gone) < BROKEN)) { gone = 0; b->broken = 1; }
            float e = m - gone;
            b->err[b->pos + i] = e;
            b->in_power += 0.0002f * (m * m - b->in_power);
            b->out_power += 0.0002f * (e * e - b->out_power);
            // If it ever adds more than it takes away, step aside until it has learned better.
            b->wet += 0.002f * ((b->out_power <= b->in_power * 1.05f) - b->wet);
            // That takes a moment to notice. What is taken away was in the mic, so it can't be much louder
            // than the mic; when it is, less of it is taken, at once.
            b->mic_now += 0.005f * (m * m - b->mic_now);
            b->gone_now += 0.005f * (gone * gone - b->gone_now);
            float over = b->gone_now / (2 * b->mic_now + 1e-12f);
            out[i] = m - b->wet * gone * (over > 1 ? 1 / (over * over) : 1);
        }
        b->pos += n; mic += n; left += n; right += n; out += n; count -= (unsigned long)n;
        if (b->pos == B) next_block(b);
    }
#ifdef __SSE__
    _mm_setcsr(mode);
#endif
}

// The part of the LADSPA interface that is needed here.
typedef struct { int hints; float low, high; } Hint;
typedef struct Descriptor {
    unsigned long id; const char *label; int properties; const char *name, *maker, *copyright;
    unsigned long ports; const int *kinds; const char *const *names; const Hint *hints; void *data;
    void *(*instantiate)(const struct Descriptor *, unsigned long);
    void (*connect)(void *, unsigned long, float *);
    void (*activate)(void *);
    void (*run)(void *, unsigned long);
    void (*run_adding)(void *, unsigned long);
    void (*set_run_adding_gain)(void *, float);
    void (*deactivate)(void *);
    void (*cleanup)(void *);
} Descriptor;

static void *make(const Descriptor *d, unsigned long rate) {
    (void)d; (void)rate;
    Bleed *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    for (int i = 0; i < N; i++) {
        b->turn[i] = cexpf(-2 * PI * I * (float)i / N);
        int r = 0;
        for (int bit = 1; bit < N; bit <<= 1) r = r << 1 | !!(i & bit);
        b->flip[i] = (unsigned short)r;
    }
    forget(b);
    return b;
}
static void connect_port(void *self, unsigned long i, float *at) { if (i < 5) ((Bleed *)self)->port[i] = at; }
static void start(void *self) { forget(self); }

__attribute__((visibility("default"))) const Descriptor *ladspa_descriptor(unsigned long i) {
    enum { IN = 1, OUT = 2, NUMBER = 4, SOUND = 8 };
    static const int kinds[] = {IN | SOUND, IN | SOUND, IN | SOUND, OUT | SOUND, IN | NUMBER};
    static const char *const names[] = {"Mic", "Left", "Right", "Out", "On"};
    static const Hint hints[] = {{0}, {0}, {0}, {0}, {0x4 | 0x240, 0, 1}}; // a switch, on by default
    static const Descriptor d = {
        .id = 0, .label = "bleed", .name = "Talkback bleed", .maker = "talkback", .copyright = "", .ports = 5, .kinds = kinds,
        .names = names, .hints = hints, .instantiate = make, .connect = connect_port, .activate = start, .run = run, .cleanup = free,
    };
    return i == 0 ? &d : NULL;
}
