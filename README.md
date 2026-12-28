# EqualizerAPO-XT

**English** | [한국어](README.ko.md)

EqualizerAPO-XT is an active fork of [Equalizer APO 1.4.2](https://sourceforge.net/p/equalizerapo/) for Windows. It keeps Equalizer APO's system-wide audio processing model while modernizing the audio engine, build pipeline, and GUI tools.

This fork builds on earlier double-precision work from [equalizer-apo-64](https://github.com/chebum/equalizer-apo-64) and later SIMD/build work from TheFireKahuna's Equalizer APO forks.

Looking to configure it? The [GitHub Wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki) has installation help and a full [configuration reference](https://github.com/115dkk/EqualizerAPO-XT/wiki/Configuration-reference) for every filter command, in English and Korean.

## Project Status

The original fork goals are complete: the convolution tail bug is fixed, the engine code was refactored and put under regression tests, the Editor UI was rebuilt, SIMD support was consolidated, and releases ship as Velopack packages with automatic updates. The full history since the fork is in [CHANGELOG.md](CHANGELOG.md).

Current work areas:

1. Acting on findings from the biweekly automated code audit. The 2026-12-02
   audit ([#566](https://github.com/115dkk/EqualizerAPO-XT/issues/566)) was
   handled in four pull requests
   ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568),
   [#569](https://github.com/115dkk/EqualizerAPO-XT/pull/569),
   [#570](https://github.com/115dkk/EqualizerAPO-XT/pull/570),
   [#571](https://github.com/115dkk/EqualizerAPO-XT/pull/571)): a device that
   carries 24-bit samples in a 32-bit word plays at its proper level through an
   endpoint's ASIO entry, a configuration that fails to load no longer
   half-applies or goes empty, one module owns the order a VST panel is opened
   in, and the Editor's offscreen checks share one harness that includes a
   check that must fail. The maintainer's answers to the questions it left
   open went in through [#584](https://github.com/115dkk/EqualizerAPO-XT/pull/584) and
   [#585](https://github.com/115dkk/EqualizerAPO-XT/pull/585): an ASIO entry reports the configuration's delay to the
   DAW, a WAV impulse response with an unknown data size loads, and a Send
   card's channel board scrolls sideways when it is wider than the card. The
   2026-10-15
   audit ([#422](https://github.com/115dkk/EqualizerAPO-XT/issues/422)) was
   handled in one pull request
   ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)): compiler
   warnings now fail the build, copies of the same rule scattered through the
   engine, ASIO, VST and Editor code now live in one place each, and the rack
   skin's three brushing recipes are now one. The stereo-read follow-up reduces
   the SSE2 conversion from 217 ns to 120 ns for 480 frames on a local i5-12600KF.
   ARM64 CI passed the new boundary tests and measured 141–142 ns, compared with
   277 ns in an earlier CI run; this was not a controlled same-machine comparison. The matching DLL/PDB confirms native NEON
   deinterleaving without the old stack-based lane assembly. Other SIMD variants
   keep their existing read kernels
   ([#425](https://github.com/115dkk/EqualizerAPO-XT/pull/425)).
2. Refining the Editor skins from community feedback rounds. The five concrete
   skins now have guarded per-skin modules so visual work stays local while
   behavior remains shared. The latest pass gives a right-docked analysis graph
   a balanced starting width and keeps mouse-driven card selection and focus in
   sync ([#266](https://github.com/115dkk/EqualizerAPO-XT/pull/266)); the module
   boundaries landed in
   [#264](https://github.com/115dkk/EqualizerAPO-XT/pull/264), and earlier rounds
   covered the Soft pastel rework, dark-mode state contrast, the compact
   analysis panel, the modern GraphicEQ card, the insertion contract, and the
   skinned Device Selector ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172)).
   The Soft Lab skin was rebuilt as an ordinary desktop app and renamed Stock Flat
   ([#500](https://github.com/115dkk/EqualizerAPO-XT/pull/500)), and the
   Device Selector's installation check was rebuilt to follow the skin and
   to say, per device, what the problem is and what to do
   ([#503](https://github.com/115dkk/EqualizerAPO-XT/pull/503)).
3. Phase and time. The analysis graph now switches between magnitude, phase and
   group delay, the all-pass filter has its own card and a 1st-order section,
   and `Delay` and the all-pass share a "Phase & Time" group in the picker. An
   all-pass changes nothing about level, so a magnitude-only graph could never
   show one ([#228](https://github.com/115dkk/EqualizerAPO-XT/issues/228),
   [docs/features/phase-and-time.md](docs/features/phase-and-time.md)).
4. Editors for the programmatic config commands (`If:`/`ElseIf:`/`Else:`/`EndIf:`/`Eval:`) — complete. Each skin presents blocks with its own instrument driven by the analysis run, the picker inserts the vocabulary, custom-coefficient IIR lines have their own card, and lines with inline `` `expression` `` parameters keep their card in a dynamic mode ([#178](https://github.com/115dkk/EqualizerAPO-XT/pull/178), [#182](https://github.com/115dkk/EqualizerAPO-XT/pull/182), [#183](https://github.com/115dkk/EqualizerAPO-XT/pull/183), [#184](https://github.com/115dkk/EqualizerAPO-XT/pull/184)).

   Legacy configurations can keep semicolon-separated expressions such as
   `Eval: inL=1;inR=2`. This restores compatibility with SECS channel mappings and
   other configurations written for Equalizer APO's older parser. An impulse
   response at another sample rate than the device is converted when it loads. See the
   [reproduction and compatibility notes](docs/architecture/legacy-expression-separators.md)
   ([#426](https://github.com/115dkk/EqualizerAPO-XT/pull/426)).
5. Subwoofer routing ([#246](https://github.com/115dkk/EqualizerAPO-XT/issues/246)) — the core feature set is complete: the `SubwooferRouting:` command, the MIT SubwooferRoutingCore DSP library, the standalone VST3 plugin, the 4.1 host-negotiation fix, the Editor card with a per-skin instrument in every skin, and the full editor dialog with both routing matrices and a response view. Remaining follow-ups: writing changes back to a linked profile file (the dialog currently converts the row to inline state), audition/solo overrides, Korean translations for the new strings, and a custom VST3 editor view (hosts show their generic parameter panel).
6. Explicit VST3 bus layouts ([#216](https://github.com/115dkk/EqualizerAPO-XT/issues/216)) — the backend `VSTPlugin:` `Input`/`Output` syntax and deterministic host tests are complete, including asymmetric layouts, 4.1, strict failure passthrough, and quiet VST2 ignore semantics. The Qt Editor now carries Input/Output selectors beside the plugin name in every skin's own visual language, with a verdict lamp for the actually negotiated bus, VST2 lock/repair handling, and the legacy `StereoInput` migration ([#265](https://github.com/115dkk/EqualizerAPO-XT/pull/265)). The current round adds per-slot channel fill (`InputChannels`/`OutputChannels` place arbitrary config channels into the negotiated slots, untouched channels pass through) and plain Input/Output dropdowns in the legacy row ([#290](https://github.com/115dkk/EqualizerAPO-XT/pull/290)). The fill lists now have their editor in every skin: two rails inside the card with per-slot channel dropdowns that follow the line's `Channel:`/`Copy:` flow, a fold switch when both rails exist, and combo rows in the legacy presentation ([#292](https://github.com/115dkk/EqualizerAPO-XT/pull/292)).
7. ASIO ([#310](https://github.com/115dkk/EqualizerAPO-XT/issues/310)) —
   merged ([#314](https://github.com/115dkk/EqualizerAPO-XT/pull/314)): the
   wrapper driver, the engine host process, the ring between them, the device
   records, the Device Selector options and the CI gate. Verified with a fake
   driver on CI and, on a Topping USB Audio Device, by registering the entry
   through the Device Selector and opening it the way a DAW does. Samples now
   stay 64-bit float between the driver and the engine, and an entry can
   report 64-bit float channels to the application, an option of the entry
   in the Device Selector that is off by default
   ([#530](https://github.com/115dkk/EqualizerAPO-XT/pull/530),
   [#531](https://github.com/115dkk/EqualizerAPO-XT/pull/531), proposed in
   [#528](https://github.com/115dkk/EqualizerAPO-XT/issues/528)). In
   progress: an entry can hold the device at one sample rate and convert the
   application's, so 44.1 kHz files play through a configuration built for
   48 kHz ([#556](https://github.com/115dkk/EqualizerAPO-XT/pull/556)), now
   an on/off option, Allow resampling, in the Device Selector ([#557](https://github.com/115dkk/EqualizerAPO-XT/pull/557)). Remaining: runs under more DAWs, the x64 entry for x64
   DAWs on ARM64 machines, the 64-bit float option under an application that
   outputs 64-bit float, and the held sample rate on a real device.
8. Recording devices ([#321](https://github.com/115dkk/EqualizerAPO-XT/pull/321)) -
   a field report of a microphone with neither the EQ nor a VST applied.
   The path is now measured on every build: a CI gate installs a virtual
   cable driver, registers the APO on its recording side through the
   Device Selector and checks that a recording app hears the configured
   preamp. Fixed along the way: a slot the Device Selector fills is
   registered for every processing mode of its direction, so voice-chat
   streams on mode-aware drivers get the EQ too. The "(experimental)" label
   is gone. Remaining: the report's own environment is unknown; the probes
   in [docs/features/capture.md](docs/features/capture.md) are what to run
   on it.
9. WASAPI exclusive mode ([#325](https://github.com/115dkk/EqualizerAPO-XT/pull/325)) -
   an exclusive-mode stream never reaches an APO, so the ASIO wrapper
   learned a second kind of target: any Windows endpoint, opened in WASAPI
   exclusive mode, offered to ASIO applications from the endpoint's own row
   in the Device Selector. Measured on a virtual cable locally and on CI;
   the study, with the low-latency answer, is in
   [docs/architecture/wasapi-exclusive-study.md](docs/architecture/wasapi-exclusive-study.md).
   Buffers below the device's smallest period open too, so the 64 or 128
   that rhythm games recommend is no longer refused
   ([#410](https://github.com/115dkk/EqualizerAPO-XT/pull/410)). Remaining:
   hardware beyond the cable and a real game. For measurements with REW
   ([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575)), the
   channels carry their device's name
   ([#590](https://github.com/115dkk/EqualizerAPO-XT/pull/590)), a playback
   endpoint's entry can take its inputs from another device's microphone,
   kept on the playback clock
   ([#593](https://github.com/115dkk/EqualizerAPO-XT/pull/593)), and an
   entry can loop its outputs back to inputs
   ([#591](https://github.com/115dkk/EqualizerAPO-XT/pull/591)). None of it
   has been run with REW or a real measurement microphone yet. From v2.97.2
   Adobe Audition did not open an endpoint entry, while foobar2000 and REW
   did. The 64-bit wrapper used the Visual C++ runtime the program had
   already loaded, and an older copy crashed it; that was reproduced here
   with older runtimes but not yet confirmed on Audition. The wrapper now
   carries its own runtime
   ([#632](https://github.com/115dkk/EqualizerAPO-XT/pull/632)).
10. Virtual channels and sending audio to another endpoint. `NewChannel:`
    declares silent virtual channels and adds them to the selection, so an
    upmixer plug-in can write to channels the device does not have
    ([#407](https://github.com/115dkk/EqualizerAPO-XT/pull/407)). `Send:`
    hands channels to the APO of another playback endpoint in the same audio
    engine, for interfaces such as the Topping E4x4 Pre that Windows shows as
    several stereo endpoints; the Device Selector's Send option keeps the
    receiving endpoint running
    ([#409](https://github.com/115dkk/EqualizerAPO-XT/pull/409),
    [docs/features/send.md](docs/features/send.md)). Remaining: measurements
    on a real multi-endpoint interface, and latency that follows the
    receiver's period (`Latency=Auto`).
11. A shorter filter list ([#491](https://github.com/115dkk/EqualizerAPO-XT/issues/491)). A card takes 135 to 145 px
    for a line the original rows showed in 77 px. So far the cards lost parts
    they did not need: the graph switches of the all-pass and Hilbert cards
    ([#536](https://github.com/115dkk/EqualizerAPO-XT/pull/536), [#540](https://github.com/115dkk/EqualizerAPO-XT/pull/540)), the old Subwoofer Routing
    card in favour of a one-line reference card
    ([#539](https://github.com/115dkk/EqualizerAPO-XT/pull/539)), and an always-open channel mapping that now folds
    ([#533](https://github.com/115dkk/EqualizerAPO-XT/pull/533)). A third interface, Modern rows, shows one line
    per filter in the skin's own look. The original row layout is now called
    Legacy editor ([#546](https://github.com/115dkk/EqualizerAPO-XT/pull/546)), the Hardware Rack cards have lower buttons
    whose outlines show on all four sides
    ([#547](https://github.com/115dkk/EqualizerAPO-XT/pull/547)), and all five skins draw Modern rows
    ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550)): a filter line is 84 px, and a 32-line test
    configuration is 3,501 to 3,628 px tall as rows where it is 4,291 to
    4,778 px as cards. A new installation opens in Modern rows. What is left
    is listed in #550: a Channel line with more seats than a narrow window
    holds shortens its add field instead of wrapping, three German row names
    are shortened, and a few card readouts are still cut.

12. Android port ([#567](https://github.com/115dkk/EqualizerAPO-XT/pull/567),
    [#576](https://github.com/115dkk/EqualizerAPO-XT/pull/576),
    [#578](https://github.com/115dkk/EqualizerAPO-XT/pull/578),
    [#580](https://github.com/115dkk/EqualizerAPO-XT/pull/580),
    [#587](https://github.com/115dkk/EqualizerAPO-XT/pull/587),
    [#595](https://github.com/115dkk/EqualizerAPO-XT/pull/595),
    [#596](https://github.com/115dkk/EqualizerAPO-XT/pull/596),
    [#598](https://github.com/115dkk/EqualizerAPO-XT/pull/598),
    [#601](https://github.com/115dkk/EqualizerAPO-XT/pull/601),
    [#602](https://github.com/115dkk/EqualizerAPO-XT/pull/602),
    [#603](https://github.com/115dkk/EqualizerAPO-XT/pull/603),
    [#605](https://github.com/115dkk/EqualizerAPO-XT/pull/605),
    [#609](https://github.com/115dkk/EqualizerAPO-XT/pull/609),
    [#610](https://github.com/115dkk/EqualizerAPO-XT/pull/610),
    [#611](https://github.com/115dkk/EqualizerAPO-XT/pull/611),
    [#613](https://github.com/115dkk/EqualizerAPO-XT/pull/613),
    [#614](https://github.com/115dkk/EqualizerAPO-XT/pull/614),
    [#617](https://github.com/115dkk/EqualizerAPO-XT/pull/617),
    [#618](https://github.com/115dkk/EqualizerAPO-XT/pull/618),
    [#625](https://github.com/115dkk/EqualizerAPO-XT/pull/625),
    [#628](https://github.com/115dkk/EqualizerAPO-XT/pull/628),
    [#629](https://github.com/115dkk/EqualizerAPO-XT/pull/629),
    [#631](https://github.com/115dkk/EqualizerAPO-XT/pull/631)). Betas come
    out as prereleases on the
    [releases page](https://github.com/115dkk/EqualizerAPO-XT/releases),
    under the newest tag that starts with `android-v`; after the first
    install, later betas come through the app itself. It needs an arm64
    phone with Android 13 or newer, and Shizuku. The same filter engine
    builds for Android (arm64) and matches the 32 Windows audio regression
    references, and the Editor builds as an
    Android APK. That app receives playback through Shizuku without the
    screen-capture permission, runs it through the engine and plays it back.
    On one real device it ran without dropouts while music played and the
    filters measurably applied; how it sounds has not been checked by ear
    yet. The Editor lays itself out for a phone: one app bar, sheets from
    the bottom edge, cards at the height of a line of text. Its switch
    starts and stops processing, which runs in a process of its own and
    goes on when the Editor is swiped away. Processing left on comes back
    by itself after the phone restarts, once Shizuku runs again (a menu
    switch, on by default). The app looks for a newer Android beta, downloads
    it when asked and hands it to Android's installer (Updates in the menu).
    A VST card picks a plug-in from
    the app's own folder and shows its parameters. VST plug-ins run in a
    separate process; that host and its worker are in the app, and a test
    plug-in ran in the installed app. Five real plug-ins built
    for Linux and for Windows have processed audio inside a test app that
    carried the runtimes separately (a glibc loader for the Linux ones, Wine
    and FEX for the Windows ones). Four of them have since processed music
    that was actually playing, in the same test app: one Linux plug-in and
    three Windows ones, the heaviest of which needs 20 ms more delay to
    keep up without missed blocks. The filter that connects Windows
    plug-ins is in the repository, and the build makes those runtimes
    from pinned inputs and packs them into the APK. The app unpacks them
    on the phone the first time a Linux or Windows plug-in is imported
    (about 427 MB, after asking), and the plug-in sheet takes Linux
    (glibc, aarch64) and Windows (64-bit x86, single file) plug-ins. The
    parameter sheet edits Windows plug-ins too: the engine host opens a
    second instance of the plug-in for editing, and the card stores the
    state it reads back. The card also opens a Windows plug-in's own panel,
    where one finger is the mouse and two fingers zoom. The design and the measurements are in
    [ADR 0003](docs/adr/0003-android-port.md) (Korean). Until Android
    joins the regular releases, only the newest beta stays on the releases
    page.

## Features

- No added latency by default. The engine processes each block in the callback it arrives in, and long convolutions, multi-core processing and plugin hosting are built so that stays true. Delay is something the user chooses ([docs/LatencyPolicy.md](docs/LatencyPolicy.md)).
- Double-precision internal audio processing for complex filter chains.
- Convolution, GraphicEQ, parametric EQ, VST2/VST3, and standard Equalizer APO filter support.
- ASIO: every ASIO driver appears in the Device Selector's playback and
  capture lists; ticking one registers a `<driver> (EQ APO XT)` entry that
  DAWs and other ASIO hosts pick, and the same `config.txt` applies. The
  engine runs in a separate host process started on demand, so nothing but a
  thin wrapper enters the application ([docs/features/asio.md](docs/features/asio.md)).
- For measuring over ASIO: **EQ ASIO Loopback channels** (Editor, Settings)
  adds up to eight outputs that reach no device and come back as inputs
  (`EQ ASIO Loopback Out 1` returns on `EQ ASIO Loopback In 1`); **ASIO buffer** (Editor, Troubleshooting) suggests a buffer size
  to programs that take whatever the driver suggests; **Input buffering**
  (Device Selector) makes an entry that plays to one device and records from
  another start the microphone at the same delay every time and resample it
  continuously onto the playback device's clock, so no sample is dropped or
  repeated and a loopback timing reference works with two devices. The same
  page says what has been checked on real hardware and what has not.
- CPU options (Editor, Settings): *Adjust the minimum CPU speed while audio
  plays* raises Windows' minimum processor state only as far as the measured
  processing times need and puts your value back when audio stops (on by
  default, never on battery); *Process audio on efficiency cores only* keeps
  the engine on the E-cores for people who want the performance cores free
  (off by default; the processing itself gets slower).
- MultiConvolution filter for true-stereo and BRIR (Binaural Room Impulse Response) playback: each mapping convolves its channel's own signal with the listed channels of one multichannel impulse response and sums them back, independent of the Channel command. Only the channel's own signal enters it, so a 4-track speaker BRIR (each ear hears both speakers) needs `Copy:` lines around it; the wiki's Configuration reference gives the lines for ear-ordered files and for Impulcifer's `jamesdsp.wav`. Channels no mapping names pass through, so `MultiConvolution: L=0 R=1 C=2 SL=3 SR=4 correction.wav` corrects five speakers of a 7.1 layout without a `Channel:` line. Each mapped channel takes an optional factor with Copy's grammar (`L=0.5*0+1`; `-1` inverts the phase, `-6dB` works too). The Editor edits the mapping in every skin's routing view.
- A built-in 1025-tap linear-phase Hilbert transform with explicit phase-shift
  and latency-alignment roles. For example,
  `Hilbert: Shift=SL,SR Align=L,R Direction=-90` applies the selected ±90°
  transform to `SL,SR` and the matching 512-sample delay to `L,R`.
- A built-in sparse velvet-noise decorrelator. `Velvet: Mode=Dynamic` gives
  every channel an independent, unit-energy kernel and renews the kernels with
  an equal-power transition; Static mode and the amount, time spread, density,
  evolution, transition, decay, and deterministic variation are all explicit
  parameters. Frequency-response analysis freezes Dynamic mode to one labelled
  snapshot because a time-varying response has no single permanent curve.
  The independent, MIT-licensed
  [Dynamic Velvet Decorrelator VST3](https://github.com/115dkk/Velvet-Noise-Decorrelator-VST3)
  exposes the same portable DSP outside EqualizerAPO-XT.
- A compressor and a limiter: `Compressor:` turns loud passages down and
  `Limiter:` keeps peaks below a level you set. Both turn all selected channels
  down together, so the stereo image stays where it is, and neither delays the
  sound.
- Five effects, each a command and a card of its own: `Contour:` (mids down,
  highs up), `BassShape:` (deep or punchy low end), `TrebleLift:`,
  `Harmonics:` (even harmonics, with the original sound left untouched) and
  `StereoWidth:` (optionally only above a chosen frequency). None of them
  delays the sound. The wiki's [Effects](https://github.com/115dkk/EqualizerAPO-XT/wiki/Effects) page
  says what each one does, and the Configuration reference has the settings.
- One-line subwoofer routing: `SubwooferRouting:` runs per-speaker-group
  crossovers, dedicated bass paths, preservation of the physical LFE input,
  per-path gain/polarity/delay/EQ and an output summing matrix from one JSON
  state (inline or a `*.swxt.json` profile), with automatic headroom and a
  built-in preset reproducing issue #246's original chain sample for sample.
  The same MIT-licensed DSP core also ships as the standalone
  `EAPO XT Subwoofer Routing` VST3 plugin, exchanging the identical JSON state.
  The plug-in carries its own C++ runtime, so a host's older copy does not
  affect it ([#633](https://github.com/115dkk/EqualizerAPO-XT/pull/633)).
- Send between endpoints: `Send: {endpoint} L=SUB1 R=SUB2` hands channels to the equalizer of another playback endpoint of the same computer, delays this endpoint's own channels to match, and can mix into or replace what the receiver plays. The Device Selector's Send option keeps the receiving endpoint processing even when nothing plays on it. The Editor's Send card sets the endpoint, mix or replace, and the latency on a knob with the default always shown.
- Spatial objects on your own speakers: with spatial sound turned on for a device, `SpatialObjects: Layout 7.1.4` has Equalizer APO render the sound objects of games and apps to that layout (5.1 to 9.1.6, or speakers you list by name, azimuth and elevation) in place of Windows, and the lines after it (a BRIR, a downmix) receive the channels. Ordinary playback passes through unchanged. With Dolby Atmos for Headphones selected (Dolby Access), the objects of a Dolby Atmos file played through Windows' own decoder are rendered the same way. The Editor's Spatial objects card picks the layout and shows where the objects are. On Windows 11 24H2 it works on one device at a time at 44.1 or 48 kHz (Windows turns spatial sound off on a device set above 48 kHz). If the sample rate or buffer length does not match, Windows plays the spatial sound as before.
- Tails after playback stops: with the Device Selector's *Allow silent buffer modification* on a playback endpoint, delayed sound and convolution reverb tails play out after the last application stops. The device keeps running until the output has gone quiet ([docs/features/tails.md](docs/features/tails.md)).
- A final dither: `Dither: TPDF auto` (or `NJAD`, `Naturalize`) reduces the output to the PCM depth the device receives, after every other filter and on every output channel, wherever the line sits. NJAD and Naturalize are ported from Airwindows. On a 16-bit shared-mode device Windows already dithers, so the equalizer leaves it to Windows ([docs/features/dither.md](docs/features/dither.md)).
- Virtual channels by name: `NewChannel: VC VRL VRR` declares silent channels the device does not have and adds them to the channel selection, so a VST upmixer's extra outputs have somewhere to go before a `Copy:` line mixes them back into the device's channels.
- Native VST3 hosting through the Steinberg VST3 SDK (MIT-licensed pluginterfaces), with 64-bit (double) processing where the plug-in supports it. Channel layouts are negotiated from the actual channel names, so a 4.1 system negotiates as 4.1 instead of being mislabeled 5.0.
- **Troubleshooting > Reload plug-ins that crashed while processing** retries a VST plug-in whenever the EQ configuration changes. This is off by default because each crashed copy keeps its memory until the audio service restarts.
- Explicit asymmetric VST3 main buses through `VSTPlugin: Library "...\\Plugin.vst3" Input Stereo Output 7.1`. Input and output independently support Auto, Mono, Stereo, 4.0, 4.1, 5.0, 5.1, 6.1, 7.1, 7.1.2, 7.1.4, and 13.1; rejected VST3 contracts safely pass audio through instead of silently choosing another width, while VST2 ignores the layout keys. See the [configuration reference](https://github.com/115dkk/EqualizerAPO-XT/wiki/Configuration-reference#vstplugin-bus-layouts).
- Portable SIMD kernels written once with [Google Highway](https://github.com/google/highway) and compiled per variant: SSE2, AVX, AVX2, AVX-512, and AVX10.1 on x64, NEON on ARM64.
- Modernized Qt Editor: card-based filter UI and five fully differentiated visual skins — each with its own row chrome, knob rendering, and Copy routing renderer ([docs/skin-integration-report.md](docs/skin-integration-report.md)) — plus embedded fonts and high-DPI scaling.
- Automatic updates: the Editor downloads new releases in the background and applies them on exit. Settings > Automatic updates turns this off, and Troubleshooting > Check for updates checks on request.
- Benchmark: Troubleshooting > Open benchmark in the Editor opens EQ APO XT Benchmark, a window of its own. It processes the open configuration at real-time pace in buffers of the chosen device's size and shows whether it plays without dropouts, with the time per buffer, the load on one CPU core, memory, delay and peak output. It can save the whole configuration as an impulse response WAV and a finished run as a JSON record. `BenchmarkApp.exe --mcp` serves the same measurement to AI agents as a Model Context Protocol server over stdin and stdout (tools `list_devices`, `measure`, `save_impulse_response`); `--mcp-command` and `--mcp-config` print what registers it with Claude Code or another client. The console `Benchmark.exe` is unchanged.
- AI assistants: `ConfigCheck.exe` lists the lines of a configuration that the equalizer will not do as written, checked by the engine itself. A Claude Code plugin teaches Claude the syntax and runs the check before a file that is in use is saved. See the [wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki/AI-assistants).
- Auto-detect installer that picks the matching SIMD build for the local CPU and verifies the download against the release checksums before running it.
- AOCL-FFTW, libsndfile, muparserx, TCLAP, and Qt-based GUI tools.
- Shared VC++ runtime DLLs for better Windows compatibility.
- GitHub Actions pipeline for builds, tests, installers, and releases, plus a biweekly automated code audit that builds the tree and runs the test suites.

## Installation

Install from the [Releases page](https://github.com/115dkk/EqualizerAPO-XT/releases). A push to `main` builds all supported variants and creates a GitHub Release with Velopack-packaged installers and a source code zip.

The recommended download is **EqualizerAPO-XT-Setup.exe**, an auto-detect installer. It detects your CPU (architecture and AVX level), downloads the matching build, shows the progress and the SHA-256 verification in its own window, and only launches a download that matches the release's `SHA256SUMS.txt`. The per-channel `…-Setup.exe` files stay available for installing a specific build. See [docs/AutoDetectInstaller.md](docs/AutoDetectInstaller.md).

Releases are not code-signed yet, so Windows Defender/SmartScreen can flag a fresh download as unknown (reports have used the generic `Trojan:Win32/Wacatac.B!ml` label - a reputation verdict on unsigned new files, not an actual analysis). Every asset can be checked against the release's `SHA256SUMS.txt`; the auto-detect installer does this automatically before anything runs.

After installation the app appears in the Start menu and in Apps & Features
as **EQ APO XT** plus its instruction set: the baseline SSE2 build is just
"EQ APO XT", the others are "EQ APO XT AVX", "EQ APO XT AVX2",
"EQ APO XT AVX-512", "EQ APO XT AVX10" and "EQ APO XT Neon".

After installation the Editor keeps itself current: it downloads newer releases in the background and applies them when the Editor closes. If Windows audio is still running the previous engine after an update, the Editor says so at startup and offers to restart Windows audio; the Troubleshooting menu has the same restart, a manual update check and a link for reporting a problem. The flow is documented in [docs/VelopackUpdates.md](docs/VelopackUpdates.md).

## Documentation

User documentation lives in the [GitHub Wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki) in English and Korean, synced from `Wiki/github-wiki/` in this repository. Developer notes live under [docs/](docs/).

## Building

The project uses Visual Studio, Qt, Velopack, and a small set of external libraries. Running [setup-build.ps1](setup-build.ps1) provisions all of them for a local build (binary dependencies, header-only checkouts, and Qt 6.12.0). The manual layout is documented in [docs/LocalDependencySetup.md](docs/LocalDependencySetup.md).

The prebuilt dependencies are downloaded from these repositories, which mirror TheFireKahuna's releases of the same tags byte for byte (`.github/simd-variants.psd1` pins each asset's SHA-256):

- [AOCL-FFTW 5.1 / FFTW 3.3.10](https://github.com/115dkk/amd-fftw)
- [muparserx 4.0.13](https://github.com/115dkk/muparserx)
- [libsndfile 1.2.2](https://github.com/115dkk/libsndfile)
- [tclap 1.2.5](https://github.com/115dkk/tclap) (header-only, checked out at a pinned commit)

Two header-only dependencies are checked out rather than vendored: [Google Highway](https://github.com/google/highway) under `deps/highway` and the Steinberg [VST3 pluginterfaces](https://github.com/steinbergmedia/vst3_pluginterfaces) under `deps/vst3sdk/pluginterfaces`.

By default, project files look for dependencies under the repo-local `deps/` directory:

- `deps/fftw`
- `deps/libsndfile`
- `deps/muparserx`
- `deps/tclap`
- `deps/highway`
- `deps/vst3sdk`
- `deps/asiosdk/ASIOSDK`
- `deps/velopack_libc`

The same environment variables can override those defaults:

- `FFTW_INCLUDE`, `FFTW_LIB`
- `LIBSNDFILE_INCLUDE`, `LIBSNDFILE_LIB`
- `MUPARSERX_INCLUDE`, `MUPARSERX_LIB`
- `TCLAP_ROOT`
- `HIGHWAY_INCLUDE`
- `VST3_SDK`
- `ASIO_SDK`
- `VELOPACK_INCLUDE`, `VELOPACK_LIB`

The SIMD variant set is defined once in `.github/simd-variants.psd1`. That manifest drives the CI matrix, the pinned dependency downloads, the installer channel names, and the release notes. CI currently builds these variants:

- `windows-x64-sse2`
- `windows-x64-avx`
- `windows-x64-avx2`
- `windows-x64-avx512`
- `windows-x64-avx10_1`
- `windows-arm64`

Pull requests build only the primary `avx2` variant. Pushes to `main` build all six when the automatic version bump produces a new version; pushes that cannot produce a release (docs, CI, refactor-only changes) skip the build matrix. Manual `workflow_dispatch` runs always build all six. The SIMD matrix, dependency artifact names, installer artifact names, and test policy are tracked in [docs/SimdBuildMatrix.md](docs/SimdBuildMatrix.md).

Qt tools are built through qmake in CI and in the documented local setup. The Visual Studio solution holds only the MSBuild projects; the Qt apps have no .vcxproj.

## Tests

`Tests/` holds the test suites, the fixtures they load and the probes CI drives:

- **Suites:** `EditorLogicTests` and `HybridConvTests` (unit tests), `EngineOrchestrationTests` (engine routing, config swap, device and registry behavior), `AudioRegressionTests` (engine output compared against committed references, also run across SIMD variants in CI) and `AsioTests` (the ASIO wrapper, host link and engine host).
- **Fixtures:** `TestVst2Plugin` and `TestVst3Plugin` (self-built plug-ins that exercise the VST2 and VST3 hosts), `FakeAsioDriver` (an ASIO driver for the wrapper tests), `TestChildApo` (a real APO DLL that applies a fixed -6 dB gain, loaded as a child effect by EngineOrchestrationTests and the capture gate) and `AsioSupport` (shared test headers).
- **Probes:** `VstPreviewProbe` (the `vst3-preview-probe` workflow's check of the panel's live-audio preview on a real endpoint), `AsioProbe` (the ASIO probe gate), and `ApoHostProbe` and `CaptureProbe` (the capture gate on a virtual-cable runner). `SpatialProbe` plays moving objects on a device with spatial sound turned on; it is for checking by hand and CI does not run it.
- **Linux and Android suites:** `android/engine/CMakeLists.txt` builds the engine suites for a Linux host and for Android, together with `IsolatedVstTests`, `PluginFolderTests` and `WineHostTests`, which exist only there. The `android.yml` workflow runs the Linux host ones on every pull request.
- **Panel input gate:** `.github/scripts/Invoke-PanelInputGate.ps1` opens the panels of DPF-Plugins' 3 Band EQ and MVerb (VST2 and VST3, built from pinned sources by `Build-DpfTestPlugins.ps1`) in the Editor, drags their controls with real mouse input, presses OK and Save, and checks the saved state, the reopened panel and what Benchmark renders from the saved line. CI runs it with the shipped Editor and with an Editor built with AddressSanitizer.

Test policy per variant is part of [docs/SimdBuildMatrix.md](docs/SimdBuildMatrix.md).

## Contributing

Pull requests are welcome in any language, Korean preferred, and pull requests
made with AI are accepted. When a pull request is closed, how review and
merging work, and the license terms are in [CONTRIBUTING.md](CONTRIBUTING.md).
Report security vulnerabilities privately as [SECURITY.md](SECURITY.md)
describes.

## License

Equalizer APO and EqualizerAPO-XT's own code are licensed under the GNU
General Public License, version 2 or (at your option) any later version
([License.txt](License.txt)). The ASIO wrapper is built against the Steinberg
ASIO SDK under the SDK's GPL version 3 option, so the binaries that include it
(`EqualizerAPOAsio.dll` and the installers that ship it) are distributed under
GPL version 3 ([License-gpl-3.0.txt](License-gpl-3.0.txt)). The spatial object
mixer in `spatial/` is derived from the BIO renderer plug-in for Native Spatial
Pipe by Bio and is licensed under GPL version 3 or later; binaries that include
it are distributed under GPL version 3 as well. The object capture reader in
the same folder is derived from Native Spatial Pipe (Copyright 2026 BestGreed
and Native Spatial Pipe contributors, Apache License 2.0) and is licensed under
GPL version 3 or later too. Both GPL texts are installed next to the program.

The implementations of `Contour`, `BassShape`, `TrebleLift`, `Harmonics` and
`StereoWidth` in `filters/` are derived from DDALKKAK EQ (`engine/core/Vital`,
Copyright 2026 tetomikubobim) and licensed under GPL version 3 or later
(`GPL-3.0-or-later`).

The Subwoofer Routing DSP core and its VST3
plugin are MIT-licensed ([SubwooferRoutingCore/LICENSE](SubwooferRoutingCore/LICENSE)).

ASIO is a trademark and software of Steinberg Media Technologies GmbH.

## Special Thanks

- **Mephistos (DCinside)** - diagnosed why VST3 plugin panels showed no live meters or graphs in the Editor, built and shared a working WASAPI-loopback patch under the GPL, and provided the Open-XTC plugin used to verify the fix. The panel preview feed (`Editor/helpers/PanelPreviewFeeder`) is derived from that contribution.
- **[tetomikubobim](https://github.com/tetomikubobim)** - wrote [DDALKKAK EQ](https://github.com/tetomikubobim/DDALKKAK-EQ_Customization_AutoEQ_Tool) (GPL version 3 or later). The Contour, Bass shape, Treble lift, Harmonics and Stereo width effects are derived from its engine.
- **[xing-cg](https://github.com/xing-cg)** - wrote the compressor and the limiter ([#682](https://github.com/115dkk/EqualizerAPO-XT/pull/682)).
- **[weirdsoup](https://github.com/weirdsoup)** - shared the source of Custom Audio Manager (MIT). Several of EqualizerAPO-XT's plug-in safeguards and diagnostics were adapted from it; they are listed with the notice in [ThirdPartyNotices.txt](ThirdPartyNotices.txt).

## Begging

The developer needs money.\
If you like this program, spare a coin...

**Current goal:** one EV certificate, $359, once. It lets the driver of a new
app (personal-BRIR Dolby Atmos on headphones) be signed by Microsoft, so the
app installs without turning off Secure Boot. ($15 / $359)

**That app is in development right now:** [spatial-audio-softreceiver](https://github.com/115dkk/spatial-audio-softreceiver)

**Anything beyond that goes to:**

- AI subscriptions
- The hardware keys AI companies keep asking for
- A tiny dent in the developer's mortgage

[GitHub Sponsors](https://github.com/sponsors/115dkk)
