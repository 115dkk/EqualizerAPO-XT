# Development and test environment variables

Audit #250 F063/F048: three of these gates existed only in source. This is
the one list; add new `EAPO_*` variables here in the same change that
introduces them.

These are development and CI switches, test fixtures and field troubleshooting
switches. None is required for normal use; unset, the released binaries use
their normal behavior.

`.github/scripts/Test-SourceSync.ps1` checks this list in both directions. It
recognises literal environment reads in C++ (including `%NAME%` config-path
fixtures), PowerShell environment-variable reads in root scripts and under
`.github/scripts`, shell and Python reads in `android/scripts` and
`android/runtime`, and the CodeQL workflow read listed below. It does not trace
variable names assembled at runtime. Compile-time defines are not environment
variables and do not belong in this list.

## Editor / skin gallery

- `EAPO_GALLERY_LEGACY` — renders the heritage (Legacy editor) gallery dumps
  instead of the per-skin card gallery.
- `EAPO_GATE_LOG` sends `Logging` output from a headless gate or gallery to
  the named UTF-8 file. When it is unset, empty, or cannot be opened, that
  output goes to `NUL`; Qt messages continue to use stderr.
- `EAPO_SWITCH_ROW_LIMIT_MS` / `EAPO_SWITCH_ROW_WARN_MS` - override the
  skin-switch stopwatch gate in `--skin-switch-test`, in milliseconds for each
  row of its document (defaults live in
  `Editor/gallery/GalleryGates.cpp`; `.github/scripts/Invoke-EditorOffscreenTest.ps1`
  passes CI's values). Raise them when judging on a loaded machine.
- `EAPO_MOVE_LIMIT_MS` / `EAPO_MOVE_WARN_MS` — the same budget for the
  `--card-move-test` gate (a card move must not rebuild the whole list);
  `Invoke-EditorOffscreenTest.ps1` passes CI's values.
- `EAPO_PLUGIN_LOAD_GAP_LIMIT_MS` — the longest pause of the UI thread's
  20 ms timer the `--plugin-load-test` gate accepts while a slow fixture
  plug-in loads (default 2000); `Invoke-EditorOffscreenTest.ps1` passes CI's
  value.
- `EAPO_STALL_SAMPLE_MS` — when a timed operation of the skin-switch or
  card-move gate runs longer than this many milliseconds, the gate samples
  the GUI thread's call stack until it ends and prints a `StallWatch:` report
  (process, system and memory counters, the commonest stacks, the other
  threads at the moment the threshold was crossed, and the CPU time other
  processes used from then on). Without it the gate starts sampling at
  its warning budget (`EAPO_SWITCH_ROW_WARN_MS` times the rows,
  `EAPO_MOVE_WARN_MS`) or at a multiple of the median of the operations it has timed so far (1.5 for
  skin switches, 2 for card moves), whichever is lower.
- `EAPO_STALL_SELFTEST` — `1` makes the first two watched operations stall on
  purpose (a 900 ms sleep, then a 600 ms busy loop), to check that the
  `StallWatch:` report names them. Never set in CI.
- `EAPO_ANALYSIS_LAYOUT_HOLD_MS` — keeps the Editor open that many
  milliseconds (0 to 30000) after the analysis-dock layout test, so the
  window can be captured.
- `EAPO_FRAME_PROBE_LINGER` — `1` leaves the window of the
  `--frame-hittest-test` probe open after its checks, with the native child
  cascade still in place, so the title bar and the edges can be dragged by
  hand. Never set in CI.
- `EAPO_FORCE_WINDOW_OUTLINE` — a review tool: set to anything, it makes the
  dialogs that draw their own caption (`Editor/widgets/DialogChrome.cpp`: the
  Editor's dialogs and file dialog, the Device Selector, the Benchmark
  window) paint the one-pixel window edge they paint before Windows 11, on
  any system and on the offscreen platform, so the edge can be looked at in
  rendered pictures.
- `EAPO_GALLERY_LANG` — renders the gallery with a shipped translation
  (for example `ko`) instead of the default untranslated English, to judge
  translated typography.
- `EAPO_GALLERY_PROBE` — a review tool: the named spec file lists whole
  documents, one per line
  (`name|channel count|channel mask (hex)|viewport width|line 1;;line 2;;...`),
  and each skin and mode renders only those, each as one table capture
  `<skin>_<mode>_probe_<name>.png`, logging every card's height on a `PROBE`
  line. The registered scenes are not rendered, so the run reports their
  output as missing and exits 1.
- `EAPO_GALLERY_OUTLINE_REPORT` — appends one TSV line per measured outline
  side to the named file while the gallery checks a skin's control contract
  (`Editor/gallery/GalleryOutlineCheck.cpp`): skin, mode, scene, state,
  class, name, properties, x, y, w, h, side, value, verdict, then the part's
  own state and the outline and outside colours. Exempt parts get one line
  with the exemption's reason; lit parts add a `colour` line with the
  largest delta-E between two of their sides. The file is appended to, not
  truncated.
- `EAPO_GALLERY_VST2_PLUGIN` / `EAPO_GALLERY_VST3_PLUGIN` /
  `EAPO_GALLERY_VST3_UPMIXER` — the test plug-ins the gallery's VST cards
  load (`TestVst2Plugin`, `TestVst3Plugin`, and a copy of the latter named
  `Upmixer.vst3`); `Invoke-EditorOffscreenTest.ps1` sets them. The
  `--vst-untouched-test` gate loads `EAPO_GALLERY_VST2_PLUGIN` as well, and
  `--selftest-vst` the two VST3 ones.
- `EAPO_GALLERY_VST3_SYMMETRIC_UPMIXER` — a third copy for `--selftest-vst`
  alone (`SymmetricUpmixer.vst3`), a plug-in that takes the upmixer's layouts
  but does not come up with them; set by the same script.

## Editor field switches

- `EAPO_DISABLE_PANEL_FEED` — turns the VST panel's live preview off
  entirely (no meters, no monitor), the Editor as it was before the feed.
- `EAPO_DISABLE_PANEL_MONITOR` — keeps the panel's meters but never plays
  the audio a plug-in generates on its own.

Both are kill switches for the field and the control arms of the
`vst3-preview-probe` A/B checks; unset, the Editor behaves as shipped.

## ASIO

- `EAPO_WASAPI_FORCE_BRIDGE` — an integer from 2 to 8: makes the WASAPI
  exclusive target serve that many ASIO periods per device event from the
  start, instead of deciding from the first events, to exercise that path
  on a driver that does not need it.

## Android engine

- `EAPO_XT_FFTW_WISDOM_DIR` is read by
  `dsp/FftwPlanningPolicyPosix.cpp` in the Android engine. It names the
  directory that holds `fftw_wisdom.dat`; the engine imports that file before
  planning and exports newly measured plans to it. When it is unset, the engine
  uses `LOCALAPPDATA/EqualizerAPO`. An empty value falls back to `LOCALAPPDATA`
  itself. If the selected directory is unavailable or empty, wisdom import and
  export are disabled.
- `EAPO_XT_LOG_DIR` is read by `services/logging/LoggingPosix.cpp` in the
  Android engine. It names the directory for user log files. When it is unset,
  the engine uses `TMPDIR`, then `/data/local/tmp` if `TMPDIR` is unset too.
- `EAPO_XT_VST_PLUGIN_DIR` is read by `vst/VSTPluginPath.h` on Linux and
  Android. It names the plug-ins folder, from which a relative `Library` of a
  `VSTPlugin` line is taken. The Android app sets it in its processing process
  only. Unset, a relative name is taken from the working directory.
- `EAPO_XT_VST_WORKER` is read by `vst/isolated/IsolatedVstRuntime.cpp` in the
  Android engine, unless the host was given its locations in code. It names
  the `vst-audio-worker` executable the isolated VST host starts for a
  plug-in. The app sets it at start-up to the worker in its native library
  directory (`ProcessingPaths.kt`). When it is unset or empty, a `VSTPlugin`
  line is not loaded and the log says that no VST worker is configured.
- `EAPO_XT_VST_GLIBC_LOADER` / `EAPO_XT_VST_GLIBC_LIBRARY_DIR` /
  `EAPO_XT_VST_GLIBC_WORKER` are read with it: the dynamic loader, the library
  directory and the worker for plug-ins built against glibc. Either all three
  are set or none is; when `EAPO_XT_VST_GLIBC_WORKER` does not name a regular
  file, all three are ignored and the host starts only the Android worker.
- `EAPO_XT_WINE_HOST_NATIVE` and `EAPO_XT_WINE_HOST_PAYLOAD` enable the POSIX
  Wine host for a `VSTPlugin` library whose file starts with `MZ`. The first
  names the directory containing `libvst_wineserver.so` and `libvst_wine.so`.
  The second names the data payload containing `wine-prefix`, `home` and `tmp`.
  Both must be set and nonempty; otherwise this host stays inactive.
- `EAPO_XT_WINE_HOST_WAIT_US` sets how long the audio thread may wait for a
  Wine relay reply after its pipeline period has elapsed. It accepts 0 through
  5000 microseconds and defaults to 1000.
- `EAPO_XT_WINE_HOST_STATUS` names an optional status file. While a Wine-hosted
  filter exists, the shared runtime replaces the file every two seconds with
  the instance, delivered, missed, dead-link and latency-change counters.

## Tests

- `EAPO_XT_BRIR_DIR` — points `EngineOrchestrationTests` at a directory
  holding real BRIR captures (`Thead400FL.wav`, ...) to run
  `testRealBrirCrossfeed`. No CI workflow sets it, so that test is a local,
  data-in-hand check; without the variable the test states that it was
  skipped and why.
- `EAPO_XT_VST_TEST_VST2` / `EAPO_XT_VST_TEST_VST3` — point
  `IsolatedVstTests` at the fixture plug-ins to load, for running the suite's
  binary away from the dependency prefix it was built against (on a device,
  for instance). `EAPO_XT_VST_WORKER` does the same for the worker. Unset,
  the suite uses the prefix's own files. `session_core_tests` sets
  `EAPO_XT_VST_WORKER` for its VST self-test and restores it afterwards.
- `EAPO_XT_TEST_IR_DIR` - set by `Tests/HybridConvTests/HybridConvTests.cpp`
  and `Tests/EditorLogicTests/ConfigImportTests.cpp` to check environment
  expansion in convolution paths. Not meant to be set by hand.
- `EAPO_XT_TEST_IMPORT_IR` - set by
  `Tests/EditorLogicTests/ConfigImportTests.cpp` to check that the import
  scanner collects an IR referenced through an environment variable.
  Not meant to be set by hand.
- `EAPO_XT_JUDGED_IR` - set and cleared by `assertJudgedIrCacheReuse` in
  `Tests/HybridConvTests/HybridConvTests.cpp`. It names the temporary IR that
  the test opens twice through a quoted environment-variable path to check
  decoded-cache reuse. Not meant to be set by hand.
- `EAPO_TEST_VST_METADATA` — makes `TestVst2Plugin` report the synthetic
  metadata variant named by the value, so `HybridConvTests` can exercise
  host-side metadata handling.
- `EAPO_TEST_VST_HOST_CALLBACKS` — set by `HybridConvTests`
  (`VstHostTests.cpp`) while it loads `TestVst2Plugin`: the fixture then
  calls the host's PRODUCT_NAME and SUPPORTS callbacks with null and valid
  pointers at load and refuses to load if any answer is wrong. Not meant to
  be set by hand.
- `EAPO_TEST_VST3_UI_THREAD_BOUND` — set to `1` while loading a fresh
  `TestVst3Plugin` bundle to bind its live components to the thread of the
  first initialization. Its panel refuses attachment on another thread and
  exported counters record lifecycle violations. Used only by host tests.
- `EAPO_TEST_VST3_PANEL` — set by `HybridConvTests` (`HostPanelTests.cpp`)
  while it loads a fresh `TestVst3Plugin` bundle: `1` gives the fixture's
  editor a solid red picture that a left click turns green, with a gain edit,
  and a popup window that a right click opens and closes. `alpha` makes the
  popup half transparent, and `fault` raises an access violation on the left
  click. Not meant to be set by hand.
- `EAPO_TEST_VST3_HOST_CONTEXT` — set to `notimpl` by `HybridConvTests`
  (`Vst3HostTests.cpp`) while it loads a fresh `TestVst3Plugin` bundle: the
  fixture's factory returns `kNotImplemented` from `setHostContext` without
  keeping the context, then still creates and initializes its component. Not
  meant to be set by hand.
- `EAPO_TEST_VST_EDITOR` — set by `HybridConvTests` (`VstHostTests.cpp`)
  while it loads `TestVst2Plugin`: `fixed` gives the fixture a 320x200
  editor that does not take the content scale request, `scaled` one that
  does, and `late` one that drops a scale request received before its editor
  opens, as JUCE 6.0.0 to 6.1.2 do. Unset, the fixture has no editor. The
  Editor's `--vst-untouched-test` gate sets `fixed` too, to embed the
  fixture's panel under the offscreen platform. Not meant to be set by hand.
- `EAPO_TEST_VST_STATE` — set by the Editor's `--vst-untouched-test` gate
  while it loads `TestVst2Plugin`: `zip-clock` makes the fixture hand out its
  state as a ZIP archive whose file times move on every read, as the
  Kilohearts plug-ins do (#459), and `zip-clock-automate` also makes it call
  the host's automate while its state is being written.
  `zip-clock-automate-on-read` makes it call automate while its state is
  being read instead, as zDolbi Surround Upmixer announces its parameters from
  inside the host's state read (#554). Unset, the state is the plain 16-byte
  blob. Not meant to be set by hand.
- `EAPO_XT_TEST_NO_CPU_OPTIONS` — set by the test executables that build
  engines (`EngineOrchestrationTests`, `HybridConvTests`, `AsioTests`,
  `AudioRegressionTests`) at the start of `main`, and inherited by the
  processes they start. With it set, an engine ignores the two CPU
  management options whatever the registry holds, so a test run never
  changes the machine's power plan or thread placement. Not meant to be set
  by hand.
- `EAPO_XT_TEST_IMPORT_DIR` / `EAPO_XT_TEST_INCLUDE_DIR` — set by
  `EditorLogicTests` (`ConfigImportTests.cpp`) and `EngineOrchestrationTests`
  (`ConfigLoadTests.cpp`) themselves, so a test config can write
  `Include: %VAR%\file.txt` and check that the Editor import and the
  engine expand variables in Include paths. Not meant to be set by hand.

## Build / release

- `EAPO_CODEQL_MODEL_PACK` — set by `codeql.yml` to the path of
  `.github/codeql/eapo-models`, so the analyze step can pass the project's
  CodeQL model pack. Used only inside that workflow.

## Android build scripts

Read by the scripts under `android/scripts` and by `android/runtime/build.py`.
`android.yml` sets the ones it needs; the rest are for building by hand.

- `EAPO_BUILD_JOBS` - parallel build jobs, 1 to 8, for
  `build-vst-audio.sh`, `build-host-deps.sh` and `build.py` (its `--jobs`
  default). Unset, the first and the last use 3 and `build-host-deps.sh` uses
  the processor count, at most 8. A value outside 1 to 8 stops each of them.
- `EAPO_DEPS_FORCE` - `1` rebuilds or reinstalls even when the stamp of the
  last build matches (`build-deps.sh`, `build-host-deps.sh`,
  `build-vst-audio.sh`, `install-qt.sh`, `build-qt-patched.sh`).
- `EAPO_QT_DOWNLOADS` - where `install-qt.sh` and `build-qt-patched.sh` keep
  the downloaded Qt archives; unset, `deps/downloads/qt`.
- `EAPO_QTGUI_WORK` - the work folder of `build-qt-patched.sh`; unset, a
  folder under `RUNNER_TEMP` or `/tmp`.
- `EAPO_VST_AUDIO_SOURCE` - a checkout of the vst-audio sources for
  `build-vst-audio.sh` to build instead of downloading the pinned archive.
- `EAPO_VST_AUDIO_OFFLINE` - `1` makes `build-vst-audio.sh` skip installing the
  Rust toolchain and fetching the crates, and build with what is already on
  the machine.
- `EAPO_ANDROID_VERSION_CODE` / `EAPO_ANDROID_VERSION_NAME` - printed by
  `release-version.sh` for a beta and read by `stage-beta.sh`, which writes
  them into `android-update.json`.
- `EAPO_EXPECT_VERSION_CODE` / `EAPO_EXPECT_VERSION_NAME` /
  `EAPO_EXPECT_SIGNER_SHA256` - what `check-apk.sh` requires of the APK it
  inspects: the version a beta must carry and the SHA-256 of the one
  certificate that must have signed it. Unset, those checks are skipped.
