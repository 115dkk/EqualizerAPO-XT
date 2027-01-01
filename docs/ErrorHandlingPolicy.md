# Error Handling Policy

EqualizerAPO-XT uses different error-reporting models in different layers.
The split is intentional: each layer picks the model that matches when it runs
and what the caller can do about a failure. This document records the per-layer
rule so callers know what to expect and reviewers do not "fix" one model into
another by accident.

## Per-layer models

| Layer | Model | Representative files |
| --- | --- | --- |
| System integration (registry, service control) | Throw an exception | `services/registry/WindowsRegistry.cpp`, `services/windows/WindowsService.cpp` |
| Install / uninstall orchestration | Return a `Result` enum | `services/install/ApoRegistration.h`, `services/install/ApoRegistration.cpp` |
| VST plugin loading | Return `bool` | `vst/VSTPluginInstance.cpp`, `vst/VST2Instance.cpp`, `vst/VST3Instance.cpp` |
| Aligned allocation (audio / real-time path) | Return `nullptr` and log | `runtime/memory/AlignedMemory.cpp` |
| Configuration parsing | Report the line and keep loading | `filters/*Factory.cpp`, `ConfigLoadTrace.h` |

## Why each layer differs

### System-integration / setup-time code throws

`WindowsRegistry` and `WindowsServiceControl` throw on failure. `WindowsRegistry::readValue`
and the other registry accessors throw `RegistryError` (declared in
`RegistryError.h`) with a descriptive message; `WindowsServiceControl::restart`
and `WindowsService::fail` throw `WindowsServiceError` (declared in `WindowsService.h`).

These routines run once, off the audio path, during install, uninstall, or a
service restart. A registry value that is missing or has the wrong type, or a
service that will not stop, has to abort the whole operation. An exception
carries a human-readable message straight to the setup or Editor UI and unwinds
the multi-step sequence without every caller threading a status code back up by
hand. The cost of throwing does not matter here because nothing real-time is
running.

The thrown types share one base, `WideError` (`runtime/errors/WideError.h`):
`RegistryError`, `DeviceException`, `WindowsServiceError`,
`AccessQueryException`, `ComError`, `DeviceTestReceiver`'s `ReceiveException` and
VoicemeeterClient's `InitError`. It derives from `std::exception`, keeps the
wide message for `getMessage()` and gives `what()` the same text in UTF-8. The
device adapters' `install`, `uninstall` and `reinstall` (`AbstractAPOInfo`)
throw only `RegistryError` or `DeviceException`, so a caller that does not care
which catches `const WideError&`. Before audit #348 (C1/TD-32) the types had no
common base, and four call sites of the same three operations caught three
different combinations. The endpoint and ASIO adapters run each operation in a
`RegistryTransaction` through `ReportedOperation::run`, which rolls back and
fills the `DeviceInstallReport` before the exception reaches the caller.

### Install/uninstall orchestration returns a `Result` enum

`ApoRegistration::install` and `ApoRegistration::uninstall` return
`ApoRegistration::Result` (`Success`, `RegistrationFailed`, `RegistryFailed`,
`AclFailed`, `ServiceFailed`, `DeviceUninstallFailed`, `DllNotFound`). The
orchestration runs a fixed sequence of steps and the caller needs to know which
step failed so it can report the right message and decide whether to continue,
roll back, or stop. A named enum makes that branch explicit at the call site
instead of wrapping the whole sequence in a `catch` that has lost track of which
step threw.

Auxiliary entry points use other results: `ApoRegistration::stopAudioService`
returns `bool`, and `ApoRegistration::registerComServer` returns an `int`
(zero on success, the COM `HRESULT` on failure). Shortcut creation is separate:
`StartMenuShortcuts::create` in `services/shell/StartMenuShortcuts.cpp` returns
`bool`. The `Result` enum is the model for the staged install/uninstall flow
specifically.

### VST plugin loading returns `bool`

`VSTPluginInstance::initialize` (and the format implementations behind it,
`VST2Instance::initializeImpl` / `VST3Instance::initializeImpl`) return `bool`. Loading a third-party plugin is runtime work
that can fail in ordinary ways (wrong magic number, a VST3 interface that will
not instantiate) or crash outright; the VST2 loader even wraps the plugin entry
point in a structured-exception guard and reports the crash as `false`. A plain
`bool` keeps that failure local: the filter passes audio through and the engine
keeps building the rest of the filter graph, with no exception crossing the
graph-construction path. The caller branches on "did it load". After a `false`
it can ask `VSTPluginInstance::initializationFailure()` which of two kinds it
was, `InitializationFailure::Refused` or `StructuredException` (only the VST2
implementation reports the second); `VSTPluginFilter::initializeInstance` uses
that to choose the log line, and both kinds end in the same pass-through.

### Configuration parsing reports malformed lines and continues

Configuration files can be edited by hand. A malformed filter line is reported
without discarding the valid lines that follow it.

A factory that recognises its command but cannot use the parameters returns
`LineOutcome::malformed(reason)` (`engine/IFilterFactory.h`). The dispatch loop in
`engine/FilterEngine.Configuration.cpp` calls `FilterEngine::reportParseError`,
which logs the file and line and sends the reason to `ConfigLoadTrace` so the
Editor can mark the row. The load continues with the next line. The loop also
catches and logs `std::exception` from `createFilter`; this is separate from the
malformed-line result.

Two rules make this honest. **The factory classifies the line.** `Consumed`
means the command needs no filter, `Produced` carries filters, `Malformed`
carries a reason, and `NotMine` offers the line to the next factory. The engine
does not infer a parse error from an empty filter list. **A line no factory
claimed is not an error.** Prose, comments and unknown keys are how 1.4.2
configurations carry notes, and reporting them would bury the real diagnostics.

### Allocation helpers return `nullptr` by contract

`AlignedMemory::alloc` returns `nullptr` on failure and logs the requested size
with `LogFStatic`. It does not throw and it does not abort. This is the contract
on the audio / real-time path: that code must not throw, so a null pointer is the
lightweight no-throw failure signal. Callers are responsible for checking the
return value before using the buffer. The general rule for the real-time and
audio-processing path is status returns and no-throw behavior; `AlignedMemory` is
the representative allocation case.

## Note on convergence

Converging these five models into one is out of scope for this change and is
intentionally deferred. The models are kept distinct on purpose: the boundary
runs along "setup-time, failure aborts the operation" (exceptions or a staged
`Result`) versus "real-time / audio path, failure must stay local and
non-throwing" (`bool` or `nullptr`). Any future unification should preserve that
boundary rather than force the real-time path to adopt setup-time error handling.
