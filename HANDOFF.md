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

## Open
- Tom may record his own piano later: a second instrument (UPRIGHT next to GRAND) through the same PNO2 format.
- The LOOP's knob recording (the FM-1 records knob moves) is left out: the DAW's automation does that.
