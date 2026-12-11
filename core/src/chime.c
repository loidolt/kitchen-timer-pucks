#include "kt/chime.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#define C6 1047
#define D6 1175
#define E6 1319
#define G6 1568
#define A6 1760
#define C7 2093
#define D7 2349

// Pentatonic, so any of them sound fine together when two pucks ring at once.
static const kt_chime_t k_chimes[KT_CHIME_COUNT] = {
    {"Rise", {{C6, 140, 0}, {E6, 140, 0}, {G6, 140, 0}, {C7, 700, 0}}, 4},        // even steps up
    {"Ding-dong", {{E6, 450, 0}, {C6, 900, 0}}, 2},                         // slow doorbell
    {"Cascade", {{A6, 110, 0}, {G6, 110, 0}, {E6, 110, 0}, {C6, 800, 0}}, 4},     // quick run down
    {"Knock-knock", {{G6, 120, 0}, {G6, 240, 0}, {D7, 800, 0}}, 3},            // da-da-DING
};

const kt_chime_t *kt_chime(unsigned index)
{
    return &k_chimes[index % KT_CHIME_COUNT];
}

// Bell-like partials (ratios of a small struck bar/bell) and their levels. KT_NOTE_SOFT uses
// the same ratios with only the fundamental and a faint octave.
static const float k_ratio[KT_SYNTH_PARTIALS] = {1.0f, 2.0f, 2.76f, 5.40f};
static const float k_level[KT_SYNTH_PARTIALS] = {1.0f, 0.45f, 0.30f, 0.12f};
static const float k_level_soft[KT_SYNTH_PARTIALS] = {1.0f, 0.12f, 0.0f, 0.0f};
#define LEVEL_SUM 1.87f
#define LEVEL_SUM_SOFT 1.12f

// Ring time from the note length: short notes are clicks, long notes ring like a bell.
static float tau_ms(uint16_t dur_ms)
{
    if (dur_ms < 30) return (float)dur_ms / 3.0f;
    float t = (float)dur_ms * 1.5f;
    if (t < 300.0f) t = 300.0f;
    if (t > 900.0f) t = 900.0f;
    return t;
}

static uint32_t life_ms(uint16_t dur_ms)
{
    if (dur_ms < 30) return dur_ms;
    float l = tau_ms(dur_ms) * 4.5f;
    return (uint32_t)(l > 2500.0f ? 2500.0f : l);
}

static void strike(kt_synth_t *s, const kt_note_t *n)
{
    // Free voice, else steal the oldest.
    kt_voice_t *v = &s->voice[0];
    for (int i = 0; i < KT_SYNTH_VOICES; i++) {
        if (!s->voice[i].active) {
            v = &s->voice[i];
            break;
        }
        if (s->voice[i].age > v->age) v = &s->voice[i];
    }
    memset(v, 0, sizeof(*v));
    const float sr = (float)s->sample_rate;
    const float tau = tau_ms(n->dur_ms) * sr / 1000.0f;
    const bool soft = (n->flags & KT_NOTE_SOFT) != 0;
    const float *level = soft ? k_level_soft : k_level;
    const float level_sum = soft ? LEVEL_SUM_SOFT : LEVEL_SUM;
    for (int k = 0; k < KT_SYNTH_PARTIALS; k++) {
        if (level[k] == 0.0f) continue;
        const float f = (float)n->freq_hz * k_ratio[k];
        if (f >= 0.45f * sr) continue;  // would alias: leave this partial silent
        const float w = 2.0f * (float)M_PI * f / sr;
        v->rot_re[k] = cosf(w);
        v->rot_im[k] = sinf(w);
        v->re[k] = 1.0f;
        v->im[k] = 0.0f;
        v->amp[k] = level[k] / level_sum;
        v->decay[k] = expf(-(1.0f + 1.5f * (float)k) / tau);  // higher partials die faster
    }
    v->attack = s->sample_rate / (soft ? 200 : 500);  // 5 ms soft, 2 ms bell
    v->life = life_ms(n->dur_ms) * s->sample_rate / 1000;
    v->active = 1;
}

void kt_synth_start(kt_synth_t *s, const kt_note_t *notes, size_t count, uint32_t sample_rate, int volume)
{
    memset(s, 0, sizeof(*s));
    if (count > KT_SYNTH_MAX_NOTES) count = KT_SYNTH_MAX_NOTES;
    memcpy(s->notes, notes, count * sizeof(*notes));
    s->count = count;
    s->sample_rate = sample_rate ? sample_rate : 16000;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    s->gain = (float)volume / 100.0f;
}

size_t kt_synth_render(kt_synth_t *s, int16_t *out, size_t frames)
{
    size_t n = 0;
    for (; n < frames; n++) {
        while (s->next < s->count && s->t >= s->next_onset) {
            const kt_note_t *note = &s->notes[s->next++];
            if (note->freq_hz) strike(s, note);
            s->next_onset += (uint32_t)note->dur_ms * s->sample_rate / 1000;
        }

        int any = 0;
        float mix = 0.0f;
        for (int i = 0; i < KT_SYNTH_VOICES; i++) {
            kt_voice_t *v = &s->voice[i];
            if (!v->active) continue;
            any = 1;
            float x = 0.0f;
            for (int k = 0; k < KT_SYNTH_PARTIALS; k++) {
                if (v->amp[k] == 0.0f) continue;
                const float re = v->re[k] * v->rot_re[k] - v->im[k] * v->rot_im[k];
                const float im = v->re[k] * v->rot_im[k] + v->im[k] * v->rot_re[k];
                v->re[k] = re;
                v->im[k] = im;
                x += v->amp[k] * im;
                v->amp[k] *= v->decay[k];
            }
            if (v->age < v->attack) x *= (float)v->age / (float)v->attack;
            const uint32_t fade = s->sample_rate / 33;  // last 30 ms: fade to zero, no click
            if (v->life - v->age < fade) x *= (float)(v->life - v->age) / (float)fade;
            mix += x;
            v->age++;
            if ((v->age & 1023) == 0) {  // keep the phasors on the unit circle
                for (int k = 0; k < KT_SYNTH_PARTIALS; k++) {
                    const float m = sqrtf(v->re[k] * v->re[k] + v->im[k] * v->im[k]);
                    if (m > 0.0f) v->re[k] /= m, v->im[k] /= m;
                }
            }
            if (v->age >= v->life) v->active = 0;
        }

        if (!any && s->next >= s->count) break;  // finished
        // Gentle limiter: overlapping bells never hard-clip.
        float y = mix * 0.9f * s->gain;
        y = y / (1.0f + 0.25f * fabsf(y));
        out[n] = (int16_t)(y * 32000.0f);
        s->t++;
    }
    return n;
}

uint32_t kt_synth_length_ms(const kt_note_t *notes, size_t count)
{
    uint32_t onset = 0, end = 0;
    for (size_t i = 0; i < count; i++) {
        if (notes[i].freq_hz) {
            const uint32_t e = onset + life_ms(notes[i].dur_ms);
            if (e > end) end = e;
        }
        onset += notes[i].dur_ms;
    }
    return onset > end ? onset : end;
}
