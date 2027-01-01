# Notes for working on GRAIN PIANO (the plugin)

## Working rules (several chats work on these repos at the same time)

- Before you start: list the open PRs (`gh api repos/swtdr34mz-afk/GRAIN-PIANO-VST/pulls?state=open --jq '.[]|[.number,.title]'`).
  If one already covers the same topic, build on its branch instead of opening a second PR.
- Notes go only under `## Unreleased` in CHANGES.md, one point per line (`[minor]` / `[major]` for a bigger step,
  `<!-- no-announce -->` for no Discord post). Never touch VERSION: the release sets it after the merge.
- Shared code (`SwtdHelp.h` ...) lives in swtdr34mz-afk/swtd-common (the submodule `common/`); `src/Swtd*.h` forward there.
- Open the PR when the work is done and stop there: `automerge` merges it once the build is green, the release follows.
  The label `hold` keeps a PR from merging.
- Save tokens: short outputs (`--jq`, `tail`), no long logs, nothing checked twice.

## This repo
- Start with HANDOFF.md.
- `dsp/grain.c` / `grain.h` are the FM-1 mod's engine (swtdr34mz-afk/GRAIN_PIANO), copied with these changes: `g_render`
  writes floats, a forward declaration is gone, and (since 1.1) the sample reader plays 16-bit stereo PCM ("PNO2",
  the full Salamander grand) instead of the mod's 4-bit ADPCM. `dsp/GrainEngine.h` includes it inside a struct: one engine per
  plugin instance. Fix sound bugs in the firmware repo and copy them over.
- `dsp/LiveGrand.h` + `dsp/grand/`: the LIVE piano (param `grand`), FLUEGELSCHLAG's engine as voices at any pitch. `dsp/grand/Grand.h`,
  `Math.h`, `Simd.h`, `Scale.h`, `Tuner.h` are copies from swtdr34mz-afk/FLUEGELSCHLAG (`src/`, `core/`): change them there. After a new
  `Grand.h` make `Level.h` again (`tools/grand_level.cpp`); the stored levels hold the top keys (90 up) back by hand, up to 4.8 dB: keep that.
- `src/GpTables.inc`: the presets, macros and scales, cut from the mod's `app.c`; since 1.2 the presets are gentler
  (the piano leads). The engine has 64 voices / 128 grains here (the mod 8 / 24).
- Tests and the panel's picture: `cmake -B build-tools -DGP_TOOLS=ON` (`tools/gp_ui_test.cpp`, `tools/gp_render.cpp`;
  `GP_ZOOM=1` also writes every section zoomed). Without X11 dev headers locally: CXXFLAGS="-DJUCE_USE_XRANDR=0
  -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XCURSOR=0 -DJUCE_USE_XRENDER=0".
- The panel is rendered (`tools/design`, Blender as a Python package; `res/gui`): see HANDOFF.md, "The new face".
- Licence GPL-3.0 (the engine).
