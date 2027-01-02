# Code rules

[한국어](CodeRules.ko.md)

These are the rules code in this repository follows. They apply to the
maintainer, to outside contributors and to AI agents alike. A pull request
that misses one is not rejected: the maintainer either requests changes or
fixes it with commits stacked on the pull request, as
[CONTRIBUTING.md](../CONTRIBUTING.md) describes.

Where existing code still breaks a rule, that code is a debt, not a
precedent.

## 1. Pass the compiler and cppcheck

- **Warnings are errors.** The MSBuild products and suites compile with `/WX`
  (`Directory.Build.props`). Dependency headers are compiled as external, so
  a new warning comes from this repository's code.
- **cppcheck has a baseline of zero.** CI runs cppcheck 2.22.0 with the flags
  in `.github/workflows/build.yml`. Fix a finding in the code. Suppress one
  only when it is a false positive, inline, with a comment that says why.
- **Do not silence a check to get green.** No `#pragma warning(disable)`
  around new code, no blanket suppression, no skipped or deleted test.
- **Engine sources are compiled more than once.** `filters/` and the other
  engine folders listed in `Editor/Editor.pro` are built without Qt by
  `Common.vcxproj`, again behind Qt's headers by the Editor, and a third time
  by `android/engine/CMakeLists.txt` with Clang. Code that compiles in one of
  them can fail in another. See section 7.
- **The memory check runs your tests.** The memcheck job rebuilds the suites
  with AddressSanitizer. A use-after-free or an overflow in a test you added
  fails CI even when the assertions pass.

You may open a pull request without building locally; CI builds it. If you did
not build or run something, say so in the pull request.

## 2. Ownership and object lifetime (RAII)

Every resource has one owner, the owner is visible in the type, and the
resource is released by a destructor. Nobody has to remember to release
anything.

- **No manual release at the end of a function.** A `CloseHandle`, `Release`,
  `sf_close`, `free` or `delete` written before a `return` is skipped by the
  next early return someone adds, and by every exception. The one exception is
  a close whose failure has to be reported, because a destructor cannot report
  it. `diagnostics/benchmark/ImpulseResponse.cpp` ends a finished file with
  `sf_close(wav.release())` and checks the result. Until that line the handle
  owns the file, so every earlier way out still closes it.
- **No naked `new` and `delete`.** Use `std::make_unique`, a container, or a
  value member. There are three exceptions, and all three are still ownership
  by type:
  - a filter is created with `makeFilter<T>(...)` (`engine/IFilter.h`), which
    allocates aligned memory and returns a `FilterPtr` whose deleter frees it;
  - a Qt widget is created with `new` and a parent, and the parent deletes it
    (section 7);
  - an object `std::make_unique` cannot build goes from `new` into its owner in
    the same expression: a `std::unique_ptr` with its own deleter
    (`VSTPluginInstancePtr(new VST2Instance(...))`) or a counted pointer
    (`IPtr<T>::adopt(new T(...))`).

  `delete this` is not one of them. See below.
- **A raw pointer, a reference or a `std::span` never owns.** It borrows
  something whose owner outlives the borrower. If a function takes ownership,
  it takes a `std::unique_ptr` (or the project's handle type) by value.
- **`std::shared_ptr` is for something that really has several owners**, such
  as a device entry held by both the device list and a running device test.
  It is not a way to avoid deciding who owns an object.
- **An owning type is move-only** unless copying has a meaning (as it does for
  a COM pointer, where a copy is `AddRef`).

### Objects that come from outside can be owned the same way

A handle from Windows, a pointer from a C library and an object from a plug-in
SDK do not know about C++ destructors. That is not a reason to manage them by
hand. Wrap them at the point where they enter the program, and from there on
they are ordinary owned objects. The repository already has a wrapper for
each kind:

| What comes in | Owner type | Where |
|---|---|---|
| A C library pointer with a close function (`SNDFILE*`) | `sndfile::Handle`, a `std::unique_ptr` with a deleter | `audio/io/SndfileRAII.h` |
| FFTW plans and buffers | `fftw::Plan`, `fftw::RealBuffer`, `fftw::ComplexBuffer` | `dsp/FftwRAII.h` |
| Win32 handles, registry keys, service handles, modules, mapped views, SIDs | `winutil::UniqueHandle`, `UniqueRegistryKey` and the other `UniqueResource` aliases | `platform/windows/Win32Resource.h` |
| COM interfaces | `winutil::ComPtr<T>` | `platform/windows/ComPtr.h` |
| POSIX file descriptors | `platform::UniqueFileHandle` | `platform/FileHandle.h` |
| VST2 effects, VST3 factories and plug-in instances | `VST2EffectDeleter`, `FactoryDeleter`, `VSTPluginInstanceDeleter` | `vst/` |
| A paired call with no object (lock and unlock, begin and end) | `SCOPE_EXIT { ... };` | `runtime/lifetime/ScopeExit.h` |

A new kind of outside object takes a few lines. A pointer with a release
function becomes a `std::unique_ptr` with a deleter. This is the whole of the
FFTW plan's owner in `dsp/FftwRAII.h`:

```cpp
struct PlanDeleter
{
    void operator()(fftw_plan_s* plan) const noexcept
    {
        if (plan != nullptr)
            fftw_destroy_plan(plan);
    }
};

using Plan = std::unique_ptr<fftw_plan_s, PlanDeleter>;
```

A function that holds a `fftw::Plan` has no `fftw_destroy_plan` call in it.
The plan is destroyed at the end of the scope, on an early return and when an
exception passes through.

A Win32 resource whose invalid value is not a null pointer gets a traits
struct for `winutil::UniqueResource`; the existing traits in
`Win32Resource.h` are the model. Before you write a wrapper, look for one:
the kind you need is probably there.

When an outside API fills an out-parameter, receive it straight into the
owner (`ComPtr::put()`, `UniqueResource::put()` or the type's equivalent) so
that no line exists where the resource is held by a bare variable.

### `delete this` is tolerated, not recommended

The COM objects written by hand here run `delete this` in `Release()` when
their count reaches zero. This project does not recommend that. It is still
there for one reason: to remove it, the reference counting, and in the APO the
COM aggregation as well, would have to be rewritten on ATL. Most of these
objects live in processes this project does not control, such as `audiodg.exe`
or a DAW. Nobody can say beforehand where such a rewrite breaks, a mistake in
the APO stops it from loading for every user, and automated tests cannot show
that it is safe (see the comment on `INonDelegatingUnknown` in
`EqualizerAPO/EqualizerAPO.h`). The risk is larger than the gain, so the code
stays.

- `delete this` belongs only in the `Release()` of a reference-counted COM or
  VST3 object. It is not accepted anywhere else. VST3 objects have the same
  shape because the SDK's `FUnknown` prescribes it.
- The existing ones are not a precedent. Do not write another reference count
  by hand: derive a new COM object from `eapo::asio::ComObject`
  (`asio/ComObject.h`) and a new VST3 object from `VST3RefCounted`
  (`vst/VST3RefCounted.h`). If neither fits, extend the base.
- Do not move the existing ones to ATL as a cleanup. That is a piece of work of
  its own, and it needs a plan for checking the result inside the real hosts.
- Whoever uses such an object still owns it by type, with `winutil::ComPtr` or
  the SDK's `IPtr`.

### Lifetime across threads

The audio thread does not allocate, free, lock a mutex or do file I/O. An
object the audio thread uses is built before it is handed over and destroyed
after the audio thread has let go of it. A configuration reload builds new
filter objects and never re-initializes the old ones (`engine/IFilter.h`).

## 3. Headers declare, sources implement

A `.h` file says what exists. A `.cpp` file says how it works. A header is
not an implementation.

- **Parsing, formatting, processing loops and anything with a branch worth
  testing go in a `.cpp`.** If a header includes `<sstream>`, `<iostream>`,
  `<locale>`, `<regex>` or `<windows.h>` only for the bodies it contains,
  those bodies belong in a source file.
- **Every header is compiled by every file that includes it**, in up to three
  build environments. A body in a header is rebuilt in each, and a change to
  it rebuilds them all.
- **What may stay in a header:** templates, `constexpr` values and functions,
  and accessors of a line or two. The small RAII wrappers of section 2 are
  templates or a handful of one-line members, which is why they are headers.
- **A new `.cpp` goes into the source lists.** For an engine source that is
  `Common.vcxproj` (and its `.filters`), `Editor/Editor.pro` and
  `android/engine/CMakeLists.txt`; a Windows-only source stays out of the
  last. `Test-SourceSync.ps1` fails CI when the lists disagree.
- **Include what you use.** Do not rely on another header to bring in
  `<cmath>` or `<algorithm>` for you.
- **A header must stand alone.** It compiles when it is the first include of
  a source file.

Having to add a file to three lists is not a reason to put the code in a
header.

## 4. Classes are a tool, not a doctrine

This project has no duty to object-oriented design. A class is one of the
tools C++ offers. Use one when there is state with an invariant to protect or
a resource to own. A function that needs no state is a free function in a
namespace, and plain data is a `struct`.

### Java-style helpers are not accepted

- Use a namespace for stateless functions, not a class of `static` methods.
- No `XxxHelper`, `XxxUtil`, `XxxUtils` or `XxxManager` that collects
  unrelated functions, and no catch-all folder named `helpers` or `utils`. Put a
  function where its subject lives; if no such module exists, that is the
  design question to answer.
- No getter and setter pair for every field of what is really a `struct`.
- No interface with a single implementation and no test double. An interface
  is for a boundary that is actually crossed: a platform, a plug-in format,
  or a seam a test replaces ([TestSeams.md](TestSeams.md)).
- Do not introduce factory classes unless COM or VST3 requires them. A
  configuration command is a function in the table in `filters/ConfigCommands.cpp`,
  not a class with a single method.

The same rules apply in the Editor. Put a widget in `Editor/widgets/`, a
file dialog in `Editor/dialogs/` and plug-in panel code in `Editor/vst/`.
The legacy row readers live in `Editor/guis/LegacyRows.cpp` and the card
table in `Editor/widgets/cards/CardEditors.cpp`.

### Inheritance

Inheritance is used throughout this repository (filters, editor
rows, skins, COM objects, Qt widgets), so it is not banned outright. The
forms that cause trouble are banned.

Banned:

- **Virtual inheritance.** There is none in this repository, and none will
  be added.
- **The diamond: one base class with data or implemented behaviour reached
  along two paths.** Implementing two COM or VST3 interfaces that both derive
  from `IUnknown` or `FUnknown` is not this case. Those bases are pure
  interfaces, and it is how such objects are written.
- **Double inheritance: a second base class that carries data or implemented
  behaviour.** A class has at most one implementation base. Any number of
  pure interfaces may be added to it, which is what the COM objects, the
  ASIO wrapper and `DeviceTestThread` do.

What is in use and stays allowed:

- implementing an interface (`IFilter`, `IFilterGUI`, a
  skin interface, a COM or SDK interface);
- deriving from the Qt class a widget or object has to be;
- one implementation base that several classes share, such as
  `ScalarKnobCardEditor` for the single-knob cards or the reference-counting
  bases of the COM and VST3 objects.

When two classes only need the same few lines, a function or a member object
is simpler than a new base class.

`CopyFilterGUIConnectionItem` (`QObject` together with `QGraphicsLineItem`) is
the one class found with two implementation bases. It is older code and not
a precedent.

## 5. Architecture, and deep modules

### The layout

| Part | Folders | What holds for it |
|---|---|---|
| Engine | `engine/`, `filters/`, `parser/`, `dsp/`, `audio/`, `spatial/`, `libHybridConv-0.1.1/` | Compiled into `Common.lib`, into the Editor and for Android. Includes no Qt header and nothing from `Editor/`. |
| Shared modules | `runtime/`, `platform/`, `text/`, `services/`, `devices/`, `vst/` | Each folder has one subject. Qt appears only in `platform/qt/` and in the Qt app files under `services/` (`services/app/`, `services/settings/EditorSettings.h`). |
| Hosts of the engine | `EqualizerAPO/` (the APO DLL), `asio/` with `EqualizerAPOAsio/` and `EqualizerAPOHost/`, `Benchmark/`, `android/` | Each connects a host's audio callback to the engine. Filters live in the engine, not here. What a host adds is what its transport needs, such as the ASIO wrapper's clock following and rate conversion. |
| Editor and tools | `Editor/`, `DeviceSelector/`, `BenchmarkApp/` | Qt apps built from `.pro` files. They use the engine; the engine does not use them. |
| Skins | `Editor/skins/<id>/`, with `Editor/skins/shared/` | `shared` and `Editor/widgets` never name a skin id. A skin's code stays in its folder (`Test-SkinModules.ps1`). |
| Tests | `Tests/` | Suites, fixtures and probes. They reach the code through the seams in [TestSeams.md](TestSeams.md). |

A source that only builds on Windows stays out of
`android/engine/CMakeLists.txt`. The wrappers for Windows resources are in
`platform/windows/`.

The folder list with one line per folder is in [CLAUDE.md](../CLAUDE.md)
under '저장소 구조'.

### Rules that follow from it

- **One place answers each question.** Each row in `filters/ConfigCommands.cpp`
  lists the keywords, the gate and the function that reads a line. The engine
  calls these functions in table order. Declare a new reader in
  `filters/ConfigReaders.h` and implement it in its own source file.
  `FilterCommandCatalog` supplies the Editor's names, colours and descriptions.
  The reader and the Editor share the command's codec (`filters/*Command.h`).
  Do not write a second parser or a second list.
- **The audio thread stays real-time.** No allocation, lock, file I/O or
  logging inside `process()`. Count the event and report it elsewhere.
- **No added delay.** [LatencyPolicy.md](LatencyPolicy.md) is part of the
  architecture, not an option.
- **Each layer reports errors its own way**, as
  [ErrorHandlingPolicy.md](ErrorHandlingPolicy.md) records. Do not convert
  one model into another on the way past.
- **A config line that worked keeps working.** A command's syntax cannot
  change once it is released. Refuse a value only when it cannot be read or
  would break the sound; a value that is merely unusual is accepted.
- **Decisions already made are written down.**
  [ArchitectureRoadmap.md](ArchitectureRoadmap.md) lists what was reviewed
  and deliberately left alone, and `docs/adr/` holds the decision records.
  Read them before proposing a restructuring.

### Deep modules

The project designs by the deep-module method (John Ousterhout, *A Philosophy
of Software Design*). A module is deep when a small interface hides a large
amount of work. A caller learns little and gets much, and a change inside
does not reach the callers. A module is shallow when its interface is nearly
as large as what it does: it adds something to learn and hides nothing.

Deep modules already here:

- `config::canonicalCommand(key)` is one function. Behind it
  are the prefix rule for `Filter`, the exact-match rule for every other
  command and case sensitivity that old configurations depend on. The engine,
  the card model and the card registry all get the same answer.
- `makeFilter<T>` hides aligned allocation, construction and the matching
  deleter behind one call.
- `RegistryTransaction` (`services/registry/`) hides rollback of a
  half-finished install behind a scope.
- The two-stage convolver takes a block and returns a block. Partitioning,
  the head and tail split and the worker threads are not visible to a filter
  that uses it.

What this asks of a change:

- **Hide a decision in one module.** If a rule (a file format, a unit, a
  range, an ordering) has to be known in two places, the second place calls
  the first.
- **Make the common call simple.** Defaults belong inside the module. A
  caller should not have to pass six arguments to get the ordinary behaviour.
- **Do not add pass-through layers.** A function that only forwards its
  arguments, a wrapper class that renames another class and a
  one-method-per-file split make the code longer to read and hide nothing.
- **Do not leak the inside.** Returning a reference to an internal container,
  or exposing a member so that a caller can finish the module's job, makes
  every caller part of the implementation.
- **Prefer one module that does the whole job to three that each do a third**
  and have to be called in the right order.

A change that adds a module should be able to say what the module hides.

## 6. Line endings

This repository has been bitten by line endings repeatedly, in its own work
as well as in contributions (audits #467 TD-23 and #566 TD-113 are two of the
times). The rules are short.

- **A pull request changes the lines it means to change.** A diff that shows
  a whole file as rewritten because its line endings flipped cannot be
  reviewed and conflicts with every other open branch. It gets a change
  request, or the maintainer rewrites it.
- **Text is stored with LF, and git sees to it.** `.gitattributes` says
  `* text=auto`, so git turns every text file into LF when it is added,
  whatever your `core.autocrlf` is and whatever a tool saved. Your checkout
  gets what your own settings ask for. You do not convert anything by hand.
- **Shell scripts, patches and lock files are LF in the checkout too**
  (`*.sh`, `*.patch`, `*.lock`): a shell reads them from a Windows checkout as
  well. A new kind of file with the same need gets its own line in
  `.gitattributes`.
- **Two files stay out of the conversion.** `EqualizerAPO/resource.h` is
  UTF-16, so leave its encoding alone. `android/capture-spike/gradlew.bat`
  keeps the CRLF that Gradle generated.
- **Do not add or remove a byte order mark** in a file you edit. New C++
  sources are ASCII where possible; a source without a BOM that holds other
  characters is read in the system code page by some tools.

git repairs line endings and nothing else. These can still change the encoding,
the byte order mark or the indentation of a whole file without telling you:

- an editor set to normalize on save, or an `.editorconfig` from elsewhere;
- a script that reads a file as text and writes it back (Windows PowerShell's
  `Set-Content` saves in the system code page);
- an AI agent that rewrites a whole file to change three lines.

The last one happened here often enough that the maintainer's own agent
setup now runs a hook for it (the `whitespace-guard` Claude Code plug-in).
Before a file is written, the hook sets the content's line endings to what
git would check out, or to the existing file's endings when git has no rule.
After a write or an edit, it reports lines whose indentation does not match
the file's tabs or spaces. If you work with an agent, give it the same kind
of check.

**Indentation follows the file.** Most C++ sources here indent with tabs,
some older ones with spaces, and the documents with spaces. Use what the file
you are editing uses, and what its neighbours use for a new file. Do not
re-indent lines you are not changing.

Before you push, run `git diff --stat origin/main` and `git diff --check`. If
a file you touched in one place shows hundreds of changed lines, a tool
rewrote it. Restore the file and make the edit again with a tool that changes
only what you meant to change.

## 7. Qt: common mistakes and how not to make them

### Qt keywords in engine code

`signals`, `slots`, `emit`, `foreach` and `forever` are macros in a Qt build.
Engine sources are also compiled inside the Editor, so a variable or a member
with one of these names compiles in `Common.vcxproj` and fails in the Editor.

How not to: do not use those words as identifiers anywhere under the engine
folders. If you changed an engine source, build both
`Build-Solution.ps1` and `Build-QtApps.ps1`, or let CI do it and read the
result.

### Three source lists

The Qt apps are built from `.pro` files and are not in the solution. An
engine source added to `Common.vcxproj` alone links in the DLL and is missing
from the Editor.

How not to: add the file to `Common.vcxproj`, `Editor/Editor.pro` and
`android/engine/CMakeLists.txt` in the same commit (section 3).

### Ownership of widgets

A `QObject` with a parent is deleted by its parent.

- Create child widgets and layouts with a parent, or add them to a layout
  that has one. Do not `delete` them yourself and do not hold them in a
  `std::unique_ptr`: that is two owners.
- A `QObject` without a parent is yours. Hold it in a `std::unique_ptr` or
  give it a parent.
- To destroy an object from inside one of its own signal handlers, use
  `deleteLater()`.
- A lambda connected to a signal names a context object as the third
  argument: `connect(sender, &Sender::changed, this, [this] { ... });`.
  Without it the connection lasts as long as the sender, and the lambda runs
  after `this` is gone. The builds define `QT_NO_CONTEXTLESS_CONNECT`
  (`common.pri`), so the form without a context does not compile.
- The context also decides the thread: the lambda runs in the thread the
  context object lives in. If it has to run on the thread that emits the
  signal, say so with `Qt::DirectConnection`, as the device test's console
  output in `DeviceSelector/main.cpp` does.

### Signal connections

A connection written with `SIGNAL()` and `SLOT()` strings is checked only at
run time. A misspelled name compiles, prints a warning nobody reads and does
nothing.

How not to: use the pointer-to-member form in new code. Do not block the UI
thread in a slot; long work goes to a worker, as the plug-in loader and the
analysis panel do.

### Styling and skins

The Editor has five skins, each with a light and a dark sheet, and each
governed by its document under [docs/skins/](skins/README.md).

- **Give a widget an object name.** A sheet selects by `objectName` and by
  class. A widget with neither gets the default look in all five skins.
- **A custom widget class needs `Q_OBJECT`** for a class selector to match
  it. Without the macro its class name is `QWidget`.
- **No colours, fonts or pixel sizes in widget code.** They belong to the
  skin's sheet and tokens, and a widget asks for a token. The token values are
  C++ themselves (`Editor/skins/SkinThemeData.cpp` and the skin's own folder),
  and a command's colour comes from `FilterCommandCatalog`. A colour written
  into a widget is wrong in nine of the ten sheets.
- **Build a card from the parts the other cards use** (`EditableValue`,
  `AudioKnob`, `ChipRow`, `ScalarKnobCardEditor`,
  `ISkin::fieldCaption`). A bare `QSpinBox` gets only the sheet's general
  input-field rule, not the look the skin gives a card's values.
- **Give a card's own parts their role.** The card's root, the containers in
  it and its captions carry the dynamic property `cardRole` (`root`, `block`,
  `valueCaption` over a knob's value, `fieldCaption` in front of a row), and
  every sheet dresses them by it. Set it where you set the object name, before
  Qt polishes the widget. A card that does so needs no sheet change for them;
  a container without a role comes out as an opaque rectangle.
- **A sheet picture goes into both `Editor.qrc` and
  `DeviceSelectorSkins.qrc`.** `Test-SkinModules.ps1` compares them.
- **A new card kind has to be placed in every skin.** Minimal and Matrix
  `switch` over `FilterCardKind` with no `default`, so the build fails until
  the new kind has a case. Do not add a `default` to make the error go away.
  Rack looks a kind up by its type string and falls back silently, and the
  remaining skins have no table of kinds, so nothing tells you there: look at
  the row in each skin.
- **Do not turn off Qt's HiDPI scaling**, and measure a font after
  `ensurePolished()`: the sheet overrides `setFont`.
- **Read [FilterListUiPolicy.md](FilterListUiPolicy.md)** before adding an
  editor row. The legacy editor is kept so that existing usage keeps working;
  new editing goes into cards.

A pull request that changes the UI is merged only after the maintainer has
looked at rendered pictures of it. This takes longer than CI. You are not
asked to produce the pictures.

### Strings and translation

- Every string a user sees goes through `tr()` or
  `QCoreApplication::translate()`. A table of strings uses
  `QT_TRANSLATE_NOOP` with the same context it is later translated in; a
  mismatched context compiles and shows English.
- A class that calls `tr()` needs `Q_OBJECT`, or its strings land in the
  base class's context.
- Do not build a sentence by concatenating translated pieces. Use one string
  with `%1` placeholders: word order differs between languages.
- The catalogues are `Editor/translations/*.ts` with the compiled `.qm`
  beside them. You do not have to update them; the maintainer runs `lupdate`
  and has the new strings translated.
- `EditorLogicTests` asserts the size of the command and template rosters. A
  new command changes those numbers; update the test with it.

### Numbers and text in a config line

A config file uses a period as the decimal mark and accepts a comma, in every
locale.

- Do not write a number into a line with `QString::number` plus your own
  formatting, or with `QLocale::system()`. Call the command's codec
  (`XxxCommand::serialize()`), so the card, the legacy editor and the engine
  agree on one spelling.
- Do not parse a line in the Editor. Call the same codec's `parse()`. Decimal
  commas go through `numeric_text::normalizeDecimalComma`
  (`parser/NumericText.h`).
- A card that cannot represent a line (an expression, an unknown word)
  returns `nullptr` from its creator, and the row falls back to the text
  editor. It never rewrites what it could not read.
- Convert between `QString` and `std::wstring` with `toStdWString()` and
  `fromStdWString()`. Do not go through a narrow string: file paths and
  device names are not ASCII.

### Qt in the wrong place

Qt belongs to the Editor, Device Selector and Benchmark window. Do not
include a Qt header from the engine, and do not call a Qt API from the audio
thread.

## 8. Addresses, positions and ranges

C++ lets an address be calculated like any other number and says nothing when
the result is wrong. Most of these calculations can be written without an
address.

- **Count a position; do not subtract addresses.** `&line - lines` is defined
  only while `line` is a reference to an element of `lines`. Leave one `&` out
  of the loop and `line` is a copy somewhere else. It still compiles, the
  subtraction is undefined behaviour, and the number means nothing. Use an
  index or a counter:

  ```cpp
  for (size_t number = 0; const wchar_t* line : lines)
  {
      ++number;
      // ...
  }
  ```

- **Pass a range as a `std::span`, not as a pointer and a separate length**, so
  that the two stay together on the way. That is all a span does for you. Read
  the next part before you use one.
- **Calculate with a pointer only where a pointer is demanded**: a SIMD load or
  store, a C library, a call into Windows or a plug-in SDK. Write the
  calculation in that call (`hn::LoadU(d, &a0[i])`) and do not carry the
  result further.
- **Check a number that comes from outside before it becomes an index, an
  offset or a length.** Outside means a configuration line, a file, another
  process, a plug-in or a script. Write the check so that it cannot wrap
  around: `offset <= size && count <= size - offset`. The shorter
  `offset + count <= size` also passes when the sum overflows.

`IFilter::process(double** output, double** input, unsigned frameCount)` is the
engine's interface and stays as it is.

### `std::span` is not a safety feature

A span is a pointer and a length that somebody wrote down. It does not own the
memory, it does not know whether the length is true, and it does not check an
index. Replacing a pointer with a span removes no undefined behaviour. Used
without thought it is one more way to write it, and a harder one to spot in a
review, because the code looks as if somebody had checked.

All of these compile:

| Code | What goes wrong |
|---|---|
| `s[i]` with `i >= s.size()` | Undefined behaviour. The release builds do not check it, and in C++20 `std::span` has no `at()`. |
| `s.subspan(offset)`, `s.first(n)` or `s.last(n)` past the end | Undefined behaviour. With `offset` past the end the new length, `size() - offset`, wraps around to a huge number, and every later check against `size()` passes. |
| `std::span(p, n)` with a wrong `n` | The span believes it. |
| A span of a vector that grows or is destroyed afterwards | Once the vector has reallocated or gone, the span points at freed memory. |
| `std::span<const double> s = makeSamples();` where the function returns a vector | The vector is gone at the end of that line. |

The checks of section 1 do not find all of them. In a small trial cppcheck
2.22.0 reported the last row and said nothing about the wrong length or the
vector that grew. AddressSanitizer says nothing when the span of one channel
runs into the next channel of the same buffer, because that memory is valid.

So a change that uses a span does this:

- **Know what makes the length true.** Make the span from the container or the
  array itself. Where only a pointer and a length exist, as in a host's
  callback or a C API, make the span once, at that point, after checking both.
- **Check before `[]`, `first`, `last` and `subspan`**, unless the value is
  already bounded by the `size()` of the same span. `translateMetadataObject`
  in `spatial/ObjectMetadata.cpp` is the model: it compares every length the
  data declares with what is left, and cuts only after that.
- **A function that takes a span checks its length or states the length it
  needs.** `VbapTable::pan` (`spatial/VbapTable.h`) says in the header how many
  gains it writes.
- **Do not keep a span after the call it was passed to**, unless its owner
  outlives it. `filters/effects/HalfBand.h` keeps one, and it points at a
  constant table.
- **Do not turn existing pointer code into spans as a cleanup of its own.**
  Change it when you work on that code for another reason, and check its
  lengths then. "A span is safer" is not a reason for a change. The check is.
