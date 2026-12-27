/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's sound engine: one instrument, a sampled grand piano (the Salamander Grand Piano V3; in the plugin
 * all 30 notes in four velocity layers, stereo) that a granulator reads in grains, straight from the samples.
 * Eight voices; each plays the piano note itself (the dry piano) and sends grains out of the same sample, at the
 * note's pitch, from a position that scans through the sample or stands still (FREEZE). Then a tone filter, a soft
 * "felt", a ping-pong delay and a reverb of variable size.
 * The main loop talks to it through g_* calls (a small queue); g_render runs in the audio interrupt. */
#pragma once
#include <stdint.h>

#define G_SR 44100.0f
#define G_NV 64                         /* voices (notes at once; the FM-1 has 8) */
#define G_NREV 8                        /* grains played backwards at once */
#define G_NG 128                        /* grains at once at most, shared by the voices (CLOUD at 16: 63 % CPU) */

enum { LFO_POS, LFO_PITCH, LFO_FILTER, LFO_PAN, NLFO_TARGET };
enum { HALO_OFF, HALO_OCT, HALO_FIFTH, HALO_OCT5, HALO_MAJ, HALO_MIN, HALO_SUS, HALO_MAJ9, NHALO };
enum { PRESS_OFF, PRESS_DENSITY, PRESS_POSITION, PRESS_VIBRATO, PRESS_SWELL, NPRESS };
enum { PULSE_OFF, PULSE_4, PULSE_8, PULSE_8T, PULSE_16, PULSE_32, NPULSE };
enum { TEX_OFF, TEX_RAIN, TEX_VINYL, TEX_TAPE, TEX_WIND, TEX_SEA, TEX_ROOM, NTEX };

enum { LOW_OFF, LOW_BASS, LOW_DRY, NLOW };
enum { XF_PRISM, XF_LIQUID, XF_GHOSTS, XF_MIRROR, XF_AFTERGLOW, NXF };
typedef struct {                        /* every value 0..1, but ltarget (LFO_*) */
    float tone, dyn, mix;               /* SEL: brightness, velocity response, piano (0) .. grains (1) */
    float size, dens, pos, spray;       /* EDIT: grain size, grains a second, where in the sample, scatter */
    float atk, rel, pedal, freeze;      /* ENV: attack, the grains' release, the piano's damper (pedal), scan .. frozen */
    float lrate, ldepth, wobble;        /* LFO: rate, depth, tape wobble */
    float rsize, rmix, delay, felt;     /* FX: room size, reverb mix, delay, felt (damped, warm) */
    float rev, hamt, width;             /* MAGIC: the share of grains played backwards, of grains in the HALO's
                                         * intervals, the grains' stereo width */
    float tlev, tchar, treact;          /* TEXTURE: level, character (light .. heavy), how much it follows the playing */
    float pamt, mlev, mscan;            /* MAGIC 2: what the keys' pressure does, how much; MEMORY's level, how fast its
                                         * cloud wanders through the phrase */
    float bpm, swing, pump;             /* PULSE: tempo (an outside MIDI clock wins: g_tempo), swing, the pumping */
    uint8_t ltarget, halo, tex, press, pulse;   /* LFO_*, HALO_*, TEX_*, PRESS_*, PULSE_* */
    /* (plugin) the SCALE the keys play in: the HALO's and SPRAY's intervals land on its steps. sn 0: as they are */
    uint8_t sn;
    float sper, sbase, sc[13];          /* its period and steps (cents), its root (MIDI) */
    /* (plugin) INSTRUMENT, each 0..1: TUNING (perfect .. old, honky-tonk), BODY (an upright
    * .. a concert grand, 0.5 as recorded), STRINGS (steel .. bronze .. glass), HAMMER (as recorded .. wood .. metal),
     * RESONANCE (the strings ringing along, the dampers' and the pedal's sounds), CHARACTER (each key its own) */
    float tune, body, strings, hammer, reson, chr;
    /* (plugin) the grains that listen (XF_*), each 0..1, beside the piano, never instead of it */
    float xf[5];
    /* (plugin) LOW SPLIT: keys below lowpt play one bass note at a time (LOW_BASS), and beside the grains, the delay and
     * the room (LOW_DRY); lowg: its gain */
    uint8_t low, lowpt;
    float lowg;
    /* (plugin) the piano beside the grains: 1 LIVE, calculated (FLUEGELSCHLAG's engine, LiveGrand.h), 0 the recording; a note
     * keeps what it was struck with */
    uint8_t live;
    /* (plugin) how loud the engine may get before the processor's limiter takes everything down: the room gives way first */
    float top;
    /* (plugin) VOICE LIMIT: never more notes than this at once (0: all of them, G_NV) */
    uint8_t vmax;
} gparams_t;

void g_init(void);
/* the piano's samples ("PNO2": res/piano.idx + the frames of res/piano.flac, tools/make_piano.py); 1 = taken, 0 = none;
 * the data stays the caller's and must outlive the engine */
int g_samples(const uint8_t *p, uint32_t len);
void g_params(const gparams_t *p);
/* a note: id names it (the same id again strikes it again; g_note_off lets it go), pitch in MIDI semitones, fractions
 * too (the scales between the piano's keys), velocity 0..1 */
void g_note_on(int id, float pitch, float vel);
void g_note_off(int id);
void g_press(int id, float p);          /* a key's pressure, 0..1 (PRESS_*) */
void g_tempo(float bpm);                /* an outside MIDI clock's tempo; 0: none (PULSE plays at its own BPM) */
void g_memory(int on);                  /* MEMORY: 1 the last seconds played, frozen into a cloud of their own; 0 it fades */
int g_memory_on(void);
/* the sequencer: notes and knob moves in a loop of 1 .. 16 bars at the tempo (gparams_t bpm, or an outside clock) */
enum { SEQ_STOP, SEQ_PLAY, SEQ_REC_ON, SEQ_REC_OFF, SEQ_CLEAR };
enum { CLICK_OFF, CLICK_REC, CLICK_ON, NCLICK };
void g_seq(int op);                     /* SEQ_*: play from the top / stop, record (from a bar's count-in when stopped) */
void g_seq_cfg(int bars, int quant_ticks, int click);   /* its length, the grid notes land on (0: as played), CLICK_* */
void g_seq_knob(int k, int v);          /* a knob moved: kept in the loop while it records */
int g_seq_knob_out(int *k, int *v);     /* a knob move the loop plays back: 1 = one (the app sets it) */
/* where it is: playing, recording (1 the count-in, 2 recording), the place 0..1, the bar (0 ..), the events (for the
 * screen: each one's place 0..1, its kind (0 a note's start, 1 its end, 2 a knob move) and pitch) */
int g_seq_state(int *play, int *rec, float *where, int *bar);
int g_seq_event(int i, float *where, int *kind, float *pitch);
uint32_t g_seq_fired(void);             /* notes the loop has played back since the start (the host's checks) */
void g_all_off(void);                   /* every note released (they fade) */
void g_panic(void);                     /* silence now */
void g_pedal(int down);                 /* (plugin) the sustain pedal: the strings ring along, its sound */
void g_pedal_pos(float x);              /* the same with its way, 0..1: half a pedal lifts the dampers half */
void g_render(float *lr, uint32_t n, float gain);   /* (the plugin: floats, -1..1 at gain 1) */
void g_shed(void);                      /* the render ran late: fewer grains for a while (audio interrupt) */

/* for the screen: the grains sounding (where in their sample 0..255, how loud 0..255, their voice), and the voices */
int g_grains(uint8_t *pos, uint8_t *lvl, uint8_t *voice, int max);
int g_voice_pos(int v, uint8_t *note, uint8_t *pos);   /* 1 = voice v sounds: its note, its scan position 0..255 */
void g_keys(float *k88);                 /* (plugin) how loud each of the piano's keys sounds, 0..1 */
float g_level(void);                    /* the output level, 0..1, smoothed */
int g_env(int note, int at);            /* the sample a note plays: its loudness at at (0..255 along it), 0..255 */
