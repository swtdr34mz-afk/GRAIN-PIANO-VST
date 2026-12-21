# HANDOFF - GRAIN PIANO (plugin)

## State (21.12.2026)
- 1.0 built: the FM-1 mod's engine per instance, the SWTD look: light columns on 8 pages (6 each), macros always visible, the cloud display, presets (8 + the
  player's own), LOOP, MEMORY, scales, split, aftertouch, sustain, MIDI learn, tooltips, section zoom.
- Tests: tools/gp_ui_test.cpp (all green locally).

## Open
- The samples are the FM-1's (4-bit ADPCM, 22 kHz, nine notes). A full-quality set (16-bit, more notes) needs an
  engine change in the sample reader (dec_t) - possible next step.
- The LOOP's knob recording (the FM-1 records knob moves) is left out: the DAW's automation does that.
