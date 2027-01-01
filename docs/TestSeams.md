# Test seams: what each suite can and cannot compile

Written for audit #275 (TD-30/B3, TD-36): two pieces of load-bearing
knowledge about the test projects lived only in project-file comments, and
one of them had already been violated once at the cost of the largest
untested UI model in the tree.

## EditorLogicTests compiles a widget-free subset, without moc

`Tests/EditorLogicTests` is the seam for Editor logic: document and selection
state live in widget-free models so this suite can verify them as a plain
console binary. Three constraints define which sources may join its list
(`EditorLogicTests.vcxproj`), and a fourth rule says how they are compiled:

1. **No Qt widget stack.** The binary links Qt6Core/Gui/Widgets import
   libraries but constructs no QApplication; sources must stand without the
   widget machinery.
2. **No moc.** The project has no moc step, so any source that needs
   generated meta-object code - `Q_OBJECT`, signals, slots - cannot be
   compiled here. `Q_DECLARE_TR_FUNCTIONS` is fine (it needs no moc), which
   is how `FilterCardModel` translates.
3. **No engine sources.** The suite links `Common.lib`, including the command
   table. Do not compile a second copy of an engine `.cpp` in the suite.
4. **No `EapoVariantArch`, by decision (audit #348).** The suite's own
   sources, the Editor analysis code included (`Editor/analysis/*.cpp`), are
   compiled for the baseline instruction set, while the shipped Editor is
   built with the variant's flags. That is accepted: there is no per-variant
   build of the EditorLogicTests sources. The per-variant DSP is covered by
   the engine suites (HybridConvTests, EngineOrchestrationTests,
   AudioRegressionTests), which opt into `EapoVariantArch` and run per
   variant. The suite itself still runs only on legs whose variant executes
   (`Build-Solution.ps1`), because the `Common.lib` it links carries the
   variant's instructions; that decides whether the binary can start, not
   which instruction set the analysis code is tested with.

The consequence of (2) is a design convention, not just a build detail:

> **A model that wants EditorLogicTests coverage keeps its behavior in a
> signal-free core.** A `Q_OBJECT` model silently falls outside the seam -
> the build does not fail, the tests just cannot reach it.

Precedents: `FilterListModel` (signal-free from the start) and
`SubwooferRoutingUiState` (the mutation/validation core extracted from the
`SubwooferRoutingUiModel` QObject shell, whose only remaining job is turning
"this mutated" into the two signals widgets connect to).

## The other suites

- **HybridConvTests / EngineOrchestrationTests / AudioRegressionTests** are
  Qt-free consoles linking `Common.lib`; shared scaffolding
  lives in `Tests/Tests.props`. The test projects that link no engine (the
  capture and APO-host probes, FakeAsioDriver, the two VST fixtures) import
  only `Tests/TestScaffold.props`, the compile, link and hardening half.
- **Widget-level behavior** (anything that genuinely needs moc or a live
  QApplication) is exercised by the Editor's own offscreen gates
  (`SkinGallery` and the `--*-test` flags), not by these suites.

## Shared fixtures

Each of these replaced private copies in the suites (audit #275 D5/TD-23
created them, audit #348 D4/TD-72 moved the copies onto them). A suite that
needs one of these jobs uses the header rather than writing its own.

| Header | Job | Used by |
|--------|-----|---------|
| `Tests/TestHarness.h` | Assertions. `expectNear` compares with an absolute tolerance; `test::nearlyEqual` is the same comparison as a bool, for a check that folds several values (`a && b`, a loop verdict) into one. | every suite |
| `Tests/TestDirectory.h` | One temporary directory per suite and process, deleting the files it tracked. | EngineOrchestrationTests (one directory for the whole executable), AsioTests, and in HybridConvTests: HybridConvTests, MultiConvolutionTests, ConfigPathPolicyTests, ChannelCommandTests |
| `Tests/WavFixtures.h` | Writes a double-precision WAV, mono, interleaved or per channel. Returns false when the file does not open or a frame is not written; the caller fails the test (`require`). | HybridConvTests, MultiConvolutionTests, EngineOrchestrationTests, AudioRegressionTests |
| `Tests/Vst3Bundle.h` | Wraps a staged VST3 module in a `.vst3` bundle (`Contents\<arch>-win\`). | Vst3HostTests, SubwooferRoutingVst3Tests |

SubwooferRoutingEngineTests keeps its own directory fixture: it creates a
fresh directory per fixture instance with a collision retry and checks both
steps, which `TestDirectory` does not do.

## EngineOrchestrationTests is one executable of topic files

`EngineOrchestrationTestSupport.h` declares the shared fixtures (the temporary
directory, `writeConfig`, `testEngineSetup`/`initializeEngine`, `processDcBlock`).
`EngineOrchestrationTests.cpp` defines them and calls `test::runAll` from `main()`.
Topic files register tests with `TEST_CASE(suite, name)` from `Tests/TestHarness.h`;
`runAll` supplies one `test::Harness` per registered suite, runs its cases and
cleanups, then reports the checks and aligned-memory balance. The tests live by topic:

| File | Topic |
|------|-------|
| `RuntimeUtilityTests.cpp` | COM boundary, log destinations, registry export header, SynchronizedState, ParallelExecutor, WeakValueCache |
| `JudgedPathTests.cpp` | judged paths on a real file system (pins, attributes-only ancestors, refusals) |
| `DeviceVocabularyTests.cpp` | install value names, device test pipe name, install-state comparison, Voicemeeter strips, process search |
| `EngineLifecycleTests.cpp` | process() without a configuration, first-load publication, swap channel, channel expansion, crossfade, failed reload, config watcher |
| `EngineRoutingTests.cpp` | Channel, Copy, MultiConvolution mapping, real BRIR crossfeed |
| `ConfigLoadTests.cpp` | load trace, parse and setup errors, Include, network paths, registry port, analysis mode. Tests needing extra commands pass their own table to `FilterEngine`; the table and its keyword arrays must outlive the engine. |

Add a new case with `TEST_CASE`, not a declaration in the support header or a
call in `main()`. Add a new topic `.cpp` to the suite's `.vcxproj` as a
`ClCompile Include` entry, and to its `.vcxproj.filters` if it has one; static
registration only happens when the file is compiled into the executable.

`.github/scripts/Test-SourceSync.ps1` rejects plain no-argument `void test...()`
definitions in the four self-registering suites. It also checks the shared
Common/Editor source lists, project entries and other source contracts; it does
not check a hand-written test call list. `.github/scripts/Test-VariantSync.ps1`
checks installer channels against the variant manifest and rejects per-project
instruction-set literals. Their fixture tests are in
`.github/scripts/Tests/Test-SourceSync.Tests.ps1` and
`.github/scripts/Tests/ReleaseScripts.Tests.ps1`, respectively.
