// Plays noise through a made-up room and checks the plugin. Run with tools/test-bleed.
#include <stdio.h>
#include "bleed.c"

enum { SEC = 48000, ROOM = 2400 };
static float room[2][ROOM], left[12 * SEC], right[12 * SEC], echo[12 * SEC], voice[12 * SEC], mic[12 * SEC], out[12 * SEC];
static unsigned seed = 1;
static float noise(void) { seed = seed * 1664525u + 1013904223u; return (float)(int)seed / 2147483648.0f; }
static float db(const float *a, const float *b, int from, int to) {
    double s = 1e-20;
    for (int i = from; i < to; i++) { double d = a[i] - (b ? b[i] : 0); s += d * d; }
    return (float)(10 * log10(s / (to - from)));
}
static void play(int chunk, float on) {
    const Descriptor *d = ladspa_descriptor(0);
    void *b = d->instantiate(d, SEC);
    d->connect(b, 4, &on);
    d->activate(b);
    for (int i = 0, n; i < 12 * SEC; i += n) {
        n = chunk ? chunk : 1 + (int)(fabsf(noise()) * 1400);
        if (i + n > 12 * SEC) n = 12 * SEC - i;
        d->connect(b, 0, mic + i); d->connect(b, 1, left + i); d->connect(b, 2, right + i); d->connect(b, 3, out + i);
        d->run(b, (unsigned long)n);
    }
    d->cleanup(b);
}
// Web audio: nothing above 16 kHz, with pauses, and someone talking, for minutes. Gives the loudest output
// against the loudest mic.
static float web(int minutes, float room_loud, float voice_loud) {
    enum { TAPS = 511 };
    static float sinc[TAPS], raw[2][12 * SEC];
    for (int i = 0; i < TAPS; i++) {
        float x = (float)(i - TAPS / 2), a = 2 * PI * (float)i / (TAPS - 1);
        sinc[i] = (x == 0 ? 2.0f / 3 : sinf(PI * x * 2 / 3) / (PI * x)) * (0.42f - 0.5f * cosf(a) + 0.08f * cosf(2 * a));
    }
    float low[2] = {0};
    for (int i = 0; i < 12 * SEC; i++) {
        float both = noise();
        for (int h = 0; h < 2; h++) raw[h][i] = low[h] += 0.04f * (both + 0.5f * noise() - low[h]);
    }
    memset(left, 0, sizeof left); memset(right, 0, sizeof right); memset(echo, 0, sizeof echo);
    for (int i = TAPS; i < 12 * SEC; i++) {
        if (i % (4 * SEC) < SEC) continue; // Starts and stops hard, like the play button.
        for (int k = 0; k < TAPS; k++) { left[i] += sinc[k] * raw[0][i - k]; right[i] += sinc[k] * raw[1][i - k]; }
    }
    for (int i = ROOM; i < 12 * SEC; i++) for (int k = 900; k < ROOM; k++) echo[i] += room_loud * (room[0][k] * left[i - k] + room[1][k] * right[i - k]);
    const Descriptor *d = ladspa_descriptor(0);
    void *b = d->instantiate(d, SEC);
    float on = 1, loud = 0, most = 0;
    d->connect(b, 4, &on);
    for (int again = 0; again < minutes * 5; again++) {
        for (int i = 0; i < 12 * SEC; i++) { mic[i] = echo[i] + (i % (5 * SEC) < 2 * SEC ? voice_loud : 1e-4f) * noise(); loud = fmaxf(loud, fabsf(mic[i])); }
        for (int i = 0; i < 12 * SEC; i += 256) {
            d->connect(b, 0, mic + i); d->connect(b, 1, left + i); d->connect(b, 2, right + i); d->connect(b, 3, out + i);
            d->run(b, 256);
        }
        for (int i = 0; i < 12 * SEC; i++) most = isfinite(out[i]) ? fmaxf(most, fabsf(out[i])) : 1e9f;
    }
    float w = 0;
    for (int h = 0; h < 2; h++) for (int l = 0; l < PARTS; l++) for (int k = 0; k < K; k++) w = fmaxf(w, power(((Bleed *)b)->w[h][l][k]));
    printf("       (largest value in the filter: %.2g)\n", sqrtf(w));
    d->cleanup(b);
    return 20 * log10f(most / loud);
}
// Breaks a filter that has learned well, and gives the loudest output against the loudest mic.
static float broken(float by, float *after) {
    const Descriptor *d = ladspa_descriptor(0);
    Bleed *b = d->instantiate(d, SEC);
    float on = 1, loud = 0, most = 0;
    d->connect(b, 4, &on);
    for (int i = 0; i < 12 * SEC; i += 64) {
        if (i == 6 * SEC) for (int l = 0; l < PARTS; l++) for (int k = 0; k < K; k++) b->w[0][l][k] = by;
        d->connect(b, 0, mic + i); d->connect(b, 1, left + i); d->connect(b, 2, right + i); d->connect(b, 3, out + i);
        d->run(b, 64);
    }
    for (int i = 6 * SEC; i < 12 * SEC; i++) { loud = fmaxf(loud, fabsf(mic[i])); most = isfinite(out[i]) ? fmaxf(most, fabsf(out[i])) : 1e9f; }
    *after = db(echo, NULL, 11 * SEC, 12 * SEC) - db(out, voice, 11 * SEC, 12 * SEC);
    d->cleanup(b);
    return 20 * log10f(most / loud);
}
static int bad;
static void check(const char *what, int ok, float seen) { printf("%s %s (%.1f dB)\n", ok ? "ok  " : "FAIL", what, seen); bad |= !ok; }

int main(void) {
    for (int h = 0; h < 2; h++) for (int i = 900; i < ROOM; i++) room[h][i] = 0.02f * noise() * expf(-(float)(i - 900) / 250);
    for (int i = 0; i < 12 * SEC; i++) {
        float both = noise();
        left[i] = 0.2f * (both + 0.5f * noise()); right[i] = 0.2f * (both + 0.5f * noise());
        // A buzzy voice that starts after five seconds; the speakers get twice as loud after nine.
        if (i > 5 * SEC) voice[i] = 0.02f * sinf(i * 0.016f) * sinf(i * 0.0003f) + 0.01f * sinf(i * 0.0721f + 2 * sinf(i * 0.0002f));
    }
    for (int i = ROOM; i < 12 * SEC; i++) {
        float s = 0;
        for (int k = 900; k < ROOM; k++) s += room[0][k] * left[i - k] + room[1][k] * right[i - k];
        echo[i] = s * (i > 9 * SEC ? 2 : 1);
        mic[i] = voice[i] + echo[i];
    }
    static const int chunks[] = {256, 64, 1024, 0};
    for (int c = 0; c < 4; c++) {
        play(chunks[c], 1);
        printf("%d samples at a time\n", chunks[c]);
        float a = db(echo, NULL, 3 * SEC, 5 * SEC) - db(out, NULL, 3 * SEC, 5 * SEC);
        check("  takes the speakers out", a > 20, a);
        a = db(out, voice, 7 * SEC, 9 * SEC) - db(voice, NULL, 7 * SEC, 9 * SEC);
        check("  keeps the voice as it was", a < -18, a);
        a = db(echo, NULL, 11 * SEC, 12 * SEC) - db(out, voice, 11 * SEC, 12 * SEC);
        check("  finds its way after the volume changed", a > 15, a);
    }
    static const float by[] = {3, 1e6f, NAN};
    for (int i = 0; i < 3; i++) {
        float after, a = broken(by[i], &after);
        printf("a filter broken by %g\n", by[i]);
        check("  is not much louder than the mic", a < 9, a);
        check("  finds its way again", after > 15, after);
    }
    play(256, 0);
    check("off: nothing changes", db(out, mic, 0, 12 * SEC) < -190, db(out, mic, 0, 12 * SEC));
    memcpy(mic, voice, sizeof mic); memset(left, 0, sizeof left); memset(right, 0, sizeof right);
    play(256, 1);
    check("silent speakers: nothing changes", db(out, mic, 0, 12 * SEC) < -190, db(out, mic, 0, 12 * SEC));
    printf("minutes of web audio with pauses\n");
    float a = web(8, 0.3f, 0.01f);
    check("  no blasts while someone talks", a < 3, a);
    a = web(8, 1, 1e-4f);
    check("  no blasts in a quiet room", a < 3, a);
    return bad;
}
