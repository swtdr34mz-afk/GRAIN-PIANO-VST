/* From the FM-1 mod (app.c), unchanged: the knobs' names, the presets, the macros, the scales. */
inline const char *const K_NAME[NK] = {"TONE", "DYNAMICS", "MIX", "SIZE", "DENSITY", "POSITION", "SPRAY", "ATTACK",
    "RELEASE", "PEDAL", "FREEZE", "RATE", "DEPTH", "TARGET", "WOBBLE", "ROOM", "REVERB", "DELAY", "FELT", "REVERSE",
    "HALO", "HALO MIX", "WIDTH", "TEXTURE", "LEVEL", "CHAR", "REACT", "PRESSURE", "AMOUNT", "MEMORY", "WANDER", "PULSE",
    "BPM", "SWING", "PUMP", "MACRO 1", "MACRO 2"};
inline const char *const TARGET_NAME[NLFO_TARGET] = {"POSITION", "PITCH", "FILTER", "PAN"};
inline const char *const HALO_NAME[NHALO] = {"OFF", "OCTAVE", "FIFTH", "OCT+5TH", "MAJOR", "MINOR", "SUS", "MAJ9"};
inline const char *const TEX_NAME[NTEX] = {"OFF", "RAIN", "VINYL", "TAPE", "WIND", "SEA", "ROOM"};
inline const char *const PRESS_NAME[NPRESS] = {"OFF", "DENSITY", "POSITION", "VIBRATO", "SWELL"};
inline const char *const PULSE_NAME[NPULSE] = {"OFF", "1/4", "1/8", "1/8T", "1/16", "1/32"};

inline const char *const PRESET_NAME[NPRESET] = {"CONCERT GRAND", "FELT PIANO", "CLOUD", "AURORA", "MIDNIGHT RAIN",
                                                 "DREAMCORE", "UNDERWATER", "STARDUST"};

/* (plugin) gentler than the FM-1 mod's, nearer CONCERT GRAND: the grains' MIX, DENSITY, SPRAY, REVERSE, the wobble,
 * the texture and the room turned down, so the piano leads and the grains bloom around it */
inline const uint8_t PRESET_K[NPRESET][NK] = {
    {72, 70, 10, 50, 20, 15, 8, 0, 35, 45, 0, 30, 0, LFO_POS, 0, 45, 19, 0, 0, 0, HALO_OFF, 0, 50, TEX_OFF, 14, 50, 0, PRESS_OFF, 60, 70, 30, PULSE_OFF, 50, 0, 40, 0, 0},
    {45, 55, 22, 60, 24, 25, 8, 2, 50, 60, 30, 20, 0, LFO_POS, 9, 35, 26, 10, 75, 0, HALO_OFF, 0, 50, TEX_OFF, 14, 40, 0, PRESS_OFF, 60, 70, 30, PULSE_OFF, 50, 0, 40, 0, 0},
    {60, 40, 46, 80, 52, 35, 24, 45, 80, 80, 85, 15, 40, LFO_POS, 6, 85, 47, 25, 10, 0, HALO_OFF, 0, 60, TEX_OFF, 14, 50, 0, PRESS_DENSITY, 60, 70, 30, PULSE_OFF, 50, 0, 40, 0, 0},
    /* AURORA: the cloud, an octave and a fifth above it, wide, a huge room */
    {78, 40, 44, 75, 48, 40, 20, 50, 70, 80, 75, 12, 35, LFO_POS, 3, 80, 45, 20, 0, 5, HALO_OCT5, 40, 85, TEX_OFF, 9, 40, 0, PRESS_DENSITY, 60, 75, 25, PULSE_OFF, 50, 0, 40, 0, 0},
    /* MIDNIGHT RAIN: a felt piano in the rain, the filter breathing */
    {42, 50, 36, 70, 36, 30, 16, 20, 70, 75, 70, 10, 30, LFO_FILTER, 6, 70, 38, 15, 60, 8, HALO_OFF, 0, 60, TEX_RAIN, 9, 55, 30, PRESS_SWELL, 50, 65, 30, PULSE_OFF, 45, 0, 40, 0, 0},
    /* DREAMCORE: a few grains backwards, a halo in the chord you play, a tape that barely leans */
    {58, 40, 42, 65, 44, 45, 28, 35, 75, 70, 60, 20, 8, LFO_PITCH, 8, 75, 42, 30, 20, 18, HALO_MAJ, 35, 70, TEX_TAPE, 6, 40, 20, PRESS_SWELL, 60, 70, 40, PULSE_OFF, 50, 20, 40, 0, 0},
    /* UNDERWATER: dark, slow waves, the filter rolling with the sea */
    {35, 40, 41, 85, 44, 40, 20, 40, 80, 80, 80, 8, 70, LFO_FILTER, 9, 80, 47, 10, 40, 10, HALO_OCT, 20, 60, TEX_SEA, 5, 60, 10, PRESS_DENSITY, 60, 70, 20, PULSE_OFF, 40, 0, 40, 0, 0},
    /* STARDUST: long glittering grains, the chord's tones sparkling above it, a little vinyl dust */
    {66, 50, 40, 72, 50, 55, 16, 40, 75, 70, 55, 15, 30, LFO_PAN, 3, 78, 45, 28, 15, 0, HALO_MAJ9, 50, 90, TEX_VINYL, 6, 30, 25, PRESS_SWELL, 50, 70, 35, PULSE_OFF, 55, 25, 40, 0, 0},
};

inline const macro_t MACRO[NPRESET][2] = {
    {   /* CONCERT GRAND: the grand opens into a cloud; a halo of octaves and fifths rises over it */
        {"BLOOM", 7, {{K_MIX, 70, 0}, {K_DENS, 45, 0}, {K_SIZE, 25, 0}, {K_FREEZE, 60, 0}, {K_RMIX, 30, 0},
                      {K_RSIZE, 35, 0}, {K_ATK, 15, 0}}},
        {"SHIMMER", 7, {{K_HALO, HALO_OCT5, 5}, {K_HAMT, 65, 0}, {K_MIX, 50, 0}, {K_DENS, 35, 0}, {K_TONE, 15, 0},
                        {K_RMIX, 25, 0}, {K_WIDTH, 30, 0}}},
    },
    {   /* FELT PIANO: drifts into a dream; an old cassette full of dust */
        {"DREAM", 7, {{K_MIX, 55, 0}, {K_FREEZE, 55, 0}, {K_REL, 40, 0}, {K_ATK, 25, 0}, {K_RMIX, 30, 0},
                      {K_WOBBLE, 25, 0}, {K_DENS, 30, 0}}},
        {"DUSTY", 7, {{K_TEX, TEX_VINYL, 5}, {K_TLEV, 35, 0}, {K_FELT, 20, 0}, {K_WOBBLE, 50, 0}, {K_TONE, -20, 0},
                      {K_LTARGET, LFO_PITCH, 5}, {K_LDEPTH, 30, 0}}},
    },
    {   /* CLOUD: a storm of scattered grains, backwards; heaven: the cloud lifts an octave and a fifth */
        {"STORM", 7, {{K_SPRAY, 60, 0}, {K_DENS, 30, 0}, {K_SIZE, -50, 0}, {K_REV, 40, 0}, {K_LRATE, 50, 0},
                      {K_LDEPTH, 50, 0}, {K_WIDTH, 15, 0}}},
        {"HEAVEN", 6, {{K_HALO, HALO_OCT5, 5}, {K_HAMT, 65, 0}, {K_RSIZE, 15, 0}, {K_RMIX, 30, 0}, {K_TONE, 20, 0},
                       {K_FREEZE, 15, 0}}},
    },
    {   /* AURORA: the lights move; then it bursts into glittering sixteenths */
        {"N. LIGHTS", 6, {{K_LRATE, 30, 0}, {K_LDEPTH, 55, 0}, {K_SPRAY, 40, 0}, {K_HAMT, 35, 0}, {K_WIDTH, 15, 0},
                          {K_DELAY, 35, 0}}},
        {"SUPERNOVA", 7, {{K_SIZE, -45, 0}, {K_DENS, 35, 0}, {K_SPRAY, 55, 0}, {K_REV, 35, 0},
                          {K_PULSE, PULSE_16, 55}, {K_PUMP, 30, 0}, {K_TONE, 15, 0}}},
    },
    {   /* MIDNIGHT RAIN: the rain gets heavy; city lights: a minor halo, echoes, then a slow pulse */
        {"DOWNPOUR", 6, {{K_TLEV, 60, 0}, {K_TCHAR, 45, 0}, {K_LDEPTH, 30, 0}, {K_RMIX, 20, 0}, {K_DENS, 25, 0},
                         {K_SPRAY, 20, 0}}},
        {"NEON", 7, {{K_HALO, HALO_MIN, 5}, {K_HAMT, 50, 0}, {K_DELAY, 45, 0}, {K_TONE, 25, 0},
                     {K_PULSE, PULSE_8, 60}, {K_PUMP, 40, 0}, {K_FELT, -40, 0}}},
    },
    {   /* DREAMCORE: everything melts; then it glitches in swung sixteenths */
        {"MELT", 6, {{K_WOBBLE, 55, 0}, {K_REV, 35, 0}, {K_LDEPTH, 40, 0}, {K_FREEZE, 30, 0}, {K_TONE, -25, 0},
                     {K_SIZE, 20, 0}}},
        {"GLITCH", 6, {{K_SIZE, -60, 0}, {K_DENS, 35, 0}, {K_SPRAY, 50, 0}, {K_PULSE, PULSE_16, 30},
                       {K_PUMP, 50, 0}, {K_SWING, 40, 0}}},
    },
    {   /* UNDERWATER: down into the deep sea; up to the surface, the light coming through */
        {"DEEPER", 6, {{K_TONE, -30, 0}, {K_LDEPTH, 25, 0}, {K_TLEV, 40, 0}, {K_TCHAR, 35, 0}, {K_RSIZE, 15, 0},
                       {K_WOBBLE, 25, 0}}},
        {"SURFACE", 6, {{K_TONE, 45, 0}, {K_HALO, HALO_OCT, 5}, {K_HAMT, 50, 0}, {K_SPRAY, 35, 0},
                        {K_LRATE, 40, 0}, {K_WIDTH, 25, 0}}},
    },
    {   /* STARDUST: out into space; then a lo-fi beat */
        {"COSMOS", 6, {{K_RSIZE, 25, 0}, {K_RMIX, 35, 0}, {K_FREEZE, 30, 0}, {K_HAMT, 40, 0}, {K_WIDTH, 20, 0},
                       {K_DELAY, 30, 0}}},
        {"BEAT", 6, {{K_PULSE, PULSE_8, 5}, {K_PUMP, 50, 0}, {K_SWING, 30, 0}, {K_DENS, 30, 0}, {K_TLEV, 30, 0},
                     {K_TCHAR, 25, 0}}},
    },
};

inline const scale_t SCALES[] = {
    {"CHROMATIC", "CHROM", 12, 1200.0f, {0, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100}},
    {"MAJOR", "MAJOR", 7, 1200.0f, {0, 200, 400, 500, 700, 900, 1100}},
    {"MINOR", "MINOR", 7, 1200.0f, {0, 200, 300, 500, 700, 800, 1000}},
    {"PHONK", "PHONK", 7, 1200.0f, {0, 100, 300, 500, 700, 800, 1000}},          /* phrygian: the dark half step */
    {"TRAP", "TRAP", 7, 1200.0f, {0, 200, 300, 500, 700, 800, 1100}},           /* harmonic minor: the dark flute */
    {"DRILL", "DRILL", 7, 1200.0f, {0, 200, 300, 600, 700, 800, 1100}},         /* hungarian minor: more tension */
    {"LOFI", "LOFI", 7, 1200.0f, {0, 200, 300, 500, 700, 900, 1000}},           /* dorian: warm, nostalgic */
    {"DREAMCORE", "DREAM", 7, 1200.0f, {0, 200, 400, 600, 700, 900, 1100}},     /* lydian: floating */
    {"ARABIC", "ARABIC", 7, 1200.0f, {0, 100, 400, 500, 700, 800, 1100}},       /* double harmonic */
    {"MAQAM RAST", "RAST", 7, 1200.0f, {0, 200, 350, 500, 700, 900, 1050}},     /* quarter tones: the neutral 3rd, 7th */
    {"OVERTONE", "OVERT.", 8, 1200.0f, {0, 203.9f, 386.3f, 551.3f, 702.0f, 840.5f, 968.8f, 1088.3f}},   /* harmonics 8..15 */
    {"PELOG", "PELOG", 7, 1200.0f, {0, 120, 270, 540, 670, 785, 950}},          /* the gamelan's tuning */
    {"FLOAT MAJ9", "MAJ9", 5, 1200.0f, {0, 200, 400, 700, 1100}},               /* only a maj9's notes */
    {"FLOAT MIN11", "MIN11", 6, 1200.0f, {0, 200, 300, 500, 700, 1000}},        /* only a m11's notes */
    {"ALIEN", "ALIEN", 9, 1901.955f, {0, 292.6f, 438.9f, 585.2f, 877.8f, 1024.1f, 1316.7f, 1463.0f, 1755.6f}},
    /* (Bohlen-Pierce, its lambda mode: 13 equal steps of an octave and a fifth, 9 of them) */
};

