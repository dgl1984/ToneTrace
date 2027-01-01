# Tone Trace 2.1 source handoff

Start with `README.md`, `TESTING.md`, and `plugins/README.md`.

## Canonical architecture

- `plugins/juce` is the only plug-in implementation. VST3 and CLAP share one
  processor, editor, state model, accessibility layer, and correction controller.
- `include/` and `src/` contain the shared engine. The matching code retains
  its 1.0.5 checksum. In 2.1 the renderer staggers live FFT work across
  instances. Offline renders retain the original partition boundaries.
- `plugins/juce/tests/SourceContractTests.ps1` pins the engine and important
  behavior contracts. Do not change those hashes casually.
- The old independent CLAP/Win32 wrapper, its private CLAP SDK copy, and its
  wrapper-only tests have been removed so there is no alternate implementation
  for a porter to mistake as current code.

## Platform status

The Windows x64 and universal macOS plug-ins share the JUCE implementation. Build metadata takes the release number from `VERSION`. See `TESTING.md` for verification procedures. Linux coverage is limited to the engine.

## Windows package verification

When verifying a Windows package, check the following items on the packaged build.

1. all registered Windows CTest suites pass;
2. `plugins/juce/tests/SourceContractTests.ps1` passes;
3. `tools/verify_release_notes.ps1` passes;
4. staged-package verification passes;
5. pluginval and clap-validator pass on the exact packaged binaries;
6. the full Reference -> Target -> Correct -> Preview -> Freeze workflow passes
   in the normal host configuration;
7. project save/reload, duplicate/moved instances, stop/restart, bypass, offline
   render, and import/export are checked;
8. NVDA/OSARA and Narrator keyboard/accessibility acceptance is completed.

## Accessibility/platform rule

Spoken announcements must use the platform accessibility system, never a speech
synthesizer. Windows uses the NVDA controller when available and falls back to UI Automation notifications. Apple builds use JUCE's
native accessibility announcement path. Preserve keyboard operation, control names,
roles, focus order, spoken dB values, and exact-entry behavior while porting.

## Build hygiene

Generated builds, dependency checkouts, binaries, logs, screenshots, and distribution
ZIPs are not source. Keep them out of handoff archives. Do not add a second format- or
platform-specific processor/editor implementation; platform adaptations should stay
behind small adapters or build configuration wherever possible.
