# HANDOFF - GRAIN PIANO (plugin)

## State (21.12.2026)
- 1.0 built: the FM-1 mod's engine per instance, the SWTD look: light columns on 8 pages (6 each), macros always visible, the cloud display, presets (8 + the
  player's own), LOOP, MEMORY, scales, split, aftertouch, sustain, MIDI learn, tooltips, section zoom.
- Tests: tools/gp_ui_test.cpp (all green locally).

- 1.1 (PR): the full Salamander grand (tools/make_piano.py -> res/piano.flac + piano.idx, 30 notes x layers 4/8/12/16,
  stereo, 44.1 kHz; decoded once per process in GpPianoData, ~103 MB RAM), the engine's sample reader is PCM now
  (DIFFERS from the FM-1 engine: dec_t, g_samples "PNO2", smp_layer, stereo dry voice). New page PERFORM (first): four
  global macros gp::WORLD (GpModel.h) as params X_W1..X_W4, applied in makeParams after the preset's macros, saved in
  preset files. Render demos: GP_PERFORM=a,b,c,d gp_render out.wav <prog> <seconds>.

- INSTRUMENT (1.1): params X_TUNE..X_CHAR -> gparams tune/body/strings/hammer/reson/chr (plugin-only); engine: two layers
  blended (ea_/eb, lx), unison reader (dryu), per-key key_rnd detune/level/brightness, glass partials (2x, 4x), hammer
  (highpassed attack, wood knock, metal ping 4x/8x), instrument_chunk/instrument(): BODY biquads, RS_N=18 comb strings
  tuned to the SCALE, damper/pedal one-shots (PNO2 kinds 1-3, g_pedal). gp_render: GP_SET=id=v,..  GP_PEDAL=1.

- The grains that listen (plugin only, grain.c "X"): a second grain layer beside the piano, gparams xf[NXF], driven only by
  the presets' two macros (GpTables MACRO, pseudo knobs K_PRISM ..). Knows the held chord (x_chord), 32 notes of history.
  Demos: GP_PHRASE=1 GP_SET=macro_1=100 gp_render out.wav <prog> 18.

- Engine rework (branch engine-64, for 1.5): 64 voices / 128 grains, the quietest gives way (voice_loud), never the lowest note;
  dsp/SincRead.h (16-tap sinc, smp_at) for piano, unison, grains and listening grains; the dry piano rendered a voice at a time
  with gain lines; stereo grains, HALO grains read a recording half the way up; MEMORY float stereo; reverb: echoes, 4 diffusers
  a side, 8 lines; float delay; dampers by pitch + dulling (dmp/rlp), half pedal (g_pedal_pos, I.lift), kill 3 = struck again
  under the pedal; no tanh at the output (out_soft above 1), look-ahead limiter in PluginProcessor.cpp (1.5 ms, in the latency).

- PANIC (proc.panic(), CC 120: fade 8 ms, g_panic, silence, on), the texture's gate E.txf, shorter presets; LOW SPLIT in the engine's
  note_on (LOW_BASS, LOW_DRY past delay and room; params X_LOW, X_LPOINT 48, X_LLEV), page SPLIT.

- Knobs glide (glide_params: E.q is what sounds, E.p where they stand; the end of the chain per sample, s_*); the room's size
  crossfades between two sets of taps (rs_a, rs_b, rs_x). The crackle test (gp_ui_test, a cross-section; everything: GP_STRESS=0 and =1,
  10 minutes each; one case: GP_CRACKLE="preset,many,rate,name") must stay at 0. Anything a knob moves needs a line or a glide per sample.

- Clear bass: low_part (C1 .. C3) scales PEDAL's ringing on, the grains' release and level; low_cut (160 Hz) before room and delay.

- A voice's fade ends by kf alone (kfs is gone: it hung voices with only grains left). GP_LIVE=30: played live from two threads,
  presets switched with the macros up; GP_FUZZ=n the same in one thread.

- LIVE piano (branch live-grand, for 2.1): param X_GRAND (0 RECORDED, 1 LIVE, new projects LIVE, state/presets without it RECORDED).
  grain.c: voice_t.live, lvv[] (one grandlive::Voice per voice, struck in voice_strike, run in the dry part), lopen (88 open strings,
  open_strings(); only in scales of the piano's own keys, else the rs_buf strings), CLEAN UP cut, gtune (grains follow the tuner).
  The grains still read the Salamander recording: the LIVE piano was measured on the same grand. 64 notes under the pedal: about 36 % of a
  slow core (RECORDED 8 %). SAG is left out. The homepage's manual needs GRAND on the page INSTRUMENT (picture too) at the release.

- The new face (23.12.2026, for 2.1, same PR): the instruments' line (NACHTEULE, FLUEGELSCHLAG) in night and cyan. Rendered pictures res/gui, made by
  tools/design (`pip install bpy`): strings.py (rest, lit), front.py (panel, tube), then assets.py. The layout's numbers in front.py and
  PluginEditor.cpp (WINDOW, TAGBOX, NAMEBOX, KP, SY ..) must agree. Cloud (the window): blend() mixes rest / lit per column by g_keys, compose() puts
  the light in the air, the motes and the sound's wave into one picture (through juce::Graphics that cost 14 ms a frame, now 2). Check: GP_BENCH=1,
  GP_FRAMES=n, GP_EDITOR=1 with gp_render. At the release: card picture, manual (all pictures, GRAND, the strip) and Discord thumbnail anew.

- The room gives way (23.12.2026, for 2.2, heard and approved): gparams `top` (the limiter's ceiling over VOLUME), E.yg = the reverb's gain,
  only the reverb steps back before the processor's limiter would take everything down. Measure: `GP_FULL=1 GP_SET=perform_infinite=100 gp_render x.wav 2 19`.

## Open
- swtdr34mz may record his own piano later: a second instrument (UPRIGHT next to GRAND) through the same PNO2 format.
- The LOOP's knob recording (the FM-1 records knob moves) is left out: the DAW's automation does that.
- VOICE LIMIT (`voice_limit`, page KEYS): kept with the project, never with a sound; it is the last parameter of the list, a new one goes behind it. The engine gets it every block (`setVoiceLimit`; tests: "voice limit").
