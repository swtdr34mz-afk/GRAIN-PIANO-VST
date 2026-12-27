/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's sound engine. See grain.h. Single precision only, no double, no libc.
 * The render works in chunks of 32 frames: envelopes, the LFO, the filters' coefficients and the grains' births are
 * updated per chunk, the voices, grains and effects per sample.
 *
 * The plugin's samples (tools/make_piano.py: the full Salamander grand, 30 notes x 4 velocity layers, stereo, 16 bits)
 * are read in place. The FM-1 mod's were nine notes of 4-bit ADPCM: here a grain starts anywhere at once. g_samples
 * keeps each sample's loudness every 256 frames (a grain from the quiet tail is lifted, so FREEZE and POSITION work the
 * whole length). The dry voice plays both channels, the grains the middle (left + right). */
#include "grain.h"
#include "fastmath.h"
#include "plat.h"

#define SR G_SR
#define CHUNK 32u
#define CK_SH 8u                        /* a block of 256 frames: the loudness is kept per block */
#define CK_MAX 131072u                  /* the 120 samples (614 s at 44,100 Hz) take about 105,700 */
#define MS_MAX 2048u                    /* blocks in one sample at most (the longest: 7.5 s, 1,292) */
#define SMP_MAX 192
#define RV_MAXL 8192u                   /* the reverb's lines (a power of two) */
#define RV_NL 8                         /* (plugin) eight lines; before them four diffusers per side and the first echoes */
#define RV_PRE 8192u
#define DL_N 18000u                     /* the ping-pong delay, per side: 0.41 s (MEMORY took the rest) */
#define DL_L 12000u                     /* its left time (0.27 s) and right (0.4 s) */
#define DL_R 17640u
#define MEM_N 96000u                    /* MEMORY: the last 2.2 s played, stereo, as it was (the FM-1: 22 kHz, 8 bits) */
#define G_NM 6                          /* MEMORY's grains at once */

static void zero(void *d, uint32_t n) { uint8_t *p = (uint8_t *)d; while (n--) *p++ = 0; }
static void copy(void *d, const void *s, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    while (n--) *p++ = *q++;
}

/* ------------------------------------------------------------------ big buffers (the pool on the device) --- */
static uint16_t ck_gain[CK_MAX] PLAT_POOL;   /* a grain's lift there, Q8 (256 = as it is) */
static uint8_t smp_env[CK_MAX];         /* each block's loudness, 0..255 of the note's loudest (the screen's outline) */
static float rv_line[RV_NL][RV_MAXL] PLAT_POOL;
static float rv_pre[2][RV_PRE] PLAT_POOL;
static float rv_ap[2][4][1024] PLAT_POOL;
static float dl_buf[2][DL_N] PLAT_POOL;
#define RB_N 16384u                     /* a backwards grain: at most so many frames */
static float mem_buf[2][MEM_N] PLAT_POOL;
#define MEM_BLK 512u                    /* MEMORY's loudness, a block of 512 samples each: where its grains may start */
static uint8_t mem_loud[MEM_N / MEM_BLK + 1u];

/* ------------------------------------------------------------------ the samples --- */
typedef struct { uint8_t root, layer, kind, pad1; uint32_t off, len, loop; } smp_ent_t;
enum { SK_NOTE, SK_REL, SK_PDOWN, SK_PUP };   /* a note; the damper falling back (a key let go); the pedal down, up */
static const int16_t *smp_pcm;          /* the frames, left and right */
static smp_ent_t smp_e[SMP_MAX];
static uint32_t ck_off[SMP_MAX];
static int smp_n, smp_nl;               /* samples, velocity layers */
static float smp_ratio;                 /* the samples' rate / SR */

typedef struct {                        /* a reader on one sample */
    const int16_t *d;
    uint32_t pos, len, loop;
} dec_t;

/* the next frame (the middle, or both sides); at the sample's end it goes on from the loop's start */
static inline int32_t dec_next(dec_t *s)
{
    int32_t out = ((int32_t)s->d[2u * s->pos] + (int32_t)s->d[2u * s->pos + 1u]) >> 1;
    if (++s->pos >= s->len) s->pos = s->loop;
    return out;
}
static inline void dec_next2(dec_t *s, float *l, float *r)
{
    *l = (float)s->d[2u * s->pos];
    *r = (float)s->d[2u * s->pos + 1u];
    if (++s->pos >= s->len) s->pos = s->loop;
}

/* (plugin) between the frames: i0 the one at or before the place, fr past it; past the end it goes on from the loop */
static inline void smp_at(const float (*tab)[gpsinc::TAPS], const dec_t *s, uint32_t i0, float fr, float *l, float *r)
{
    int16_t t[2 * gpsinc::TAPS];
    int k;
    while (i0 >= s->len) i0 -= s->len - s->loop;
    if (i0 >= (uint32_t)gpsinc::BEFORE && i0 + (uint32_t)(gpsinc::TAPS - gpsinc::BEFORE) <= s->len) {
        gpsinc::read(tab, s->d + 2u * (i0 - (uint32_t)gpsinc::BEFORE), fr, l, r);
        return;
    }
    for (k = 0; k < gpsinc::TAPS; k++) {
        int32_t q = (int32_t)i0 + k - gpsinc::BEFORE;
        if (q >= (int32_t)s->len) q = (int32_t)s->loop + (q - (int32_t)s->len) % (int32_t)(s->len - s->loop);
        t[2 * k] = q < 0 ? 0 : s->d[2 * q];
        t[2 * k + 1] = q < 0 ? 0 : s->d[2 * q + 1];
    }
    gpsinc::read(tab, t, fr, l, r);
}

static void dec_start(dec_t *s, int e)
{
    const smp_ent_t *x = &smp_e[e];
    s->d = smp_pcm + 2u * x->off; s->len = x->len; s->loop = x->loop; s->pos = 0;
}

static void dec_seek(dec_t *s, int e, uint32_t p)
{
    dec_start(s, e);
    s->pos = p >= s->len ? s->len - 1u : p;
}

/* "PNO2", count, rate, channels (2); 16 bytes per sample; then the frames (int16, left and right) */
int g_samples(const uint8_t *p, uint32_t len)
{
    uint32_t n, i, magic, rate, ch, total = 0, data, frames = 0;
    smp_pcm = 0; smp_n = 0; smp_nl = 0;
    if (!p || len < 16u) return 0;
    copy(&magic, p, 4); copy(&n, p + 4, 4); copy(&rate, p + 8, 4); copy(&ch, p + 12, 4);
    if (magic != 0x324F4E50u || n == 0u || n > SMP_MAX || ch != 2u || len < 16u + n * 16u || rate < 8000u ||
        rate > 96000u)
        return 0;
    data = 16u + n * 16u;
    for (i = 0; i < n; i++) {
        smp_ent_t e;
        copy(&e, p + 16u + i * 16u, 16u);
        if (e.len < 1024u || e.loop >= e.len || e.off + e.len > (len - data) / 4u || e.layer >= 16u) return 0;
        smp_e[i] = e;
        ck_off[i] = total;
        total += (e.len + (1u << CK_SH) - 1u) >> CK_SH;
        if (total > CK_MAX) return 0;
        if (e.kind == SK_NOTE && e.layer + 1 > smp_nl) smp_nl = e.layer + 1;
        frames += e.len;
    }
    (void)frames;
    smp_pcm = (const int16_t *)(const void *)(p + data);
    smp_n = (int)n;
    /* every sample read once: each block's loudness (RMS over 1024 frames around it) */
    for (i = 0; i < n; i++) {
        static float ms[MS_MAX], rr[MS_MAX];   /* each block's mean square, then its RMS around it */
        dec_t d;
        uint32_t k, j, len = smp_e[i].len, nb = (len + (1u << CK_SH) - 1u) >> CK_SH;
        float top = 0.0f;
        if (nb > MS_MAX) { smp_n = 0; return 0; }
        dec_start(&d, (int)i);
        for (j = 0; j < len; j++) {
            float x;
            if (!(j & ((1u << CK_SH) - 1u))) ms[j >> CK_SH] = 0.0f;
            x = (float)dec_next(&d) * (1.0f / 32768.0f);
            ms[j >> CK_SH] += x * x * (1.0f / (float)(1u << CK_SH));
        }
        for (k = 0; k < nb; k++) {
            float a = 0.0f;
            int32_t q, c = 0;
            for (q = (int32_t)k - 1; q <= (int32_t)k + 2; q++)
                if (q >= 0 && q < (int32_t)nb) { a += ms[q]; c++; }
            rr[k] = fm_sqrtf(a / (float)c);
            if (rr[k] > top) top = rr[k];
        }
        for (k = 0; k < nb; k++)        /* the outline the screen draws */
            smp_env[ck_off[i] + k] = (uint8_t)(top > 0.0f ? fm_minf(255.0f, rr[k] / top * 255.0f) : 0.0f);
        for (k = 0; k < nb; k++) {      /* a grain from a quiet part is lifted most of the way, never more than 18 dB */
            float g = rr[k] > 1e-6f ? top / rr[k] : 12.0f;
            g = fm_powf(fm_clampf(g, 1.0f, 12.0f), 0.8f);
            ck_gain[ck_off[i] + k] = (uint16_t)(g * 256.0f);
        }
    }
    smp_ratio = (float)rate / SR;
    return 1;
}

/* the sample nearest pitch m in velocity layer lay */
static int smp_nearest(float m, int lay)
{
    int i, best = 0;
    float bd = 1e9f;
    if (lay >= smp_nl) lay = smp_nl - 1;
    for (i = 0; i < smp_n; i++) {
        float d = fm_fabsf(m - (float)smp_e[i].root);
        if (smp_e[i].kind == SK_NOTE && smp_e[i].layer == lay && d < bd) { bd = d; best = i; }
    }
    return best;
}

/* the layer for a velocity, with fractions: between two layers the dry voice blends them. DYNAMICS at 0 plays the
 * third of four always (the FM-1's layer, 12 of 16) */
static float smp_layerf(float vel, float dyn)
{
    float ve = dyn * vel + (1.0f - dyn) * 0.7f;
    return fm_clampf(ve * (float)smp_nl - 0.7f, 0.0f, (float)(smp_nl - 1));
}
static int smp_layer(float vel, float dyn) { return (int)(smp_layerf(vel, dyn) + 0.5f); }
/* the sample of a kind nearest pitch m (-1: none) */
static int smp_kind(float m, int kind)
{
    int i, best = -1;
    float bd = 1e9f;
    for (i = 0; i < smp_n; i++)
        if (smp_e[i].kind == kind && fm_fabsf(m - (float)smp_e[i].root) < bd) { bd = fm_fabsf(m - (float)smp_e[i].root); best = i; }
    return best;
}
/* a key's own number -1..1 (CHARACTER, TUNING): the same every time */
static float key_rnd(int note, uint32_t salt)
{
    uint32_t h = ((uint32_t)note + 1u) * 2654435761u ^ salt * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return (float)(h & 0xFFFFu) * (2.0f / 65535.0f) - 1.0f;
}

/* ------------------------------------------------------------------ the command queue (main loop -> render) --- */
enum { CMD_ON, CMD_OFF, CMD_ALLOFF, CMD_PANIC, CMD_PRESS, CMD_TEMPO, CMD_MEM, CMD_SEQ, CMD_SEQCFG, CMD_KNOB, CMD_PEDAL };
typedef struct { uint8_t t; uint16_t note; float pitch, vel; } cmd_t;
#define QN 1024u                       /* (plugin: the pedal up lets 128 keys go at once, a chord may press them all) */
static cmd_t cq[QN];
static volatile uint32_t cq_head, cq_tail;
static gparams_t pbuf[2];
static volatile uint32_t pcur;

static void push(uint8_t t, int note, float pitch, float vel)
{
    uint32_t h = cq_head, nh = (h + 1u) % QN;
    if (nh == cq_tail) return;          /* full (the render is not running): dropped */
    cq[h].t = t; cq[h].note = (uint16_t)note; cq[h].pitch = pitch; cq[h].vel = vel;
    GP_BARRIER();
    cq_head = nh;
}
void g_note_on(int id, float pitch, float vel) { push(CMD_ON, id, fm_clampf(pitch, 12.0f, 120.0f), vel); }
void g_note_off(int id) { push(CMD_OFF, id, 0.0f, 0.0f); }
void g_all_off(void) { push(CMD_ALLOFF, 0, 0.0f, 0.0f); }
void g_press(int id, float p) { push(CMD_PRESS, id, 0.0f, p); }
void g_tempo(float bpm) { push(CMD_TEMPO, 0, bpm, 0.0f); }
void g_memory(int on) { push(CMD_MEM, on != 0, 0.0f, 0.0f); }
void g_seq(int op) { push(CMD_SEQ, op, 0.0f, 0.0f); }
void g_seq_cfg(int bars, int quant, int click) { push(CMD_SEQCFG, bars, (float)quant, (float)click); }
void g_seq_knob(int k, int v) { push(CMD_KNOB, k, 0.0f, (float)v); }
void g_panic(void) { push(CMD_PANIC, 0, 0.0f, 0.0f); }
void g_pedal(int down) { push(CMD_PEDAL, down != 0, down ? 1.0f : 0.0f, 0.0f); }
void g_pedal_pos(float x) { push(CMD_PEDAL, x >= 0.5f, fm_clampf((x - 0.15f) * (1.0f / 0.7f), 0.0f, 1.0f), 0.0f); }
void g_params(const gparams_t *p)       /* into the buffer the render does not read, then swapped */
{
    uint32_t nx = pcur ^ 1u;
    pbuf[nx] = *p;
    GP_BARRIER();
    pcur = nx;
}

/* ------------------------------------------------------------------ state (render side) --- */
typedef struct {
    uint8_t on, held, e, dry_on, ng;
    uint8_t kill, pheld;                /* 1: taken for another note: it fades out first (no click), then pnote;
                                         * 2: let go for good (struck again elsewhere): it fades out, then off; 3: slowly */
    uint8_t low, plow;                  /* LOW SPLIT: a bass note (LOW_*); the next one's */
    uint16_t note, pnote;               /* the note's id, the next one's */
    float m, pm, pvel, kf;              /* the pitch (MIDI, fractions too), the next note's pitch and velocity; the fade */
    float press, ptarget, sw;           /* the key's pressure (gliding to ptarget), SWELL's gain from it this chunk */
    float vel, amp, pan, rate;          /* rate: the step through its sample for its pitch (per chunk, with the wobble) */
    dec_t dry;
    float dfrac, dg, dgt;               /* the dry voice: where between two frames, its fade at the loop */
    float gvp, rlp, rlpr, dmp;          /* its gain at the last chunk's end; the damper: felt on the string, dulling it */
    float denv, aenv, genv;             /* the damper (1 until released), the attack, the grains' envelope */
    float vlp, vlpr, va;                /* the velocity's brightness on the dry voice: its low-pass and coefficient */
    /* (plugin) INSTRUMENT: the layer above and its share; the unison string (TUNING); the key's own detune (cents) and
     * level; the glass partials; the hammer's attack, its knock, the metal's ping */
    uint8_t ea_, eb;
    float lx;
    dec_t dryb;
    dec_t dryu;
    float ufrac, urate;
    float kdet, klev;
    float gph1, gph2, genv2, gf;        /* glass: the partials' phases, their envelope, the note's frequency / SR */
    float hk, hkn, hhp, hhpr, mph, menv, knk;
    float scan;                         /* how far the grains' position has moved since the note began (samples) */
    float gnext;                        /* samples to the next grain */
    uint32_t age;
    uint8_t live;                       /* (plugin) the LIVE piano plays it (lv, its strings), not the recording */
    float bend, gtune, ldmp;                  /* its pitch now against the pitch struck (a ratio less one); the grains' share of the tuning */
} voice_t;

typedef struct {
    uint8_t on, v;
    dec_t d;                            /* d.pos: the frame at or before its place (it runs down when rev) */
    uint8_t rev, rb;                    /* played backwards (rb: its place among the G_NREV) */
    float frac, rmul, step, ph, inc, amp, pl, pr, gl, gr;   /* gl, gr: its gain now, each side (gliding to gtl, gtr) */
    float gtl, gtr;
} grain_t;

static struct {
    gparams_t p;
    voice_t v[G_NV];
    grain_t g[G_NG];
    uint32_t rng, age;
    float lfo_ph, wob1, wob2;
    float tlpl, tlpr, ta;               /* the tone filter */
    float level;
    uint32_t dl_w, rv_w;
    float dl_lpl, dl_lpr;
    float rv_gs[RV_NL], rv_g[RV_NL], rv_lp[RV_NL], rv_mph;
    float rs_a, rs_b, rs_x;             /* the room's size: now, the next one, how far it has faded over (no gliding: that
                                         * would bend the pitch of the whole tail) */
    float rv_wo[RV_NL];                 /* the lines' wander at the last chunk's end */
    int rv_run;
    float lc[3][2];                     /* the room's and the delay's low cut (160 Hz, 12 dB): no bass in there */
    float yd, yw, yg1, yg;              /* the room gives way: how loud the piano and the room are, the room's gain (twice smoothed) */
    float rv_in;                        /* the room opens: what goes in fades in (or it would start with a jump) */
    float ul0, gl0, hm0, wd0, mt0;                     /* TUNING's second string, STRINGS' glass at the last chunk's end */
    /* the knobs glide: q is what sounds, E.p where they stand; the ones at the end of the chain per sample */
    gparams_t q;
    int q_on;
    float fenv, s_grg, s_wet, s_send, s_fb, s_ta, s_felt, s_pan, s_pump, s_txg;
    uint8_t texnow;                     /* the texture sounding (another one: this one fades out first) */
    float rv_hpl, rv_hpr;
    float gain_s;
    uint32_t glimit, gcalm;             /* grains allowed now (g_shed lowers it, a calm second raises it again) */
    uint32_t rb_busy;                   /* the backwards buffers in use (bits) */
    uint8_t rev_born;                   /* a backwards grain born this chunk (one a chunk: its decoding takes time) */
    float txf;                          /* the texture's own fade: it goes when the playing has gone */
    float lowz[2];                      /* the dry bass's tone filter */
    float act;                          /* how much is being played, 0..1, smoothed (the texture's REACT) */
    /* the textures */
    float tx_lp[4], tx_vl[2], tx_hp[2], tx_svl[2], tx_svb[2], tx_ph, tx_ph2, tx_walk, tx_gust, tx_env[2];
    float dr_y1[4], dr_y2[4], dr_a1[4], dr_a2[4], dr_pl[4], dr_pr[4];   /* rain drops: four resonators */
    float dr_x[4];                      /* a drop's push, still to come */
    uint32_t dr_n[4];
    uint8_t dr_next;
    /* PULSE, the pressure's vibrato */
    float ext_bpm, pul_left, pump, vib_ph;
    uint32_t pul_n;
    /* MEMORY */
    uint32_t mem_w, mem_fill;           /* where it writes, how much it holds */
    float mem_g, mem_gt, mem_pos, mem_next;
    uint8_t mem_frozen, mem_on;
    struct { uint8_t on; float pos, step, ph, inc, pl, pr, gl, gr, tl, tr; } mg[G_NM];
} E;
static const float RV_BASE[RV_NL] = {1123.0f, 1381.0f, 1607.0f, 1949.0f, 2269.0f, 2617.0f, 3001.0f, 3433.0f};
static const uint16_t RV_AP[2][4] = {{142u, 107u, 379u, 277u}, {151u, 113u, 397u, 263u}};
/* the first echoes off the walls: where (samples at size 1), how loud, each side */
static const float RV_ET[2][6] = {{331.0f, 743.0f, 1129.0f, 1693.0f, 2389.0f, 3067.0f}, {421.0f, 673.0f, 1277.0f, 1811.0f, 2213.0f, 3253.0f}};
static const float RV_EG[6] = {0.62f, -0.50f, 0.44f, 0.36f, -0.29f, 0.23f};

/* (plugin) LIVE: FLUEGELSCHLAG's calculated piano, a set of strings per voice, and the open strings (LiveGrand.h) */
static grandlive::Voice lvv[G_NV];
static grandlive::Open lopen;

/* for the screen */
static volatile uint8_t disp_pos[G_NG], disp_lvl[G_NG], disp_v[G_NG], disp_n;

static inline float rnd(void)           /* -1 .. 1 */
{
    E.rng ^= E.rng << 13; E.rng ^= E.rng >> 17; E.rng ^= E.rng << 5;
    return (float)(int32_t)E.rng * (1.0f / 2147483648.0f);
}
static inline float rndu(void) { return 0.5f + 0.5f * rnd(); }
static inline float chunk_coef(float secs) { return fm_expf(-(float)CHUNK / (fm_maxf(secs, 0.001f) * SR)); }
static inline float exp_range(float x, float lo, float hi) { return lo * fm_powf(hi / lo, x); }

/* ------------------------------------------------------------------ the instrument (plugin) --- */
/* RESONANCE: strings tuned to the SCALE's steps (two octaves and a half from its root, two octaves down), each a comb
 * with a damper: lifted by the pedal (or PEDAL), or by a key of its name held; fed by the dry piano */
#define RS_N 18
#define RS_LEN 1024u
#define NZ_N 6
static float rs_buf[RS_N][RS_LEN];
static struct {
    int sus;                            /* the sustain pedal */
    float lift;                         /* how far it lifts the dampers, 0..1 (half pedal) */
    uint32_t hrng;                      /* no two strikes the same: its own chance */
    float rs_in;                        /* RESONANCE opens: what goes in fades in */
    float rs_fs[RS_N];
    float rs_o[RS_N], rs_os[RS_N];      /* each ringing string's level (it fades to be tuned anew), per sample */
    float rs_d[RS_N], rs_fb[RS_N], rs_lp[RS_N], rs_p[RS_N];
    uint32_t rs_w;
    struct { uint8_t on; dec_t d; float g, pan; } nz[NZ_N];   /* the dampers' and the pedal's sounds */
    float bz[2][4], bb[6], bp[6], bk, bw;   /* BODY: two biquads per side (low shelf, the box), their coefficients */
    float bbt[6], bpt[6], bbi[6], bpi[6], bwt, bwi;   /* where BODY's filters go, a sample's step */
    uint32_t bi;
    float lev_env, lev_g;               /* the grains' level rider */
    int live12;                         /* LIVE, in a scale of the piano's own keys: the open strings answer */
    float rs_lv;                        /* the strings of rs_buf: heard (not then), gliding */
} I;

/* a damper's or the pedal's sound, from sample e (-1: none), at gain g, near pitch m (its place in the stereo) */
static void noise(int e, float g, float m)
{
    int j, f = -1;
    if (e < 0 || g <= 0.001f || E.p.reson <= 0.001f) return;
    for (j = 0; j < NZ_N; j++) if (!I.nz[j].on) { f = j; break; }
    if (f < 0) return;
    dec_start(&I.nz[f].d, e);
    I.nz[f].g = g * 0.45f * E.p.reson * (1.0f / 32768.0f);   /* (quiet: a real damper is) */
    I.nz[f].pan = fm_clampf((m - 66.0f) * (1.0f / 40.0f), -0.6f, 0.6f);
    I.nz[f].on = 1;
}

/* RBJ biquads: a low shelf, a peak (gain in dB) */
static void bq_shelf(float *c, float f, float db)
{
    float A = fm_exp2f(db * (0.5f * 0.166096405f)), w = 6.2831853f * f / SR, cs = fm_cosf(w), sn = fm_sinf(w);
    float al = sn * 0.5f * 1.41421356f, sa = 2.0f * fm_sqrtf(A) * al;
    float b0 = A * ((A + 1.0f) - (A - 1.0f) * cs + sa), b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs);
    float b2 = A * ((A + 1.0f) - (A - 1.0f) * cs - sa), a0 = (A + 1.0f) + (A - 1.0f) * cs + sa;
    float a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cs), a2 = (A + 1.0f) + (A - 1.0f) * cs - sa;
    c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
}
static void bq_peak(float *c, float f, float q, float db)
{
    float A = fm_exp2f(db * (0.5f * 0.166096405f)), w = 6.2831853f * f / SR, cs = fm_cosf(w), al = fm_sinf(w) / (2.0f * q);
    float a0 = 1.0f + al / A;
    c[0] = (1.0f + al * A) / a0; c[1] = -2.0f * cs / a0; c[2] = (1.0f - al * A) / a0;
    c[3] = -2.0f * cs / a0; c[4] = (1.0f - al / A) / a0;
}
static inline float bq(const float *c, float *z, float x)   /* (transposed direct form II) */
{
    float y = c[0] * x + z[0];
    z[0] = c[1] * x - c[3] * y + z[1];
    z[1] = c[2] * x - c[4] * y;
    return y;
}

/* per chunk: the strings' tuning and dampers, BODY's filters */
static void instrument_chunk(const gparams_t *p)
{
    int k, i, s = 0, per = 0;
    float open_all = fm_maxf(I.lift, p->pedal * p->pedal), t60 = 2.5f + 4.5f * p->reson;
    I.live12 = p->live;
    if (p->sn) {
        if (fm_fabsf(p->sper - 1200.0f) > 1.0f) I.live12 = 0;
        for (k = 0; k < p->sn && k < 13; k++) if (fm_fabsf(p->sc[k] * 0.01f - fm_floorf(p->sc[k] * 0.01f + 0.5f)) > 0.03f) I.live12 = 0;
    }
    for (k = 0; k < RS_N; k++) {
        float m;
        if (p->sn && p->sper >= 1.0f) {
            m = p->sbase - 24.0f + ((float)per * p->sper + p->sc[s]) * 0.01f;
            if (++s >= p->sn || s >= 13) { s = 0; per++; }
        } else m = 36.0f + (float)k;
        if (I.rs_d[k] < 8.0f) I.rs_o[k] = 1.0f;     /* (the first time) */
        else if (fm_fabsf(m - I.rs_p[k]) > 0.005f) {   /* another scale: this string fades, then it is tuned anew */
            I.rs_o[k] = fm_maxf(0.0f, I.rs_o[k] - 0.05f);
            if (p->reson <= 0.001f) I.rs_os[k] = 0.0f;
            if (I.rs_os[k] > 0.0003f) continue;
            zero(rs_buf[k], sizeof rs_buf[k]); I.rs_lp[k] = 0.0f; I.rs_o[k] = 0.0f;
        } else I.rs_o[k] = fm_minf(1.0f, fm_maxf(0.0f, I.rs_o[k]) + 0.05f);
        I.rs_p[k] = m;
        I.rs_d[k] = fm_clampf(SR / (440.0f * fm_exp2f((m - 69.0f) * (1.0f / 12.0f))) - 1.0f, 8.0f, (float)RS_LEN - 4.0f);
    }
    for (k = 0; k < RS_N; k++) {
        float open = open_all, target;
        for (i = 0; i < G_NV; i++) {    /* a key held: its strings free, in every octave */
            const voice_t *v = &E.v[i];
            float d;
            if (!v->on || !v->held || v->kill) continue;
            d = v->m - I.rs_p[k];
            d -= 12.0f * (float)(int32_t)(d * (1.0f / 12.0f) + (d >= 0.0f ? 0.5f : -0.5f));
            if (fm_fabsf(d) < 0.3f) { open = 1.0f; break; }
        }
        target = fm_exp2f(-9.965784f * I.rs_d[k] / (SR * (0.06f + open * t60)));
        I.rs_fb[k] = target;            /* (glides per sample, rs_fs) */
    }
    if (p->body != I.bk) {              /* BODY: small = boxy, a thin bass, narrow; big = a deep, wide bass */
        float b = p->body;
        const int fresh = I.bw <= 0.0f;     /* (the first time: at once) */
        I.bk = b;
        bq_shelf(I.bbt, 140.0f, (b - 0.5f) * 16.0f);
        bq_peak(I.bpt, 520.0f, 1.1f, fm_maxf(0.0f, 0.5f - b) * 12.0f);
        I.bwt = fm_minf(1.0f, 0.55f + 0.9f * b);   /* (small: narrower) */
        if (fresh) { for (i = 0; i < 5; i++) { I.bb[i] = I.bbt[i]; I.bp[i] = I.bpt[i]; } I.bw = I.bwt; }
        else {                          /* the filters turn in lines through the chunk */
            for (i = 0; i < 5; i++) { I.bbi[i] = (I.bbt[i] - I.bb[i]) * (1.0f / (float)CHUNK); I.bpi[i] = (I.bpt[i] - I.bp[i]) * (1.0f / (float)CHUNK); }
            I.bwi = (I.bwt - I.bw) * (1.0f / (float)CHUNK);
            I.bi = CHUNK;
        }
    }
}

/* per sample: the dry piano (dl, dr) through BODY, the strings ringing along and the noises added */
static inline void instrument(const gparams_t *p, float *dl, float *dr)
{
    float l = *dl, r = *dr, x, rl = 0.0f, rr = 0.0f, w;
    int k, j;
    for (j = 0; j < NZ_N; j++) {        /* the dampers', the pedal's sounds */
        float a, b;
        if (!I.nz[j].on) continue;
        dec_next2(&I.nz[j].d, &a, &b);
        if (I.nz[j].d.pos + 1u >= I.nz[j].d.len) I.nz[j].on = 0;
        {                               /* (in and out softly: the recording's cut would tick) */
            uint32_t left = I.nz[j].d.len - I.nz[j].d.pos, at = I.nz[j].d.pos;
            float e = left < 512u ? (float)(left - 1u) * (1.0f / 512.0f) : at < 64u ? (float)at * (1.0f / 64.0f) : 1.0f;
            a *= e; b *= e;
        }
        l += a * I.nz[j].g * (0.8f - 0.3f * I.nz[j].pan);
        r += b * I.nz[j].g * (0.8f + 0.3f * I.nz[j].pan);
    }
    {                                   /* (at 0.5 they pass it as it is) */
        if (I.bi) { I.bi--; for (k = 0; k < 5; k++) { I.bb[k] += I.bbi[k]; I.bp[k] += I.bpi[k]; } I.bw += I.bwi;
            if (!I.bi) { for (k = 0; k < 5; k++) { I.bb[k] = I.bbt[k]; I.bp[k] = I.bpt[k]; } I.bw = I.bwt; } }
        l = bq(I.bp, I.bz[0] + 2, bq(I.bb, I.bz[0], l));
        r = bq(I.bp, I.bz[1] + 2, bq(I.bb, I.bz[1], r));
        w = I.bw;
        if (w < 1.0f) { float mid = 0.5f * (l + r), side = 0.5f * (l - r) * w; l = mid + side; r = mid - side; }
    }
    if (p->reson > 0.001f && (!I.live12 || I.rs_lv > 0.0005f)) {   /* the strings ringing along */
        I.rs_lv += ((I.live12 ? 0.0f : 1.0f) - I.rs_lv) * 0.002f;
        I.rs_in += (1.0f - I.rs_in) * 0.002f;
        x = (*dl + *dr) * 0.5f * I.rs_in;
        for (k = 0; k < RS_N; k++) {
            float d = I.rs_d[k], fr, y;
            uint32_t ip = (uint32_t)d, a, b;
            fr = d - (float)ip;
            a = (I.rs_w + RS_LEN - ip) & (RS_LEN - 1u);
            b = (a + RS_LEN - 1u) & (RS_LEN - 1u);
            y = rs_buf[k][a] + (rs_buf[k][b] - rs_buf[k][a]) * fr;
            I.rs_lp[k] += 0.5f * (y - I.rs_lp[k]);
            rs_buf[k][I.rs_w] = x * 0.04f + I.rs_lp[k] * (I.rs_fs[k] += (I.rs_fb[k] - I.rs_fs[k]) * 0.004f);
            I.rs_os[k] += ((I.rs_o[k] > 0.0f ? I.rs_o[k] : 0.0f) - I.rs_os[k]) * 0.006f;
            y *= I.rs_os[k];
            if (k & 1) rr += y; else rl += y;
        }
        I.rs_w = (I.rs_w + 1u) & (RS_LEN - 1u);
        rl = fm_tanhf(rl * 0.5f) * p->reson * 0.45f * I.rs_lv;
        rr = fm_tanhf(rr * 0.5f) * p->reson * 0.45f * I.rs_lv;
        l += rl + 0.25f * rr;
        r += rr + 0.25f * rl;
    }
    else if (I.rs_in > 0.0f) { I.rs_in = 0.0f; I.rs_lv = 0.0f; zero(rs_buf, sizeof rs_buf); zero(I.rs_lp, sizeof I.rs_lp); }
    *dl = l; *dr = r;
}

void g_init(void)
{
    gparams_t d;
    zero(&E, sizeof E);
    zero(rv_pre, sizeof rv_pre);
    zero(rv_ap, sizeof rv_ap);
    zero(mem_buf, sizeof mem_buf);
    zero(rv_line, sizeof rv_line);
    zero(dl_buf, sizeof dl_buf);
    zero(rs_buf, sizeof rs_buf);
    zero(&I, sizeof I);
    for (int i = 0; i < G_NV; i++) lvv[i].on = false;
    lopen.clear();
    grandlive::table();                 /* (made here, never while it plays) */
    I.bk = -1.0f;
    I.lev_g = 1.0f;
    I.hrng = 0x1234567u;
    zero(&X, sizeof X);
    X.gain = 1.0f; X.mid = 60.0f;
    zero(&d, sizeof d);
    d.tone = 0.7f; d.dyn = 0.6f; d.mix = 0.3f; d.size = 0.5f; d.dens = 0.3f; d.pos = 0.2f; d.rel = 0.4f; d.pedal = 0.4f;
    d.lowg = 1.0f; d.lowpt = 48; d.live = 1; d.top = 0.7f;
    E.yg = E.yg1 = 1.0f;
    d.lrate = 0.3f; d.rsize = 0.5f; d.rmix = 0.3f; d.body = 0.5f;
    pbuf[0] = pbuf[1] = d;
    E.p = d;
    E.rng = 0x2545F491u;
    E.ta = 0.9f;
    E.glimit = G_NG;
}

void g_shed(void)
{
    if (E.glimit > 10u) E.glimit -= 2u;
    E.gcalm = 0;
}

/* ------------------------------------------------------------------ notes --- */
/* ------------------------------------------------------------------ the grains that listen (plugin) --- */
/* A second layer of grains beside the piano (the piano is never turned down for it). It knows the chord held, the one
 * before and the last 32 notes. Each grain is read from the soft recording nearest its own pitch (a real string, not a
 * note sped up), after the hammer, in stereo, and lands on the chord held when it sounds.
 *   PRISM      a note opens into its overtones, one after the other, each at its own place in the stereo
 *   LIQUID     the last chord's notes slide into the new one's, each to the nearest, damped, under the piano
 *   GHOSTS     the tune played some seconds ago comes back at half speed, struck, as from the next room, on the chord
 *              held now
 *   MIRROR     each note is answered by its reflection around the middle of the playing: up is down
 *   AFTERGLOW  silent while the hands play; in the gaps the chord rises out of the silence, octave by octave */
#define X_NG 72
#define X_NQ 96
#define X_NH 32
typedef struct { uint8_t on; dec_t d; float fr, st0, st1, ph, inc, pk, amp, pl, pr, lc, zl, zr; } xgrain_t;
typedef struct { uint8_t on, fit, hard; float t, m0, m1, dur, pk, amp, pan, lp; } xev_t;   /* hard: with the hammer; lp: a low-pass (Hz) */
static struct {
    xgrain_t g[X_NG];
    xev_t q[X_NQ];
    struct { float m, vel; double t; } h[X_NH];
    uint32_t hn;                        /* notes ever played */
    double now;                         /* seconds */
    float mid;                          /* the middle of the playing (MIDI) */
    float pc[12]; int npc;              /* the last chord's pitch classes */
    float gt; uint32_t gi;              /* GHOSTS: to the next one, which */
    float at, glow, lt;                 /* AFTERGLOW: to the next grain, how far up; LIQUID: to the next slide */
    float env, gain;                    /* the layer's level rider */
    uint32_t rng;                       /* its own chance: the piano's grains stay as they are */
} X;

static float x_rnd(void) { X.rng = X.rng * 1664525u + 1013904223u; return (float)(X.rng >> 8) * (1.0f / 16777216.0f); }

static float x_class(float m) { return m - 12.0f * fm_floorf(m * (1.0f / 12.0f)); }

/* the chord held now (two notes and more); else the last one, while the note m belongs to it; else m and its fifth */
static void x_chord(float m)
{
    float pc[12];
    int n = 0, i, k;
    for (i = 0; i < G_NV; i++) {
        const voice_t *v = &E.v[i];
        float c;
        if (!v->on || !v->held || v->kill) continue;
        c = x_class(v->m);
        for (k = 0; k < n && fm_fabsf(pc[k] - c) > 0.2f; k++) {}
        if (k == n && n < 12) pc[n++] = c;
    }
    if (n >= 2) { for (k = 0; k < n; k++) X.pc[k] = pc[k]; X.npc = n; return; }
    if (n == 1) m = pc[0];
    if (m < 0.0f) return;
    m = x_class(m);
    for (k = 0; k < X.npc; k++) if (fm_fabsf(X.pc[k] - m) < 0.2f) return;
    X.pc[0] = m; X.pc[1] = x_class(m + 7.0f); X.npc = 2;
}

/* the chord's note nearest pitch t */
static float x_fit(float t)
{
    float best = t, bd = 1e9f;
    int k, o;
    for (k = 0; k < X.npc; k++) {
        float b = X.pc[k] + 12.0f * fm_floorf((t - X.pc[k]) * (1.0f / 12.0f));
        for (o = 0; o < 2; o++) {
            float x = b + 12.0f * (float)o, d = fm_fabsf(x - t);
            if (d < bd) { bd = d; best = x; }
        }
    }
    return best;
}

static xev_t *x_queue(float t, float m0, float m1, int fit, float dur, float pk, float amp, float pan)
{
    int i;
    for (i = 0; i < X_NQ; i++) {
        xev_t *q = &X.q[i];
        if (q->on) continue;
        q->t = t; q->m0 = m0; q->m1 = m1; q->fit = (uint8_t)fit; q->dur = dur; q->pk = pk; q->amp = amp; q->pan = pan;
        q->hard = 0; q->lp = 20000.0f;
        q->on = 1;
        return q;
    }
    return 0;
}

static void x_fire(const xev_t *q)
{
    float m0 = q->m0, m1 = q->m1, mc, r, pan = fm_clampf(q->pan, -1.0f, 1.0f);
    int i, e;
    uint32_t ip, span;
    xgrain_t *g = 0;
    if (q->fit) { x_chord(-1.0f); m1 = x_fit(m1); m0 = m1; }
    while (m0 > 103.0f || m1 > 103.0f) { m0 -= 12.0f; m1 -= 12.0f; }
    if (m0 < 24.0f || m1 < 24.0f || smp_n < 1) return;
    for (i = 0; i < X_NG && !g; i++) if (!X.g[i].on) g = &X.g[i];
    if (!g) return;
    mc = 0.5f * (m0 + m1);
    e = smp_nearest(mc, mc > 84.0f ? 0 : 1);
    r = smp_ratio;
    g->st0 = r * fm_exp2f((m0 - (float)smp_e[e].root) * (1.0f / 12.0f));
    g->st1 = r * fm_exp2f((m1 - (float)smp_e[e].root) * (1.0f / 12.0f));
    ip = q->hard ? 0u : (uint32_t)((0.07f + 0.10f * x_rnd()) * SR);     /* past the hammer (or with it) */
    span = (uint32_t)(q->dur * SR * fm_maxf(g->st0, g->st1)) + 8u;
    if (ip + span >= smp_e[e].len) ip = smp_e[e].len > span + 1u ? smp_e[e].len - span - 1u : 0u;
    dec_seek(&g->d, e, ip);
    g->lc = q->lp >= 16000.0f ? 1.0f : 1.0f - fm_expf(-6.2831853f * q->lp / SR);
    g->zl = g->zr = 0.0f;
    g->fr = 0.0f; g->ph = 0.0f; g->pk = q->pk;
    g->inc = 1.0f / (q->dur * SR);
    g->amp = q->amp * (1.0f / 32768.0f);
    g->pl = fm_sqrtf(0.5f * (1.0f - pan)); g->pr = fm_sqrtf(0.5f * (1.0f + pan));
    g->on = 1;
}

/* a note is struck */
static void x_note(float m, float vel)
{
    const float *f = E.p.xf;
    float v = 0.35f + 0.65f * vel, side = (X.hn & 1u) ? 1.0f : -1.0f;
    int k;
    if (f[XF_PRISM] > 0.0f && m > 40.0f) {
        const float iv[6] = {12.0f, 19.0f, 24.0f, 28.0f, 31.0f, 36.0f}, at[6] = {0.09f, 0.22f, 0.37f, 0.54f, 0.74f, 0.98f};
        float a = f[XF_PRISM] * v * 0.72f;
        for (k = 0; k < 6; k++, a *= 0.80f)
            x_queue(at[k] * (0.92f + 0.16f * x_rnd()), m, m + iv[k], 1, 1.25f - 0.11f * (float)k, 0.16f, a,
                    side * ((k & 1) ? -1.0f : 1.0f) * (0.25f + 0.13f * (float)k));
    }
    if (f[XF_LIQUID] > 0.0f) {          /* the nearest note of what was played before this chord */
        float best = 0.0f, bd = 9.5f;
        double grp = -1.0;
        for (k = 1; k <= X_NH && (uint32_t)k <= X.hn; k++) {
            uint32_t j = (X.hn - (uint32_t)k) % X_NH;
            double ago = X.now - X.h[j].t;
            float d = fm_fabsf(X.h[j].m - m);
            if (ago < 0.09) continue;
            if (ago > 5.0) break;
            if (grp < 0.0) grp = X.h[j].t;
            if (grp - X.h[j].t > 0.12) break;
            if (d > 0.3f && d < bd) { bd = d; best = X.h[j].m; }
        }
        if (bd < 9.4f) {
            /* damped: under the new chord, not over it (a wide slide more than a small one) */
            xev_t *q = x_queue(0.0f, best, m, 0, 1.6f, 0.34f, f[XF_LIQUID] * v * 1.35f * (1.0f - 0.055f * bd), side * 0.45f);
            if (q) q->lp = 1100.0f;
        }
    }
    if (f[XF_MIRROR] > 0.0f && X.hn > 0u) {
        float t = 2.0f * X.mid - m;
        while (t < 50.0f) t += 12.0f;
        while (t > 91.0f) t -= 12.0f;
        if (fm_fabsf(t - m) < 2.5f) t += 12.0f;
        x_queue(0.10f, m, t, 1, 1.7f, 0.24f, f[XF_MIRROR] * v * 1.15f, -fm_clampf((m - X.mid) * 0.07f, -0.8f, 0.8f));
        x_queue(0.34f, m, t + 12.0f, 1, 1.6f, 0.34f, f[XF_MIRROR] * v * 0.58f, fm_clampf((m - X.mid) * 0.07f, -0.8f, 0.8f));
    }
    X.mid = X.hn ? X.mid + 0.12f * (m - X.mid) : m;
    k = (int)(X.hn % X_NH);
    X.h[k].m = m; X.h[k].vel = vel; X.h[k].t = X.now;
    X.hn++;
}

/* per chunk: what is due, and the two that play on their own */
static void x_chunk(uint32_t cn)
{
    const float *f = E.p.xf;
    float dt = (float)cn / SR, last = X.hn ? (float)(X.now - X.h[(X.hn - 1u) % X_NH].t) : 1e6f;
    int i, held = 0;
    X.now += (double)dt;
    for (i = 0; i < X_NQ; i++) {
        xev_t *q = &X.q[i];
        if (!q->on || (q->t -= dt) > 0.0f) continue;
        q->on = 0;
        x_fire(q);
    }
    for (i = 0; i < G_NV; i++) if (E.v[i].on && E.v[i].held && !E.v[i].kill) held = 1;
    if (f[XF_GHOSTS] > 0.0f && X.hn > 3u && last < 7.0f && (X.gt -= dt) <= 0.0f) {
        uint32_t lo = X.hn > X_NH ? X.hn - X_NH : 0u, a, b;
        float gap = 0.4f;
        if (X.gi < lo || X.gi >= X.hn || X.now - X.h[X.gi % X_NH].t < 2.0) {   /* back to the start of what it knows */
            X.gi = lo;
            if (X.now - X.h[lo % X_NH].t < 2.0) { X.gt = 0.25f; goto glow; }
        }
        a = X.gi % X_NH; b = (X.gi + 1u) % X_NH;
        {   /* the tune only: of notes struck together the highest; with its hammer, from the next room */
            int top = 1;
            uint32_t q;
            for (q = lo; q < X.hn; q++) {
                double d = X.h[q % X_NH].t - X.h[a].t;
                if (d > -0.09 && d < 0.09 && X.h[q % X_NH].m > X.h[a].m + 0.1f) top = 0;
            }
            if (top) {
                xev_t *e = x_queue(0.0f, X.h[a].m, X.h[a].m, 1, 1.5f, 0.012f,
                                   f[XF_GHOSTS] * (0.4f + 0.6f * X.h[a].vel) * 1.35f * fm_clampf((7.0f - last) * 0.4f, 0.0f, 1.0f),
                                   (X.gi & 1u) ? 0.8f : -0.8f);
                if (e) { e->hard = 1; e->lp = 1500.0f; }
            }
        }
        if (X.gi + 1u < X.hn) gap = 2.0f * (float)(X.h[b].t - X.h[a].t);
        X.gt = gap < 0.12f ? 0.0f : fm_minf(gap, 1.6f);
        X.gi++;
    }
glow:
    X.glow = last > 0.45f && last < (held ? 14.0f : 9.0f) ? fm_minf(1.0f, X.glow + dt / 1.3f) : fm_maxf(0.0f, X.glow - dt / 0.5f);
    if (f[XF_AFTERGLOW] > 0.0f && X.glow > 0.02f && X.npc > 0 && (X.at -= dt) <= 0.0f) {
        float up = fm_clampf(last * 0.16f, 0.0f, 1.0f) * 24.0f;   /* it climbs two octaves in six seconds */
        x_queue(0.0f, 60.0f, 67.0f + 0.7f * up * x_rnd() + 12.0f * x_rnd(), 1, 2.6f, 0.45f, f[XF_AFTERGLOW] * X.glow * 1.50f, (2.0f * x_rnd() - 1.0f) * 0.85f);
        X.at = 0.17f + 0.10f * x_rnd();
    }
    x_chord(-1.0f);
}

static inline void x_render(const float (*tab)[gpsinc::TAPS], float *L, float *R)
{
    float l = 0.0f, r = 0.0f, a;
    int i;
    for (i = 0; i < X_NG; i++) {
        xgrain_t *g = &X.g[i];
        float s, w, ol, orr;
        if (!g->on) continue;
        g->ph += g->inc;
        if (g->ph >= 1.0f) { g->on = 0; continue; }
        s = fm_clampf((g->ph - 0.12f) * (1.0f / 0.30f), 0.0f, 1.0f);   /* (the slide, over the grain's first half) */
        s = s * s * (3.0f - 2.0f * s);
        g->fr += g->st0 + (g->st1 - g->st0) * s;
        while (g->fr >= 1.0f) { g->fr -= 1.0f; if (++g->d.pos >= g->d.len) g->d.pos = g->d.loop; }
        smp_at(tab, &g->d, g->d.pos, g->fr, &ol, &orr);
        w = g->ph < g->pk ? g->ph / g->pk : (1.0f - g->ph) / (1.0f - g->pk);
        w = w * w * (3.0f - 2.0f * w) * g->amp;
        g->zl += g->lc * (ol - g->zl);
        g->zr += g->lc * (orr - g->zr);
        l += g->zl * w * g->pl;
        r += g->zr * w * g->pr;
    }
    a = fm_fabsf(l) + fm_fabsf(r);
    X.env += (a - X.env) * (a > X.env ? 0.0015f : 0.00008f);
    X.gain += (fm_minf(1.0f, 0.40f / fm_maxf(X.env, 1e-4f)) - X.gain) * 0.0005f;
    *L += l * X.gain;
    *R += r * X.gain;
}

static float hrnd(void) { I.hrng = I.hrng * 1664525u + 1013904223u; return (float)(I.hrng >> 8) * (2.0f / 16777216.0f) - 1.0f; }

static void voice_strike(voice_t *v, int note, float m, float vel)
{
    const gparams_t *p = &E.p;
    float bright;
    v->note = (uint16_t)note; v->m = m; v->vel = vel; v->held = 1; v->on = 1; v->age = ++E.age;
    {                                   /* two layers, blended by the velocity */
        float lf = smp_layerf(vel, p->dyn);
        int la = (int)lf, ea = smp_nearest(m, la), eb = smp_nearest(m, la + 1 < smp_nl ? la + 1 : la);
        /* (a short blend: two recordings' waves half and half thin each other out) */
        v->lx = fm_clampf((lf - (float)la - 0.5f) * 2.6f + 0.5f, 0.0f, 1.0f);
        v->eb = (uint8_t)eb;
        v->e = (uint8_t)(v->lx > 0.5f ? eb : ea);
        v->ea_ = (uint8_t)ea;
    }
    /* velocity: louder and brighter, as much as DYNAMICS says */
    v->amp = (1.0f - p->dyn) * 0.75f + p->dyn * (0.15f + 0.85f * vel * vel);
    bright = 1.0f - p->dyn * (1.0f - vel);
    {   /* INSTRUMENT: STRINGS (bronze darker), CHARACTER (each key a little brighter or darker, louder or softer) */
        float s = p->strings, bronze = s < 0.5f ? 2.0f * s : 2.0f - 2.0f * s;
        float fcv = exp_range(bright, p->live ? 6000.0f : 1800.0f, 20000.0f) * fm_exp2f(0.10f * hrnd()) * (1.0f - 0.55f * bronze) * fm_exp2f(p->chr * 0.9f * key_rnd(note, 3u));
        v->va = 1.0f - fm_expf(-6.2831853f * fm_clampf(fcv, 300.0f, 20000.0f) / SR);
        v->klev = fm_db2lin(p->chr * 2.5f * key_rnd(note, 5u) + 0.5f * hrnd());   /* (no two strikes the same) */
        v->kdet = p->tune * p->tune * 16.0f * key_rnd(note, 7u) + p->chr * 3.5f * key_rnd(note, 11u) + 0.5f * hrnd();
        v->gf = 440.0f * fm_exp2f((m - 69.0f) * (1.0f / 12.0f)) / SR;
        v->gph1 = v->gph2 = v->mph = 0.0f;
        v->genv2 = 1.0f; v->hk = 1.0f; v->hkn = 1.0f; v->menv = 1.0f; v->hhp = v->hhpr = 0.0f;
    }
    v->pan = fm_clampf((m - 66.0f) * (1.0f / 40.0f), -0.6f, 0.6f);
    dec_start(&v->dry, v->ea_);
    dec_start(&v->dryb, v->eb);
    dec_start(&v->dryu, v->ea_);
    v->dryu.pos = 37u;                  /* (the unison string a hair later: no comb on the attack) */
    v->ufrac = 0.0f;
    v->gvp = 0.0f; v->rlp = v->rlpr = 0.0f; v->dmp = 0.0f; v->vlp = v->vlpr = 0.0f;
    v->dfrac = 0.0f; v->dg = v->dgt = 1.0f; v->dry_on = 1;
    v->denv = 1.0f; v->genv = 1.0f; v->kf = 1.0f; v->kill = 0;
    v->press = v->ptarget = 0.0f; v->sw = 1.0f;
    v->scan = 0.0f;
    v->gnext = 0.0f;
    v->live = p->live; v->bend = 0.0f; v->ldmp = 0.0f; v->gtune = 1.0f;
    if (v->live) {
        /* CLEAN UP, as FLUEGELSCHLAG: a low note above a lower one that is held leaves the ground to it */
        float cut = 0.0f;
        int i;
        if (m < 60.0f)
            for (i = 0; i < G_NV; i++)
                if (&E.v[i] != v && E.v[i].on && E.v[i].held && !E.v[i].kill && E.v[i].m < m - 0.5f) { cut = 0.75f * fm_minf(1.0f, (60.0f - m) * 0.1f); break; }
        v->gtune = grandlive::Voice::inTune(m);   /* (the recordings' own pitch is a few cents off: grains and strings agree) */
        lvv[v - E.v].strike(m, grandlive::Voice::stroke(p->dyn * vel + (1.0f - p->dyn) * 0.7f), cut, p->chr, I.hrng);
    }
}

/* a sounding voice taken for a note: it fades out first, and the note starts when it is silent (voice_tick) */
static void voice_take(voice_t *v, int note, float m, float vel)
{
    v->kill = 1; v->pnote = (uint16_t)note; v->pm = m; v->pvel = vel; v->pheld = 1;
}

/* how loud a voice's piano and grains are now, about */
static float voice_loud(const voice_t *v)
{
    uint32_t at = v->dry.pos < v->dry.len ? v->dry.pos : v->dry.len - 1u;
    float dry = v->dry_on && v->live ? fm_minf(1.0f, 5.0f * lvv[v - E.v].level()) : v->dry_on ? v->denv * v->dgt * (float)smp_env[ck_off[v->ea_] + (at >> CK_SH)] * (1.0f / 255.0f) : 0.0f;
    float gr = v->ng ? 0.35f * v->genv * E.p.mix : 0.0f;
    return v->amp * fm_maxf(dry, gr);
}
/* 0 at C1 and below .. 1 from C3 on: how much of the ringing on, the grains, a note gets (the bass stays clear) */
static float low_part(float m) { return fm_clampf((m - 36.0f) * (1.0f / 24.0f), 0.0f, 1.0f); }
/* VOICE LIMIT: the voices there are (LOW SPLIT: its bass note and one more, at least) */
static int voices_max(void)
{
    int n = E.p.vmax ? E.p.vmax : G_NV, least = E.p.low ? 2 : 1;
    return n < least ? least : n > G_NV ? G_NV : n;
}

static void note_on(int note, float m, float vel)
{
    int i, best = -1, low = -1;
    const int N = voices_max();
    float bl = 1e9f;
    uint8_t bass = E.p.low && (note & 0x7FFF) < (int)E.p.lowpt ? E.p.low : (uint8_t)LOW_OFF;
    if (!smp_n) return;
    if (bass != LOW_DRY) x_note(m, vel);
    if (bass)                           /* one bass note at a time: the one before ends, softly, the pedal or not */
        for (i = 0; i < G_NV; i++) {
            if (!E.v[i].on || E.v[i].note == note) continue;
            if (E.v[i].kill == 1 && E.v[i].plow) E.v[i].kill = 2;
            else if (E.v[i].low && !E.v[i].kill) { E.v[i].kill = 3; E.v[i].held = 0; }
        }
    for (i = 0; i < G_NV; i++) {        /* the same note struck again: the old one fades (a damper), the new one on its own voice */
        if (E.v[i].on && E.v[i].kill == 1 && E.v[i].pnote == note) { E.v[i].plow = bass; E.v[i].pm = m; E.v[i].pvel = vel; E.v[i].pheld = 1; return; }
        if (E.v[i].on && !E.v[i].kill && E.v[i].note == note) { E.v[i].kill = I.lift > 0.5f ? 3 : 2; E.v[i].held = 0; }
    }
    for (i = 0; i < N; i++)
        if (!E.v[i].on) { E.v[i].aenv = 0.0f; E.v[i].ng = 0; voice_strike(&E.v[i], note, m, vel); E.v[i].low = bass; return; }
    for (i = 0; i < N; i++)          /* none free: one already fading takes it */
        if (E.v[i].kill >= 2) { E.v[i].kill = 1; E.v[i].plow = bass; E.v[i].pnote = (uint16_t)note; E.v[i].pm = m; E.v[i].pvel = vel; E.v[i].pheld = 1; return; }
    /* none free: the quietest gives way (a key still down counts double), never the bass under it all */
    for (i = 0; i < N; i++) if (!E.v[i].kill && (low < 0 || E.v[i].m < E.v[low].m)) low = i;
    for (i = 0; i < N; i++) {
        float a;
        if (E.v[i].kill || i == low) continue;
        a = voice_loud(&E.v[i]) * (E.v[i].held ? 2.0f : 1.0f);
        if (a < bl) { bl = a; best = i; }
    }
    if (best < 0) {                     /* (every voice already waits for a note: the oldest of them plays this one) */
        uint32_t oldest = 0xFFFFFFFFu;
        best = 0;
        for (i = 0; i < N; i++) if (E.v[i].age < oldest) { oldest = E.v[i].age; best = i; }
    }
    voice_take(&E.v[best], note, m, vel);
    E.v[best].plow = bass;
}

/* per chunk: a voice fading out for another note; silent, its grains go and the note begins */
static void voice_tick(voice_t *v)
{
    int i;
    if (!v->kill) return;
    /* ~3 ms (a note waits), ~10 ms, or (3: struck again with the pedal down: the hammer meets a ringing string) ~150 ms */
    v->kf *= v->kill == 1 ? 0.72f : v->kill == 2 ? 0.9f : 0.97f;
    if (v->kf > 0.003f) return;         /* (kf alone: a voice with only grains left has to end too, or it hangs here for good) */
    for (i = 0; i < G_NG; i++)
        if (E.g[i].on && &E.v[E.g[i].v] == v) grain_off(&E.g[i]);
    v->ng = 0;
    v->aenv = 0.0f;
    if (v->kill >= 2) { v->on = 0; v->kill = 0; v->dry_on = 0; return; }
    voice_strike(v, v->pnote, v->pm, v->pvel);
    v->held = v->pheld;
    v->low = v->plow;
}

static void note_off(int id)
{
    int i;
    for (i = 0; i < G_NV; i++) {
        if (E.v[i].on && E.v[i].kill && E.v[i].pnote == id) E.v[i].pheld = 0;
        else if (E.v[i].on && E.v[i].note == id) {
            if (E.v[i].held && E.v[i].dry_on && !I.sus)   /* the damper falls back on the string */
                noise(smp_kind(E.v[i].m, SK_REL), 0.35f + 0.65f * E.v[i].vel, E.v[i].m);
            E.v[i].held = 0;
        }
    }
}

/* ------------------------------------------------------------------ the sequencer --- */
/* Notes and knob moves, each at its place in the loop (ticks: 96 a beat), played back live through the engine, so the
 * sound can be changed while it plays. Recording stamps what comes in at the loop's place (to the grid, with
 * QUANTIZE: a note keeps its length); a recorded event does not sound again in the pass it was played. A knob moved
 * while recording replaces that knob's moves of before. Played-back notes are ids | 0x8000, apart from the keys'. */
#define SEQ_PPQ 96u
#define SEQ_MAXEV 1536u
#define SEQ_KQ 64u
enum { EV_ON, EV_OFF, EV_KNOB };
typedef struct { uint32_t t; uint16_t id; uint8_t type, k, v, pad; int16_t skip; float pitch; } sev_t;   /* skip: the pass it is
                                         * not played in (it was heard live; -1 none) */
static sev_t sev[SEQ_MAXEV];
static struct {
    uint32_t n, len, quant, fired;
    int16_t npass;                      /* the passes round the loop (for skip) */
    float pos, count, abs;
    uint8_t play, rec, click;
    uint32_t touched[2];                /* knobs moved in this recording (their old moves gone) */
    struct { uint16_t id; uint8_t on; int32_t off; } open[16];   /* recorded notes waiting for their release */
    float ck_env, ck_ph, ck_inc;        /* the click */
    uint8_t kq_k[SEQ_KQ], kq_v[SEQ_KQ];
    volatile uint32_t kq_h, kq_t;
} S = {};                                /* (the plugin: the length and the click come with the first g_seq_cfg) */

/* an event at t (ticks from the loop's start, may be past its end). Heard live as it was played: it is not played
 * again until the loop comes round, so when t is still ahead in this pass (a note moved forward to the grid), or at
 * the next pass's start, that pass skips it */
static sev_t *seq_add(uint32_t t, int type, int id, float pitch, int v, int k)
{
    sev_t *e;
    uint32_t now = (uint32_t)S.pos;
    if (S.n >= SEQ_MAXEV) return 0;     /* (full: no more) */
    e = &sev[S.n++];
    e->type = (uint8_t)type; e->id = (uint16_t)id; e->pitch = pitch; e->v = (uint8_t)v; e->k = (uint8_t)k;
    e->skip = -1;
    if (t >= S.len) { t -= S.len; e->skip = (int16_t)(S.npass + 1); }   /* (into the next pass) */
    else if (t > now) e->skip = S.npass;   /* (later in this one) */
    e->t = t;
    return e;
}
static uint32_t seq_now(void) { return (uint32_t)S.pos % S.len; }

static void seq_rec_on(int id, float pitch, float vel)
{
    uint32_t t, tq;
    int i, slot = -1;
    sev_t *e;
    if (id & 0x8000) return;
    if (S.rec == 1 && S.count <= (float)SEQ_PPQ) {   /* in the count-in's last beat: a note a little early is the
                                                        * loop's first, on its first beat (its length kept) */
        for (i = 0; i < 16; i++) if (!S.open[i].on) { slot = i; break; }
        if (slot >= 0) { S.open[slot].on = 1; S.open[slot].id = (uint16_t)id; S.open[slot].off = (int32_t)S.count; }
        e = seq_add(0, EV_ON, id, pitch, (int)(vel * 127.0f + 0.5f), 0);
        if (e) e->skip = (int16_t)(S.npass + 1);   /* (heard now: not again as the loop begins) */
        return;
    }
    if (S.rec != 2) return;
    t = seq_now(); tq = t;
    if (S.quant) tq = ((t + S.quant / 2u) / S.quant) * S.quant;   /* (may be the loop's end: the next start) */
    for (i = 0; i < 16; i++) if (!S.open[i].on) { slot = i; break; }
    if (slot >= 0) { S.open[slot].on = 1; S.open[slot].id = (uint16_t)id; S.open[slot].off = (int32_t)tq - (int32_t)t; }
    seq_add(tq, EV_ON, id, pitch, (int)(vel * 127.0f + 0.5f), 0);
}
static void seq_rec_off(int id)
{
    int i;
    if (S.rec == 0 || (id & 0x8000)) return;
    for (i = 0; i < 16; i++)
        if (S.open[i].on && S.open[i].id == id) {
            int32_t t = (int32_t)seq_now() + S.open[i].off;
            if (S.rec == 1) {           /* let go still in the count-in: a short note on the first beat */
                t = S.open[i].off - (int32_t)S.count;
                if (t < 1) t = 1;
            }
            while (t < 0) t += (int32_t)S.len;
            seq_add((uint32_t)t, EV_OFF, id, 0.0f, 0, 0);
            S.open[i].on = 0;
        }
}
static void seq_close(void)             /* recording ends: the notes still down are let go here */
{
    int i;
    for (i = 0; i < 16; i++)
        if (S.open[i].on) {
            int32_t t = (int32_t)seq_now() + S.open[i].off;
            while (t < 0) t += (int32_t)S.len;
            seq_add((uint32_t)t, EV_OFF, S.open[i].id, 0.0f, 0, 0);
            S.open[i].on = 0;
        }
}
static void seq_rec_knob(int k, int v)
{
    uint32_t i, j;
    if (S.rec != 2 || k < 0 || k > 63) return;
    if (!(S.touched[k >> 5] >> (k & 31) & 1u)) {   /* the first move of it in this recording: its old moves go */
        S.touched[k >> 5] |= 1u << (k & 31);
        for (i = j = 0; i < S.n; i++)
            if (!(sev[i].type == EV_KNOB && sev[i].k == k)) sev[j++] = sev[i];
        S.n = j;
    }
    seq_add(seq_now(), EV_KNOB, 0, 0.0f, v, k);
}
static void seq_release_all(void)       /* the loop's notes let go */
{
    int i;
    for (i = 0; i < G_NV; i++) {
        if (E.v[i].on && (E.v[i].note & 0x8000u)) E.v[i].held = 0;
        if (E.v[i].on && E.v[i].kill && (E.v[i].pnote & 0x8000u)) E.v[i].pheld = 0;
    }
}
static void seq_op(int op)
{
    switch (op) {
    case SEQ_PLAY: S.play = 1; S.rec = 0; S.pos = 0.0f; S.abs = 0.0f; S.npass++; break;
    case SEQ_STOP:
        if (S.rec == 2) seq_close();
        S.play = 0; S.rec = 0;
        seq_release_all();
        break;
    case SEQ_REC_ON:
        S.touched[0] = S.touched[1] = 0;
        if (!S.play) { S.play = 1; S.rec = 1; S.count = 4.0f * SEQ_PPQ; S.pos = 0.0f; S.abs = 0.0f; }   /* a bar first */
        else S.rec = 2;
        break;
    case SEQ_REC_OFF: if (S.rec == 2) seq_close(); S.rec = 0; break;
    case SEQ_CLEAR: S.n = 0; seq_release_all(); { int i; for (i = 0; i < 16; i++) S.open[i].on = 0; } break;
    default: break;
    }
}
static void seq_cfg(int bars, int quant, int click)
{
    S.len = (uint32_t)(bars < 1 ? 1 : bars > 16 ? 16 : bars) * 4u * SEQ_PPQ;
    S.quant = (uint32_t)(quant < 0 ? 0 : quant);
    S.click = (uint8_t)click;
    while (S.pos >= (float)S.len) S.pos -= (float)S.len;
}
static void seq_fire(float a, float b)  /* the events in [a, b) */
{
    uint32_t i;
    for (i = 0; i < S.n; i++) {
        sev_t *e = &sev[i];
        float t = (float)e->t;
        if (t < a || t >= b || e->t >= S.len) continue;
        if (e->skip == S.npass) { e->skip = -1; continue; }   /* (it was heard live, as played) */
        e->skip = -1;
        if (e->type == EV_ON) { note_on(e->id | 0x8000, e->pitch, (float)e->v * (1.0f / 127.0f)); S.fired++; }
        else if (e->type == EV_OFF) note_off(e->id | 0x8000);
        else {
            uint32_t h = S.kq_h, nh = (h + 1u) % SEQ_KQ;
            if (nh != S.kq_t) { S.kq_k[h] = e->k; S.kq_v[h] = e->v; S.kq_h = nh; }
        }
    }
}
static void seq_click(int accent)
{
    S.ck_env = accent ? 0.32f : 0.2f;
    S.ck_inc = (accent ? 1760.0f : 1320.0f) / SR;
    S.ck_ph = 0.0f;
}
/* per chunk: the loop moves on; the events, the click and MIDI clock out (24 a beat) on their ticks */
static void seq_chunk(uint32_t cn, float bpm)
{
    float adv, a0, a1;
    uint32_t q0, q1;
    if (!S.play) return;
    adv = (float)cn * bpm * (float)SEQ_PPQ / (60.0f * SR);
    a0 = S.abs; a1 = a0 + adv; S.abs = a1;
    q0 = (uint32_t)a0; q1 = (uint32_t)a1;
    {                                   /* beats: the click (the bar's first, higher) */
        uint32_t b0 = q0 / SEQ_PPQ, b1 = q1 / SEQ_PPQ;
        if (a0 == 0.0f || b1 != b0) {
            uint32_t beat = a0 == 0.0f ? 0u : b1;
            if (S.click == CLICK_ON || (S.click == CLICK_REC && S.rec)) seq_click(beat % 4u == 0u);
        }
    }
    if (E.ext_bpm <= 20.0f) {           /* MIDI clock out (not while following one) */
        uint32_t c0 = q0 / (SEQ_PPQ / 24u), c1 = q1 / (SEQ_PPQ / 24u);
        for (; c0 < c1; c0++) plat_midi_send(0x0Fu | 0xF8u << 8, TO_USB);
    }
    if (S.rec == 1) {                   /* the count-in: the loop waits */
        S.count -= adv;
        if (S.count > 0.0f) return;
        S.rec = 2; S.pos = 0.0f; S.npass++;   /* the loop begins: this chunk plays its start (below) */
    }
    {
        float p0 = S.pos, p1 = p0 + adv, len = (float)S.len;
        if (p1 >= len) { seq_fire(p0, len); p1 -= len; S.npass++; seq_fire(0.0f, p1); }
        else seq_fire(p0, p1);
        S.pos = p1;
    }
}

int g_seq_knob_out(int *k, int *v)
{
    uint32_t t = S.kq_t;
    if (t == S.kq_h) return 0;
    *k = S.kq_k[t]; *v = S.kq_v[t];
    S.kq_t = (t + 1u) % SEQ_KQ;
    return 1;
}
int g_seq_state(int *play, int *rec, float *where, int *bar)
{
    *play = S.play; *rec = S.rec;
    *where = S.rec == 1 ? 0.0f : S.pos / (float)S.len;
    *bar = (int)(S.pos / (4.0f * SEQ_PPQ));
    return (int)(S.len / (4u * SEQ_PPQ));
}
int g_seq_event(int i, float *where, int *kind, float *pitch)
{
    if (i < 0 || (uint32_t)i >= S.n) return 0;
    *where = (float)sev[i].t / (float)S.len;
    *kind = sev[i].type == EV_KNOB ? 2 : sev[i].type == EV_OFF ? 1 : 0;
    *pitch = sev[i].pitch;
    return 1;
}
uint32_t g_seq_fired(void) { return S.fired; }

static void run_commands(void)
{
    int i;
    while (cq_tail != cq_head) {
        cmd_t c = cq[cq_tail];
        cq_tail = (cq_tail + 1u) % QN;
        switch (c.t) {
        case CMD_ON: note_on(c.note, c.pitch, c.vel); seq_rec_on(c.note, c.pitch, c.vel); break;
        case CMD_OFF: note_off(c.note); seq_rec_off(c.note); break;
        case CMD_SEQ: seq_op(c.note); break;
        case CMD_SEQCFG: seq_cfg(c.note, (int)c.pitch, (int)c.vel); break;
        case CMD_KNOB: seq_rec_knob(c.note, (int)c.vel); break;
        case CMD_PRESS:
            for (i = 0; i < G_NV; i++)
                if (E.v[i].on && !E.v[i].kill && E.v[i].note == c.note) E.v[i].ptarget = fm_clampf(c.vel, 0.0f, 1.0f);
            break;
        case CMD_TEMPO: E.ext_bpm = c.pitch; break;
        case CMD_PEDAL:
            I.lift = fm_clampf(c.pitch, 0.0f, 1.0f);
            if ((int)c.note != I.sus) { I.sus = (int)c.note; noise(smp_kind(60.0f, c.note ? SK_PDOWN : SK_PUP), 0.55f, 60.0f); }
            break;
        case CMD_MEM:
            if (c.note && E.mem_fill > 8820u) {   /* (at least 0.2 s played) */
                uint32_t b, k, base = (E.mem_w + MEM_N - E.mem_fill) % MEM_N, top = 1u;
                for (b = 0; b * MEM_BLK < E.mem_fill; b++) {   /* each block's loudness, the loudest = 255 */
                    uint32_t a = 0;
                    for (k = 0; k < MEM_BLK; k++) {
                        uint32_t at = (base + b * MEM_BLK + k) % MEM_N;
                        a += (uint32_t)(127.0f * fm_sqrtf(fm_minf(1.0f, 0.5f * fm_fabsf(mem_buf[0][at] + mem_buf[1][at]))));
                    }
                    a /= MEM_BLK;
                    mem_loud[b] = (uint8_t)(a > 255u ? 255u : a);
                    if (mem_loud[b] > top) top = mem_loud[b];
                }
                for (k = 0; k < b; k++) mem_loud[k] = (uint8_t)(mem_loud[k] * 255u / top);
                E.mem_frozen = 1; E.mem_on = 1; E.mem_gt = 1.0f;
                E.mem_pos = 0.0f; E.mem_next = 0.0f;
            } else E.mem_gt = 0.0f;
            break;
        case CMD_ALLOFF:
            for (i = 0; i < G_NV; i++) { E.v[i].held = 0; E.v[i].pheld = 0; }
            break;
        case CMD_PANIC:
            I.sus = 0; I.lift = 0.0f;
            for (i = 0; i < G_NV; i++) { E.v[i].on = 0; E.v[i].ng = 0; }
            for (i = 0; i < G_NG; i++) E.g[i].on = 0;
            E.rb_busy = 0;
            E.mem_on = 0; E.mem_frozen = 0; E.mem_g = E.mem_gt = 0.0f;
            for (i = 0; i < G_NM; i++) E.mg[i].on = 0;
            zero(rv_line, sizeof rv_line);
            zero(rv_pre, sizeof rv_pre);
            zero(rv_ap, sizeof rv_ap);
            zero(rs_buf, sizeof rs_buf);
            for (i = 0; i < NZ_N; i++) I.nz[i].on = 0;
            for (i = 0; i < X_NG; i++) X.g[i].on = 0;
            for (i = 0; i < X_NQ; i++) X.q[i].on = 0;
            X.hn = 0; X.npc = 0; X.glow = 0.0f;
            E.txf = E.s_txg = 0.0f; E.dl_lpl = E.dl_lpr = E.tlpl = E.tlpr = E.rv_hpl = E.rv_hpr = E.lowz[0] = E.lowz[1] = 0.0f;
            zero(E.rv_lp, sizeof E.rv_lp); zero(E.lc, sizeof E.lc); zero(I.rs_lp, sizeof I.rs_lp); zero(I.bz, sizeof I.bz);
            for (i = 0; i < 4; i++) E.dr_y1[i] = E.dr_y2[i] = 0.0f;
            zero(dl_buf, sizeof dl_buf);
            lopen.clear();
            break;
        }
    }
}

/* an interval up from pitch m, onto the nearest step of the SCALE (so the HALO's thirds and sevenths are the scale's) */
static float snap_iv(float m, float iv)
{
    const gparams_t *p = &E.p;
    float c, best = 0.0f, bd = 1e9f;
    int32_t per, i, s;
    if (iv == 0.0f) return iv;
    if (!p->sn || p->sper < 1.0f || (p->sn == 12 && fm_fabsf(p->sper - 1200.0f) < 1.0f)) {
        /* no key given (CHROMATIC): the notes held now are the harmony; one note alone: its octaves and fifths */
        float pcs[G_NV + 2], t = m + iv, bt = t, bdd = 1e9f;
        int n = 0, k, q;
        for (k = 0; k < G_NV; k++) {
            const voice_t *v = &E.v[k];
            if (v->on && v->held && !v->kill) {
                float pc = v->m - 12.0f * fm_floorf(v->m * (1.0f / 12.0f));
                for (q = 0; q < n && fm_fabsf(pcs[q] - pc) > 0.2f; q++) {}
                if (q == n && n < G_NV) pcs[n++] = pc;
            }
        }
        if (n < 2) {
            float pc = m - 12.0f * fm_floorf(m * (1.0f / 12.0f));
            n = 0; pcs[n++] = pc; pcs[n++] = pc + 7.0f >= 12.0f ? pc - 5.0f : pc + 7.0f;
        }
        for (k = 0; k < n; k++) {
            float base = pcs[k] + 12.0f * fm_floorf((t - pcs[k]) * (1.0f / 12.0f));
            for (q = 0; q < 2; q++) {
                float x = base + 12.0f * (float)q, d = fm_fabsf(x - t);
                if (iv > 0.0f && x <= m + 0.5f) continue;   /* (up stays up) */
                if (d < bdd) { bdd = d; bt = x; }
            }
        }
        return bdd < 1e8f ? bt - m : iv;
    }
    c = (m + iv - p->sbase) * 100.0f;
    per = (int32_t)(c / p->sper + 1000.0f) - 1000;   /* (floor) */
    for (i = per - 1; i <= per + 1; i++)
        for (s = 0; s < p->sn && s < 13; s++) {
            float x = (float)i * p->sper + p->sc[s], d = fm_fabsf(x - c);
            if (d < bd - 0.01f) { bd = d; best = x; }
        }
    return p->sbase + best * 0.01f - m;
}

/* a new grain from voice vi */
static void spawn(int vi, float lfo, float size_s, float gnorm)
{
    const gparams_t *p = &E.p;
    voice_t *v = &E.v[vi];
    const smp_ent_t *e = &smp_e[v->e];
    int gs = v->e;
    grain_t *g = 0;
    float len = (float)e->len, loop = (float)e->loop, at, semis, pan, sp2 = p->spray * p->spray;
    uint32_t ip, busy = 0;
    int i;
    for (i = 0; i < G_NG; i++) {
        if (E.g[i].on) busy++;
        else if (!g) g = &E.g[i];
    }
    if (busy >= E.glimit) return;       /* (fewer, after g_shed) */
    if (!g) return;                     /* all busy: this one is skipped */
    at = p->pos * (len - 1.0f) + v->scan;
    if (p->ltarget == LFO_POS) at += lfo * p->ldepth * 0.35f * len;
    if (p->press == PRESS_POSITION) at += v->press * p->pamt * 0.5f * len;
    at += rnd() * (0.004f + 0.5f * sp2) * len;
    if (at < 0.0f) at = -at;
    while (at >= len) at -= (len - loop);   /* past the end: into the loop at the tail */
    ip = (uint32_t)at;
    g->frac = 0.0f;
    semis = rnd() * sp2 * 0.6f;         /* scattered in pitch a little; past the middle, octaves and fifths now and then */
    if (p->spray > 0.55f && rndu() < (p->spray - 0.55f) * 1.4f) {
        float r = rndu();
        semis += snap_iv(v->m, r < 0.6f ? 12.0f : r < 0.85f ? 7.0f : r < 0.95f ? 19.0f : -12.0f);
    }
    if (p->halo != HALO_OFF && p->halo < NHALO && rndu() < p->hamt) {   /* HALO: up into the chord's intervals */
        static const int8_t IV[NHALO][4] = {{0, 0, 0, 0}, {12, 12, 12, 12}, {7, 7, 7, 7}, {7, 12, 7, 12},
                                            {4, 7, 12, 16}, {3, 7, 12, 15}, {5, 7, 12, 14}, {4, 7, 11, 14}};
        semis += snap_iv(v->m, (float)IV[p->halo][(E.rng >> 7) & 3u]);
    }
    g->rmul = fm_exp2f(semis * (1.0f / 12.0f));
    if (fm_fabsf(semis) > 2.0f) {       /* (plugin) not this string sped up by an octave: a recording half the way up,
                                         * so it stays a piano and keeps its glitter */
        gs = smp_nearest(v->m + 0.5f * semis, smp_e[v->e].layer);
        g->rmul = fm_exp2f((semis + (float)smp_e[v->e].root - (float)smp_e[gs].root) * (1.0f / 12.0f));
        while (ip >= smp_e[gs].len) ip -= smp_e[gs].len - smp_e[gs].loop;
    }
    dec_seek(&g->d, gs, ip);
    g->ph = 0.0f;
    g->inc = 1.0f / (size_s * SR * (1.0f + 0.35f * p->spray * rnd()));
    g->rev = 0;
    if (p->rev > 0.0f && !E.rev_born && rndu() < p->rev) {   /* backwards: the stretch it plays, decoded into a buffer */
        uint32_t b, span;
        float step = v->rate * g->rmul;
        for (b = 0; b < G_NREV && (E.rb_busy >> b & 1u); b++) {}
        if (b < G_NREV && step > 0.0f) {
            span = (uint32_t)(step / g->inc) + 3u;
            if (span > RB_N) { span = RB_N; g->inc = step / (float)(RB_N - 3u); }   /* (a shorter grain) */
            ip = ip + span < smp_e[gs].len ? ip + span : smp_e[gs].len - 1u;
            if (ip < span) ip = span;
            g->d.pos = ip;
            g->rev = 1; g->rb = (uint8_t)b;
            E.rb_busy |= 1u << b;
            E.rev_born = 1;
        }
    }
    pan = fm_clampf(v->pan * 0.6f + rnd() * (0.2f + 0.7f * p->spray) * (0.3f + 1.4f * p->width), -1.0f, 1.0f);
    g->pl = fm_sqrtf(0.5f * (1.0f - pan));
    g->pr = fm_sqrtf(0.5f * (1.0f + pan));
    g->gl = g->gr = 0.0f;
    g->amp = (0.45f + 0.55f * fm_clampf((v->m - 36.0f) * (1.0f / 24.0f), 0.0f, 1.0f)) * gnorm * (0.75f + 0.25f * rndu()) * (float)ck_gain[ck_off[gs] + (ip >> CK_SH)] * (1.0f / 256.0f);
    g->v = (uint8_t)vi;
    g->on = 1;
    v->ng++;
}

static void grain_off(grain_t *g)
{
    voice_t *v = &E.v[g->v];
    g->on = 0;
    if (g->rev) E.rb_busy &= ~(1u << g->rb);
    if (v->ng) v->ng--;
}

static inline float window(float ph)    /* 0 .. 1 .. 0, smooth at both ends */
{
    float x = 4.0f * ph * (1.0f - ph);
    return x * x * (3.0f - 2.0f * x);
}

static inline float rd_line(const float *b, uint32_t w, float d)   /* read d behind w, between the frames (a cubic: no dulling) */
{
    uint32_t i = (uint32_t)d;
    float fr = d - (float)i;
    float ym = b[(w - i + 1u) & (RV_MAXL - 1u)], y0 = b[(w - i) & (RV_MAXL - 1u)], y1 = b[(w - i - 1u) & (RV_MAXL - 1u)],
          y2 = b[(w - i - 2u) & (RV_MAXL - 1u)];
    float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
    return ((c3 * fr + c2) * fr + c1) * fr + y0;
}

/* ------------------------------------------------------------------ the textures --- */
/* Sounds beside the piano, made here (no recordings: nothing to license, next to no memory), each with a CHARACTER from
 * light to heavy: RAIN (a soft hiss and drops: four resonators struck at random), VINYL (crackle and dust), TAPE (hiss
 * that breathes), WIND (noise through a band-pass that wanders, in gusts), SEA (waves: noise swelling and opening in
 * slow cycles, each side its own), ROOM (the air of a quiet room). */
static void texture_chunk(const gparams_t *p, uint32_t cn)
{
    float c = p->tchar;
    E.tx_ph += (float)cn / (SR * (11.0f - 4.0f * c)); if (E.tx_ph >= 1.0f) E.tx_ph -= 1.0f;   /* SEA: a wave */
    E.tx_ph2 += (float)cn / (SR * (8.3f - 3.0f * c)); if (E.tx_ph2 >= 1.0f) E.tx_ph2 -= 1.0f;
    E.tx_walk = fm_clampf(E.tx_walk + rnd() * 0.02f, 0.0f, 1.0f);                             /* WIND: where it blows */
    E.tx_gust += (fm_clampf(0.5f + rnd() * 2.0f, 0.0f, 1.0f) - E.tx_gust) * 0.004f * (1.0f + c);
}

static void drop_strike(float c)        /* RAIN: a drop, somewhere */
{
    int d = E.dr_next++ & 3;
    float f = 900.0f + 4200.0f * rndu() * rndu(), r = fm_expf(-1.0f / ((0.002f + 0.01f * rndu()) * SR));
    float a = (0.15f + 0.85f * rndu() * rndu()) * (0.6f + 0.4f * c), pan = rnd() * 0.9f;
    E.dr_a1[d] = 2.0f * r * fm_cosf(6.2831853f * f / SR);
    E.dr_a2[d] = -r * r;
    E.dr_x[d] = a * (1.0f / 9.0f); E.dr_n[d] = 0u;      /* (over five samples: a drop, not a click) */
    E.dr_pl[d] = fm_sqrtf(0.5f * (1.0f - pan));
    E.dr_pr[d] = fm_sqrtf(0.5f * (1.0f + pan));
}

static void texture(const gparams_t *p, float *l, float *r)
{
    float nl = rnd(), nr = rnd(), c = p->tchar, ol = 0.0f, orr = 0.0f;
    int k;
    switch (p->tex) {
    case TEX_RAIN:
        E.tx_lp[0] += 0.08f * (nl - E.tx_lp[0]); E.tx_lp[1] += 0.08f * (nr - E.tx_lp[1]);
        ol = E.tx_lp[0] * (0.35f + 0.4f * c); orr = E.tx_lp[1] * (0.35f + 0.4f * c);
        if (rndu() < (3.0f + 70.0f * c * c) / SR) drop_strike(c);
        for (k = 0; k < 4; k++) {
            static const float DR[5] = {1.0f, 2.0f, 3.0f, 2.0f, 1.0f};
            float y = E.dr_a1[k] * E.dr_y1[k] + E.dr_a2[k] * E.dr_y2[k];
            if (E.dr_x[k] > 0.0f) { y += E.dr_x[k] * DR[E.dr_n[k]]; if (++E.dr_n[k] >= 5u) E.dr_x[k] = 0.0f; }
            E.dr_y2[k] = E.dr_y1[k]; E.dr_y1[k] = y;
            ol += y * E.dr_pl[k] * 0.22f; orr += y * E.dr_pr[k] * 0.22f;
        }
        break;
    case TEX_VINYL: {
        /* a real record is not bright: the crackle is soft pops (a little body, lowpassed), the dust a dull hiss, all
         * through the stylus' roll-off (two poles, about 3.5 kHz) */
        float hl, hr;
        E.tx_hp[0] += 0.02f * (nl - E.tx_hp[0]);
        hl = hr = (nl - E.tx_hp[0]) * 0.022f;           /* dust */
        if (rndu() < (8.0f + 220.0f * c * c) / SR) {    /* a crackle: mostly small, now and then a pop */
            float a = rndu(), sg = rnd() < 0.0f ? -1.0f : 1.0f;
            a = a * a * a * sg * (rndu() < 0.08f ? 2.2f : 1.0f);
            E.tx_env[0] = a; E.tx_env[1] = a * (0.5f + 0.5f * rndu());
        }
        hl += E.tx_env[0]; hr += E.tx_env[1];
        E.tx_env[0] *= 0.82f; E.tx_env[1] *= 0.82f;
        E.tx_lp[2] += 0.38f * (hl - E.tx_lp[2]); E.tx_lp[3] += 0.38f * (hr - E.tx_lp[3]);   /* the roll-off */
        E.tx_vl[0] += 0.38f * (E.tx_lp[2] - E.tx_vl[0]); E.tx_vl[1] += 0.38f * (E.tx_lp[3] - E.tx_vl[1]);
        E.tx_lp[0] += 0.0015f * (nl - E.tx_lp[0]);     /* the record's rumble */
        ol = E.tx_vl[0] * 1.6f + E.tx_lp[0] * 0.5f;
        orr = E.tx_vl[1] * 1.6f + E.tx_lp[0] * 0.5f;
        break;
    }
    case TEX_TAPE: {
        float br = 0.85f + 0.15f * fm_sin_turns(E.tx_ph2) + 0.1f * c * fm_sin_turns(E.tx_ph);
        E.tx_hp[0] += 0.05f * (nl - E.tx_hp[0]); E.tx_hp[1] += 0.05f * (nr - E.tx_hp[1]);
        E.tx_lp[0] += 0.45f * ((nl - E.tx_hp[0]) - E.tx_lp[0]); E.tx_lp[1] += 0.45f * ((nr - E.tx_hp[1]) - E.tx_lp[1]);
        ol = E.tx_lp[0] * (0.12f + 0.16f * c) * br; orr = E.tx_lp[1] * (0.12f + 0.16f * c) * br;
        break;
    }
    case TEX_WIND: {
        float f = 2.0f * fm_sin_pi((220.0f + 900.0f * E.tx_walk + 500.0f * c * E.tx_gust) / SR), q = 0.35f;
        float g = (0.25f + 0.75f * E.tx_gust) * (0.5f + 0.5f * c) * 1.2f;
        for (k = 0; k < 2; k++) {
            float in = k ? nr : nl, hi = in - E.tx_svl[k] - q * E.tx_svb[k];
            E.tx_svb[k] += f * hi; E.tx_svl[k] += f * E.tx_svb[k];
        }
        ol = E.tx_svb[0] * g; orr = E.tx_svb[1] * g;
        break;
    }
    case TEX_SEA: {
        float wl = fm_sin_turns(E.tx_ph), wr = fm_sin_turns(E.tx_ph2), el = wl * wl, er = wr * wr;
        float al = 0.01f + 0.12f * el * (0.5f + c), ar = 0.01f + 0.12f * er * (0.5f + c);
        E.tx_lp[0] += al * (nl - E.tx_lp[0]); E.tx_lp[1] += ar * (nr - E.tx_lp[1]);
        ol = E.tx_lp[0] * (0.25f + 1.1f * el) * (0.6f + 0.6f * c);
        orr = E.tx_lp[1] * (0.25f + 1.1f * er) * (0.6f + 0.6f * c);
        break;
    }
    case TEX_ROOM:
        E.tx_lp[0] += (0.04f + 0.12f * c) * (nl - E.tx_lp[0]); E.tx_lp[1] += (0.04f + 0.12f * c) * (nr - E.tx_lp[1]);
        E.tx_lp[2] += 0.004f * (nl - E.tx_lp[2]);
        ol = E.tx_lp[0] * 0.18f + E.tx_lp[2] * 0.6f; orr = E.tx_lp[1] * 0.18f + E.tx_lp[2] * 0.6f;
        break;
    default: break;
    }
    *l = ol; *r = orr;
}

static inline float low_cut(float *z, float x)
{
    z[0] += 0.0225f * (x - z[0]); x -= z[0];
    z[1] += 0.0225f * (x - z[1]); return x - z[1];
}
/* straight up to 4, then rounded, never above 8: twenty loud notes stay clean, the processor's limiter takes them down as a
 * whole (rounded at 1, their steep edges ticked) */
static inline float out_soft(float x)
{
    float a = fm_fabsf(x);
    if (a <= 4.0f) return x;
    a = 4.0f + 4.0f * fm_tanhf((a - 4.0f) * 0.25f);
    return x < 0.0f ? -a : a;
}

/* a chunk's step of every knob towards where it stands (about 12 ms); the lists and the rest as they are */
static void glide_params(void)
{
    static const uint16_t AT[] = {
#define GP_AT(x) (uint16_t)offsetof(gparams_t, x)
        GP_AT(tone), GP_AT(mix), GP_AT(felt), GP_AT(delay), GP_AT(rmix), GP_AT(tlev),
        GP_AT(lowg), GP_AT(mlev), GP_AT(ldepth), GP_AT(pump), GP_AT(wobble), GP_AT(pamt), GP_AT(treact),
        GP_AT(tune), GP_AT(body), GP_AT(strings), GP_AT(hammer), GP_AT(reson)   /* (these five slower: they turn filters) */
#undef GP_AT
    };
    gparams_t old = E.q;
    uint32_t i;
    E.q = E.p;
    if (!E.q_on) { E.q_on = 1; return; }
    for (i = 0; i < sizeof AT / sizeof AT[0]; i++) {
        const float *a = (const float *)((const char *)&old + AT[i]);
        float *b = (float *)((char *)&E.q + AT[i]), d = *b - *a;
        if (fm_fabsf(d) > 0.0002f) *b = *a + (i + 5u < sizeof AT / sizeof AT[0] ? d * 0.06f : fm_clampf(d * 0.03f, -0.006f, 0.006f));
    }
}

/* (plugin) LIVE: RESONANCE is the piano's own open strings, all 88, free where the pedal (or PEDAL) lifts the dampers or a key is
 * held that does not sound; in a SCALE only its strings. A scale between the keys keeps the strings tuned to it (rs_buf) */
static void open_strings(const gparams_t *p, float *l, float *r, uint32_t cn)
{
    float up[grandlive::NK], all = fm_maxf(I.lift, p->pedal * p->pedal);
    uint8_t own[grandlive::NK];
    int i, k, use = I.live12;
    uint32_t in = 0xFFFu;
    if (use && p->sn) {
        in = 0;
        for (i = 0; i < p->sn && i < 13; i++) in |= 1u << ((uint32_t)(p->sc[i] * 0.01f + 0.5f + p->sbase + 1200.0f) % 12u);
    }
    for (k = 0; k < grandlive::NK; k++) { up[k] = k + grandlive::LO > grandlive::LAST || (in >> ((k + grandlive::LO) % 12) & 1u) ? all : 0.0f; own[k] = 0; }
    for (i = 0; i < G_NV; i++) {
        const voice_t *v = &E.v[i];
        if (!v->on || v->kill) continue;
        k = (int)(v->m + 0.5f) - grandlive::LO;
        if (k < 0 || k >= grandlive::NK) continue;
        if (v->held) up[k] = 1.0f;
        if (v->dry_on) own[k] = 1;
    }
    lopen.run(l, r, (int)cn, up, own, use ? p->reson * 3.3f : 0.0f);
}

/* ------------------------------------------------------------------ the render --- */
void g_render(float *lr, uint32_t n, float gain)
{
    uint32_t c0, s;
    int i;
    const float (*tab)[gpsinc::TAPS] = gpsinc::table();
    E.p = pbuf[pcur];                   /* (first: a note struck now plays with the knobs as they are now) */
    run_commands();
    if (E.glimit < G_NG && ++E.gcalm >= 344u) { E.glimit++; E.gcalm = 0; }   /* two calm seconds: one more */
    for (c0 = 0; c0 < n; c0 += CHUNK) {
        const gparams_t *p = &E.q;
        uint32_t cn = n - c0 < CHUNK ? n - c0 : CHUNK;
        float lfo, pmul, wob, size_s, dens_hz, gnorm, interval, dryg, grg, fc, atk_step, g_rel, scan_k;
        float felt_atk, rsa, rsb, rsx, rsi, t60, lpan = 0.0f, send_d, fb_d, wet, rv_o[RV_NL], rv_oi[RV_NL], ul, hmr, wood, metal, glass;
        uint8_t live[G_NG];
        float hk_c, hkn_c, men_c, gl_c;
        float vbl[CHUNK], vbr[CHUNK];   /* the dry piano of this chunk */
        float lbl[CHUNK], lbr[CHUNK];   /* the dry bass (LOW SPLIT) */
        int anyl = 0;
        int ng_live = 0, j;
        float act = 0.0f, txg, pumpg = 1.0f;
        int tick = 0, mem_rec = !E.mem_frozen;
        const int first = !E.q_on;
        E.rev_born = 0;
        glide_params();
        E.vib_ph += (float)cn * 5.5f / SR; if (E.vib_ph >= 1.0f) E.vib_ph -= 1.0f;
        seq_chunk(cn, E.ext_bpm > 20.0f ? E.ext_bpm : p->bpm);   /* the loop's notes for this chunk, before the voices */
        if (p->pulse != PULSE_OFF && p->pulse < NPULSE) {   /* PULSE: the beat (an outside clock's tempo wins) */
            static const float DIV[NPULSE] = {1.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 0.125f};
            float bpm = E.ext_bpm > 20.0f ? E.ext_bpm : p->bpm, per = SR * 60.0f / fm_maxf(bpm, 20.0f) * DIV[p->pulse];
            E.pul_left -= (float)cn;
            if (E.pul_left <= 0.0f) {
                tick = 1;
                E.pul_n++;
                E.pul_left += per * (E.pul_n & 1u ? 1.0f + 0.33f * p->swing : 1.0f - 0.33f * p->swing);
                if (E.pul_left < 0.0f) E.pul_left = per;
                E.pump = 1.0f;
            }
            E.pump *= chunk_coef(per * 0.22f / SR);
            pumpg = 1.0f - p->pump * 0.85f * E.pump;
        } else E.pump = 0.0f;
        if (E.mem_on) {                 /* MEMORY: its fade, its wandering, its grains' births */
            /* its own grains, whatever the preset's: long (0.15 .. 0.45 s with SIZE), always about three at once, so
             * the cloud is smooth, never a stutter of short pieces */
            float msz = 0.15f + 0.3f * p->size, mint = msz * SR / 3.2f, span = (float)(E.mem_fill > 2u ? E.mem_fill - 2u : 1u);
            E.mem_g += (E.mem_gt - E.mem_g) * (E.mem_gt > E.mem_g ? 0.01f : 0.004f);
            if (E.mem_gt <= 0.0f && E.mem_g < 0.001f) { E.mem_on = 0; E.mem_frozen = 0; E.mem_fill = 0; }
            E.mem_pos += (float)cn * p->mscan * p->mscan;
            if (E.mem_pos >= span) E.mem_pos -= span;
            E.mem_next -= (float)cn;
            while (E.mem_next <= 0.0f && E.mem_on) {
                int f = -1;
                for (j = 0; j < G_NM; j++) if (!E.mg[j].on) { f = j; break; }
                E.mem_next += mint * (1.0f + 0.3f * rnd());
                if (f >= 0) {
                    float at = 0.0f, semis = 0.0f, pan;
                    int tries;
                    for (tries = 0; tries < 6; tries++) {   /* somewhere near the wandering point, where it sounds */
                        at = E.mem_pos + rnd() * (0.12f + 0.4f * p->spray * p->spray) * span;
                        while (at < 0.0f) at += span;
                        while (at >= span) at -= span;
                        if (mem_loud[(uint32_t)at / MEM_BLK] > 60u) break;
                    }
                    if (tries == 6) {           /* a quiet stretch: on to the next place that sounds */
                        uint32_t nb = (uint32_t)span / MEM_BLK, b0 = (uint32_t)at / MEM_BLK, q;
                        for (q = 1; q <= nb; q++) {
                            uint32_t bq = (b0 + q) % (nb ? nb : 1u);
                            if (mem_loud[bq] > 60u) { at = (float)(bq * MEM_BLK) + rndu() * (float)MEM_BLK; break; }
                        }
                    }
                    if (p->halo != HALO_OFF && p->halo < NHALO && rndu() < p->hamt) semis = rndu() < 0.5f ? 12.0f : 7.0f;
                    /* a grain never reads over the seam between the newest and the oldest: it starts early enough, or is shorter */
                    float stp = fm_exp2f(semis * (1.0f / 12.0f)), glen = msz * SR;
                    if (glen * stp > span - 4.0f) glen = (span - 4.0f) / stp;
                    if (at > span - 2.0f - glen * stp) at = span - 2.0f - glen * stp;
                    if (at < 0.0f) at = 0.0f;
                    E.mg[f].pos = (float)((E.mem_w + MEM_N - E.mem_fill) % MEM_N) + at;
                    if (E.mg[f].pos >= (float)MEM_N) E.mg[f].pos -= (float)MEM_N;
                    E.mg[f].step = stp;
                    E.mg[f].ph = 0.0f;
                    E.mg[f].inc = 1.0f / glen;
                    E.mg[f].gl = E.mg[f].gr = -1.0f;    /* (its level at once: its window starts at 0) */
                    pan = rnd() * (0.3f + 0.6f * p->width);
                    E.mg[f].pr = fm_sqrtf(0.5f * (1.0f + pan));
                    E.mg[f].pl = fm_sqrtf(0.5f * (1.0f - pan));
                    E.mg[f].on = 1;
                }
            }
            {                           /* each grain's level this chunk: MEMORY's level, its fade */
                float g = p->mlev * p->mlev * 1.6f * E.mem_g;
                for (j = 0; j < G_NM; j++) {
                    E.mg[j].tl = E.mg[j].pl * g; E.mg[j].tr = E.mg[j].pr * g;
                    if (E.mg[j].gl < 0.0f) { E.mg[j].gl = E.mg[j].tl; E.mg[j].gr = E.mg[j].tr; }
                }
            }
        }
        /* ---- per chunk: the LFO, the wobble, the filters, the envelopes, the grains' births */
        E.lfo_ph += (float)cn * exp_range(p->lrate, 0.05f, 8.0f) / SR;
        if (E.lfo_ph >= 1.0f) E.lfo_ph -= 1.0f;
        lfo = fm_sin_turns(E.lfo_ph);
        E.wob1 += (float)cn * 0.53f / SR; if (E.wob1 >= 1.0f) E.wob1 -= 1.0f;
        E.wob2 += (float)cn * 1.37f / SR; if (E.wob2 >= 1.0f) E.wob2 -= 1.0f;
        wob = p->wobble * (24.0f * fm_sin_turns(E.wob1) + 9.0f * fm_sin_turns(E.wob2));   /* cents */
        pmul = wob;
        if (p->ltarget == LFO_PITCH) pmul += lfo * p->ldepth * 50.0f;   /* half a semitone at most */
        pmul = fm_exp2f(pmul * (1.0f / 1200.0f));
        if (p->ltarget == LFO_PAN) lpan = lfo * p->ldepth;
        size_s = exp_range(p->size, 0.015f, 0.6f);
        dens_hz = p->dens * p->dens * 70.0f;
        gnorm = 1.5f / fm_sqrtf(1.0f + 0.7f * dens_hz * size_s);
        interval = dens_hz > 0.05f ? SR / dens_hz : 1e9f;
        dryg = fm_clampf(2.0f * (1.0f - p->mix), 0.25f, 1.0f);   /* (never without the piano: a key always answers) */
        grg = fm_minf(1.0f, 2.0f * p->mix) * (dens_hz > 0.05f ? 1.0f : 0.0f);
        if (first) E.s_grg = grg;
        E.s_grg += (grg - E.s_grg) * 0.06f;
        if (grg <= 0.0f && E.s_grg < 0.0005f) E.s_grg = 0.0f;
        grg = E.s_grg;
        fc = exp_range(p->tone, 450.0f, 18000.0f) * (1.0f - 0.82f * p->felt);
        if (p->ltarget == LFO_FILTER) fc *= fm_exp2f(lfo * p->ldepth * 2.0f);
        fc = fm_clampf(fc, 60.0f, 19000.0f);
        E.ta = 1.0f - fm_expf(-6.2831853f * fc / SR);
        felt_atk = p->felt * 0.035f;    /* felt: the hammer softened */
        atk_step = (float)cn / (fm_maxf(exp_range(p->atk, 0.001f, 4.0f), felt_atk + 0.001f) * SR);
        g_rel = chunk_coef(exp_range(p->rel, 0.05f, 8.0f));
        scan_k = (1.0f - p->freeze) * (1.0f - p->freeze);
        instrument_chunk(p);
        x_chunk(cn);
        {   /* INSTRUMENT, per chunk: the hammer's attack and knock, the metal's ping, the glass's ring fade */
            hk_c = chunk_coef(0.045f); hkn_c = chunk_coef(0.007f); men_c = chunk_coef(0.25f);
            gl_c = chunk_coef(1.4f + 2.0f * p->strings);
            for (i = 0; i < G_NV; i++) {
                voice_t *v = &E.v[i];
                if (!v->on) continue;
                v->hk *= hk_c; v->hkn *= hkn_c; v->menv *= men_c; v->genv2 *= gl_c;
            }
        }
        const int vn = voices_max();
        for (i = 0; i < G_NV; i++) {
            voice_t *v = &E.v[i];
            if (!v->on) continue;
            if (i >= vn && v->kill < 2) { v->kill = 2; v->held = 0; }   /* (over the VOICE LIMIT now: out in 10 ms) */
            voice_tick(v);
            v->aenv = fm_minf(1.0f, v->aenv + atk_step);
            if (!v->held) {
                /* the damper: quick in the bass (a run stays clear), none on the top octave and a half; lifted by the
                 * pedal, half or wholly; it takes the highs first. The knob PEDAL's ringing on is for the notes above: it
                 * and the grains' RELEASE get short towards C1 */
                float on = (1.0f - I.lift) * (1.0f - I.lift), k = fm_clampf(0.6f + 0.012f * (v->m - 28.0f), 0.6f, 0.9f);
                const float hi = low_part(v->m), ped = p->pedal * p->pedal * 8.0f * hi * hi * hi;
                if (v->m > 89.5f) k = 14.0f;
                v->denv *= fm_exp2f(-(float)cn * 1.442695f * on / (SR * (k * 0.12f + ped)));
                v->dmp += (on - v->dmp) * (1.0f - chunk_coef(0.03f + 0.25f * ped));
                v->genv *= hi < 1.0f ? fm_exp2f(fm_log2f(g_rel) / (0.12f + 0.88f * hi * hi + (1.0f - hi) * I.lift)) : g_rel;
            }
            v->scan += (float)cn * smp_ratio * scan_k;
            {
                const smp_ent_t *e = &smp_e[v->e];
                float len = (float)e->len, span = len - (float)e->loop;
                while (p->pos * (len - 1.0f) + v->scan >= len) v->scan -= span;
            }
            if (v->dry_on && (v->live ? !lvv[i].on : v->dgt < 0.002f || v->denv < 0.0005f)) v->dry_on = 0;
            v->press += (v->ptarget - v->press) * 0.15f;
            v->sw += ((p->press == PRESS_SWELL ? 1.0f + 1.5f * v->press * p->pamt : 1.0f) - v->sw) * 0.06f;
            v->rate = fm_exp2f((v->m - (float)smp_e[v->e].root) * (1.0f / 12.0f)) * smp_ratio * v->gtune * pmul;
            v->bend = pmul;
            if (p->press == PRESS_VIBRATO && v->press > 0.001f)   /* up to 40 cents, at 5.5 Hz */
            {
                float vb = fm_exp2f(fm_sin_turns(E.vib_ph) * v->press * p->pamt * (40.0f / 1200.0f));
                v->rate *= vb; v->bend *= vb;
            }
            {   /* TUNING, CHARACTER: the key's own detune; the unison string beating against it */
                float kd = fm_exp2f(v->kdet * (1.0f / 1200.0f)), beat = 0.5f + 9.0f * p->tune;
                v->rate *= kd;
                v->bend = v->bend * kd - 1.0f;
                v->urate = v->rate * fm_exp2f((key_rnd(v->note, 13u) < 0.0f ? -beat : beat) * (1.0f / 1200.0f));
                v->gf = 440.0f * fm_exp2f((v->m - 69.0f) * (1.0f / 12.0f)) / SR * pmul * kd;
            }
            if (grg > 0.0f && v->genv > 0.002f && !v->kill && v->low != LOW_DRY) {
                if (tick) {                 /* PULSE: a burst of grains on the beat */
                    int b, nb = 2 + (int)(p->dens * 5.0f);
                    for (b = 0; b < nb; b++) spawn(i, lfo, size_s, gnorm);
                } else if (p->pulse == PULSE_OFF) {
                    float iv = interval;
                    if (p->press == PRESS_DENSITY) iv /= 1.0f + 3.0f * v->press * p->pamt;
                    v->gnext -= (float)cn;
                    while (v->gnext <= 0.0f) {
                        spawn(i, lfo, size_s, gnorm);
                        v->gnext += iv * (1.0f + (0.15f + 0.8f * p->spray) * rnd());
                        if (v->gnext < 8.0f) v->gnext = 8.0f;
                    }
                }
            }
            /* done: let go, the piano silent, no grain left and none to come. A held voice stays (silent, it
             * may be), so its grains come back when DENSITY or MIX are turned up again */
            if (!v->held && !v->kill && !v->dry_on && v->ng == 0 && (v->genv <= 0.002f || grg <= 0.0f || v->low == LOW_DRY)) v->on = 0;
            if (v->on) act += v->amp * fm_maxf(v->genv * grg, (v->live ? (v->dry_on ? fm_minf(1.0f, 5.0f * lvv[i].level()) : 0.0f) : v->denv * v->dgt) * dryg) * v->aenv;
        }
        E.act += (fm_minf(1.0f, act * 0.6f) - E.act) * (act * 0.6f > E.act ? 0.02f : 0.004f);
        ng_live = 0;
        for (i = 0; i < G_NG; i++)      /* the grains sounding: their step and gain for this chunk, in a short list */
            if (E.g[i].on) {
                grain_t *g = &E.g[i];
                const voice_t *v = &E.v[g->v];
                float k = g->amp * v->genv * v->aenv * v->amp * v->kf * v->sw * grg * (1.0f / 32768.0f);
                g->step = v->rate * g->rmul;
                g->gtl = k * g->pl;
                g->gtr = k * g->pr;
                live[ng_live++] = (uint8_t)i;
            }
        /* the room's size: turned, the old and the new room fade into each other (40 ms), then on to where the knob is by now */
        {
            float to = 0.35f + 1.25f * p->rsize;
            if (E.rs_a <= 0.0f) E.rs_a = E.rs_b = to;
            if (E.rs_x >= 1.0f) { E.rs_a = E.rs_b; E.rs_x = 0.0f; }
            if (E.rs_x <= 0.0f && fm_fabsf(to - E.rs_a) > 0.004f) { E.rs_b = to; E.rs_x = 1e-6f; }
            rsa = E.rs_a; rsb = E.rs_b; rsx = E.rs_x; rsi = 0.0f;
            if (E.rs_x > 0.0f) {
                E.rs_x = fm_minf(1.0f, E.rs_x + (float)cn / (0.04f * SR));
                rsi = (E.rs_x - rsx) / (float)cn;
            }
        }
        t60 = 0.6f + fm_powf(p->rsize, 1.5f) * 14.0f;
        for (i = 0; i < RV_NL; i++) {
            float g = fm_exp2f(-9.965784f * RV_BASE[i] * (rsa + (rsb - rsa) * E.rs_x) / (SR * t60));
            E.rv_g[i] = g;
            if (first) E.rv_gs[i] = g;
        }
        E.rv_mph += (float)cn * 0.6f / SR; if (E.rv_mph >= 1.0f) E.rv_mph -= 1.0f;
        for (i = 0; i < RV_NL; i++) {   /* the lines' slow wander (no metallic ring), a line through the chunk */
            float o = (i & 1 ? 4.0f : -4.0f) * fm_sin_turns(E.rv_mph + 0.125f * (float)i) + 6.0f;
            rv_o[i] = first ? o : E.rv_wo[i];
            rv_oi[i] = (o - rv_o[i]) / (float)cn;
            E.rv_wo[i] = o;
        }
        {                               /* each texture levelled: at LEVEL 100 about as loud as the piano */
            static const float TG[NTEX] = {0.0f, 2.3f, 3.5f, 5.0f, 3.0f, 2.0f, 6.0f};
            if (E.texnow != p->tex && E.s_txg < 0.0005f) E.texnow = p->tex;
            E.q.tex = E.texnow;
            txg = E.texnow == E.p.tex && p->tex != TEX_OFF && p->tex < NTEX ?
                  p->tlev * fm_sqrtf(p->tlev) * 0.6f * TG[p->tex] * (1.0f - p->treact + p->treact * E.act) : 0.0f;
        }
        /* the texture comes with the playing and goes after it (3 s): no rain without an end */
        if (act > 0.03f || S.play) E.txf = fm_minf(1.0f, E.txf + (float)cn / (0.25f * SR));
        else E.txf = fm_maxf(0.0f, E.txf - (float)cn / (3.0f * SR));
        txg *= E.txf * E.txf;
        if (txg > 0.0f || E.s_txg > 0.0f) texture_chunk(p, cn);
        send_d = p->delay * 0.8f;
        ul = 0.6f * p->tune;
        hmr = p->hammer;
        wood = fm_clampf((p->hammer - 0.3f) * 2.0f, 0.0f, 1.0f) * (p->hammer < 0.85f ? 1.0f : (1.0f - p->hammer) * 6.67f);
        metal = fm_clampf((p->hammer - 0.6f) * 2.5f, 0.0f, 1.0f);
        glass = fm_clampf((p->strings - 0.5f) * 2.0f, 0.0f, 1.0f);
        fb_d = 0.2f + 0.55f * p->delay;
        wet = p->rmix;
        if (first) { E.ul0 = ul; E.gl0 = glass; E.hm0 = hmr; E.wd0 = wood; E.mt0 = metal; E.s_wet = wet; E.s_send = send_d; E.s_fb = fb_d; E.s_ta = E.ta; E.s_felt = p->felt; E.s_pump = 1.0f; }
        if (wet > 0.001f || E.s_wet > 0.001f) E.rv_run = 1;
        else if (E.rv_run) {            /* the room shut: emptied, or its old tail would jump out when it opens */
            E.rv_run = 0; E.rv_in = 0.0f;
            zero(rv_line, sizeof rv_line); zero(rv_pre, sizeof rv_pre); zero(rv_ap, sizeof rv_ap); zero(E.rv_lp, sizeof E.rv_lp);
            E.rv_hpl = E.rv_hpr = 0.0f;
        }
        /* ---- the dry piano, a voice at a time */
        for (s = 0; s < cn; s++) vbl[s] = vbr[s] = lbl[s] = lbr[s] = 0.0f;
        for (i = 0; i < G_NV; i++) {
            voice_t *v = &E.v[i];
            float gv, gs, rk, *bl_ = vbl, *br_ = vbr;
            if (!v->on || !v->dry_on) continue;
            v->dg += (v->dgt - v->dg) * 0.0159f;   /* (gliding there: a step would tick) */
            gs = v->gvp;
            gv = v->dg * (v->live ? 1.0f : v->denv) * v->aenv * v->amp * v->kf * v->sw * v->klev * (v->low == LOW_DRY ? 1.0f : dryg) * (v->low ? p->lowg : 1.0f);
            if (v->low == LOW_DRY) { bl_ = lbl; br_ = lbr; anyl = 1; }   /* (the image is the recording's) */
            v->gvp = gv;
            gv = (gv - gs) / (float)cn;     /* a line from chunk to chunk: no steps */
            rk = v->dmp > 0.002f && !v->live ? 1.0f - fm_expf(-6.2831853f * exp_range(v->dmp, 16000.0f, 900.0f) / SR) : 1.0f;
            {
                const float uln = ul, uls = (uln - E.ul0) / (float)cn, gls = (glass - E.gl0) / (float)cn;   /* (lines too) */
                float ul = E.ul0, uk, glass = E.gl0;
                /* the hammer's and the strings' colours, lines as well: from the last chunk's values to this one's */
                const float ci = 1.0f / (float)cn, hrs = (hmr - E.hm0) * ci, wds = (wood - E.wd0) * ci, mts = (metal - E.mt0) * ci;
                float hmr = E.hm0, wood = E.wd0, metal = E.mt0, hk = v->hk / hk_c, hkn = v->hkn / hkn_c, menv = v->menv / men_c, genv2 = v->genv2 / gl_c;
                const float hks = (v->hk - hk) * ci, hns = (v->hkn - hkn) * ci, mes = (v->menv - menv) * ci, ges = (v->genv2 - genv2) * ci;
                const float pl = 0.7f - 0.15f * v->pan, pr = 0.7f + 0.15f * v->pan;
                float ll[CHUNK], lr_[CHUNK];
                if (v->live) {          /* the strings themselves; the damper lies on every partial as it should, PEDAL holds it off;
                                         * TUNING: the two and three strings of a note drift apart */
                    float on = v->held ? 0.0f : (1.0f - I.lift) * (1.0f - I.lift), hi = low_part(v->m), k = 0.12f * fm_clampf(0.6f + 0.012f * (v->m - 28.0f), 0.6f, 0.9f);
                    float cents = p->tune * (0.5f + 9.0f * p->tune);
                    if (v->m > 89.5f) on = 0.0f;
                    on *= k / (k + p->pedal * p->pedal * 8.0f * hi * hi * hi);
                    v->ldmp += (on - v->ldmp) * 0.06f;
                    if (v->ldmp < 1e-6f) v->ldmp = 0.0f;
                    lvv[i].run(ll, lr_, (int)cn, v->bend, cents * 0.00057779f, v->ldmp);
                }
                for (s = 0; s < cn; s++) {
                    float ol, orr;
                    ul += uls; glass += gls; hmr += hrs; wood += wds; metal += mts; hk += hks; hkn += hns; menv += mes; genv2 += ges;
                    uk = 1.0f / (1.0f + 0.5f * ul);
                    if (v->live) { ol = ll[s]; orr = lr_[s]; }
                    else {
                    v->dfrac += v->rate;
                    while (v->dfrac >= 1.0f) {
                        v->dfrac -= 1.0f;
                        if (++v->dry.pos >= v->dry.len) { v->dry.pos = v->dry.loop; v->dgt *= 0.7f; }  /* back at the loop: it fades on, as a piano does */
                        if (++v->dryb.pos >= v->dryb.len) v->dryb.pos = v->dryb.loop;
                    }
                    /* the two layers, blended */
                    if (v->lx < 1.0f) smp_at(tab, &v->dry, v->dry.pos, v->dfrac, &ol, &orr); else ol = orr = 0.0f;
                    if (v->lx > 0.0f) {
                        float bl, br;
                        smp_at(tab, &v->dryb, v->dryb.pos, v->dfrac, &bl, &br);
                        ol += (bl - ol) * v->lx; orr += (br - orr) * v->lx;
                    }
                    ol *= 1.0f / 32768.0f; orr *= 1.0f / 32768.0f;
                    if (ul > 0.0f) {        /* TUNING: the unison string, a few cents off: it beats, as an old piano does */
                        float a, b;
                        v->ufrac += v->urate;
                        while (v->ufrac >= 1.0f) { v->ufrac -= 1.0f; if (++v->dryu.pos >= v->dryu.len) v->dryu.pos = v->dryu.loop; }
                        smp_at(tab, &v->dryu, v->dryu.pos, v->ufrac, &a, &b);
                        ol = ol * uk + a * ul * (1.0f / 32768.0f); orr = orr * uk + b * ul * (1.0f / 32768.0f);
                    }
                    }
                    v->vlp += v->va * (ol - v->vlp);
                    v->vlpr += v->va * (orr - v->vlpr);
                    ol = v->vlp; orr = v->vlpr;
                    v->hhp += 0.19f * (ol - v->hhp); v->hhpr += 0.19f * (orr - v->hhpr);
                    if (hmr > 0.0f) {       /* HAMMER: harder (a brighter strike), wood (a knock), metal (a ping, in octaves) */
                        float hb = hmr * 1.8f * hk;
                        ol += (ol - v->hhp) * hb; orr += (orr - v->hhpr) * hb;
                        if (wood > 0.0f && hkn > 0.0003f) {
                            float nz;
                            v->knk += 0.35f * (rnd() - v->knk);
                            nz = v->knk * hkn * wood * 0.5f;
                            ol += nz; orr += nz;
                        }
                        if (metal > 0.0f && menv > 0.0002f) {
                            float pg;
                            v->mph += v->gf * 4.0f; if (v->mph >= 1.0f) v->mph -= 1.0f;
                            pg = (fm_sin_turns(v->mph) + 0.45f * fm_sin_turns(v->mph * 2.0f)) * menv * metal * 0.16f;
                            ol += pg; orr += pg;
                        }
                    }
                    if (glass > 0.0f && genv2 > 0.0002f) {   /* STRINGS, glass: partials an octave and two up, ringing */
                        float gp;
                        v->gph1 += v->gf * 2.0f; if (v->gph1 >= 1.0f) v->gph1 -= 1.0f;
                        v->gph2 += v->gf * 4.0f * 1.0023f; if (v->gph2 >= 1.0f) v->gph2 -= 1.0f;
                        gp = (0.6f * fm_sin_turns(v->gph1) + 0.4f * fm_sin_turns(v->gph2)) * genv2 * glass * 0.2f;
                        ol += gp; orr += gp;
                    }
                    v->rlp += rk * (ol - v->rlp); v->rlpr += rk * (orr - v->rlpr);   /* the damper's felt */
                    gs += gv;
                    bl_[s] += v->rlp * gs * pl;
                    br_[s] += v->rlpr * gs * pr;
                }
            }
        }
        E.ul0 = ul; E.gl0 = glass; E.hm0 = hmr; E.wd0 = wood; E.mt0 = metal;
        open_strings(p, vbl, vbr, cn);
        /* ---- per sample */
        for (s = 0; s < cn; s++) {
            float L = 0.0f, R = 0.0f;
            float dL = vbl[s], dR = vbr[s];
            E.s_wet += (wet - E.s_wet) * 0.004f; E.s_send += (send_d - E.s_send) * 0.004f; E.s_fb += (fb_d - E.s_fb) * 0.004f;
            E.s_ta += (E.ta - E.s_ta) * 0.004f; E.s_felt += (p->felt - E.s_felt) * 0.004f; E.s_pan += (lpan - E.s_pan) * 0.004f;
            E.s_pump += (pumpg - E.s_pump) * 0.006f; E.s_txg += (txg - E.s_txg) * 0.004f;
            instrument(p, &dL, &dR);    /* BODY, the strings ringing along, the dampers' sounds */
            L += dL; R += dR;
            {
            float gL = 0.0f, gR = 0.0f, ga;
            for (j = 0; j < ng_live; j++) {   /* the grains */
                grain_t *g = &E.g[live[j]];
                float ol, orr, w;
                if (!g->on) continue;
                g->ph += g->inc;
                if (g->ph >= 1.0f) { grain_off(g); continue; }
                if (g->rev) {           /* backwards */
                    g->frac -= g->step;
                    while (g->frac < 0.0f) { g->frac += 1.0f; if (g->d.pos) g->d.pos--; }
                } else {
                    g->frac += g->step;
                    while (g->frac >= 1.0f) { g->frac -= 1.0f; if (++g->d.pos >= g->d.len) g->d.pos = g->d.loop; }
                }
                smp_at(tab, &g->d, g->d.pos, g->frac, &ol, &orr);
                w = window(g->ph);
                g->gl += (g->gtl - g->gl) * 0.02f; g->gr += (g->gtr - g->gr) * 0.02f;
                gL += ol * w * g->gl;
                gR += orr * w * g->gr;
            }
            /* (plugin) the grains' level rider: many voices' clouds never pile up past a calm level */
            ga = fm_fabsf(gL) + fm_fabsf(gR);
            I.lev_env += (ga - I.lev_env) * (ga > I.lev_env ? 0.0015f : 0.00008f);
            I.lev_g += (fm_minf(1.0f, 0.42f / fm_maxf(I.lev_env, 1e-4f)) - I.lev_g) * 0.0005f;
            L += gL * I.lev_g;
            R += gR * I.lev_g;
            }
            x_render(tab, &L, &R);           /* the grains that listen */
            if (mem_rec) {              /* MEMORY listens: the piano and its grains */
                mem_buf[0][E.mem_w] = L; mem_buf[1][E.mem_w] = R;
                if (++E.mem_w >= MEM_N) E.mem_w = 0u;
                if (E.mem_fill < MEM_N) E.mem_fill++;
            }
            if (E.mem_on) {             /* MEMORY's cloud */
                for (j = 0; j < G_NM; j++) {
                    float fr, w;
                    int32_t i0, i1;
                    if (!E.mg[j].on) continue;
                    E.mg[j].ph += E.mg[j].inc;
                    if (E.mg[j].ph >= 1.0f) { E.mg[j].on = 0; continue; }
                    E.mg[j].gl += (E.mg[j].tl - E.mg[j].gl) * 0.004f; E.mg[j].gr += (E.mg[j].tr - E.mg[j].gr) * 0.004f;
                    E.mg[j].pos += E.mg[j].step;
                    if (E.mg[j].pos >= (float)MEM_N) E.mg[j].pos -= (float)MEM_N;
                    i0 = (int32_t)E.mg[j].pos;
                    fr = E.mg[j].pos - (float)i0;
                    i1 = i0 + 1 >= (int32_t)MEM_N ? 0 : i0 + 1;
                    w = 1.12f * window(E.mg[j].ph);
                    L += (mem_buf[0][i0] + (mem_buf[0][i1] - mem_buf[0][i0]) * fr) * w * E.mg[j].gl;
                    R += (mem_buf[1][i0] + (mem_buf[1][i1] - mem_buf[1][i0]) * fr) * w * E.mg[j].gr;
                }
            }
            L *= E.s_pump * (1.0f - E.s_pan * 0.8f); R *= E.s_pump * (1.0f + E.s_pan * 0.8f);
            /* the tone */
            E.tlpl += E.s_ta * (L - E.tlpl);
            E.tlpr += E.s_ta * (R - E.tlpr);
            L = E.tlpl; R = E.tlpr;
            if (E.s_felt > 0.0001f) {   /* felt: a little warmth (soft saturation) */
                float fa = fm_maxf(fm_fabsf(L), fm_fabsf(R)), k;
                E.fenv += (fa - E.fenv) * (fa > E.fenv ? 0.01f : 0.0001f);
                k = 1.6f * E.fenv; k *= k;
                k = (1.0f + 2.0f * E.s_felt) / fm_sqrtf(fm_sqrtf(1.0f + k * k));   /* (many notes: warm, never driven hard) */
                L += E.s_felt * (fm_tanhf(L * k) / k - L) * 0.6f;
                R += E.s_felt * (fm_tanhf(R * k) / k - R) * 0.6f;
            }
            if (txg > 0.0f || E.s_txg > 0.0001f) {   /* the texture, beside the piano (into the delay and the room too) */
                float tl, tr;
                texture(p, &tl, &tr);
                L += tl * E.s_txg;
                R += tr * E.s_txg;
            }
            /* the ping-pong delay */
            {
                float dlo, dro, in = low_cut(E.lc[2], (L + R) * 0.5f) * E.s_send;
                uint32_t rl = E.dl_w + DL_N - DL_L, rr = E.dl_w + DL_N - DL_R;
                if (rl >= DL_N) rl -= DL_N;
                if (rr >= DL_N) rr -= DL_N;
                dlo = dl_buf[0][rl];
                dro = dl_buf[1][rr];
                E.dl_lpl += 0.35f * (dro - E.dl_lpl);   /* each repeat darker */
                E.dl_lpr += 0.35f * (dlo - E.dl_lpr);
                dl_buf[0][E.dl_w] = fm_clampf(in + E.s_fb * E.dl_lpl, -8.0f, 8.0f);
                dl_buf[1][E.dl_w] = fm_clampf(E.s_fb * E.dl_lpr, -8.0f, 8.0f);
                if (++E.dl_w >= DL_N) E.dl_w = 0u;
                L += dlo * 0.85f;
                R += dro * 0.85f;
            }
            /* the reverb: the first echoes off the walls, four diffusers each side, then eight lines in a Hadamard mix,
             * damped, its size and decay from ROOM */
            if (E.rv_run) {
                float y[RV_NL], in[2], er[2] = {0.0f, 0.0f}, ol, orr;
                int k, c;
                E.rv_in += (1.0f - E.rv_in) * 0.002f;
                rv_pre[0][E.rv_w & (RV_PRE - 1u)] = low_cut(E.lc[0], L) * E.rv_in; rv_pre[1][E.rv_w & (RV_PRE - 1u)] = low_cut(E.lc[1], R) * E.rv_in;
                for (c = 0; c < 2; c++) {
                    float x;
                    for (k = 0; k < 6; k++) {   /* (each wall sends some of the other side) */
                        const float *b = rv_pre[k & 1 ? 1 - c : c];
                        float e = b[(E.rv_w - (uint32_t)(RV_ET[c][k] * rsa)) & (RV_PRE - 1u)];
                        if (rsx > 0.0f) e += (b[(E.rv_w - (uint32_t)(RV_ET[c][k] * rsb)) & (RV_PRE - 1u)] - e) * rsx;
                        er[c] += RV_EG[k] * e;
                    }
                    x = rv_pre[c][(E.rv_w - (uint32_t)(260.0f * rsa)) & (RV_PRE - 1u)];
                    if (rsx > 0.0f) x += (rv_pre[c][(E.rv_w - (uint32_t)(260.0f * rsb)) & (RV_PRE - 1u)] - x) * rsx;
                    for (k = 0; k < 4; k++) {
                        float *b = rv_ap[c][k], g = k < 2 ? 0.70f : 0.60f, q = b[(E.rv_w - RV_AP[c][k]) & 1023u], u = x - g * q;
                        b[E.rv_w & 1023u] = u;
                        x = q + g * u;
                    }
                    in[c] = x * 0.18f;
                }
                for (k = 0; k < RV_NL; k++) {
                    rv_o[k] += rv_oi[k];
                    y[k] = rd_line(rv_line[k], E.rv_w, RV_BASE[k] * rsa + rv_o[k]);
                    if (rsx > 0.0f) y[k] += (rd_line(rv_line[k], E.rv_w, RV_BASE[k] * rsb + rv_o[k]) - y[k]) * rsx;
                    E.rv_lp[k] += 0.55f * (y[k] - E.rv_lp[k]);
                    y[k] = E.rv_lp[k];
                }
                ol = 0.62f * (y[0] - y[2] + y[4] - y[6]) + 0.22f * er[0];
                orr = 0.62f * (y[1] - y[3] + y[5] - y[7]) + 0.22f * er[1];
                for (c = 1; c < RV_NL; c <<= 1)
                    for (k = 0; k < RV_NL; k++)
                        if (!(k & c)) { float a = y[k], b = y[k | c]; y[k] = a + b; y[k | c] = a - b; }
                for (k = 0; k < RV_NL; k++)
                    rv_line[k][E.rv_w & (RV_MAXL - 1u)] = y[k] * 0.35355339f * (E.rv_gs[k] += (E.rv_g[k] - E.rv_gs[k]) * 0.003f) + (k & 2 ? -in[k & 1] : in[k & 1]);
                E.rv_w++;
                rsx += rsi;
                E.rv_hpl += 0.004f * (ol - E.rv_hpl); ol -= E.rv_hpl;   /* no rumble */
                E.rv_hpr += 0.004f * (orr - E.rv_hpr); orr -= E.rv_hpr;
                L *= 1.0f - 0.45f * E.s_wet; R *= 1.0f - 0.45f * E.s_wet;
                ol *= E.s_wet * 1.6f; orr *= E.s_wet * 1.6f;
                {   /* full playing in a big room: what does not fit under the limiter comes off the room, never off the keys */
                    float d = fm_maxf(fm_fabsf(L), fm_fabsf(R)), w = fm_maxf(fm_fabsf(ol), fm_fabsf(orr)), t = p->top * 0.86f, g;
                    E.yd += (d - E.yd) * (d > E.yd ? 0.02f : 0.00008f);
                    E.yw += (w - E.yw) * (w > E.yw ? 0.02f : 0.00008f);
                    g = fm_clampf((t - E.yd) / fm_maxf(0.8f * E.yw, 1e-4f), 0.25f, 1.0f);
                    E.yg1 += (g - E.yg1) * (g < E.yg1 ? 0.003f : 0.00008f);
                    E.yg += (E.yg1 - E.yg) * 0.004f;
                    L += ol * E.yg; R += orr * E.yg;
                }
            }
            if (anyl || fm_fabsf(E.lowz[0]) + fm_fabsf(E.lowz[1]) > 1e-6f) {   /* LOW SPLIT, dry: past the delay and the room */
                E.lowz[0] += E.s_ta * (lbl[s] - E.lowz[0]); E.lowz[1] += E.s_ta * (lbr[s] - E.lowz[1]);
                L += E.lowz[0]; R += E.lowz[1];
            }
            /* out: a soft limit, then MASTER */
            if (S.ck_env > 0.001f) {    /* the click, dry, beside everything */
                float ck = fm_sin_turns(S.ck_ph) * S.ck_env;
                S.ck_ph += S.ck_inc; if (S.ck_ph >= 1.0f) S.ck_ph -= 1.0f;
                S.ck_env *= 0.9975f;
                L += ck; R += ck;
            }
            L = out_soft(L * 1.1f);     /* (plugin: clean; the processor's limiter looks ahead) */
            R = out_soft(R * 1.1f);
            {
                float lv = fm_fabsf(L) + fm_fabsf(R);
                E.level += (lv * 0.5f - E.level) * 0.0005f;
            }
            E.gain_s += (gain - E.gain_s) * 0.004f;
            lr[2u * (c0 + s)] = L * E.gain_s;
            lr[2u * (c0 + s) + 1u] = R * E.gain_s;
        }
        E.tlpl = fm_flush(E.tlpl); E.tlpr = fm_flush(E.tlpr);
        E.dl_lpl = fm_flush(E.dl_lpl); E.dl_lpr = fm_flush(E.dl_lpr);
        for (i = 0; i < RV_NL; i++) E.rv_lp[i] = fm_flush(E.rv_lp[i]);
        for (i = 0; i < G_NV; i++) { E.v[i].vlp = fm_flush(E.v[i].vlp); E.v[i].vlpr = fm_flush(E.v[i].vlpr); E.v[i].rlp = fm_flush(E.v[i].rlp); E.v[i].rlpr = fm_flush(E.v[i].rlpr); }
        for (i = 0; i < 4; i++) { E.tx_lp[i] = fm_flush(E.tx_lp[i]); E.dr_y1[i] = fm_flush(E.dr_y1[i]); E.dr_y2[i] = fm_flush(E.dr_y2[i]); }
        for (i = 0; i < 2; i++) { E.tx_vl[i] = fm_flush(E.tx_vl[i]); E.tx_svl[i] = fm_flush(E.tx_svl[i]); E.tx_svb[i] = fm_flush(E.tx_svb[i]); }
    }
    {                                   /* for the screen */
        uint8_t m = 0;
        for (i = 0; i < G_NG; i++) {
            const grain_t *g = &E.g[i];
            float lv;
            if (!g->on) continue;
            disp_pos[m] = (uint8_t)((uint32_t)g->d.pos * 255u / (g->d.len ? g->d.len : 1u));
            lv = window(g->ph) * fm_minf(1.0f, g->amp * E.v[g->v].genv * E.v[g->v].amp);
            disp_lvl[m] = (uint8_t)(fm_clampf(lv, 0.0f, 1.0f) * 255.0f);
            disp_v[m] = g->v;
            m++;
        }
        disp_n = m;
    }
}

int g_grains(uint8_t *pos, uint8_t *lvl, uint8_t *voice, int max)
{
    int i, m = disp_n;
    if (m > max) m = max;
    for (i = 0; i < m; i++) { pos[i] = disp_pos[i]; lvl[i] = disp_lvl[i]; voice[i] = disp_v[i]; }
    return m;
}

int g_memory_on(void) { return E.mem_on; }

int g_voice_pos(int v, uint8_t *note, uint8_t *pos)
{
    const voice_t *x;
    float len, at;
    if (v < 0 || v >= G_NV || !E.v[v].on || !smp_n) return 0;
    x = &E.v[v];
    len = (float)smp_e[x->e].len;
    at = E.p.pos * (len - 1.0f) + x->scan;
    if (at < 0.0f) at = 0.0f;
    if (at >= len) at = len - 1.0f;
    *note = (uint8_t)fm_clampf(x->m + 0.5f, 0.0f, 127.0f);
    *pos = (uint8_t)(at * 255.0f / len);
    return 1;
}

float g_level(void) { return E.level; }

void g_keys(float *k)                   /* (plugin) for the screen: how loud each of the 88 keys sounds, 0..1 */
{
    int i;
    for (i = 0; i < 88; i++) k[i] = 0.0f;
    for (i = 0; i < G_NV; i++) {
        const voice_t *v = &E.v[i];
        int n = (int)(v->m + 0.5f) - 21;
        float dry, gr;
        if (!v->on) continue;
        n = n < 0 ? 0 : n > 87 ? 87 : n;
        dry = !v->dry_on ? 0.0f : v->live ? fm_minf(1.0f, 5.0f * lvv[i].level()) : voice_loud(v) / fm_maxf(v->amp, 1e-4f);
        gr = v->ng ? 0.5f * v->genv * E.s_grg : 0.0f;
        k[n] = fm_maxf(k[n], v->amp * v->aenv * v->kf * fm_maxf(dry, gr));
    }
}

int g_env(int note, int at)             /* the sample note plays: its loudness at at (0..255 of its length), 0..255 */
{
    int e;
    uint32_t nb;
    if (!smp_n) return 0;
    e = smp_nearest((float)note, smp_layer(0.7f, 0.0f));
    nb = (smp_e[e].len + (1u << CK_SH) - 1u) >> CK_SH;
    return smp_env[ck_off[e] + (uint32_t)at * (nb - 1u) / 255u];
}
