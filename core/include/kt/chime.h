// Chime patterns and a small bell synthesizer, shared by the firmware and the simulator.
//
// A note's dur_ms is the time until the next note starts; the bell keeps ringing past it
// (up to KT_SYNTH_VOICES notes overlap). freq_hz 0 is a rest.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
    uint16_t flags;  // KT_NOTE_*; 0 = bell
} kt_note_t;

// A near-pure tone (fundamental and a faint octave, no bell partials) with a softer
// attack: for UI cues and clicks. Bells stay for alarms. The tiny speaker makes the bell's
// upper partials (up to 5.4x the note) sound harsh on short cues.
#define KT_NOTE_SOFT 0x0001

#define KT_CHIME_COUNT 4
#define KT_CHIME_MAX_NOTES 8

typedef struct {
    const char *name;
    kt_note_t notes[KT_CHIME_MAX_NOTES];
    uint8_t count;
} kt_chime_t;

// One recognisable pattern per puck: different contour AND rhythm, so they can be told
// apart by ear from another room. index wraps around.
const kt_chime_t *kt_chime(unsigned index);

// ---- synthesizer ------------------------------------------------------------------

#define KT_SYNTH_VOICES 4
#define KT_SYNTH_PARTIALS 4
#define KT_SYNTH_MAX_NOTES 32

typedef struct {
    float re[KT_SYNTH_PARTIALS], im[KT_SYNTH_PARTIALS];  // rotating phasors
    float rot_re[KT_SYNTH_PARTIALS], rot_im[KT_SYNTH_PARTIALS];
    float decay[KT_SYNTH_PARTIALS];  // per-sample amplitude multiplier
    float amp[KT_SYNTH_PARTIALS];
    uint32_t age;                    // samples since the strike
    uint32_t attack;                 // attack length in samples
    uint32_t life;                   // samples until the voice is silent
    int active;
} kt_voice_t;

typedef struct {
    kt_note_t notes[KT_SYNTH_MAX_NOTES];
    size_t count, next;
    uint32_t sample_rate;
    float gain;
    uint32_t t, next_onset;
    kt_voice_t voice[KT_SYNTH_VOICES];
} kt_synth_t;

// volume 0..100 scales the samples (the firmware passes 100 and sets the codec volume).
void kt_synth_start(kt_synth_t *s, const kt_note_t *notes, size_t count, uint32_t sample_rate, int volume);
// Render up to `frames` mono samples. Returns how many were written; 0 = finished.
size_t kt_synth_render(kt_synth_t *s, int16_t *out, size_t frames);
// Total length including the last bell's ring-out.
uint32_t kt_synth_length_ms(const kt_note_t *notes, size_t count);

#ifdef __cplusplus
}
#endif
