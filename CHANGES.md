# Changes

## Unreleased

## 2.6
- The LIVE piano is in tune with itself: some keys, most of all F3 to G3 and around B4, had a foreign tone close beside their own and sounded as if one string was off (MIDI notes 53 to 55, 62, 71 and 72)

## 2.5
- Fix: when a DAW resets all controllers (CC 121) the sustain pedal is up again, no note stays held. <!-- no-announce -->

## 2.4
- VOICE LIMIT, from 1 to all 64 voices, for a computer that is short of power: page KEYS. Off as it comes, kept with your project and not with the sound. <!-- no-announce -->

## 2.3
- Windows: the open window needs less CPU while knobs move, by automation or MIDI. It looks the same as before. <!-- no-announce -->
- While you drag the window's corner one picture is stretched, and drawn sharp again the moment you stop. <!-- no-announce -->

## 2.2
- Loud playing in a big room: the piano keeps its level now. When it gets full, the reverb steps back for a moment, before it took the ringing notes down with it

## 2.1
- The piano is alive now: GRAND on the INSTRUMENT page plays FLÜGELSCHLAG's engine. Every string is calculated while you play, partial by partial, from pianissimo to fortissimo, no two strokes the same. The grains, the room and all effects bloom out of it
- Pedal down, all 88 open strings answer what you play (RESONANCE), and the dampers take hold of every partial like felt does
- Low chords stay clear: a low note above a lower one leaves the ground to it
- TUNING lets the strings of each note drift apart, like an old piano, and the grains are in tune with the strings
- A new face: you look into a grand at night, 88 strings of glass. Every key you play lights its string, the string swings, and its grains rise from it as sparks. The sound's own wave runs across the pins, whatever you play
- Glass tubes full of light for all values, the presets in the display of the strip, in line with NACHTEULE and FLÜGELSCHLAG
- GRAND on RECORDED is the sampled piano as before. Projects and presets you already have keep it; new ones start on LIVE

## 2.0
- Fixed: the plugin could go silent, or lose notes, after a lot of playing with MELT, FLOW, INFINITE or GLOW up, and stay so until it was loaded again. Voices with only grains left never became free
- With MIX all the way up the piano stays audible underneath: a key always answers. MELT and FLOW together no longer delay the note by seconds

## 1.9
- Clear bass runs: the dampers stop the low strings quickly, the presets' ringing on is for the notes above C3, and the grains of low notes are shorter and quieter
- No bass in the reverb and the delay any more (a low cut at 160 Hz)

## 1.8
- No more crackle when you turn INFINITE or ROOM while playing: the old and the new room fade into each other, without bending the pitch
- Every knob glides now: over 2,000 test runs with 5 and 20 notes, every knob turned and thrown on every preset, without a single click
- MEMORY FREEZE, PANIC, SWELL and changing the SCALE while notes ring: no more clicks either
- Twenty loud notes stay clean: no saturation, the limiter turns them down smoothly
- Letting go of the pedal after a lot of notes never leaves one hanging

## 1.7
- MIDI Learn keeps the channel: the same CC on two channels can drive two controls (CH1 CC45 and CH2 CC45); CCs learned before still answer on every channel <!-- no-announce -->
- Fix: a knob turned with the mouse wheel just before the window closes no longer loses its automation in the DAW <!-- no-announce -->

## 1.6
- PANIC button: silences every note, grain, the room and the texture at once, and your sound stays as it is. The DAW's own "all sound off" does the same
- Rain, sea, tape and the other textures now fade out a few seconds after you stop playing. Before, they never ended
- The presets have less ambience: shorter tails and less reverb on CLOUD, AURORA, MIDNIGHT RAIN, DREAMCORE, UNDERWATER and STARDUST
- LOW SPLIT on the new SPLIT page: below C2 (or any point you set) you play one bass note at a time, with all effects or as a DRY BASS that stays clear under the cloud

## 1.5
- 64 voices instead of 32: with the sustain pedal down notes no longer disappear. If all 64 are in use, the quietest note fades out first, and the lowest note always stays
- A new sound engine: every string is read with a 16-point sinc filter instead of straight lines, so the highs are clearer and free of mirror tones
- The grains are stereo now, up to 128 at once, and MEMORY keeps what you played in full quality
- A new room: first echoes off the walls, then a much denser and smoother tail
- Real dampers: bass strings take longer to stop, the highs go first, and the top strings ring free as on a real grand
- Half pedal, and a pedal pressed just after the key still catches the note
- No two strikes sound exactly the same, and a note struck again under the pedal rings into the new one
- Loud chords stay clean: a limiter that looks ahead replaces the saturation at the output

## 1.4
- New preset macros: grains that listen to what you play, beside the piano, always on the chord you hold. PRISM (a note opens into its overtones), LIQUID (the last chord slides into the new one, softly, under the piano), GHOSTS (your tune returns at half speed, as from the next room, retuned to the chord you hold now), MIRROR (every note answered by its reflection), AFTERGLOW (the chord rises out of the silence when you stop). They replace BLOOM, SHIMMER and the others

## 1.3
- The preset arrows show as arrows on every system (they were ? symbols)

## 1.2
- No more clicks when playing fast with both hands: 32 voices instead of 8, up to 64 grains, a note struck again fades out smoothly
- The presets are gentler: the piano leads, the grains and textures bloom around it
- The dampers' and pedal's sounds are quieter
- Without a SCALE the HALO takes its notes from the chord you hold (one note alone: its fifth and octave), never a wrong third
- The grains have a level rider: a long cloud no longer piles up (AURORA)
- DREAMCORE leans less, STARDUST is new: long glittering grains, the chord sparkling above it

## 1.1
- The full grand: all 30 notes of the Salamander Grand Piano in four velocity layers, stereo, 16 bits (the FM-1's nine notes in 4 bits before)
- New first page PERFORM: four macros (MELT, FLOW, INFINITE, GLOW) that change the whole sound on every preset, ready for MIDI Learn
- The HALO and the grains' octave jumps stay in the chosen SCALE (a third over a minor note is a minor third)
- New page INSTRUMENT: TUNING (fresh .. aged .. honky-tonk), BODY (upright .. concert grand), STRINGS (steel, bronze, glass), HAMMER (felt, wood, metal), RESONANCE (sympathetic strings in the SCALE, damper and pedal sounds), CHARACTER (every key a little different)
- Velocity layers blend smoothly, the sustain pedal lifts all dampers
- Long macro names and values are no longer cut off

## 1.0
- GRAIN PIANO as a plugin: the FM-1 mod's granular grand piano with the very same engine, its eight presets and their macros, TEXTURE, PULSE to the DAW's tempo, MEMORY, the LOOP, 15 scales, the SPLIT
- The cloud behind glass: every grain a mote of light, the sample's outline, the LOOP's notes
- No wall of knobs: light columns on eight pages, the preset's two macros always at hand
- Key pressure (aftertouch), sustain pedal, MIDI learn on every knob, section zoom, tooltips, your own presets in folders

