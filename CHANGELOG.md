# Changelog

**English** | [한국어](CHANGELOG.ko.md)

All notable changes to EqualizerAPO-XT since it was forked from TheFireKahuna's
equalizerAPO64 tree (last upstream commit `7156020`, 2025-12-16). Work on this
fork started on 2026-05-22.

Versions are bumped automatically by CI from Conventional Commits message
types, so some version numbers were skipped (1.7, 1.9, 1.12.1, 1.14, 1.16,
1.23, 1.25, 2.30.1, 2.31, 2.32, 2.53, 2.54.12, 2.55.0, 2.61.5, and 2.121.1 were never released). Tags up to v1.10.1 carried a `-main.<run>` suffix; from v1.11.0 on,
tags are clean `vX.Y.Z` names. Installers for every version are on the
[Releases page](https://github.com/115dkk/EqualizerAPO-XT/releases).

## Unreleased

- **An installation no longer stays half finished.** Setup used to ask for
  administrator approval in a step that has 30 seconds and no window of its own.
  If you answered later, declined, or never saw the prompt, the APO was not
  registered with Windows audio, and the Device Selector then stopped at startup.
  The Editor now asks when it first opens, says why, and asks again the next time
  if the installation is still unfinished. If the registration fails, it shows the
  reason. Start the installer normally; it does not need **Run as administrator**.
  ([#716](https://github.com/115dkk/EqualizerAPO-XT/issues/716),
  [#717](https://github.com/115dkk/EqualizerAPO-XT/pull/717))
- **ASIO: converting the sample rate takes less than half the CPU time.** With the
  application at 44.1 kHz and a 20-channel interface at 88.2 kHz, the entry's own
  work in the application's process fell from 170 to 75 million cycles per second
  of audio (SSE2 build, measured on the efficiency cores of a Core i5-12600KF with
  a simulated driver). The sound is the same to the last bit.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#717](https://github.com/115dkk/EqualizerAPO-XT/pull/717))
- **ASIO: inputs nobody uses are no longer opened.** A playback entry asked the
  driver for every input of the interface. It now opens the inputs the application
  uses, and all of them only when the EQ is installed on the recording side.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#717](https://github.com/115dkk/EqualizerAPO-XT/pull/717))
- **The Editor follows an ASIO interface's sample rate.** It kept the rate it had
  read at startup, so a convolution file for the new rate was shown as being
  converted. The rate, the graph and the cards now change as soon as an
  application plays through the entry again.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#717](https://github.com/115dkk/EqualizerAPO-XT/pull/717))
- **The Device Selector answers when only an ASIO driver was changed.** It used to
  close without a word, which looked like a crash. It now says that the APO is
  installed and which entry to choose in your application.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#717](https://github.com/115dkk/EqualizerAPO-XT/pull/717))

## v2.121.2 — 2027-01-02

- **v2.121.1 was not published; this release carries its changes.** Its
  installers were built, but the step that writes the release notes failed, so
  the release never went public. The changes listed under v2.121.1 ship in this
  release.
- **Sounds that stand still keep their place when the configuration changes.**
  Saving a change while spatial audio played moved every still sound to the
  front, where it stayed until it moved again.
  ([#713](https://github.com/115dkk/EqualizerAPO-XT/pull/713))
- **The spatial audio card shows where a sound really comes from.** The dot of a
  moving sound could stand away from the speaker that plays it. It now stands on
  the same circle as the speakers, so you can see which one it is.
  ([#713](https://github.com/115dkk/EqualizerAPO-XT/pull/713))
- **You are told when a plug-in does not accept its saved settings.** The panel
  of such a plug-in used to open with the defaults, and pressing OK replaced the
  saved settings with them. The card now says so, and the saved settings stay
  until you change something in the panel.
  ([#713](https://github.com/115dkk/EqualizerAPO-XT/pull/713))
- **The Editor no longer freezes over a long impulse response or a slow drive.**
  Looking at the file held the window for up to 0.6 seconds, and the legacy view
  waited until a sleeping drive had woken up.
  ([#713](https://github.com/115dkk/EqualizerAPO-XT/pull/713))
- **Pressing Enter in an unchanged field of the Loudness card no longer marks the
  file as edited.**
  ([#713](https://github.com/115dkk/EqualizerAPO-XT/pull/713))

## v2.121.1 — 2027-01-02

- **A VST plug-in that crashes while it is being closed no longer takes the
  audio engine down.** v2.106.2 covered a plug-in that crashes while it opens.
  The engine now also survives a crash while processing stops, while the
  editor window closes, and while the plug-in is unloaded. A plug-in that
  crashed is not loaded again with the same settings. One that crashed while it
  was being unloaded stays out whatever its settings are: replace the plug-in
  file or restart the audio service to try it again. Checked with test plug-ins
  that crash at each of those calls; not checked inside a real `audiodg.exe`.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **A damaged impulse response file no longer stalls the engine.** One 172-byte
  WAV that claimed a sample rate of 4.8 MHz stopped every configuration load for
  five seconds and took 658 MiB of memory. Such a file is refused at once.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **The Editor follows channels by the engine's own rules.** Below an empty
  `Channel:` line, a `Copy:` line with numbered targets, or a `NewChannel:` line
  that comes after an alias, cards showed other channels than the engine uses.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **Lines the Editor stored wrongly, and problems it did not show.** Editing an
  IIR card keeps the number of a line such as `Filter 99:`. An included file
  that cannot be read is an error on its line. The Editor refuses a
  configuration file over 16 MiB, as the engine does. The Bass shape card's
  Compression stops at 100%, which is where the engine always stopped, and a
  boost above 200 dB is a line error.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **An exclusive-mode ASIO stream no longer runs on in silence.** Losing the
  device used to be the only error that ended it. A stopped audio service and
  invalidated device resources now end it at once, and any other error ends it
  after four in a row. The log says why. Not checked with a real device.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **The engine host and VoicemeeterClient leave a crash report too.** It is
  saved in the same folder as the Editor's reports and is not sent anywhere.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **A new version appears only after all of its files are there.** A release used
  to be visible while its files were still uploading, so an update check at that
  moment could ask for an installer that did not exist yet.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **ConfigCheck and the benchmark report files they cannot read or write.**
  ConfigCheck no longer passes over an unreadable file as if it had checked it,
  and the benchmark ends with an error when it cannot save its CSV.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))
- **Android beta: one plug-in can be edited while another one opens.** A Windows
  plug-in can take long to open, and until it did no other plug-in could be
  changed.
  ([#712](https://github.com/115dkk/EqualizerAPO-XT/pull/712))

## v2.121.0 — 2026-12-28

- **Bass shape: heavy bass notes no longer have to stick out.** The card has a
  new Compression knob. While the bass is loud it turns down the low end that
  the card adds, and leaves the bass of the recording and everything above it
  alone. It is off until you turn it up, and existing lines sound as before.
  Derived from the bass compressor of DDALKKAK EQ by tetomikubobim.
  ([#674](https://github.com/115dkk/EqualizerAPO-XT/issues/674),
  [#707](https://github.com/115dkk/EqualizerAPO-XT/pull/707))

## v2.120.1 — 2026-12-28

- **The Claude plugin can be added on claude.ai.** The plugin of 2.119.0 could
  only be installed from a terminal; claude.ai refused it with "1 plugin failed
  validation". Add the marketplace `115dkk/EqualizerAPO-XT` on the plugins page
  and turn the plugin on, and Claude Code loads it with the same account. If you
  installed it from a terminal, remove that marketplace and follow the
  [wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki/AI-assistants) again.
  ([#642](https://github.com/115dkk/EqualizerAPO-XT/issues/642),
  [#706](https://github.com/115dkk/EqualizerAPO-XT/pull/706))

## v2.120.0 — 2026-12-28

- **A compressor and a limiter.** Raising quiet passages with a preamp also
  pushed the loud ones past full scale, and only a plug-in could prevent that.
  The new Compressor card turns down what is louder than its threshold, and the
  Limiter card keeps every peak below a level you set. Both turn all selected
  channels down together, so the stereo image stays where it is, and neither
  delays the sound. What the knobs do is on the wiki's
  [Effects](https://github.com/115dkk/EqualizerAPO-XT/wiki/Effects) page. Written
  by xing-cg.
  ([#681](https://github.com/115dkk/EqualizerAPO-XT/issues/681),
  [#682](https://github.com/115dkk/EqualizerAPO-XT/pull/682))

## v2.119.0 — 2026-12-28

- **AI assistants can write configurations that work.** An AI usually gets some
  lines of an Equalizer APO configuration wrong, and the equalizer passes over
  most mistakes without a message. The new `ConfigCheck.exe` finds lines that
  will not do what they say, checked by the engine itself, for you or any
  assistant that can run a program. With the plugin for Claude Code, Claude
  knows the syntax of the installed version. When Claude edits a file that is in
  use, the text is checked before it is saved, and a wrong line that the check
  finds does not reach your ears. How to set it up is in the
  [wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki/AI-assistants).
  ([#642](https://github.com/115dkk/EqualizerAPO-XT/issues/642),
  [#704](https://github.com/115dkk/EqualizerAPO-XT/pull/704))

## v2.118.1 — 2026-12-28

- **A `GraphicEQ:` line with a point at 0 Hz no longer breaks the sound.** The
  curve is drawn on a logarithmic frequency axis, where 0 Hz has no place, and
  such a point made the whole output invalid. It is now left out, like other
  values the line cannot use, and the remaining points apply.
  ([#703](https://github.com/115dkk/EqualizerAPO-XT/pull/703))

## v2.118.0 — 2026-12-27

- **Outputs you do not use cost almost no CPU time.** On an audio interface with
  20 outputs that plays on six, every filter also computed the 14 silent ones. A
  channel that carries exact silence is now skipped by the convolutions,
  GraphicEQ, the parametric and IIR filters, the effects, Velvet, loudness
  correction and fractional delays. In that situation a GraphicEQ costs about a
  third of what it did, and you no longer need a `Channel:` line to keep a
  convolution off the unused outputs. The sound does not change: reverb tails
  are computed to their last sample.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#702](https://github.com/115dkk/EqualizerAPO-XT/pull/702))

## v2.117.1 — 2026-12-27

- **No more warning about the Windows audio service on an ASIO-only PC.** With
  the service turned off, the Editor said at every start that sound will not
  play until it is started. That is not true when Equalizer APO is installed
  only on ASIO drivers, which play without the service, so the message no longer
  appears there. It still does when any Windows device has Equalizer APO.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#701](https://github.com/115dkk/EqualizerAPO-XT/pull/701))

## v2.117.0 — 2026-12-27

- **`Delay` no longer rounds to a whole sample.** In an active crossover two
  bands could end up a full sample apart, which at 44.1 kHz is 41 degrees at
  5 kHz. A delay between two samples, such as `Delay: 1.0227 ms` or
  `Delay: 100.5 samples`, now comes out as written, and the Delay card accepts
  the extra decimals. Delays that are a whole number of samples change nothing
  in the signal, as before. A delay under 11 samples (0.25 ms at 44.1 kHz) is
  too short for this and is still rounded; in a crossover, add the same 1 ms to
  every channel. A value typed on a card with a decimal comma and three digits,
  such as `1,023`, is no longer read as 1023.
  ([#698](https://github.com/115dkk/EqualizerAPO-XT/issues/698),
  [#700](https://github.com/115dkk/EqualizerAPO-XT/pull/700))

## v2.116.1 — 2026-12-26

- **Dither uses much less CPU, above all on interfaces with many outputs.** The
  dither ran on every output of the device, so on a 20-output ASIO interface
  that plays on six, the 14 unused outputs cost as much as the others and
  carried a faint dither noise. Outputs with nothing on them are now skipped and
  stay exactly silent. `NJAD`, `Naturalize` and `TPDF` also take about half the
  time they did, and the sound of the outputs you use does not change.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#699](https://github.com/115dkk/EqualizerAPO-XT/pull/699))

## v2.116.0 — 2026-12-25

- **Channel names now work on ASIO interfaces with many channels.** On an
  interface with more than 8 channels, a line such as `Copy: C=L LFE=R SL=L SR=R`
  copied nothing, because its channels could only be called `1`, `2`, `3` and so
  on. The first six are now also `L R C LFE SL SR`, in the order a 5.1 device
  has them, and numbers keep working. Lines such as `Channel: L`, which these
  interfaces used to skip, now take effect there too. If your configuration made up a channel of
  its own with one of these names, such as `Copy: C=1+2`, it now writes to the
  real output; give the made-up channel another name.
  ([#696](https://github.com/115dkk/EqualizerAPO-XT/issues/696),
  [#697](https://github.com/115dkk/EqualizerAPO-XT/pull/697))

## v2.115.0 — 2026-12-25

- **You can now use a Windows plug-in's own editor on a phone.** On Android you
  could only change a Windows plug-in through a list of sliders. The VST card
  now has Open panel, which shows the panel the plug-in's maker designed. A wide
  panel turns the screen to landscape, and closing it turns the screen back. One
  finger works as the mouse: tap a switch, drag a knob. Two fingers zoom in on
  small controls and move the picture without touching any of them, and a tap
  with two fingers is a right click. The parameter list is still there, beside
  Open panel and in the bar above the panel.
  ([#694](https://github.com/115dkk/EqualizerAPO-XT/pull/694))

## v2.114.1 — 2026-12-25

- **A plug-in chosen on the phone now changes the sound.** On Android, a plug-in
  picked in a VST card looked fine and its values could be changed, but the sound
  passed by it untouched: the part that processes the audio looked for the plug-in
  file in the wrong folder. Cards you already have work after the update; there is
  no need to choose the plug-in again.
  ([#695](https://github.com/115dkk/EqualizerAPO-XT/pull/695))
- **VST3 cards on the phone no longer report a rejected layout by mistake.** Every
  VST3 plug-in with input and output on Auto showed the error, even when nothing
  was wrong. ([#695](https://github.com/115dkk/EqualizerAPO-XT/pull/695))

## v2.114.0 — 2026-12-25

- **The engine host can hand a plug-in's own editor to the Android version.**
  Until now the Android version could only list and set the parameters of a
  Windows plug-in. The engine host it runs can now open the plug-in's editor,
  send its picture and take pointer and key input for it; the screen that shows
  it in the app comes separately. Nothing changes for Windows users: on Windows
  the host refuses these requests.
  ([#693](https://github.com/115dkk/EqualizerAPO-XT/pull/693))

## v2.113.0 — 2026-12-24

- **The VST card now recognizes an upmixer by its buses instead of its name.**
  v2.112.0 set Input to Stereo only for a VST3 plug-in whose name contains
  "Upmix", so an upmixer called anything else still had to be set by hand. Now
  the card looks at the layout the plug-in comes up with: when that is a stereo
  input beside a wider output, and the plug-in accepts it on your device, Input
  starts as Stereo and the card says why. A plug-in that has "Upmix" in its name
  but comes up with the same width on both sides now stays on Auto. Existing
  configurations, layouts you set yourself and the Legacy editor do not change.
  ([#692](https://github.com/115dkk/EqualizerAPO-XT/pull/692))

## v2.112.0 — 2026-12-24

- **An upmixer you pick in a VST card starts with a stereo input.** Some
  upmixers, OpenSpatial Upmixer among them, do not declare themselves as
  upmixers, so on a 7.1 device they were given all eight channels and did not
  upmix until you set Input to Stereo yourself. Now, when you choose a VST3
  plug-in whose name contains "Upmix" and it accepts a stereo input beside a
  wider output, the card sets Input to Stereo and says so. Change it if the
  plug-in is something else. Existing configurations, layouts you set yourself
  and the Legacy editor do not change.
  ([#691](https://github.com/115dkk/EqualizerAPO-XT/pull/691))

## v2.111.2 — 2026-12-23

- **The installers are about 9 MB smaller.** They carried three Direct3D shader
  compiler files (`d3dcompiler_47.dll`, `dxcompiler.dll`, `dxil.dll`) that no XT
  program uses. Those files are no longer included. Nothing else changes.
  ([#690](https://github.com/115dkk/EqualizerAPO-XT/pull/690))

## v2.111.1 — 2026-12-22

- **The Windows Audio service no longer hangs after the PC has been on for days.**
  With the Device Selector's "Allow silent buffer modification" on for a device,
  the resident host (`EqualizerAPOHost.exe`) left a record in the Windows Audio
  service every time it checked which programs were playing. On a PC that had been
  on for three days there were 2.09 million of them, and the service had grown to
  830 MB. Updating or restarting the service then left it "stopping" while it
  discarded them, with no sound. Nothing is left behind now. Versions 2.94.1 to
  2.111.0 had this problem.
  ([#688](https://github.com/115dkk/EqualizerAPO-XT/pull/688))
- **An update recovers when the Windows Audio service will not stop.** So that a PC
  which already has those records can take this update, the service's process is
  ended and started again when it does not stop in time. The same applies when the
  Editor or the Device Selector restarts the audio service.
  ([#688](https://github.com/115dkk/EqualizerAPO-XT/pull/688))

## v2.111.0 — 2026-12-22

- **Five effects can be added as cards of their own.** Contour lowers the mids
  and lifts the highs, Bass shape boosts the low end (Deep or Punch), Treble
  lift raises the highs above a chosen frequency, Harmonics adds even
  harmonics, and Stereo width narrows or widens the image, down to a chosen
  frequency if you like. Use one alone or several in a row; none of them
  delays the sound. Bass shape boosts by up to 23 dB at full Amount, so lower
  the preamp to match. The wiki's new Effects page says what each one does. The
  configuration lines are `Contour:`, `BassShape:`, `TrebleLift:`, `Harmonics:`
  and `StereoWidth:`. They are derived from DDALKKAK EQ by tetomikubobim (GPL
  version 3 or later); its bass compressor is not included.
  ([#685](https://github.com/115dkk/EqualizerAPO-XT/pull/685))
- **Include is near the top when you add a filter.** It was the 28th entry, after
  every filter; now it stands second, right after Comment. The new effects and
  the Velvet decorrelator have a section of their own, Effects, and Velvet has
  its own icon instead of Convolution's. In the Matrix
  skin the General group is now first instead of last.
  ([#685](https://github.com/115dkk/EqualizerAPO-XT/pull/685))
- **A switched-off card dims its values and captions too.** On cards with knobs,
  such as Preamp, Delay, All-pass and Send, the numbers or captions stayed as
  bright as on a running card. In Hardware Rack, two units had their engraved
  names cut to `SPATIALO` and `SUBWOOFE`; they now show whole words. Soft Lab
  shows a card's warning as plain text beside a coloured dot instead of a whole
  sentence in red.
  ([#685](https://github.com/115dkk/EqualizerAPO-XT/pull/685))
- **Hardware Rack's two-way switches are larger.** The all-pass Order, Hilbert
  direction, Velvet mode and Send Mix/Replace switches were so small that it was
  hard to see which side was chosen. The lettering and the lever are bigger, and
  the switch is about 1.6 times as tall.
  ([#685](https://github.com/115dkk/EqualizerAPO-XT/pull/685))
- **In the Android beta, Hardware Rack's two-way toggle no longer cuts off its
  lower word.** The all-pass Order and the Hilbert direction toggles were
  affected. A switch that shares a line with a knob also stands level with it
  now, in every skin.
  ([#685](https://github.com/115dkk/EqualizerAPO-XT/pull/685))

## v2.110.0 — 2026-12-20

- **The ASIO loopback channels have names that tell them apart.** REW lists
  every input together, and `Loopback Out 1` (a copy of the real output 1, from
  **Loop back the outputs**) was easily taken for the input end of the
  virtual pair `EQ ASIO Loopback 1`. The copies of real outputs are now named
  after the output, such as `Eitr 2 Out 1 Loopback`. The two ends of each
  virtual pair are `EQ ASIO Loopback Out 1` and `EQ ASIO Loopback In 1`. A
  program that remembers channels by name needs them chosen again once.
  ([#680](https://github.com/115dkk/EqualizerAPO-XT/pull/680))

## v2.109.0 — 2026-12-19

- **With Input buffering on, an ASIO entry that plays to one device and
  records from another now starts the microphone at the same delay in every
  measurement and keeps it on the playback device's clock.** Before, REW
  opened a new stream for each measurement and the microphone landed a little
  earlier or later each time (0.2 to 5 ms in the reporter's measurements),
  and its recording ran on its own clock, about 19 ppm off. Both broke a
  loopback timing reference, which stays on the playback clock. The entry
  now times the microphone by both devices' clocks, places it before the
  first recorded frame reaches the program, and resamples it continuously
  onto the playback clock, so no sample is dropped or repeated. The
  resampler adds 32 frames to the input latency, which the reported latency
  includes. A microphone whose packets carry no time keeps the previous
  behaviour. Checked in a simulation of the reporter's devices, not on real
  hardware. With Input buffering off nothing changes.
  ([#679](https://github.com/115dkk/EqualizerAPO-XT/pull/679))

## v2.108.2 — 2026-12-19

- **REW no longer crashes when it reopens an ASIO entry, and foobar2000 should
  no longer stop with a loud hum after seeks.** REW frees the list of buffers
  it gave the driver before it closes them, and the entry changed two values
  in that freed memory when it closed. REW crashed at a later measurement,
  after one or a few. foobar2000 stops and restarts the stream at every seek,
  and in the reporter's log the last stop never finished; the device then
  repeated its last buffer as a hum until foobar2000 reported an error or
  closed. The log cannot show which call kept the stop from finishing. The
  likely one was a device period that arrived during the stop and still called
  into foobar2000. While a stop runs, the entry now plays silence and calls the
  application neither for audio nor with a message. If a stop still does not
  finish within two seconds, `EqualizerAPOAsio.log` says so and says whether
  the stream was inside a buffer switch. Both were checked with the test
  driver, not with REW or foobar2000.
  ([#678](https://github.com/115dkk/EqualizerAPO-XT/pull/678))

## v2.108.1 — 2026-12-19

- **The MultiConvolution guide no longer leads to a BRIR without crossfeed.**
  The wiki's first `MultiConvolution:` example and the Editor's filter menu
  presented `L=0+1 R=2+3 brir.wav` as a complete 4-track BRIR. Each mapping
  uses only its own channel's signal, so with that line the right speaker never
  reached the left ear. That example is gone and the menu describes the
  filter as it works. The wiki gives the crossfeed lines for ear-ordered files
  and for Impulcifer's `jamesdsp.wav`, whose crossfeed tracks are numbered the
  other way round, and a new example for what one line does well: correcting
  some speakers of a 7.1 layout without a `Channel:` line, the others passing
  through. The filter itself did not change.
  ([#677](https://github.com/115dkk/EqualizerAPO-XT/pull/677))

## v2.108.0 — 2026-12-18

- **Impulse responses at another sample rate than the device now load.**
  `Convolution:` and `MultiConvolution:` refused a file whose sample rate
  differed from the device's, so a 44.1 kHz correction filter or room response
  had to be converted by hand for a 48 kHz device. The file is now converted
  when it loads. A response that starts after a quiet stretch and a
  minimum-phase equalizer response keep their timing exactly. Any other
  response is also converted exactly but starts about 2.4 ms later. The card
  shows both rates, and that added time when there is one. A rate that is not
  a whole number of hertz, or a pair whose ratio is too fine, is still refused.
  ([#675](https://github.com/115dkk/EqualizerAPO-XT/pull/675))

## v2.107.1 — 2026-12-17

- **Android beta: two plug-in import failures now say what went wrong.** When
  an import stopped because another file already had the plug-in's name, or
  because the file name had no letters or digits the app could use, the sheet
  said "The plug-in folder could not be changed." It now names the cause and
  says to rename the file and import it again.
  ([#673](https://github.com/115dkk/EqualizerAPO-XT/pull/673))

## v2.107.0 — 2026-12-17

- **New option: reload plug-ins that crashed while processing.** Since
  v2.106.2 a VST plug-in that crashed is not loaded again until its settings
  or its file change or the audio service restarts. Turn on
  **Troubleshooting > Reload plug-ins that crashed while processing** in the
  Editor to have one that crashed while processing audio loaded again whenever
  the configuration changes, as earlier releases did. It is off by default:
  each reload leaves the crashed copy's memory in the audio service until the
  service restarts. It does not apply to a plug-in that crashed while it was
  loading, or to one that crashed before the option was turned on.
  ([#672](https://github.com/115dkk/EqualizerAPO-XT/pull/672))

## v2.106.2 — 2026-12-17

- **Android beta: its changes are recorded here from now on.** The Android
  port (an arm64 beta, described in the README) has been in the repository
  since [#567](https://github.com/115dkk/EqualizerAPO-XT/pull/567) without
  entries in this file. It carries the same filter engine and the Editor laid
  out for a phone, receives playback through Shizuku, hosts VST plug-ins built
  for Linux and for Windows in a separate process, and updates itself from
  within the app. On Windows, the engine host (`EqualizerAPOHost`) has a
  second pipe through which the Android app edits a Windows plug-in's
  parameters
  ([#611](https://github.com/115dkk/EqualizerAPO-XT/pull/611)).
- **A VST3 plug-in that crashes while it starts no longer takes the audio
  engine down.** A crash in a plug-in's initialisation, module load or bus
  negotiation ended `audiodg.exe`, because only preparing and processing were
  guarded. Those calls are guarded now and the crashed plug-in is passed
  through. The engine host's edit pipe (used by the Android app) answers
  "plug-in failed" and keeps serving instead of ending with the plug-in.
  The latency query after loading is guarded too. A plug-in that crashed is
  never called again, not even to close it, because closing a crashed object
  can crash or hang in turn; that leaves its memory in the process (a test
  plug-in that takes 4 MiB before crashing grew the process by 840 MB over 200
  reloads). So a plug-in that crashed is not loaded again in that process
  with the same file and the same settings: the line passes audio through and
  the log says why. Change the plug-in's settings on the line, replace the
  plug-in file, or restart the audio service to try it again. This also holds
  for a plug-in that crashed while processing, which used to be loaded again
  on the next configuration change.
  Checked with test plug-ins that crash at each of those calls; not checked
  inside a real `audiodg.exe`.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **A configuration file that cannot be read keeps the running configuration.**
  When `config.txt` failed to read after it was opened, or was larger than
  16 MiB, the engine applied an empty configuration and the sound went back to
  unprocessed. It now keeps what was running and logs the reason.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **CPU minimum speed during playback works across two accounts.** The audio
  engine (LOCAL SERVICE) and an ASIO engine host (your account) could not
  share the mutex that decides which of them holds the power setting; the
  second one was denied access. Both can open it now, and a process that
  cannot write the power setting gives the ownership up. Not checked with two
  real accounts.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Two-device ASIO entries stop when the recording device goes away.**
  Unplugging the recording device left the stream running on silence. It now
  ends with the same message and reset request as losing the playback device.
  A buffer size or sample rate the entry refuses comes back with a reason the
  DAW can show. Not checked by unplugging a real device.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **The engine host refuses programs of lower integrity than itself.** Both of
  its pipes now check who connects, and the edit pipe exists only when the
  host is started with `--edit-pipe` (the Android runtime does that). If a DAW
  running as administrator started the host, a DAW started normally afterwards
  is refused with "A program running as administrator may be using this
  entry"; close the elevated DAW or run both the same way. Hosts started by
  the Device Selector, the Editor or sign-in run without elevation and are not
  affected.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Editor: cards below a SpatialObjects line know its speaker channels.** They
  listed only the device's channels.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Editor: checking a VST plug-in file no longer stalls the window.** The VST
  card inspected the plug-in file on the UI thread. An elevation request also
  no longer holds up the device check.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **SpatialObjects: Gain, Bed and Objects outside ±200 dB are a line error**
  instead of producing infinite or zero gain silently.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Benchmark's MCP server: `save_impulse_response` no longer overwrites a
  file.** An existing `.wav` gets a new name beside it. The tool descriptions
  say that a configuration loads plug-ins and reads other files, the server
  ends a measurement that does not stop within five seconds, and a history
  entry counts as saved only when the file was fully stored.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Installer and install check: a report that was cut short is a failure.**
  The diagnostic report and the installer's detection result were treated as
  written even when the disk refused part of them. A conversion buffer in the
  installer that was one character short was corrected.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))
- **Android beta: plug-in sheets and installs.** A failed read of the host's answer ends the
  session instead of leaving it out of step, a plug-in install that fails on a
  file operation records the error number in the log (the sentence on screen
  is unchanged), and the engine chooses the Linux or
  Windows host by inspecting the file the way the Editor does. Not checked on
  a device.
  ([#670](https://github.com/115dkk/EqualizerAPO-XT/pull/670))

## v2.106.1 — 2026-12-17

- **Studio and Minimal: the chosen chip on the Dither and SpatialObjects cards
  is visible again.** Every chip on those two cards was drawn in the chosen
  colour, so the card did not show which module, depth, layout or low-end
  option was set.
  ([#671](https://github.com/115dkk/EqualizerAPO-XT/pull/671))
- **Matrix: Dither, Hilbert, Velvet, SubwooferRouting and SpatialObjects rows
  have letters of their own.** They all carried `R`. They are now `T`, `H`,
  `N`, `W` and `A`.
  ([#671](https://github.com/115dkk/EqualizerAPO-XT/pull/671))
- **SpatialObjects card: every bed the engine plays lights its speaker.** A
  bed Windows sends for the bottom layer or back centre was played through the
  floor and rear speakers but lit nothing on the card. Not checked with a
  program that sends those beds.
  ([#671](https://github.com/115dkk/EqualizerAPO-XT/pull/671))

## v2.106.0 — 2026-12-17

- **Two-device ASIO entries: input buffering for measurements.** An entry
  that plays to one device and records from another drops or repeats a single
  sample whenever the two clocks have moved apart, and a sweep that meets
  those steps reads the clocks further apart than they are. The Device
  Selector has a new **Input buffering** checkbox beside the entry's recording
  device (off by default; `--asio-input-reserve` from a terminal). With it the
  entry keeps 50 ms more of the recording queued and corrects nothing while
  the difference stays within 50 ms: about 46 minutes at 18 ppm, eight at
  100 ppm. The inputs reach the program 50 to 100 ms later. Checked in a
  simulation (18 ppm for ten minutes: no sample dropped or repeated); not yet
  confirmed on two real devices.
  ([#667](https://github.com/115dkk/EqualizerAPO-XT/pull/667))

## v2.105.0 — 2026-12-17

- **An ASIO buffer size for programs that do not choose one.** Some programs
  (REW among them) take the buffer size an ASIO driver suggests and offer no
  way to change it. The Editor's Troubleshooting menu now has **ASIO buffer**:
  *Follow the device and the host* (the default), or a size from 16 to 4096
  frames that every EQ APO XT ASIO entry then suggests. A program that sets
  its own size is not affected, and a size outside what the device accepts
  becomes the nearest one it does. The program has to select the driver again, or be restarted,
  to pick up a change. The menu, like **EQ ASIO Loopback channels** under
  Settings, is shown only when an EQ APO XT ASIO entry is installed.
  ([#666](https://github.com/115dkk/EqualizerAPO-XT/pull/666))

## v2.104.1 — 2026-12-17

- **Two-device ASIO entries: a late buffer no longer skews a measurement for
  seconds.** When the program's audio thread was not run in time (REW at
  512 frames and 96 kHz in the report), the microphone's audio of that time
  piled up and was removed one frame per buffer: 12 ms took five and a half
  seconds, and REW read the clocks up to a few hundred ppm apart for a sweep
  that fell into them. The input is now brought back in one step within a
  quarter of a second, also when the recording device loses a packet. The
  `ASIO two devices:` line in the log counts these alignments and what a full
  input queue discarded; it is written once per stream, not per measurement.
  Reproduced and checked in a simulation with the reporter's numbers; not yet
  confirmed on a second real device. The single-sample steps that follow the
  difference between the two clocks are unchanged.
  ([#665](https://github.com/115dkk/EqualizerAPO-XT/pull/665))

## v2.104.0 — 2026-12-16

- **Loopback channels that play on no speaker.** The ASIO entry's loopback
  copies a real output, so on a two-channel interface a measurement program's
  timing reference had to be played where a speaker is connected. **EQ ASIO
  Loopback channels** in the Editor's Settings menu now adds up to eight
  outputs that never reach the device and come back as inputs of the same
  name (`EQ ASIO Loopback 1` and so on), sample for sample, one buffer later.
  The number applies to every EQ APO XT ASIO entry the next time a program
  opens it; existing channel numbers do not move. ASIO only: a loopback device
  for all of Windows would need a driver signed by Microsoft. Exercised with
  the test driver; not yet run with REW.
  ([#664](https://github.com/115dkk/EqualizerAPO-XT/pull/664))

## v2.103.0 — 2026-12-16

- **Dolby Atmos files now reach your speaker layout.** With Dolby Atmos for
  Headphones selected as the device's spatial sound (the Dolby Access app and
  its licence), a player that uses Windows' own Dolby decoder hands the file's
  objects to Windows. `SpatialObjects:` used to leave those to Dolby; it now
  renders them to your layout like a game's objects, without added delay. The
  corners of the Atmos room land on your layout's own speakers. Anything
  Equalizer APO does not understand in a block (an object gain other than
  unity, an unknown field) leaves that block to Dolby as before. Measured with
  two Dolby Digital Plus files played through Windows' media playback; the
  Media Player and Films & TV apps themselves, other players and Dolby TrueHD
  are not verified. Game objects were also measured with Dolby Atmos for
  Headphones selected and work as with Windows Sonic.
  ([#663](https://github.com/115dkk/EqualizerAPO-XT/pull/663))

## v2.102.0 — 2026-12-16

- **Spatial objects now play on a 44.1 kHz device.** `SpatialObjects:` used to
  work only at 48 kHz; at 44.1 kHz it did nothing and Windows kept playing the
  spatial sound. Equalizer APO now renders the objects to your speaker layout
  and converts those channels to the device rate without delaying ordinary
  playback. At 48 kHz nothing changes. Above 48 kHz Windows turns spatial sound
  off by itself, so there is nothing to render.
  ([#661](https://github.com/115dkk/EqualizerAPO-XT/pull/661))

## v2.101.2 — 2026-12-15

- **The Benchmark window, the Device Selector and the Editor's dialogs get
  their edge and shadow back.** Windows that draw their own caption had no
  border and no shadow of their own, so a light one, the Benchmark window in
  Stock Flat for instance, ran into a light window behind it. They now get
  the treatment the Editor's main window has had since v2.95.1: Windows draws
  the shadow again (and on Windows 11 its border), and on Windows 10 the
  window draws a one-pixel edge in the skin's colours, lighter while another
  window is active. Not checked on a screen.
  A measurement that was stopped now says "Measurement stopped" and nothing
  else
  ([#660](https://github.com/115dkk/EqualizerAPO-XT/pull/660)).

## v2.101.1 — 2026-12-15

- **ASIO entries with a separate microphone: a long playback buffer no longer
  loses recorded packets, and a stream no longer starts with a correction.** An entry that
  plays through one device and records from another read the microphone only
  when the playback device asked for the next buffer. With a playback buffer
  longer than the microphone's own period, the microphone's buffer was
  overwritten before it was read: on the maintainer's PC a virtual recording
  endpoint lost 7% of its audio at 512 frames and half of it at 1024.
  Measurement software times a sweep against its own playback, and there a
  lost packet shows as a clock several hundred ppm off. The microphone is now
  read whenever it has a packet ready. The start of a stream is also left
  where it settled when that is safe: until now it could be corrected one
  sample per buffer for up to fifteen seconds, which is an input running a
  thousandth off the output clock. A stream that has to be aligned is aligned
  once, and what the first start learned about the microphone is kept for the
  next ones while the application has the driver loaded. The input latency of
  such an entry changes with this: a microphone that delivers one packet at a
  time stays one playback buffer, one packet and a margin of about half a
  packet behind, whatever the buffer size. Each run now writes one line starting with `ASIO two devices:`
  to `EqualizerAPOAsio.log`, with what was held, dropped, repeated and lost.
  Not checked with REW or a real microphone
  ([#658](https://github.com/115dkk/EqualizerAPO-XT/issues/658),
  [#659](https://github.com/115dkk/EqualizerAPO-XT/pull/659)).

## v2.101.0 — 2026-12-14

- **Spatial objects: the spatial sound of games on your own speaker layout.**
  With spatial sound turned on for a device, Windows receives sounds as
  objects with a position and renders them itself. A `SpatialObjects:` line
  now has Equalizer APO render them instead, to the layout you name, with
  the filters after it applied: `SpatialObjects: Layout 7.1.4` followed by
  your BRIR or downmix lines. The layouts are 5.1, 7.1, 5.1.4, 7.1.4 and
  9.1.6, or `Speakers` with each speaker's name, azimuth and elevation.
  Channels the device does not have become virtual channels, and music and
  other ordinary playback pass through unchanged. `LowFrequency 0.5` evens
  out the bass of sounds placed between speakers. The Editor's Spatial
  objects card picks the layout and shows where the objects are right now.
  Supported:
  Windows 11 24H2 (audio engine 10.0.26100.9587 to 10.0.26100.10248), a
  48 kHz device, one device at a time. Anywhere else Windows keeps playing
  the spatial sound as before
  ([#651](https://github.com/115dkk/EqualizerAPO-XT/issues/651)).

## v2.100.2 — 2026-12-14

- **Editor: no "APO not installed to device" question at startup when a
  microphone or another device already has it.** The Editor asked every time
  it opened whether to run the Device Selector if the default playback
  device had no Equalizer APO, even with Equalizer APO installed on a
  microphone only and that microphone selected. It now asks only when no
  device has Equalizer APO at all
  ([#653](https://github.com/115dkk/EqualizerAPO-XT/issues/653)).

## v2.100.1 — 2026-12-13

- **Benchmark: a CPU management option changed while the window is open is
  measured by the next run.** The window read the device's format and the
  two CPU management options once, when it opened. With the window left
  open, turning "Process audio on efficiency cores only" off in the Editor
  changed nothing: the next run still ran on the efficiency cores until the
  window was opened again. It now reads them every time Measure is pressed,
  and a chosen buffer size stays chosen. This was not tried on a real device
  with the option being changed between runs.
  ([#650](https://github.com/115dkk/EqualizerAPO-XT/pull/650))

- **Turning the efficiency-core option off puts the processing threads back
  as they were.** Turning it on also makes Windows move each thread's ideal
  processor onto an efficiency core, and turning it off left that value
  there. It is now put back. In a test program the threads returned to the
  performance cores even with the value left behind, so whether this changes
  real playback was not confirmed.
  ([#650](https://github.com/115dkk/EqualizerAPO-XT/pull/650))

- **Benchmark: the Korean title of the tight verdict uses a clearer word.**
  ([#650](https://github.com/115dkk/EqualizerAPO-XT/pull/650))

## v2.100.0 — 2026-12-13

- **AI agents can run the benchmark.** `BenchmarkApp.exe --mcp` is a Model
  Context Protocol server over stdin and stdout: it opens no window and
  measures with the code the window uses. Three tools: `list_devices`,
  `measure` (answers with the same JSON record Save record writes; a format
  can be given in place of a device, for a machine without one) and
  `save_impulse_response`. It speaks protocol revision 2026-07-28 and the
  handshake of 2025-11-25 and 2025-06-18. `BenchmarkApp.exe
  --mcp-command` prints the Claude Code command that registers it and
  `--mcp-config` the block for other clients, each with the program's own
  path filled in; the wiki's Benchmark page shows both. A plug-in that writes to standard output cannot corrupt the
  stream, but that was not tried with a real plug-in. Saving an impulse
  response, from the window too, now refuses a destination that is the
  configuration itself or a folder, and no longer removes files that happen
  to carry its temporary names.
  ([#649](https://github.com/115dkk/EqualizerAPO-XT/pull/649))

## v2.99.1 — 2026-12-13

- **Benchmark: the figure shown when the disk is short now says what it
  is.** When there was too little room to save an impulse response, the
  window said "Free 23.4 GB or more", but the figure was everything the save
  needs, not what was missing: with 20 GB free it still asked for 23.4. It
  now says "The save needs 23.4 GB free on the drive."
  ([#648](https://github.com/115dkk/EqualizerAPO-XT/pull/648))

- **The wiki has a Benchmark page.** It covers how to open EQ APO XT
  Benchmark, what the four verdicts and the six values mean, the conditions,
  saving a configuration as an impulse response and what that cannot
  reproduce, and what the benchmark does not tell. Its pictures are taken
  from the benchmark screens a build of main renders, so they follow each
  release.
  ([#647](https://github.com/115dkk/EqualizerAPO-XT/pull/647))

## v2.99.0 — 2026-12-12

- **A window that measures whether a configuration plays without dropouts.**
  Troubleshooting > Open benchmark in the Editor opens EQ APO XT Benchmark. It
  processes the open configuration for 30 seconds at real-time pace, in the
  format and buffer size of the device chosen in the analysis panel. One
  buffer over its time limit is a dropout; a slowest buffer above 80% of the
  limit is reported as barely fitting. Beside the chart of the time each
  buffer took, it shows the average and the slowest time, the load on one CPU
  core, peak memory, delay and peak output. The buffer size is the one Windows
  set on an ordinary playback device; on an ASIO entry it is the one the last
  program that opened the device chose, and other sizes can be tried under
  Conditions. Save impulse response writes the whole configuration as one WAV
  and a configuration file that plays it (one channel per pair of input and
  output when the configuration mixes channels). Save record keeps a finished
  run as JSON. The window follows the skin and language chosen in the Editor.
  With unsaved changes, a prompt to save them comes first. The console
  `Benchmark.exe` is unchanged. An ASIO entry has not been measured on a real
  device.
  ([#644](https://github.com/115dkk/EqualizerAPO-XT/pull/644))

## v2.98.2 — 2026-12-11

- **"Adjust the minimum CPU speed while audio plays" no longer keeps adding
  to the engine log.** Since v2.98.0 this option, which is on by default,
  wrote a line to the audio service's log file (`EqualizerAPO.log`) each
  time playback resumed, and more when it raised or lowered the value. On a
  PC where the account may not change the power plan it wrote a line every
  two seconds while audio played. The audio service never empties that file,
  so it kept growing. What the option does in normal operation is now
  recorded only with trace output (`EnableTrace`) on, and a problem that
  keeps it from working is recorded once. A file that has already grown can
  be deleted.
  ([#641](https://github.com/115dkk/EqualizerAPO-XT/pull/641))
- **The wiki has two new pages.** "Processing options" covers what the
  convolution and CPU options in the Editor's Settings menu, the Device
  Selector's troubleshooting options and the Editor's Troubleshooting menu
  do, and when to change them. "Interface and skins" covers the parts of a
  card and a row, the intent and look of the five skins, and why the Legacy
  editor and the modern editor exist side by side. Their pictures are taken
  from the skin gallery a build of main renders, so they follow each release.
  ([#640](https://github.com/115dkk/EqualizerAPO-XT/pull/640))

## v2.98.1 — 2026-12-11

- **Two cases after a failed power plan write are fixed in "Adjust the
  minimum CPU speed while audio plays".** When the original value was stored but
  could not be applied and the program then ended, the next start did not
  apply it again, so the minimum CPU speed could stay raised. The next start
  now applies the value and keeps its recovery record until that has worked.
  A program whose attempt to raise the value failed also kept other programs
  from managing the setting until it stopped playing; it now steps aside at
  once. Both cases only occur when Windows refuses a change to the power
  plan.
  ([#639](https://github.com/115dkk/EqualizerAPO-XT/pull/639))

## v2.98.0 — 2026-12-11

- **New "CPU management options" shorten the longest processing times of a
  heavy chain.** Some chains dropped out although the average CPU load was
  low. The audio thread rests between blocks, Windows lowers the clock of a
  resting core, and the block right after the core wakes then takes about
  twice as long. With "Adjust the minimum CPU speed while audio plays" on
  (Settings menu, CPU management options), the engine raises the "minimum
  processor state" of the Windows power plan while audio plays, only as far as
  the measured processing times need, and puts your value back when audio
  stops. On the PC it was measured on (i5-12600KF, an upmixer VST followed by
  22 two-second BRIR convolutions) the slowest blocks (p99.9) went from 9.5 ms
  to 6.4 ms at 40 %, 4.7 ms at 60 % and 3.4 ms at 100 %. A light chain changes
  nothing. The CPU draws more power while the value is raised (about 4 W at
  100 %), and it is not raised on battery. On by default. The effect inside
  the audio service was not measured; the figures come from Benchmark.
  ([#638](https://github.com/115dkk/EqualizerAPO-XT/pull/638))
- **New option to keep audio processing on the efficiency cores (E-cores).**
  With "Process audio on efficiency cores only" on, the engine's audio thread
  and convolution workers run on the E-cores only. It is for people who want
  other programs to have the performance cores; the processing itself gets
  slower (median block 1.8 ms to 3.0 ms on the same PC). The minimum CPU speed
  option then adjusts the E-cores. A CPU without P- and E-cores does not show
  the option. Off by default.
  ([#638](https://github.com/115dkk/EqualizerAPO-XT/pull/638))
- **The two convolution options in the Settings menu moved under "Convolution
  processing options".** "Ignore silence in convolution" and "Multi-core
  convolution processing" keep their names and behaviour.
  ([#638](https://github.com/115dkk/EqualizerAPO-XT/pull/638))
- **Benchmark has a `--realtime` option.** It starts each batch at the time an
  audio device would ask for it and rests in between, so the timings match
  real playback. Running the batches back to back, as before, reported less
  than half the time real playback takes.
  ([#638](https://github.com/115dkk/EqualizerAPO-XT/pull/638))

## v2.97.7 — 2026-12-10

- **ASIO: Adobe Audition starts at the rate it last chose.** After v2.97.6,
  Audition played a resampling entry at the document's rate, but every
  restart opened it at the device's rate again, and the rate had to be
  chosen once more. When it starts, Audition plays at the rate the driver
  reports and sets none. The entry now keeps the last rate each program
  chose, under `HKEY_CURRENT_USER\SOFTWARE\EqualizerAPO\ASIO Rates`, and
  reports it when that program starts again, as long as the device still
  runs at the rate it ran at then. If the device's rate has changed since,
  the entry starts at the new device rate. This was replayed with the test
  driver in the start-up order the reporter's log shows, not with Audition.
  ([#637](https://github.com/115dkk/EqualizerAPO-XT/pull/637))

## v2.97.6 — 2026-12-09

- **ASIO: Adobe Audition plays a resampling entry at the document's rate.**
  Audition opened the entry only at the device's rate: it opens the device
  at the rate the driver reports, asks for the document's rate after that,
  and on the reset the entry then asks for it loads the driver again. The
  new driver had forgotten the choice and reported the device's rate, so
  Audition gave up after two tries. The entry now keeps the rate an
  application chose while the application runs, as a hardware driver's
  clock would, unless the entry no longer resamples or cannot convert to
  it. This was replayed with the test driver in the order the reporter's
  log shows, not with Audition.
  ([#635](https://github.com/115dkk/EqualizerAPO-XT/pull/635))

## v2.97.5 — 2026-12-08

- **Hardware Rack: a tab's close button stays inside the tab.** Pointing at
  the close button of a document tab drew its red square over the tab's
  right border and one pixel past it. Qt places the button against the
  tab's outer edge, margin included, and Rack kept the gap between tabs as
  each tab's right margin. The gap is now each tab's left margin, so the
  square ends inside the border and the tab row starts 2 px from the left.
  The skin switch gate and a new gallery scene of the tab bar check every
  skin. ([#634](https://github.com/115dkk/EqualizerAPO-XT/pull/634))

## v2.97.4 — 2026-12-07

- **Subwoofer Routing VST3: the plug-in brings its own C++ runtime.** It
  imported `msvcp140.dll` like the ASIO wrapper did (#632), so a host that
  ships an older copy of that file could crash it the same way at its first
  lock. The plug-in now links the static runtime and compiles the routing
  core in, and a build whose plug-in imports the Visual C++ runtime fails.
  Not tested in a host with an older runtime. ([#633](https://github.com/115dkk/EqualizerAPO-XT/pull/633))

- **ASIO: the 64-bit wrapper no longer depends on the program's Visual C++
  runtime.** From v2.97.2 Adobe Audition marked an endpoint entry "Not
  working" while foobar2000 and REW opened it, and the logs held no line
  from Audition. A program that ships an older `msvcp140.dll` in its own
  folder has that copy loaded when it loads the wrapper, and the 64-bit
  wrapper used it. A runtime older than 14.40 crashed at the wrapper's first
  lock: the first activation failed, and from v2.97.2, which logs the calls
  an application makes, every call that logged crashed as well. The wrapper
  now carries its own runtime on every platform, as the 32-bit wrapper
  already did, and a build whose wrapper imports the runtime fails. This was
  reproduced by loading the `msvcp140.dll` of JDK 17 (14.28) and of an older
  Python package (14.32) before the wrapper; it has not been confirmed on
  Audition itself. ([#632](https://github.com/115dkk/EqualizerAPO-XT/pull/632))

## v2.97.3 — 2026-12-07

- **ASIO: the logs show which program opened an entry and where it
  stopped.** On v2.97.2 Adobe Audition marks an endpoint entry "Not
  working" at every sample rate, while foobar2000 and REW still open it.
  The logs a user sent could not say why: the engine host served streams
  from Audition, but `EqualizerAPOAsio.log` had not one line from it. The
  cause has not been found yet. The wrapper now writes which program loaded
  it, every call the program makes with the answer (each answer once), and,
  when a stream stops, how many buffers the device delivered and how many
  the program returned from. A line the log file cannot take goes to
  `EqualizerAPOAsio.log` in `%TEMP%` instead, with the reason, and the
  engine host log names the program behind each stream.
  ([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575))

## v2.97.2 — 2026-12-06

- **Editor: the Legacy editor has a Dither row.** In the Legacy editor a
  `Dither:` line was shown as plain text with nothing to pick. It now has
  the classic editor's controls: one list for the algorithm (TPDF, NJAD,
  Naturalize) and one for the depth (Auto, 16 bit, 24 bit, or another depth
  the line writes). It handles a line exactly as the Dither card in the
  modern lists does: a `Dither: Off` line shows Off, and a line the engine
  refuses says why. That reason, on the card too, is now in the interface
  language; until now it was the engine's English message ("Dither depth
  must be auto or an integer from 8 to 32") in every language.
  ([#597](https://github.com/115dkk/EqualizerAPO-XT/issues/597))

## v2.97.1 — 2026-12-05

- **ASIO: entries over endpoints with non-Latin names open in REW and Adobe
  Audition.** An endpoint whose Windows name is in Cyrillic (or Korean,
  Greek and so on) got an ASIO entry such as `Eitr 2 - Динамик (EQ APO XT)`.
  REW listed it as unreadable characters and could not load it, and Adobe
  Audition marked it "Not working"; foobar2000 opened it. Entry names, the
  driver name and the channel names are now plain ASCII: a non-Latin name is
  transliterated (`Eitr 2 - Dinamik (EQ APO XT)`), and a name that was ASCII
  already stays exactly as it was. `Device:` lines are not affected. The
  Device Selector shows an endpoint whose entry an earlier version wrote
  under such a name as "APO will be upgraded"; OK writes the entry again
  under its new name and keeps its options. Checked with REW 5.40 against a test driver
  registered under a Cyrillic and a Latin name; Audition was not available
  for testing.
  ([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575))

## v2.97.0 — 2026-12-04

- **Editor: the Send card is laid out as an export module.** The top of a
  Send card was three loose fields (endpoint, mix mode, latency text) and a
  check box at the far right. Under an "Export module" head it now has two
  rows: the receiving endpoint with a Mix/Replace switch beside it, and a
  latency knob with its value, the default latency always shown under the
  value, and a "Sync latency" key that delays this device to match (the old
  check box). Each switch sits right after its own control instead of at the
  card's far edge. The default shown is twice the sending endpoint's
  processing period as Windows reports it. The engine uses twice its own
  block length, which is that period unless a program runs the audio engine
  at a shorter one; this was not measured. A double-click on the knob
  returns to the default and removes `Latency=` from the line, and turning
  the knob keeps the unit the line is written in. A latency with a unit
  ("960 samples") can no longer be typed into the card; the raw line editor
  takes it. The card's captions follow the Dither card's: Hardware Rack,
  Matrix and Minimal print English labels (EXPORT TO, LATENCY, CHANNEL
  MAPPING) in every language, where the Korean, German, French and Chinese
  interfaces used to show translated ones; Studio writes the translated
  captions in capitals, and Stock Flat writes them as they are.
  ([#612](https://github.com/115dkk/EqualizerAPO-XT/pull/612))

## v2.95.2 — 2026-12-04

- **An imported Include no longer leaves a tab on the original file.** On a
  machine where the audio service cannot read the Downloads folder,
  importing an Include from `config.txt` copied the included file and its
  convolution IR into the configuration folder, and the copy played. A tab
  that already had the original open kept showing the original: its
  convolution card said the audio service could not read the IR, and
  importing the IR from there failed with "Could not grant audio service
  access". Such a tab now moves to the copy, keeps its unsaved edits, and
  checks its files from the copy's folder. Import on a card in a file
  outside the configuration folder now copies into the configuration
  folder. Before, it copied next to that file, where the audio service
  still could not read it. Covered by the Editor logic tests; not yet tried
  again on the machine where it was reported.
  ([#607](https://github.com/115dkk/EqualizerAPO-XT/pull/607))
- **Only one Editor runs at a time.** Two Editors could be open on the same
  configuration, and with instant mode on each saved its own copy of the
  file over the other's edits. Starting the Editor again now brings the
  running Editor to the front and opens the files it was started with
  there. An Editor running as administrator cannot take files from a start
  that is not, because Windows blocks the message; that start only brings
  the window to the front.
  ([#607](https://github.com/115dkk/EqualizerAPO-XT/pull/607))

## v2.95.1 — 2026-12-04

- **The Editor window has an edge and a shadow on Windows 10.** With a light
  skin such as Flat light, the Editor ran straight into a light window
  behind it, File Explorer included, because Windows 10 draws no border or
  shadow around a window whose caption the program draws itself. The
  Editor now draws a one-pixel edge in the skin's colours, lighter while
  another window is active and gone while maximized, and Windows draws the
  shadow again. Windows 11 already draws its own border, so nothing changes
  there. Not yet looked at on screen.
  ([#608](https://github.com/115dkk/EqualizerAPO-XT/pull/608))

## v2.95.0 — 2026-12-04

- **A final dither.** `Dither: TPDF auto` reduces the output to the PCM depth
  the device receives, with dither, after every other filter and on every
  output channel, wherever the line sits; the last `Dither:` line that applies
  wins. `NJAD` and `Naturalize` are ported from Airwindows (MIT), and
  Naturalize, which Airwindows ships at 24 bits only, also runs at 16 bits.
  `auto` follows the device's shared-mode format or the ASIO driver's sample
  type and does nothing on a device that takes float samples. On a 16-bit
  shared-mode device Windows already dithers when it converts the output, so
  the equalizer leaves it to Windows. Digital silence stays silent, so the
  dither does not keep a playback device running after playback stops. The
  Editor has a card for it; the analysis graph leaves it out
  ([#606](https://github.com/115dkk/EqualizerAPO-XT/pull/606),
  [#597](https://github.com/115dkk/EqualizerAPO-XT/issues/597)).

## v2.94.1 — 2026-12-04

- **Reverb tails no longer stop with the last application.** *Allow silent
  buffer modification* promises that delayed sound and reverb tails play out
  after the input goes silent, but on a playback device they stopped the
  moment the last program stopped playing: pausing a video cut an
  11-second convolution reverb off at once. Windows runs the equalizer only
  while some program plays on the device. The equalizer's background host
  process now keeps a silent stream running on such a device while other
  programs play there and until the output has gone quiet, at most 60
  seconds after the stop; the option's tooltip says so. The host also starts
  right after an update now. Before, the update ended it and it stayed off
  until the next logon, and Send receivers lost their keepalive with it. A
  tail made in the pre-mix stage still ends with its program. Measured on
  VB-CABLE in CI: without the host the tail stopped 0.35 s after the
  program did; with it the whole 6.5 s tail played. Not yet checked on a
  real playback device.
  ([#599](https://github.com/115dkk/EqualizerAPO-XT/pull/599))

## v2.94.0 — 2026-12-03

- **ASIO: an entry can loop its outputs back.** Measurement software such as
  REW times a measurement against a loopback, and with a DAC and a separate
  microphone there is no output to cable back into an input. **Loop back the
  outputs** in an ASIO entry's options adds one input per output
  (`Loopback Out 1` and so on) that carries what the output played, one
  buffer later and on the same clock. A choice that unfolds beside the box
  takes the application's own output (before the EQ, the default) or what
  the device was handed (after the EQ). While the entry
  converts the sample rate, the after-the-EQ inputs are silent. The
  configuration never sees these inputs. Checked with the test driver; not
  yet run with REW.
  ([#591](https://github.com/115dkk/EqualizerAPO-XT/pull/591))

## v2.93.0 — 2026-12-03

- **ASIO: a playback endpoint's entry can take its inputs from another
  device's microphone.** REW opens one ASIO driver for both directions, so a
  DAC without an ASIO driver and a USB measurement microphone could not be
  used together through the EQ. Under **Use in ASIO apps**, a playback
  endpoint now has an **Inputs** choice. The microphone's channels then
  appear as the entry's inputs, unprocessed and named after it
  (`UMIK-2 In 1`). Two devices run on two clocks: the playback device stays
  the clock, nothing is resampled, and a single sample of the microphone's
  audio is dropped or repeated whenever it drifts past a small margin.
  Before this the input ran dry or overflowed every so often and ruined a
  sweep. The inputs are silent for the first few tens of milliseconds of each
  start. When the microphone refuses the DAC's rate, the entry opens at a
  rate both accept. Checked in a simulation of clocks up to 200 ppm apart and
  on test endpoints; not checked with REW, a UMIK, or two real devices.
  ([#593](https://github.com/115dkk/EqualizerAPO-XT/pull/593))

## v2.92.0 — 2026-12-03

- **Editor: the two convolution options moved to the Settings menu.**
  **Ignore silence in convolution** and **Multi-core convolution processing**
  were under the Device Selector's troubleshooting options, although they
  apply to every device and have nothing to do with installing the APO on
  one. They are now check items in the Editor's **Settings** menu, under
  **Automatic updates**, and the Device Selector no longer shows them. The
  check marks show what the registry holds each time the menu opens. The
  values live in a key only administrators can write, so Windows asks for
  administrator approval each time one changes; a declined prompt changes
  nothing. The audio engine picks up a change without a restart, as before.
  Checked with unit tests and in the offscreen gallery; the approval prompt
  and the write were not tried on a desktop.
  ([#594](https://github.com/115dkk/EqualizerAPO-XT/pull/594))

## v2.91.3 — 2026-12-03

- **ASIO: an endpoint entry's channels carry their device's name.** The
  channels of an endpoint with **Use in ASIO apps** ticked were listed as
  `In 1`, `Out 1` and so on, so measurement software that recognises a
  microphone by its channel name found nothing there. They are now named
  after the adapter: `UMIK-2 In 1`, `TOPPING USB DAC Out 1`. A long name is
  shortened to the 31 characters ASIO allows without losing the direction or
  the number. REW is reported to apply a UMIK's calibration file from this
  name ([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575)); that
  was not checked with REW or a UMIK. Checked on a virtual cable.
  ([#590](https://github.com/115dkk/EqualizerAPO-XT/pull/590))

## v2.91.2 — 2026-12-03

- **Editor: a Send card's channel board scrolls sideways when it is wider
  than the card.** On a device with many channels, or with a line whose
  sources carry gains, the board was cut off at the card's right edge and its
  last columns or sources could not be reached; a 7.1.4 device in the Rack
  skin lost its TRR column. The board now scrolls sideways under the card's
  fields, as the MultiConvolution card's board does. A board that fits looks
  as before. A folded Send card no longer keeps the hidden board's width, so
  it no longer sticks out past the list. Checked in the offscreen gallery for
  all five skins at 760 px; not checked on a desktop at other display scales.
  ([#585](https://github.com/115dkk/EqualizerAPO-XT/pull/585))

## v2.91.1 — 2026-12-03

- **ASIO: a take recorded through an EqualizerAPO-XT ASIO entry lines up with
  playback when the configuration delays the sound.** The wrapper told the DAW
  its own buffer but not the fixed delay of filters such as a `Delay:` line, a
  linear-phase FIR or a plug-in that reports latency, so a take recorded
  against playback landed that many samples late. That delay is now part of
  the latency the DAW reads when it opens the stream, and a DAW that takes the
  `kAsioLatenciesChanged` message is told when a configuration change moves
  it. Checked with the test suites and the ASIO probe against the fake driver;
  not checked with a real DAW or audio interface.
  ([#584](https://github.com/115dkk/EqualizerAPO-XT/pull/584))
- **Convolution: an impulse response WAV written as a stream loads.** A
  program that writes a WAV before it knows its length leaves the data size at
  0xFFFFFFFF. Such a file was refused as above the sample limit, even when it
  was a few kilobytes. It is now read to the end of the file. A file that
  declares more audio than it holds for another reason, such as a copy cut off
  before its end, is still refused. ([#584](https://github.com/115dkk/EqualizerAPO-XT/pull/584))
- **The Device Selector takes Windows' shadow-stack protection.** On a CPU with
  Intel CET or AMD shadow stacks, a corrupted return address now ends the
  Device Selector, which runs as administrator, instead of running what it
  points to. Not checked on such a CPU. ([#584](https://github.com/115dkk/EqualizerAPO-XT/pull/584))

## v2.91.0 — 2026-12-02

- **The Editor, the Device Selector and the installers have their own icons.**
  The Editor showed a placeholder logo, the Device Selector Qt's stock settings
  icon, and the auto-detect installer a rotated stock graphics icon. The Editor,
  the auto-detect installer and the Velopack installer now carry the main logo,
  and the Device Selector has its own icon in the same style. Each icon has
  frames from 16 to 256 px, with the 16 and 24 px frames drawn for their size.
  Not checked on a Windows desktop at every display scale.
  ([#574](https://github.com/115dkk/EqualizerAPO-XT/pull/574))

## v2.90.2 — 2026-12-02

- **VST: a plug-in's panel is opened in one order, and the plug-in is told its
  sample rate even when no audio can be fed to the panel.** On a PC with no
  playback device, or with `EAPO_DISABLE_PANEL_FEED` set, a VST2 plug-in whose
  panel was opened was started without a sample rate or a block size. It is
  now prepared at 48000 Hz in that case. A panel opened in its own dialog now
  prepares the plug-in before it restores the saved state, as a panel embedded
  in a card already did. Checked with the two test plug-ins and, on CI, with
  the panels of two real plug-ins; not checked with other third-party plug-ins
  or on a PC without a playback device.
  ([#570](https://github.com/115dkk/EqualizerAPO-XT/pull/570))

## v2.90.1 — 2026-12-02

- **ASIO entry of an endpoint: a device that carries 24-bit samples in a
  32-bit word plays at its proper level.** The wrapper described such a
  device's samples to the application as sitting in the low bits of the word,
  while WASAPI keeps them in the high bits, so playback came out far too quiet
  and capture arrived wrong. The wrapper now announces the whole 32-bit word.
  The tests check this with a fake audio client; it was not checked on a real
  device of this kind.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Engine: a filter that fails to set up inside an included file no longer
  leaves half a configuration running.** The engine used to carry on with the
  lines it had read and replace the running configuration with them. The whole
  load is now undone and the configuration that was running stays, as it
  already did for a failure in the main file.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Engine: a configuration file that another program holds open no longer
  switches every filter off.** When the file existed but could not be opened,
  the engine published an empty configuration. It now keeps the one that is
  running. A file that is not there still means an empty configuration.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Engine: Windows initializing the APO again no longer waits on audio that
  is not running.** If the configuration had just been reloaded at that
  moment, initialization waited for the audio thread to take the new
  configuration, and that thread does not run during the call. A test
  reproduces the wait; it was not reproduced on a device.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Engine: GraphicEQ refuses gains outside -200 to 200 dB, and an IIR filter
  whose state runs away is reset before it reaches the output.** Either could
  put an infinite value into the output. A Send receiver that cannot attach no
  longer fails the whole load.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Editor: a line that failed says so in three more cases.** A filter whose
  setup threw, and an impulse response file that Convolution or
  MultiConvolution could not use, used to leave their row looking loaded.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **VST: a plug-in's faults and refusals stay with its own line.** A second
  instance of a plug-in that refuses to initialize is handled like the first:
  its line passes the signal through, where it used to reject the whole
  configuration or be reported as a crash. Restoring the saved parameters of a
  VST3 plug-in that has no controller no longer crashes, and neither does a
  block in a sample width the instance was not prepared for. A plug-in that
  faults when asked for its name, when its panel is set up, closed, scaled or
  idled, or when its state is read no longer ends the Editor.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **ASIO entry: values set by hand survive Apply.** Applying or reinstalling
  an endpoint's entry put `DeadlineUs`, `ReadyTimeoutMs` and `LingerMs` back
  to their defaults. They are kept now. The wrapper also reads the device's
  sample rate once when buffers are created: a rate that changed between its
  two reads could overrun the application's buffers.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Device Selector: the install check hears every device and survives one
  bad answer.** The check listened to one APO at a time and ended when one of
  them connected and sent nothing, and an answer that arrived while another
  was being read could be missed. It now keeps two listeners open and counts a
  bad answer instead of stopping. Closing the window while the audio service
  is restarting or a device is being reinstalled waits for that step instead
  of abandoning it after five seconds, and a registration left behind by a
  check that crashed is ignored by the APO after ten minutes. This was not run
  against the real audio service on a development PC; CI runs the headless
  check on its runners.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **The helper programs start on a PC whose desktop shell runs elevated.**
  With User Account Control switched off, or in the built-in Administrator
  account, starting the engine host and the other helpers with the shell's
  rights was refused. They now start with the shell's token. Not checked on
  such a PC.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **A vendor's APO chained under XT is released when Windows refuses the
  lock.** It stayed locked, and its effect was dropped at the next attempt.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Device Selector: a backup of the driver's chain that could not be written
  stops the change.** The device was changed anyway, with a backup file that
  was empty or cut short.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Setup: old downloads are removed.** `EqualizerAPO-XT-Setup.exe` left each
  installer it downloaded in the temporary folder. It now removes its own
  download folders that are older than a day.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))
- **Editor: three small fixes.** Opening a file that is already open under
  another spelling of its path (upper and lower case, slashes) switches to its
  tab instead of opening it twice. In the legacy editor, Normalize on an empty
  GraphicEQ curve does nothing, and an impulse response file without a sample
  rate shows 0 ms. A file check stuck on a folder that does not answer no
  longer holds up the device checks or the Editor's exit.
  ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568))

## v2.90.0 — 2026-12-01

- **Editor: Modern rows, a third way to show the filter list.** View >
  Interface now offers Modern cards, Modern rows and Legacy editor. In Modern
  rows every line is one row: its number, power switch, add, remove and
  edit-as-text stand at the left and its controls beside them, with no header
  strip above. All five skins draw rows. A filter that takes 131 to 143 px as
  a card takes 84 px as a row, and a 32-line test configuration is 3,501 to
  3,628 px tall as rows where it is 4,291 to 4,778 px as cards, depending on
  the skin. Modern cards and Modern rows each open a submenu of the skins, so
  choosing a skin chooses the presentation with it. Ctrl+Alt+1 to 5 switch
  skin within the current presentation.
  ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550))
- **Editor: a new installation opens in Modern rows with Studio Glass.** If
  you have run an earlier EqualizerAPO-XT Editor on this account, nothing
  changes: the Editor keeps Modern cards, or Legacy editor if that was your
  choice, until you choose rows in View > Interface.
  ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550))
- **Editor: lower buttons with an outline on all four sides, in every skin.**
  What Hardware Rack got in v2.86.1 now holds for the other four skins, in
  cards and rows: the buttons, selectors and chips of the filter list are
  26 px high in Studio Glass and Stock Flat and 24 px in Precision Minimal
  and Signal Matrix, with about half the room above and below their text,
  and an outline shows on all four sides in one colour, at rest where the
  skin gives the part an outline and under the pointer, when open and when
  focused. The number readouts of the Preamp, Delay and all-pass cards and
  the Send card's delay field look like the parametric filter's number
  field instead of standing out from it.
  ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550))
- **Editor, Signal Matrix: a filter card under a Channel line fits a 960 px
  window.** It scrolled sideways by a few pixels.
  ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550))
- **Editor, French: the Send row fits the list.** The label of the Send
  card's delay option is shorter (Retarder pour synchroniser), because it
  made the Send row scroll sideways in Modern rows.
  ([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550))

## v2.89.0 — 2026-12-01

- **Analysis graph: the readout keeps up with the pointer.** Every pointer
  move over the graph redrew the whole picture, and Hardware Rack and Studio
  Glass stroke the response several times for its glow. On a busy response at
  200% display scale one move took about 150 ms in Hardware Rack, so the
  cursor line and the reading trailed the pointer. While the pointer is over
  the graph, the picture under the pointer's marks is now kept and only the
  marks are redrawn: about 1 ms a move in the same window. The picture is
  still drawn once when the pointer arrives and once after the response
  changes. A picture that takes longer than a thirtieth of a second to draw
  no longer fades in under the pointer; it is lit at once.
  ([#565](https://github.com/115dkk/EqualizerAPO-XT/pull/565))
- **Analysis panel: the four fields are slim from the moment the window
  opens.** Source, Channel, Resolution and Position stood at the general field
  height (36 px in Hardware Rack) until the skin was switched once, because
  the slim rules written for them were not applied when the window opened.
  They are applied from the start now, the Resolution field is as tall as the
  selectors beside it in every skin, and in Hardware Rack the four fields are
  22 px, like the caps in the filter list. The readings under them show in
  their own type from the start as well.
  ([#565](https://github.com/115dkk/EqualizerAPO-XT/pull/565))
- **Analysis panel: as tall as its controls.** A blank band could stay under
  the controls. The panel grew by one row when Phase or Group delay brought
  the Include base delay option and kept that height afterwards, and its least
  height was a fixed 268 px whatever the controls needed. The least height is
  now what the controls need, the control column no longer stretches its frame
  over empty space, and a height dragged on top of the minimum is kept when
  the reading or the skin changes, and comes back when Fullscreen graph is
  switched off. The first time this version opens, a panel no taller than
  360 px is fitted to its controls once; a taller one keeps its height.
  ([#565](https://github.com/115dkk/EqualizerAPO-XT/pull/565))
- **Analysis panel: it stays in the window.** Pressing just under the line
  between the list and the panel, where the pointer already shows the resize
  arrows, dragged the panel out into a window of its own. The panel can no
  longer be moved or torn off by dragging. Position chooses where it sits, and
  that press now resizes it. A panel that an earlier version stored as a
  separate window comes back docked.
  ([#565](https://github.com/115dkk/EqualizerAPO-XT/pull/565))
- **Settings: Open configuration folder.** The configuration files live
  outside the program folder, so Open program folder did not lead to them.
  Both items are translated into Korean, German, French and Chinese; Open
  program folder was not translated before.
  ([#565](https://github.com/115dkk/EqualizerAPO-XT/pull/565))

## v2.88.1 — 2026-11-29

- **ASIO: with Allow resampling, an entry goes silent instead of playing at
  the wrong speed when the device's sample rate changes under it.** Until the
  application reopened the device, the entry kept converting for the old
  rate, so a change from 48 kHz to 96 kHz played the application's audio
  twice as fast and an octave high; an application that ignores reset
  requests heard it that way until it closed the device. The entry now stays
  silent in both directions until the application reopens it at the new
  rate. It also notices a driver that reports the new rate only with its
  buffers, without a rate notification, and the log names the rate the
  device reported. ([#558](https://github.com/115dkk/EqualizerAPO-XT/pull/558))

## v2.88.0 — 2026-11-29

- **ASIO: an endpoint's entry starts its sample position from zero each time
  the application starts the stream.** After the application stopped and
  started the device again without reopening it, the position carried on
  from the previous run, where the ASIO specification has it return to zero.
  An application that lines its timeline up with the position could place
  the restarted audio late. Driver entries were not affected; they report
  the driver's own position. Checked with a test endpoint.
  ([#557](https://github.com/115dkk/EqualizerAPO-XT/pull/557))

- **ASIO: resampling is an on/off option, Allow resampling, in the Device
  Selector.** The conversion added in v2.87.0 held the device at a rate given
  in hertz, set from a terminal or the registry only. It now keeps the device
  at the rate it is already set to (in the driver's control panel, or for an
  endpoint in Windows' default format) and converts whatever rate the
  application opens the entry at; the entry no longer changes the device's
  rate. An ASIO entry's troubleshooting options have an **Allow resampling**
  check box on its own line below **Use 64-bit float samples**, for a driver's entry and
  for an endpoint with **Use in ASIO apps** ticked. From a terminal it is
  `--asio-allow-resampling`, in the registry the entry's `AllowResampling`
  value; a record from v2.87.0 with a nonzero `DeviceSampleRate` reads as
  ticked. ([#557](https://github.com/115dkk/EqualizerAPO-XT/pull/557))

## v2.87.0 — 2026-11-29

- **ASIO: an entry can keep the device at one sample rate and convert the
  application's.** A player that follows each file's rate used to switch the
  device between 44.1 and 48 kHz, and a configuration built on 48 kHz
  impulse responses lost its convolution filters whenever a 44.1 kHz file
  played, because the engine refuses an impulse response at another rate.
  With the entry's new `DeviceSampleRate` setting the device stays at that
  rate, the application opens the entry at any rate that relates to it
  (44.1, 48, 88.2, 96, 176.4, 192 kHz and so on), and the engine always runs
  at the device's rate. The conversion is flat to 20 kHz and keeps
  everything above the lower Nyquist frequency at least 150 dB down. It adds
  2.4 ms in each direction for 44.1 kHz audio on a 48 kHz device, and on
  input one more application buffer; the entry reports both to the
  application. When the application uses the held rate, nothing changes.
  Set it with `DeviceSelector --install-endpoint {guid} --asio-entry
  --asio-device-rate 48000` or the entry's `DeviceSampleRate` registry
  value; the Device Selector has no check box for it yet. Checked with the
  test driver and a test endpoint; not yet run with a real device, DAW or
  player. Proposed in
  [#528](https://github.com/115dkk/EqualizerAPO-XT/issues/528).
  ([#556](https://github.com/115dkk/EqualizerAPO-XT/pull/556))

## v2.86.6 — 2026-11-29

- **Send: a receiving endpoint that resamples now starts, and keeps the
  latency the Send line asks for.** With **Resample received audio** on and
  the sender at another sample rate, the receiving endpoint could stay silent
  long after the sender had started, and once it played it was later than the
  Send line's `Latency` (by 5 to 10 ms on the timelines measured), so
  `Compensate` no longer lined the two endpoints up. The receiver emptied its
  queue whenever the queue was not yet full, which left it waiting for a read
  that happened to fall within a few microseconds of one of the sender's
  blocks. It also kept the number of queued frames steady, which depends on
  when in the sender's period it reads, instead of how far behind the sender
  it plays. It now starts at its first read and holds the latency itself, to
  within half a frame on steady timing. One thing to check in an existing
  setup: resampling needs a `Latency` of at least one block of each endpoint
  plus 4.4 ms (the filter's delay, and room for the drift correction to
  settle). A Send line without `Latency` is that 4.4 ms short when both
  endpoints have the same period; the receiving endpoint then plays that much
  later, and the log names the value to put on the line. Checked on
  the receiving code with explicit clock values; not run on two audio devices
  at different sample rates.
  ([#555](https://github.com/115dkk/EqualizerAPO-XT/pull/555))

## v2.86.5 — 2026-11-27

- **Editor: changing a control in zDolbi's panel no longer closes the
  Editor.** With the panel of zDolbi Surround Upmixer open, the Editor closed
  the moment a control was changed. Each time a plug-in reported an edit, the
  Editor read the plug-in's whole state on the spot; zDolbi reports its
  parameters again while its state is being read, so every read set off the
  next one until the Editor ran out of stack. The Editor now reads the state
  after the plug-in's call has returned, at most ten times a second, and what
  a plug-in reports while its state is being read no longer starts another
  read. Reproduced and checked with zDolbi's own panel in a test host on one
  PC, and with test plug-ins that behave the same way; the installed Editor on
  the PC where the crash was first seen has not been rechecked yet.
  ([#554](https://github.com/115dkk/EqualizerAPO-XT/pull/554))

## v2.86.4 — 2026-11-27

- **Editor, Stock Flat: a switched-off card dims its channel mapping too.**
  Switching off a MultiConvolution, Copy or Send card dimmed its header and
  selectors but left the channel mapping under them at full strength, so the
  card looked partly on. The mapping now fades with the rest of the card.
  ([#553](https://github.com/115dkk/EqualizerAPO-XT/pull/553))

## v2.86.3 — 2026-11-27

- **Editor: a line you did not change keeps its text.** Clicking into a text
  field of a card and leaving it, or pressing Enter in it, could rewrite the
  whole line in the Editor's own spelling although nothing was edited. A Send
  line's `Latency=20` became `Latency=20ms` with its keys in another order,
  `Filter 1:` lost its number, and the extra spaces after the colon of an
  Include, Convolution, VST or comment line were dropped. The Editor then
  asked whether to save changes that nobody had made. On a Send line it was
  worse: the line changed after the Editor had already found nothing to save,
  so the window closed without asking and the file no longer matched what the
  Editor had shown. A field now stores its line only when its text was
  edited. This covers the LATENCY field of Send, the three number fields of a
  parametric filter (on Enter), the note of a comment line, and the path
  field of Include, Convolution, MultiConvolution and VST.
  ([#549](https://github.com/115dkk/EqualizerAPO-XT/pull/549))

## v2.86.2 — 2026-11-27

- **Editor, French: a filter card no longer scrolls sideways.** In French
  the card of a parametric filter was wider than the filter list in every
  skin, because the names of the filter types were much longer than in the
  other languages. The types now go by their short names (Crête, Passe-bas,
  Plateau haut, Coupe-bande and so on), and the card fits.
  ([#548](https://github.com/115dkk/EqualizerAPO-XT/pull/548))

## v2.86.1 — 2026-11-27

- **Editor: the Hardware Rack skin's buttons show all four edges, and they
  are lower.** In the dark finish the outline of buttons, selectors and
  fields was almost the colour of the panel, so most of their edges did not
  show; in both finishes the buttons of the routing matrix were faint and a
  selected channel key lit only its bottom edge. Outlines now show on every
  side, also on the toolbar, in dialogs and in Device Selector, and a
  selected or focused button lights all four sides. Buttons inside the
  filter list are 22 px tall instead of 28 to 36 px, which makes every card
  a little shorter (a Send card by about 60 px). Moving through the list
  with the Tab key now shows which button has the focus.
  ([#547](https://github.com/115dkk/EqualizerAPO-XT/pull/547))

## v2.86.0 — 2026-11-26

- **Editor: the Legacy rows interface is now called Legacy editor.** View >
  Interface shows the new name. Nothing else about that interface changed,
  and whichever interface you were using stays selected after the update.
  The new name makes room for a third interface, Modern rows, which is in
  the works.
  ([#546](https://github.com/115dkk/EqualizerAPO-XT/pull/546))

## v2.85.2 — 2026-11-26

- **Editor: opening a plug-in's panel could freeze the Editor for good.**
  It happened with plug-ins built on the JUCE framework. Such a plug-in can
  only show its panel from the thread that first set it up, and the Editor's
  response analysis could get there before the plug-in's card did; the panel
  then waited for a thread that never answers. The Editor now sets up and
  tears down every plug-in instance on the thread its windows live on.
  ([#544](https://github.com/115dkk/EqualizerAPO-XT/pull/544))

## v2.85.1 — 2026-11-26

- **Editor: importing a VST3 plug-in folder (bundle) reported a missing file
  and left the Import button disabled.** Import now copies the whole bundle,
  including its resources. The Korean and Chinese import summaries also no
  longer display the total size as a file count.
  ([#542](https://github.com/115dkk/EqualizerAPO-XT/pull/542))

## v2.85.0 — 2026-11-26

- **Hardware Rack: a choice between two is a toggle switch.** The ORDER switch
  of the all-pass card, the Direction switch of the Hilbert card and the Mode
  switch of the Velvet card were a recessed bank of two machined keys, each
  with its own lamp, over a groove with a slide: a lot of metal for a choice
  between two. They are now one upright toggle switch with the two names
  printed beside it, one above the other. The lever's tip stands level with
  the chosen name, so it is plain which one is set, and clicking a name
  selects it. On the Hilbert card +90° is on top. The switch that picks among
  three readings in the analysis panel keeps its bank of keys.
  ([#538](https://github.com/115dkk/EqualizerAPO-XT/pull/538))

## v2.84.3 — 2026-11-26

- **Editor: the Hilbert card no longer has a GRAPH switch.** Like the
  all-pass card's, it did not change the filter: it asked the analysis panel
  to show phase or group delay, and the panel has that switch itself. In every
  skin the card keeps its Direction switch, its readouts and its channel lists.
  ([#540](https://github.com/115dkk/EqualizerAPO-XT/pull/540))

## v2.84.2 — 2026-11-26

- **Editor: rebuilding the filter list is about a quarter faster, and the
  Editor's log no longer gets a line for every filter.** Each time the list
  was rebuilt (a skin switch, an undo, opening a file) every filter line was
  parsed again on the window's own thread to decide which card it gets, and
  each parse appended a trace line to `Editor.log`, opening and closing the
  file for it. On a 240-line configuration one rebuild took 2.5 s and now
  takes 1.9 s (medians on one development machine). The engine still writes
  the same trace lines when it builds its filters.
  ([#541](https://github.com/115dkk/EqualizerAPO-XT/pull/541))

## v2.84.1 — 2026-11-26

- **Editor: the all-pass card no longer shows a MAGNITUDE figure or a GRAPH
  switch.** Under MAGNITUDE the card printed `0.0 dB`, which said only that an
  all-pass does not change the level, and the card's tooltip says that. The
  Phase / Group delay switch turned the analysis graph to that reading, and
  the analysis panel has the same switch. Both are gone in every skin, so the
  card is the two knobs and the ORDER switch. In the Hardware Rack skin the
  figure had also been lit green on the bare panel, which was a glaring green
  on the cream finish.
  ([#536](https://github.com/115dkk/EqualizerAPO-XT/pull/536))


## v2.84.0 — 2026-11-26

- **Editor: the Subwoofer Routing card is one line, like the Include,
  Convolution and VST cards.** The card had a layout of its own in every skin:
  two very large buttons with icons nobody could read (in Stock Flat and Signal
  Matrix the buttons were the icons alone), a row of instruments, and
  placeholder values when the profile could not be loaded. It now uses the
  reference card the other three use. It shows the profile's name, four facts
  about what the line does to the sound (speaker layout, crossover frequency,
  the LFE channel's gain, the headroom trim) and two worded buttons, **Open
  editor** and **Preset**. The card is 15 to 151 px lower, depending on the
  skin. A line that links a profile file also has a folder button to pick the
  file, and when that file is missing the button becomes **Locate...**; until
  now a broken link could not be repaired on the card, only replaced by a
  preset. While there is no profile to edit, **Open editor** is switched off
  and its tooltip says why (it used to do nothing when clicked). The card's
  words are translated into Korean, German, French and Chinese for the first
  time.
  ([#539](https://github.com/115dkk/EqualizerAPO-XT/pull/539))

## v2.83.1 — 2026-11-26

- **Editor: buttons that show only an icon or a sign have a name for screen
  readers.** Qt gives a screen reader a button's text as its name. A card's
  fold arrow was therefore named `v` or `>` and its add button `+`, and the
  power switch, the raw command button, the file buttons of the Include,
  Convolution and VST cards, the five tool buttons of the GraphicEQ card, the
  title bar's maximize button and the close button of a notice had no name
  at all. The fold arrow of the channel mapping section added in v2.83.0 had
  the same gap. Each of these buttons now has the sentence of its tooltip as
  its name (for example **Collapse channel mapping**), in the language the
  Editor runs in. Nothing on screen changes. This was checked through Qt's
  accessibility interface, not by listening to a screen reader. Buttons that
  have no tooltip (the title bar's minimize and close buttons, the `...` menu
  of the VST card) and the buttons of the Legacy rows view are as they were.
  ([#535](https://github.com/115dkk/EqualizerAPO-XT/pull/535))

## v2.83.0 — 2026-11-26

- **Editor: the channel mapping of a Send or MultiConvolution card folds down
  to one line.** These two cards carry a routing board under their own
  controls, which made them the tallest cards of most configurations. A fold
  arrow, the same `v` a card's head has, now stands before the **Channel
  mapping** caption (a Send card gains that caption). Click the arrow or the
  caption and the board goes away; the caption's line then shows the routing
  as the configuration line writes it (`L=L+0.5*R R=R`). A routing longer than
  the card ends in an ellipsis and its tooltip has the whole text. The section
  is open unless you fold it, and a fold you chose is remembered for that row,
  also when the file is opened again. Folding does not change the line and
  does not mark the file as edited. In the Hardware Rack skin a folded Send
  card is 191 px tall (387 px open) and a folded MultiConvolution card 159 px
  (353 px open). An open Send card is one caption row taller than before.
  ([#533](https://github.com/115dkk/EqualizerAPO-XT/pull/533),
  [#491](https://github.com/115dkk/EqualizerAPO-XT/issues/491))
- **Fixed: in the Signal Matrix and Precision Minimal skins a Copy card did
  not grow when its hidden channels were shown.** After `+N CH` the new rows
  were cut off at the card's old height, and the control that folds them
  again was among what was cut off. A MultiConvolution card on a surround
  device was also a scroll bar's height taller than its content. Both came
  from the same missed size update and are fixed together.
  ([#533](https://github.com/115dkk/EqualizerAPO-XT/pull/533))

## v2.82.1 — 2026-11-26

- **Hardware Rack: every button, chip and field is outlined on all four
  sides.** On the light finish the top edge of most controls (toolbar buttons,
  selectors, device and channel chips, check boxes) had the colour of the
  panel, so they looked cut off at the top, and text fields looked cut off at
  the bottom. A control under the pointer, or latched, was lit on three sides
  only. This had been fixed for the LOCATE cap alone. The whole sheet has now
  been checked, and 84 rules (54 on the light finish, 30 on the dark one) were
  changed so that an edge has one colour all the way round. A raised cap and a
  latched one still differ by the direction of the face's gradient and by the
  label's 1 px shift. On the light finish a capture well that is not latched
  has a darker outline than a playback cap, and lights up like the others
  when it is latched. The lamp line under a latched channel key and the bar on
  a latched stage key are lamps, not outlines, and stay on one side. The
  Device Selector uses the same sheet and changes with it.
  ([#534](https://github.com/115dkk/EqualizerAPO-XT/pull/534))

## v2.82.0 — 2026-11-25

- **Device Selector: an ASIO entry's options include "Use 64-bit float
  samples".** v2.81.0 let an entry report 64-bit float to the application,
  but the option could only be set from a terminal or in the registry. It is
  now a checkbox beside the entry's other options: on an ASIO driver's page,
  and under **Use in ASIO apps** for an endpoint. It stays off until ticked,
  because not every application can use a 64-bit float device: read from
  their sources, the ASIO code of JUCE has no conversion for one and NAudio
  refuses to open one. Turn it off again if the application cannot open the
  device, stays silent or the sound is wrong. Two title bar tooltips that were missing from the Device
  Selector's translations, Restore and Maximize, are filled in as well.
  ([#531](https://github.com/115dkk/EqualizerAPO-XT/pull/531),
  [#528](https://github.com/115dkk/EqualizerAPO-XT/issues/528))

## v2.81.0 — 2026-11-25

- **ASIO: samples stay 64-bit float between the driver and the equalizer, and
  an application can hand over 64-bit float buffers.** The wrapper converted
  every buffer to 32-bit float on its way to the engine host and back,
  although the equalizer computes in 64-bit float. A device that takes 32-bit
  integers therefore lost its lowest 8 bits through an `(EQ APO XT)` entry,
  even with no filter active, and a 64-bit float device was rounded to 32-bit
  float. The wrapper, the shared memory between it and the engine host, and
  the host's call into the equalizer now all carry 64-bit float, so the device
  receives what the filters computed, rounded once to its own format. An entry
  can also report 64-bit float samples (`ASIOSTFloat64LSB`) on every channel
  while the device keeps its format; an application that mixes in 64-bit float
  then sends its buffers unconverted. This is off by default, because how each
  application handles a 64-bit float driver has not been tested. Until the
  Device Selector has a checkbox for it, turn it on with `DeviceSelector
  --install-endpoint {guid} --asio-entry --asio-float64` for an endpoint's
  entry, or with the `Float64Samples` value of the entry's record. An
  application that still holds the previous driver after the update is told
  that the driver and the engine host are different versions; restarting
  the application fixes it. CI compares the stream with the equalizer's own 64-bit
  output bit for bit. The option has not yet been run under a DAW or player
  that outputs 64-bit float
  ([docs/features/asio.md](docs/features/asio.md#sample-precision-and-64-bit-float)).
  ([#530](https://github.com/115dkk/EqualizerAPO-XT/pull/530),
  [#528](https://github.com/115dkk/EqualizerAPO-XT/issues/528))

## v2.80.1 — 2026-11-25

- **Log lines written at the same moment by two threads are no longer lost.**
  The log opened its file for each line without sharing it, so a line written
  while another thread had the file open was dropped. In the audio service the
  two processing stages of one device reload the configuration at the same
  moment, and about a third of the block timing lines added in v2.80.0 went
  missing, along with some configuration loading lines. Lines are now written
  one at a time, and a line that finds another program writing the same file
  waits briefly instead of being dropped.
  ([#529](https://github.com/115dkk/EqualizerAPO-XT/pull/529))

## v2.80.0 — 2026-11-25

- **The audio service logs audio blocks that took longer than the audio they
  carry.** Nothing measured how long the equalizer took per block in the audio
  service, so an occasional one-buffer slip in a loopback recording could not
  be traced to it or ruled out. The APO now times every block. When the
  configuration is reloaded and when a stream stops, it logs how many blocks
  took longer to process than the audio they carry, and how many began more
  than 1.5 block lengths after the previous one, with the longest of each. The
  line appears when a block took longer than its audio, or always with tracing
  on: some audio engines hand over two blocks at once every other period, so
  late starts alone are common and lose nothing. The audio is not changed. ([#526](https://github.com/115dkk/EqualizerAPO-XT/pull/526))

## v2.79.1 — 2026-11-24

- **A VST plug-in's channel fill reaches channels that no `Channel:` line
  selected.** A `VSTPlugin:` line with `InputChannels` or `OutputChannels`
  could only name channels selected at that line. A device that reports no
  channel layout (Benchmark treats every device this way, and #519 saw the
  same on a 16-channel virtual cable) names its channels `1`, `2`, ..., so a
  configuration makes `L` and `R` with `Copy:`, which does not select what it
  creates. A fill naming them turned the plug-in off, and the log blamed a
  channel "this device does not have". A name in a fill now reaches every
  channel the device or an earlier line has, selected or not. Channel numbers
  in a fill still count the selected channels, a side without a fill still
  uses the first selected channels, and lines that already worked give the
  same output. When a fill names a channel that exists nowhere, the log names
  it. The Editor no longer shows such a name in the danger color.
  ([#525](https://github.com/115dkk/EqualizerAPO-XT/pull/525))

## v2.79.0 — 2026-11-24

- **Benchmark can write 24-bit PCM and 32-bit float files, and writes the
  whole input.** Benchmark always wrote 16-bit PCM, so an impulse response
  rendered through it lost everything below about -96 dB and could not be
  loaded back as an exact filter. `--format pcm24` and `--format float32`
  now write 24-bit PCM or the engine's 32-bit float samples unchanged; 16-bit
  stays the default. Benchmark also dropped the frames after the last whole
  batch (up to 1.4 s at 48 kHz with the default batch of 65536 frames) and
  refused inputs shorter than one batch. Those frames are now processed and
  written, and only left out of the timings. In 16- and 24-bit files, samples
  above full scale are clipped instead of being written with the opposite
  sign. ([#524](https://github.com/115dkk/EqualizerAPO-XT/pull/524))

## v2.78.1 — 2026-11-23

- **The Device Selector's windows wear the skin's title bar.** The device
  list and the installation check had the plain Windows title bar, while the
  Editor's dialogs in the same skin had the skin's own. They now have the
  same caption as those dialogs: the skin's strip with the window title and a
  close button. They keep the Windows title bar in the heritage look and when
  View > Interface > Native title bar is on in the Editor. Dragging, snapping
  and resizing by hand were not tried on these two windows; the frame code
  is the one the Editor's dialogs already use.
  ([#523](https://github.com/115dkk/EqualizerAPO-XT/pull/523))
- **Tooltips are set in the skin's typeface.** Tooltips were in the system
  message font, Malgun Gothic at 9 pt on a Korean Windows, which the Device
  Selector drew bold. They now use the skin's face, size and weight, in the
  Editor and the Device Selector.
  ([#523](https://github.com/115dkk/EqualizerAPO-XT/pull/523))

## v2.78.0 — 2026-11-22

- **A VST3 plugin can be given a 13.1 output bus.** `VSTPlugin:` accepts
  `Output 13.1` (and `Input 13.1`): the 7.1 floor, the top centre, and five
  heights around it, 14 channels named
  `L R C LFE RL RR SL SR TC TFL TFC TFR TRL TRR`. Until now the widest layout
  was 7.1.4, and a plugin whose main bus is wider could not be asked for it;
  a `VSTPlugin:` line that listed 14 output channels without a layout did not
  run the plugin at all. zAuro Pro's largest layouts (7.1.6 and 7.4.6 in its
  own menu) use this bus, in a spelling with the rear pair last, and the
  channels are put in the order above either way. Checked with zAuro Pro
  0.4.1 through Benchmark. The three extra LFE buses of its 7.4.6 layout are
  not read; only the main bus is.
  ([#520](https://github.com/115dkk/EqualizerAPO-XT/pull/520))

## v2.77.0 — 2026-11-21

- **Benchmark prints the delay a configuration adds.** After a run it prints
  `Real latency: <n> samples (<ms> ms)`, and with `-v` one value per output
  channel. This is the delay the filters add as a fixed number of samples: a
  `Delay:` line, the latency a VST plugin reports, the 512 samples of `Hilbert:`,
  Send's compensation, and path delays in subwoofer routing. A convolution adds
  none. Delay that belongs to a filter's own response (a linear-phase impulse
  response, the group delay of an equalizer band) is not counted. The engine
  works the figure out once when it loads a configuration. What the APO reports
  to Windows is unchanged.
  ([#515](https://github.com/115dkk/EqualizerAPO-XT/pull/515))

## v2.76.0 — 2026-11-21

- **Multi-core convolution uses as many cores as make the sound finish sooner.**
  It woke at most seven helper threads whatever the processor. The limit is now
  the processor itself (one fewer than its logical cores), and the engine
  decides how many to wake by measuring: it tries one more or one fewer for a
  few seconds and keeps the change only when each block of audio was processed
  faster, or no slower with one thread fewer. A heavy convolution on a
  many-core processor gets more threads; a convolution that seven threads did
  not speed up gets fewer, which leaves those cores to other programs. The
  sound and the latency are unchanged. On the 16-thread test machine a
  22-channel room response settled at four to six helper threads and took the
  same time per block as with seven or fifteen. It has not been measured on a
  processor with more cores, and not inside the Windows audio service.
  ([#514](https://github.com/115dkk/EqualizerAPO-XT/pull/514))

## v2.75.0 — 2026-11-21

- **The VST card's channel fill is one section below the card's body.** The
  slots that say which channel goes into and comes out of a plugin were two
  rows, one above the card's body and one below it, with the slot names shown
  twice. They are now one section at the bottom of the card: an input row and
  an output row, with the slot names shown once between them when both sides
  use the same layout and once per row when they differ. The fold control is
  part of that section in every skin. In Stock Flat the section has a heading
  and a one-line hint, each slot's name sits above its box, and a slot that is
  left silent or discarded shows the word instead of a dash.
  ([#513](https://github.com/115dkk/EqualizerAPO-XT/pull/513))

## v2.74.0 — 2026-11-21

- **Hardware Rack: the VST card says its format once, on a readout.** The card
  named VST three times: the engraving on the left ear, the title, and the
  brass plate on the right that carried `VST3` or `VST2`. The plate is gone. A
  small display at the start of the card's body now shows `VST3 MODULE` or
  `VST2 MODULE` (`VST MODULE` until a plugin has loaded), and `NOT FOUND` when
  the file is missing. The plugin's name follows it on the same line, and the
  ear engraving reads `PLUGIN`. Two flaws on the same card are fixed as well.
  The LOCATE button shown for a missing file was outlined on three sides only;
  it is outlined on all four, in bronze on the dark finish. Warning text on
  the light finish (for example the note that a module loaded as VST2) was
  printed in a pale orange that was hard to read on the cream panel; it is
  now a dark amber.
  ([#511](https://github.com/115dkk/EqualizerAPO-XT/pull/511))

## v2.73.0 — 2026-11-21

- **The file dialog opens Explorer's right-click menu, and can be the Windows
  dialog.** Right-clicking a file, a folder or empty space in the Editor's file
  dialog used to open a short menu of Qt's own. It now opens the same menu
  Explorer shows, so entries added by other programs (file search tools,
  archivers) and Properties work there. Rename is left out, because the dialog
  has no place to type the new name. The "new folder" button next to "parent
  folder" is gone; it was pressed by mistake more often than on purpose, and
  New > Folder is still in the right-click menu of the empty space. Settings >
  Interface has a new "Windows file dialog" option, off by default, that makes
  every file dialog the Windows one. With it on, pick a VST3 bundle by opening
  the bundle folder and choosing the module inside `Contents`; the Editor
  stores the bundle.
  ([#510](https://github.com/115dkk/EqualizerAPO-XT/pull/510))
- **Folders left behind by an update are removed.** After an update, a copy of
  the previous version could stay on disk: about 70 MB under
  `packages\VelopackTemp` in the install folder, or, after running Setup over
  an existing installation, a whole copy next to it in `%LOCALAPPDATA%` named
  like `EqualizerAPO-XT-x64-avx2_` plus 16 random characters. Windows' audio
  service still had the previous `EqualizerAPO.dll` open, and the updater
  stopped deleting at that file. The Editor now removes these folders when it
  starts, in the background. Copies left by earlier updates are removed too. A
  file that is still open stays until a later start.
  ([#510](https://github.com/115dkk/EqualizerAPO-XT/pull/510))

## v2.72.0 — 2026-11-20

- **Height channels have names.** On a playback device with height speakers
  (a 7.1.4 device, for example), the four height channels were listed as `9`
  to `12` in the Editor and could only be selected by number. They are now
  `TFL`, `TFR`, `TRL` and `TRR` (top front and top rear, left and right), and
  `TC`, `TFC` and `TRC` for the centre heights Windows defines. Configs that
  select these channels by number keep working, and so does a Subwoofer
  Routing setup saved while they were numbers. A line that used one of these
  names for a new channel of its own (a `Copy` target named `TFL`, say) now
  reaches the device's real height speaker instead. `VSTPlugin` with `Auto`
  layouts now recognises a 7.1.4 device by its channel names. Windows has no
  speaker position for the middle height pair of a 7.1.6 system, so those
  channels still show as numbers.
  ([#506](https://github.com/115dkk/EqualizerAPO-XT/pull/506))

## v2.71.2 — 2026-11-20

- **A tall MultiConvolution or Copy row no longer scrolls inside its card,
  and a wide routing grid can be scrolled sideways.** A row whose channel
  mapping grew past 600 px (the mapping opened over a 7.1.4 device, for
  example) was cut off there and moved under the mouse wheel inside the card,
  with no scroll bar to say so. The row is now as tall as its content. In the
  Hardware Rack and Signal Matrix skins, a grid with more columns than the
  card has room for (an impulse response file with many channels) was cut off
  at the card's edge; it now has a scroll bar under the grid, and Shift with
  the mouse wheel moves it.
  ([#505](https://github.com/115dkk/EqualizerAPO-XT/pull/505))

## v2.71.1 — 2026-11-20

- **The Stock Flat skin is stored under its own name.** The skin renamed in
  v2.71.0 was still saved as `soft`. It is now saved as `flat`, and a setting
  that still says `soft` opens Stock Flat as before. Nothing looks different.
  The HTML design system copy under `docs/design-system`, which had fallen
  behind the app in all five skins, was removed; the skin constitutions in
  `docs/skins` are the reference.
  ([#504](https://github.com/115dkk/EqualizerAPO-XT/pull/504))

## v2.71.0 — 2026-11-20

- **The Soft Lab skin is now called Stock Flat.** The name follows what the
  skin became in v2.70.0: the stock parts of an ordinary desktop app. If you
  were using Soft Lab, the Editor opens with Stock Flat after the update;
  nothing has to be chosen again.
  ([#503](https://github.com/115dkk/EqualizerAPO-XT/pull/503))

- **The installation check says what went wrong.** The window that opens
  after OK in the Device Selector used to show a red mark and "Problems were
  detected for 1 device" and nothing else. It now says in one sentence where
  the check stands, shows each device on the row it has in the Device
  Selector with the result in place of the install state, and, for every
  problem, says what happened and what to do about it, with the message
  Windows gave. A change Windows refused is reported in the same window
  instead of an error box per device. The check can be stopped with a Stop
  button, which also takes the APO off the devices it was installed on a
  moment ago, and its line-by-line record is folded away until it is opened.
  When something went wrong, a Reinstall button installs the APO again on
  the devices that had a problem, tries the refused changes again and runs
  the check once more. The
  window follows the active skin. The recommended actions (updating the
  driver, closing programs that manage audio devices) have not been verified
  on machines that show these problems.
  ([#503](https://github.com/115dkk/EqualizerAPO-XT/pull/503))

## v2.70.0 — 2026-11-20

- **The Soft skin looks like an ordinary desktop app.** The pastel colours,
  shadows and per-channel colours are gone. Cards are white boxes with a thin
  border, the light theme uses one ink accent and the dark theme one blue, and
  green, orange and red appear only on status lamps and warnings. The command
  picker, menus, file dialog, analysis graph and Device Selector follow the
  same rules, and the layout of the Editor is unchanged. A level above 0 dB is
  drawn in red in the analysis graph, a VST2 plug-in no longer shows a bus
  layout row it cannot use, and a line that is no command says that it is not
  applied to the audio.
  ([#500](https://github.com/115dkk/EqualizerAPO-XT/pull/500))

## v2.69.2 — 2026-11-20

- **Device Selector: checked boxes show their check mark.** In the Studio,
  Minimal, Rack and Matrix skins a checked box was a filled square with no
  mark, so a checked and an unchecked box differed by colour alone. The
  images were missing from the Device Selector's files.
  ([#501](https://github.com/115dkk/EqualizerAPO-XT/pull/501))

## v2.69.1 — 2026-11-20

- **Korean: the command picker names New channel and Send in Korean.** The
  list showed the English keywords while the cards were titled in Korean. The
  two warnings on the New channel card were reworded to say that the line is
  not applied to the audio.
  ([#499](https://github.com/115dkk/EqualizerAPO-XT/pull/499))

## v2.69.0 — 2026-11-19

- **Convolution and MultiConvolution use several CPU cores.** The convolver
  units of one filter (one per channel in Convolution, one per mapping in
  MultiConvolution) used to run one after another on the audio thread, so a
  long impulse response on many channels loaded a single core. They now run
  on several cores within the same block. The sound is bit-identical and no
  latency is added. On the maintainer's 22-unit, 2-second BRIR configuration
  the typical block time fell by about 30% at 480 frames and about 50% at 64
  frames; the worst-case block time did not measurably improve. Short impulse
  responses are still processed on one core, where splitting costs more than
  it saves. The Device Selector has a new troubleshooting option,
  **Multi-core convolution processing** (on by default, next to "Ignore
  silence in convolution"), to turn this off if it causes dropouts. Not yet
  measured inside the Windows audio service with several endpoints playing
  at once.
  ([#497](https://github.com/115dkk/EqualizerAPO-XT/pull/497))

## v2.68.1 — 2026-11-19

- **A plug-in that overflows its stack no longer takes the audio engine down
  on CPUs with AVX-512.** The guard around plug-in calls catches a stack
  overflow and passes the audio through, but Windows needs room on the same
  stack to report the overflow first, and on CPUs with AVX-512 (or AMX) state
  the default room is too small: the process was terminated before the guard
  ran. Threads that call plug-ins now reserve that room in advance. This was
  found through a test that crashed on some CI machines and never on others;
  it has not been reproduced on an AVX-512 PC of our own.
  ([#496](https://github.com/115dkk/EqualizerAPO-XT/pull/496))

## v2.68.0 — 2026-11-19

- **Send works between endpoints at different sample rates, as an option.** A
  `Send:` line used to be refused when the receiving endpoint ran at another
  sample rate than the sender. The Device Selector now shows **Resample
  received audio** to the right of **Send** while Send is ticked on a playback
  endpoint. With it on, the receiving endpoint converts what it is sent to its
  own sample rate and keeps the two devices' clocks aligned. It runs only when
  the rates differ: at equal rates the audio passes through unchanged, as
  before. It is off by default because converting uses CPU, adds about 1 ms of
  latency, and the result is no longer bit-identical to what was sent. The
  resampler and its drift controller were adapted from weirdsoup's Custom
  Audio Manager.
  ([#494](https://github.com/115dkk/EqualizerAPO-XT/pull/494))

## v2.67.0 — 2026-11-19

- **A plug-in panel that crashed the Editor is not reopened on its own.** If
  the Editor closed unexpectedly while a plug-in's panel was open, the next
  start reopened the same embedded panel and could crash again. The panel now
  stays closed once, and the card says why; opening it from the card works as
  before.
- **ASIO apps on the WASAPI-exclusive entry: capture slips are counted.**
  Frames the device dropped or delivered twice on the capture side are now
  counted and reported with the stream statistics. Audio is unchanged.
- A new test checks that the audio path does not allocate memory while it
  processes. These three are adapted from weirdsoup's Custom Audio Manager
  (MIT).
  ([#493](https://github.com/115dkk/EqualizerAPO-XT/pull/493))

## v2.66.0 — 2026-11-19

- **Silence at the end of an impulse response no longer costs processing.**
  Convolution and MultiConvolution now drop the silent tail of an impulse
  response when they load it (every channel more than 140 dB below the
  file's peak). A file with seconds of digital silence after the response,
  such as a 6.7-second BRIR that falls silent after 1.8 seconds, used to cost
  as much as if the whole length were sound and could cause dropouts on its
  own. Silence at the start is kept, so timing does not change. The new
  **Ignore silence in convolution** option under Device Selector's
  troubleshooting options is on by default; untick it to process files
  exactly as they are.
  ([#487](https://github.com/115dkk/EqualizerAPO-XT/pull/487))

## v2.65.9 — 2026-11-19

- **A VST plug-in that outputs NaN or infinity no longer takes the rest of the
  sound with it.** Such samples spread through every filter after the plug-in
  and reached the device as silence or full-scale noise until the
  configuration reloaded. The plug-in is now bypassed from that block on
  (audio passes through unchanged) and the log says so once.
- **Plug-ins whose latency depends on their saved state are compensated
  correctly.** The latency was read before the plug-in's state was loaded
  and processing started, so a plug-in that reports a different latency
  afterwards left the channels it does not process misaligned with the ones
  it does. The latency is now read again after activation.
  Both changes are adapted from weirdsoup's Custom Audio Manager (MIT).
  ([#492](https://github.com/115dkk/EqualizerAPO-XT/pull/492))

## v2.65.8 — 2026-11-19

- **A misbehaving VST plug-in can no longer upset the filters after it or
  crash audio on its second fault.** A plug-in that changed the processor's
  floating-point settings (denormal handling, rounding, or which arithmetic
  errors stop the program) left them changed for every filter after it in the
  same block; if it enabled arithmetic exceptions, a later filter could crash
  audiodg. The engine now puts its own settings back after every plug-in
  call. A plug-in that overflowed its stack was already caught, but only
  once per thread: the second overflow ended the process. The stack guard is
  now re-armed after each caught overflow. The same protection covers the
  Editor's plug-in panels.
  ([#489](https://github.com/115dkk/EqualizerAPO-XT/pull/489))

## v2.65.7 — 2026-11-18

- **Legacy Rows stays readable when Windows is in dark mode.** With Windows
  set to dark mode, the Legacy Rows interface drew white text on its light
  rows and menus. Legacy Rows now always uses its classic light colours,
  whatever the Windows colour mode is. A `QT_QPA_PLATFORM` value set
  outside the Editor still takes precedence.
  ([#490](https://github.com/115dkk/EqualizerAPO-XT/pull/490))

## v2.65.6 — 2026-11-18

- **Keyboard focus no longer draws a box around a box.** Switches such as the
  analysis graph's Mag / Phase / GD selector, knobs, Graphic EQ points and the
  Add filter row drew an extra frame, ring, halo or bracket around themselves
  when they had the focus, and a click gives them the focus, so the extra box
  was up right after every use. In every skin the focus now colours a border
  the control already has: on a switch, the selected key's own edge.
  ([#486](https://github.com/115dkk/EqualizerAPO-XT/pull/486))

## v2.65.5 — 2026-11-18

- **An untouched VST3 panel with Auto Apply no longer keeps marking the
  configuration as modified.** Some VST3 plug-ins report themselves dirty,
  move a read-only meter, or write slightly different state bytes on every
  read while nobody touches them. Each of these stored the plug-in line
  again, so the `*` kept coming and going and audiodg kept rereading the
  configuration. Only a changed writable parameter, or a state change after
  a real parameter edit, is stored now. Other state changes are kept when the
  dialog's OK is pressed or the embedded panel is closed.
  ([#488](https://github.com/115dkk/EqualizerAPO-XT/pull/488))

## v2.65.4 — 2026-11-18

- **Long impulse responses no longer cause dropouts.** A Convolution or
  MultiConvolution with long impulse responses (for example a 2-second,
  22-track BRIR) reprocessed the whole response on every 10 ms audio block,
  and on a heavy configuration some blocks ran past their deadline, which is
  heard as short gaps or clicks. The beginning of the response is now
  processed as before and the rest in larger pieces whose work is spread over
  the following blocks, without added latency. On that BRIR with the zAuro
  upmixer in front, the average time per block fell from 8.0 ms to 1.9 ms and
  no block went over 10 ms in a 60-second test, where 10.6% did before.
  Impulse responses up to eight blocks long (80 ms with a 10 ms block) are
  processed exactly as before.
  This was measured offline; it was not tried inside the Windows audio service.
  ([#483](https://github.com/115dkk/EqualizerAPO-XT/pull/483))

## v2.65.3 — 2026-11-18

- **Audio software from other vendors keeps working after an update.** An
  update stops the Windows audio services so the new engine can load, and
  with them any service that depends on them, such as those of SteelSeries
  Sonar or ASUS Sonic Studio. The previous version's half of the update did
  not tell the new version which services it had stopped, so those services
  stayed stopped until a reboot. The update now starts every stopped audio
  service that is set to start automatically. A service that starts only on
  demand is not covered, and this was not tried with those products.
  ([#478](https://github.com/115dkk/EqualizerAPO-XT/issues/478), [#481](https://github.com/115dkk/EqualizerAPO-XT/pull/481))

## v2.65.1 — 2026-11-18

- **A file named by an enabled `Include:` line can be saved again.** Saving
  such a file from its own Editor tab failed with "Access is denied" when the
  file sat in the configuration folder and the included file set up something
  slow, such as a VST plug-in. The save itself made the audio engine reload,
  and the engine kept the included file open until every filter in it was
  ready, which took longer than the Editor waits. The engine now closes the
  file as soon as it has read it.
  ([#477](https://github.com/115dkk/EqualizerAPO-XT/issues/477), [#479](https://github.com/115dkk/EqualizerAPO-XT/pull/479))

- **VST3 plug-ins such as LoudMax process audio again.** Since v2.24.0 a
  VST3 plug-in that answers the "start processing" call with "not
  implemented" was treated as having refused to start, and its audio was
  passed through untouched while its card and panel looked normal. That
  answer is what the VST3 SDK's own base class gives, so it is common;
  LoudMax VST3 1.47 is one such plug-in. The engine now treats it as started.
  ([#478](https://github.com/115dkk/EqualizerAPO-XT/issues/478), [#480](https://github.com/115dkk/EqualizerAPO-XT/pull/480))

## v2.65.0 — 2026-11-18

- **The Editor says when Windows audio is still running the previous engine,
  and a Troubleshooting menu collects the fixes.** After an update Windows
  audio can keep the old engine loaded, and nothing showed it. At startup the
  Editor now compares the running engine's version with the installed one and,
  if they differ, asks whether to restart Windows audio (sound stops for a few
  seconds; Windows asks for administrator approval). The new Troubleshooting
  menu has the same restart, "Check for updates" and "Report a problem", and
  Settings gains "Automatic updates" (on by default) to turn the background
  update check off. An engine from before this version does not report its
  version, so the question first appears with the update after this one. The
  restart itself was not tried on a real PC.
  ([#475](https://github.com/115dkk/EqualizerAPO-XT/pull/475))

## v2.64.1 — 2026-11-18

- **The audio engine no longer keeps running the previous version after an
  update.** Windows audio could keep the old engine loaded after the Editor
  updated itself, so the new version only took effect after a reboot or a
  manual restart of the audio services. The update now restarts
  AudioEndpointBuilder together with the Windows audio service, which makes
  Windows load the new engine. Sound stops for a few seconds during an update,
  as before. Not yet observed on a real update.
  ([#474](https://github.com/115dkk/EqualizerAPO-XT/pull/474))

## v2.64.0 — 2026-11-17

- **A line that points at an unreachable file no longer freezes the Editor.**
  Include, Convolution, MultiConvolution and VST cards asked whether their
  file exists while the window was drawing, so a line pointing at a
  disconnected network drive stalled the Editor for the network timeout every
  time its row was rebuilt. The cards now ask in the background and show
  "Checking..." until the answer arrives; the VST card's check of the files
  named inside a plug-in's state moved to the background as well. Not tried
  against a real disconnected drive.
  ([#472](https://github.com/115dkk/EqualizerAPO-XT/pull/472))

## v2.63.4 — 2026-11-17

- **Device Selector's check results name the count again, and three Editor
  messages break lines where the English does.** In German, English and French
  the one-device form of "Check failed for %n device(s)" spelled the number out
  instead of using it. A German and a Chinese warning box and the Chinese
  loudness-correction credit ran two lines together. Two French labels had a
  wrong plural (`Mises à niveau disponibles`, `périphériques`).
  ([#471](https://github.com/115dkk/EqualizerAPO-XT/pull/471))

## v2.63.3 — 2026-11-16

Everything below comes from the 2026-11-15 audit
([#467](https://github.com/115dkk/EqualizerAPO-XT/issues/467),
[#468](https://github.com/115dkk/EqualizerAPO-XT/pull/468)).

- **The settings migration no longer deletes a file it could not copy.** When
  the install step moved an older Equalizer APO configuration into the
  EqualizerAPO-XT folder, a file whose copy failed could still be removed from
  the old place. Originals are now removed only after their copy is in place
  and its size has been checked, and a file that could not be verified stays
  where it was with a line in the report. Importing a file that already sits
  below the config folder keeps it there and only repairs its access rights.
- **Several engine faults that produced wrong sound are fixed.** `Copy` wrote a
  constant offset (DC) for a source channel the device does not have; it now
  drops that channel. An `If` whose condition could not be evaluated ran its
  body; it now skips it. Preamp, GraphicEQ and IIR could emit non-finite
  samples from non-finite parameters. A block larger than the maximum the
  audio engine announced is passed through instead of being processed past
  the buffers.
- **A configuration line that names a missing or unreadable file says why.**
  The log and the Editor show the path and the Windows reason instead of
  treating the line as absent. Impulse responses and configuration files that
  are too large are refused before they are read.
- **A plug-in that faults while its panel opens no longer takes the Editor
  down.** A plug-in state that cannot be restored is reported instead of being
  dropped silently, a plug-in that refuses to initialise is no longer logged
  as a crash, and the Editor decodes saved plug-in state with the same decoder
  as the engine, so both refuse the same malformed data.
- **The Editor and the Device Selector no longer stay open waiting for work
  that never ends.** On exit a plug-in load gets 10 seconds, and the analysis,
  the device probe, the update download and the device-test receiver get 5.
  When one of them does not finish, the log names what is still running and
  the process ends; an update that was already downloaded is not applied on
  that exit, and is found again and applied after a later normal exit. This
  exit was not exercised with a plug-in that really hangs.
- **A broken Voicemeeter or ASIO registry entry no longer empties the device
  list.** The entry is skipped and logged. The Device Selector remembers the
  selected device by its GUID, closing the device test with Esc waits for the
  running test, and a registry repair that fails now says so instead of
  reporting a correction.
- **The engine host and the Voicemeeter client no longer inherit the
  administrator token** when the elevated Device Selector starts them. The
  elevated Device Selector loads Qt plug-ins only from its own folder, and the
  device-test pipe can no longer be impersonated or blocked by another
  process.
- **Installers require the Visual C++ 2026 runtime the binaries are built
  with,** and the install step brings an older runtime up to date.
- **An update that fails midway restarts the Windows audio service.** The
  time a user takes to answer the UAC prompt no longer counts against the
  update step's deadline. Closing the Editor while an update is still
  downloading ends that download without applying it; an update that was
  already downloaded is applied on exit as before.
- **The Editor warns at start-up when the Windows audio service is stopped,
  or when it cannot read the installation or config folder.** The install
  step used to report success when granting that access failed.
- **Device registry backups move to
  `%ProgramData%\EqualizerAPO-XT\Backups`,** a folder only administrators can
  write. Backups already in the config folder are left alone.
- **`EqualizerAPO-XT-Setup.exe` runs exactly the file it verified** and
  reports an HTTP failure as an HTTP failure.
- **Logs keep characters outside the system code page and are trimmed at
  start-up** (4 MiB). The Device Selector writes crash reports too, crash
  reports name the last opened file or loading plug-in, and impulse-response
  errors name the file.
- **Editor fixes.** After an instant save failed once, the document stayed
  marked as changed even when a later save succeeded, so closing asked to save
  a saved file. Save As restarted the analysis on the old file when the
  analysis starts from the open file. A line whose backticks are all escaped
  or never closed is no longer treated as an expression row. Cards that point
  at a file no longer check the audio service's access to it on the UI
  thread; the check whether the file exists still runs there.
- **An exception inside the Voicemeeter audio callback is contained.** The
  client passes audio through unfiltered until it is restarted instead of
  unwinding into Voicemeeter. This was not exercised against a live
  Voicemeeter.

## v2.63.2 — 2026-11-14

- **zAuro Pro 2D-3D Upmixer takes an Input/Output bus layout.** The plug-in
  has three pairs of auxiliary buses (LF2 to LF4) beside its main pair. When
  the host named the main buses alone, the plug-in changed its layout and
  still answered with a refusal, so a setting such as
  `Input Stereo, Output 7.1.4` was logged as an unsupported bus contract and
  the audio passed through. The automatic negotiation, without Input/Output,
  stayed on the last layout it tried rather than the first one the plug-in
  took. The host now names the auxiliary buses in the same call. Checked
  against zAuro 0.3.0 (Windows x64 VST3); zSonic Upmixer 1.0.1 and MIMO Room
  Processor 0.1.0-beta.11 negotiate as before
  ([#464](https://github.com/115dkk/EqualizerAPO-XT/pull/464)).

## v2.63.1 — 2026-11-10

- **The close prompt's Save keeps the change.** The value under the knob on
  the Preamp, Delay and All-pass cards opens for typing on a double-click.
  When the knob moved while that field was still open, the field kept the
  value it had opened with and wrote it back as soon as it lost the focus.
  The close prompt takes the focus, so its Save stored the old value, while
  Ctrl+S, which leaves the focus where it is, stored the new one. The field
  now closes on the knob's value and commits only what was typed into it
  ([#459](https://github.com/115dkk/EqualizerAPO-XT/issues/459), [#460](https://github.com/115dkk/EqualizerAPO-XT/pull/460)).
- **A value still being typed is saved.** A value typed into a card's field
  or the raw `</>` editor but not yet confirmed with Enter was left out by
  Ctrl+S, and closing the window dropped it without asking. Save, Save as and
  closing now take it in first. A plug-in panel embedded in a card is read
  right before a save instead of up to a second later. The Editor log records
  each save's file and size and the answer given to the close prompt
  ([#459](https://github.com/115dkk/EqualizerAPO-XT/issues/459), [#460](https://github.com/115dkk/EqualizerAPO-XT/pull/460)).
- **Adding a channel on the Hilbert card no longer closes the Editor.**
  Typing a channel name into the card's add field and pressing Enter crashed
  the Editor ([#460](https://github.com/115dkk/EqualizerAPO-XT/pull/460)).
- **A Kilohearts panel no longer marks the file unsaved on its own.** With
  kHs Delay or kHs Reverb embedded in a card, or its panel window open with
  auto-apply on, the Editor showed unsaved changes as soon as the panel opened
  and again a second or two after every save, without anything being touched;
  in instant mode it rewrote the file just as often. These plug-ins write
  their state as a ZIP archive anew on every read, so only the archive's file
  times changed, and their VST2 versions report a change while the Editor is
  handing them the saved state. The Editor now sets those times aside when it
  checks a panel for changes, does not count a report that arrives while it
  is writing the state, and OK or Apply in the panel window stores the state
  only when it moved
  ([#459](https://github.com/115dkk/EqualizerAPO-XT/issues/459), [#460](https://github.com/115dkk/EqualizerAPO-XT/pull/460)).

## v2.63.0 — 2026-11-09

- **On a card header, the power switch is the one control with a cap.** The
  fold arrow, `+`, the bin and `</>` now rest as bare glyphs and show their
  cap only under the pointer, while pressed, or while the raw editor is open,
  so the power switch no longer looks like one more action in a row of six
  identical boxes. The Matrix skin, whose header controls never had caps,
  shows the power switch as an `ON`/`OFF` key two grid cells wide: `ON` on a
  sunken cell, `OFF` in muted ink over a dotted rule. In the light themes the
  power glyph of a running line no longer prints fainter than that of a
  switched-off one
  ([#456](https://github.com/115dkk/EqualizerAPO-XT/issues/456), [#458](https://github.com/115dkk/EqualizerAPO-XT/pull/458)).

## v2.62.0 — 2026-11-08

- **A VST2 plug-in whose DLL also carries a VST3 entry point loads again.**
  Kilohearts ships one binary as both products, so `kHs Delay.dll` exports
  `VSTPluginMain` and `GetPluginFactory`. Since v2.35.0 the Editor and the
  engine preferred the VST3 entry point for any such file, and the plug-in's
  VST3 factory answers "not implemented" when the host offers it a context,
  so the line failed with "Library could not be loaded" (status -2). When a
  file exports both, the extension now decides: `.vst3` loads as VST3,
  `.dll` as VST2, as every DAW treats them. A file with only one entry point
  still loads by that one, so a VST3 module renamed to `.dll` keeps working.
  A VST3 factory that declines the host context is no longer refused either;
  the answer is logged and loading continues
  ([#455](https://github.com/115dkk/EqualizerAPO-XT/issues/455), [#457](https://github.com/115dkk/EqualizerAPO-XT/pull/457)).
- **Knobs no longer jump to where you click.** A click on the right edge of
  the Preamp knob used to set +20 dB at once. A press now grabs the knob
  where it stands, and the knob turns by the angle you sweep around it, still
  as a dial and not by dragging up and down. Near the knob a turn through the
  whole range takes about 200 pixels of hand movement whatever size the knob
  is drawn at; further out it follows your angle one to one. Hold Shift for
  a tenth of the speed, and double-click to return to the default (Preamp
  0 dB, Delay 0 ms, All-pass 100 Hz and Q 0.707). The minimal skin's drum
  keeps its vertical drag and gains the double-click
  ([#456](https://github.com/115dkk/EqualizerAPO-XT/issues/456), [#457](https://github.com/115dkk/EqualizerAPO-XT/pull/457)).
- **The card's remove button is a bin, and a removal offers Undo.** The `-`
  beside `+` was easy to take for another control. It is now a bin icon, and
  each header button's tooltip says what a click does from where it stands
  (the power button tells you a switched-off line stays in the file as a
  comment). Removing a filter, from the card or with Delete, shows a notice
  at the bottom of the window with an **Undo** button; undo was always on
  the toolbar and on Ctrl+Z, but nothing pointed at it when it mattered. Any
  later edit, undo or tab switch takes the notice down. The power button's
  shape is unchanged in this round
  ([#456](https://github.com/115dkk/EqualizerAPO-XT/issues/456), [#457](https://github.com/115dkk/EqualizerAPO-XT/pull/457)).
- **Device chips name the device as well as the connection.** Two
  interfaces both offering "Speakers" or "Microphone" looked the same on the
  Device card. Chips now read the way Windows names an endpoint, for example
  "Speakers (USB Audio CODEC)"; a very long name ends in an ellipsis and the
  tooltip shows it whole
  ([#456](https://github.com/115dkk/EqualizerAPO-XT/issues/456), [#457](https://github.com/115dkk/EqualizerAPO-XT/pull/457)).
- **One click on `</>` leaves the raw line editor.** Clicking the code
  button again to go back to the card used to reopen the editor at once:
  the press closed it by taking the focus away, and the release switched it
  on again. It now closes on the first click
  ([#456](https://github.com/115dkk/EqualizerAPO-XT/issues/456), [#457](https://github.com/115dkk/EqualizerAPO-XT/pull/457)).

## v2.61.6 — 2026-11-05

- **v2.61.5 was not published; this release carries its change.** No
  installer was released under v2.61.5. The comment-card fix listed under
  v2.61.5 ships in this release.
- **Uninstalling no longer leaves the install folder in the registry, and a
  config folder that no longer exists is replaced on install.** XT and the
  original Equalizer APO share `HKLM\SOFTWARE\EqualizerAPO`. After
  uninstalling XT, `InstallPath` still named the removed XT folder, so the
  original Equalizer APO's installer took it as its install folder and then
  failed to register devices. After uninstalling the original, `ConfigPath`
  could still name its deleted config folder; XT's installer treated that as
  a folder the user chose, and the Device Selector then failed on every
  install because it saves its registry backup there. Uninstalling now
  removes `InstallPath`, the migration breadcrumbs, a `ConfigPath` inside the
  removed folder and a leftover autostart entry for the engine host, while a
  config folder that survives the uninstall stays recorded. Installing
  replaces a `ConfigPath` whose folder is gone with the per-user config root,
  and the Device Selector names the missing folder if it still meets one.
  The uninstall log now lists every endpoint the APO was removed from
  ([#451](https://github.com/115dkk/EqualizerAPO-XT/issues/451), [#453](https://github.com/115dkk/EqualizerAPO-XT/pull/453)).
- **The Send keepalive starts as soon as Send is ticked in the Device
  Selector.** Ticking **Send** on a playback endpoint registered the engine
  host to start at the next logon but did not start it, so audio routed with
  `Send:` to that endpoint stayed silent until the user signed out and back
  in. The Device Selector now starts the host right after applying the
  change, and any running host, including one an ASIO application started on
  demand, keeps a stream running on every receiving endpoint and stays while
  one receives ([#452](https://github.com/115dkk/EqualizerAPO-XT/issues/452), [#453](https://github.com/115dkk/EqualizerAPO-XT/pull/453)).

## v2.61.5 — 2026-11-04

- **An open comment card shows its note once.** The note appeared twice on an
  open comment card: in the header next to the "Comment" title and again in
  the note editor right below. The header now leaves it out while the card is
  open and shows it only when the card is closed, where it is the only place
  the note appears ([#449](https://github.com/115dkk/EqualizerAPO-XT/pull/449)).

## v2.61.4 — 2026-11-04

- **The add-filter picker prints a template's description apart from its
  name in every skin.** Templates named like "Convolution (Convolution with
  impulse response)" printed the parenthetical as part of the name in the
  Rack, Matrix and Minimal pickers, and Soft put it in the bold title above
  its own caption, so long names were cut off. Each picker now prints the
  name alone and the description in its own secondary type: Rack as a smaller
  legend at the slot's right end, Matrix as a board annotation at the cell's
  right edge, Minimal as a second column of the index line, and Soft leaves
  it out of the title because the caption already describes the template.
  Studio drew it this way already; the Chinese names, written with full-width
  parentheses, now split there too. Searching still matches the description
  ([#450](https://github.com/115dkk/EqualizerAPO-XT/pull/450)).

## v2.61.3 — 2026-10-24

- **Rack's Device and Stage buttons latch in bronze too.** In the dark Rack
  skin a routed device on the Device card lit its whole button amber, and an
  engaged insert point on the Stage card wore an amber bar along its top, while
  the power and pointer buttons and the Copy grid already latch in a calm
  bronze. Both now latch in the same bronze, with the label in the text colour.
  The Channel card's seat lamp stays amber, and the light finish is unchanged
  ([#444](https://github.com/115dkk/EqualizerAPO-XT/pull/444)).

## v2.61.2 — 2026-10-24

- **Bold monospace text is bold again in every skin.** The monospace face
  (DM Mono) only comes in Light, Regular and Medium, and Qt does not fake a
  bold for it, so every bold number, readout, card coordinate and caption in
  monospace printed at the same Medium weight as the text around it. The
  Editor now bundles SemiBold and Bold faces derived from DM Mono's own design
  masters, so those places print at the weight each skin asked for. The
  minimal skin's channel names use the new SemiBold instead of the
  half-pixel double strike from 2.60.1 ([#434](https://github.com/115dkk/EqualizerAPO-XT/pull/434)).

## v2.61.1 — 2026-10-24

- **VST2 plug-ins built with JUCE 6.0.0 to 6.1.2 follow the monitor scale.**
  These plug-ins say they can scale themselves, but they ignore a scale sent
  before their panel exists, so on a 150% monitor they were still drawn at
  100%. The scale is now sent again once the panel is open
  ([#442](https://github.com/115dkk/EqualizerAPO-XT/pull/442)).

## v2.61.0 — 2026-10-23

- **VST2 plug-in panels fit high-DPI monitors.** On a monitor scaled above 100%
  (150%, for example), the frame around a VST2 panel was larger than the
  plug-in's window by the scale factor, leaving an empty strip on the right and
  at the bottom, and VST2 plug-ins that can scale themselves (DPF-based ones,
  for example) were drawn at 100% because they were never told the scale. Such
  plug-ins now receive the monitor's scale before they lay out, and every VST2
  panel's frame matches the plug-in's window. Moving the Editor or a panel
  dialog to a monitor with another scale now re-scales VST2 and VST3 panels
  ([#441](https://github.com/115dkk/EqualizerAPO-XT/pull/441)).
- **A VST2 plug-in that reports changed inputs, outputs or latency is no longer
  answered as if it asked for idle time.** The vendored VST2 interface header
  gave the idle request the value of the I/O-changed notification, so the host
  answered that notification by calling back into the plug-in mid-callback
  ([#441](https://github.com/115dkk/EqualizerAPO-XT/pull/441)).

## v2.60.6 — 2026-10-23

- **A configuration saved as "UTF-8 with BOM" no longer loses its first
  command.** Notepad's "UTF-8 with BOM" starts the file with a byte order mark.
  EQ APO XT read the mark as part of the first line, so the first command (a
  `Preamp:` line, for example) was skipped without an error. The mark is now
  ignored by the audio engine and the Editor, and the Editor saves such a file
  back without it ([#440](https://github.com/115dkk/EqualizerAPO-XT/pull/440)).

## v2.60.5 — 2026-10-23

- **VST2 parameter values are saved exactly.** The Editor wrote each VST2
  parameter value with six significant digits, so a value such as MVerb's
  default Size came back from `config.txt` as 74.99999 instead of 75 and the
  saved configuration sounded slightly different from the panel. Values are
  now written as the shortest decimal that reads back as the same number.
  Short values such as 0.5 keep their spelling, and the format is unchanged
  ([#439](https://github.com/115dkk/EqualizerAPO-XT/pull/439)).

## v2.60.4 — 2026-10-23

- **Panel edits of DPF-based VST3 plugins are saved again.** Turning a knob in
  the panel of a VST3 plugin built with DPF (3 Band EQ, MVerb and the other
  DPF-Plugins, for example) and pressing OK and Save kept the plugin's
  previous state in `ChunkData`, so the audio service played the old
  settings. While no audio runs, the Editor passes a panel edit to the plugin
  through a process call that DPF ignores. It now passes the edit with one
  silent frame, which every plugin reads. Saved configurations keep their
  format ([#437](https://github.com/115dkk/EqualizerAPO-XT/pull/437)).

## v2.60.3 — 2026-10-22

- **Rack's Copy grid latches in bronze like the other buttons.** In the dark
  Rack skin the header buttons (power, the picker's pointer) latch in a calm
  bronze, but a routed crosspoint in the Copy grid (also used by
  MultiConvolution, Send and the subwoofer routing dialog) still lit its whole
  cap amber. It now latches in the same bronze, with its value and lamp in the
  text colour. Negative gains keep the red lamp, and the light finish is
  unchanged ([#435](https://github.com/115dkk/EqualizerAPO-XT/pull/435)).

## v2.60.2 — 2026-10-22

- **The power switch on Matrix cards is visible again in the light theme.**
  Since Matrix stopped drawing a cell around the switch, the "on" glyph was
  white on the light card header and almost disappeared, while "off" printed
  darker than "on". The glyph now uses the board's ink: the text colour when
  the card is on, the muted colour when it is commented out, in both themes.
  Other skins are unchanged ([#432](https://github.com/115dkk/EqualizerAPO-XT/pull/432)).

## v2.60.1 — 2026-10-22

- **Channel names in the minimal skin's Copy listing print heavier.** The
  channel tokens (also used by MultiConvolution, Send, the subwoofer routing
  dialog and the channel-scope tokens in card headers) tell channels apart by
  colour alone, and at the Medium weight the darker inks were hard to see. DM
  Mono has no weight above Medium, so the tokens are now struck twice, half a
  pixel apart, the way a terminal makes bold text. That adds about as much ink
  as one step from Medium to SemiBold. Other skins are unchanged ([#431](https://github.com/115dkk/EqualizerAPO-XT/pull/431)).

## v2.60.0 — 2026-10-22

- **Matrix routing grids no longer paint channels in rainbow colours.** The
  row and column headers of Matrix's Copy grid (also used by MultiConvolution,
  Send and the subwoofer routing dialog) were pills filled with a different
  colour per channel, so colour on the grid no longer meant anything. They now
  print as plain monospace labels, and colour on the grid is left to the cells
  (green unity, red inversion, accent gains). Virtual channels keep a dashed
  underline. Other skins are unchanged ([#430](https://github.com/115dkk/EqualizerAPO-XT/pull/430)).

## v2.59.0 — 2026-10-22

- **Matrix cards no longer nest boxes inside boxes.** Almost everything on
  the Matrix board drew its own 1px border: header buttons, the type mark,
  value fields, selectors, reference markers and readouts, device, channel
  and stage chips, comments, the toolbar and the menu bar. A card therefore
  held two or three layers of boxes. Now the card is the only box; the
  elements inside it are fills, text or glyphs, and a border appears only
  on hover, focus or selection. Disabled cells and virtual channels show a
  dashed underline instead of a dashed box, and channel scopes in a card's
  header print as monospace text instead of coloured boxes. Other skins are
  unchanged ([#428](https://github.com/115dkk/EqualizerAPO-XT/pull/428)).

## v2.58.0 — 2026-10-22

- **The title bar drags the window again after a skin switch.** With a VST
  panel embedded in a card, Qt turned the window's title strip into a separate
  native window that took clicks as content, so dragging the title bar did not
  move the window and the side edges did not resize it. Switching skins rebuilt
  the rows and embedded the panel again, which is why it appeared after a
  switch. The frame now hands those clicks back to the window. A real-window
  probe that reproduces the condition (`--frame-hittest-test`) runs in CI
  ([#427](https://github.com/115dkk/EqualizerAPO-XT/pull/427)).
- **Tab close buttons show their X again.** Every skin's style sheet removed
  Qt's close glyph, so hovering a tab's close button showed only a red square.
  Each tab now has a close button drawn in the skin's ink, with the skin's own
  hover shape ([#427](https://github.com/115dkk/EqualizerAPO-XT/pull/427)).
- **Built on Qt 6.12.0 LTS.** The Editor and the Device Selector move from
  Qt 6.10.1, which is out of support, to Qt 6.12.0. Tab scroll buttons show
  chevrons in the skin's ink instead of empty boxes, and with Windows'
  "Animation effects" turned off, the Editor's and the Device Selector's
  animations jump straight to their end state. Thin dashed outlines (virtual
  channels, bypassed cards, add-channel fields) now draw as short dashes
  instead of dots, as Qt 6.12 renders them. aqtinstall cannot read the 6.12
  repository layout, so local setup and CI now download Qt from Qt's own
  repository and check every archive against a pinned SHA-256 ([#427](https://github.com/115dkk/EqualizerAPO-XT/pull/427)).

## v2.57.8 — 2026-10-20

- **Legacy semicolon-separated expressions work again.** Configurations such as
  SECS's `Eval: inL=1;inR=2` failed before the channel mappings were set, leaving
  FIR and gain correction unapplied. XT now preserves the older Equalizer APO
  syntax through its shared expression parser. Quoted semicolons, escaping,
  diagnostic offsets and whole-expression error behavior are preserved.
  Parser regressions and a real stereo FIR configuration cover the fix
  ([#426](https://github.com/115dkk/EqualizerAPO-XT/pull/426)).

## v2.57.7 — 2026-10-17

- **Stereo float input takes less time to convert in the SSE2 and ARM64 builds.**
  A local i5-12600KF measurement of the product's 480-frame SSE2 conversion fell
  from 217 ns to 120 ns across three runs. ARM64 CI measured 141–142 ns, versus
  277 ns in an earlier run; the reference was 331 ns in both, but this was not
  a controlled same-machine comparison. These measurements cover format
  conversion, not total audio processing. ARM64 now uses native NEON instead
  of Highway EMU128's stack-based lane assembly, confirmed in the product DLL.
  Other SIMD read kernels and all write kernels are unchanged. New tests passed
  on SSE2, AVX2 and ARM64, checking input boundaries, unaligned buffers, short
  blocks, output bounds, signed zero and quiet NaN payloads against a scalar
  conversion ([#425](https://github.com/115dkk/EqualizerAPO-XT/pull/425)).

## v2.57.6 — 2026-10-17

- **A switched-off Send, NewChannel, expression Preamp or IIR line keeps its
  card.** In card mode a line you switch off stays a card, so you can edit it
  and switch it back on in place. These four commands (seven line shapes in
  all) fell back to a collapsed row with no editor instead. They now show
  their card, switched off, like every other filter
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **The Editor no longer stalls while it reads the audio devices.** Reading
  each device's format, when the Editor opens and whenever you pick a device,
  ran on the window's thread, so a slow or unplugged device held the window
  until it answered. It now runs in the background. While a newly picked
  device is being read, the format badge is empty instead of showing the
  previous device's format. A plugin file that does not exist now shows
  "Loading plugin..." for a moment before "File not found.", as any plugin
  load does. Not tested here: a device that takes seconds to answer
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **Closing a tab that was never saved no longer adds a blank entry to the
  recent files list**
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **Updates wait for the audio service before registering the equalizer
  again.** The update steps stopped and started the Windows audio service
  without waiting for it, so the equalizer could be registered again while
  the audio engine was still stopping. Each step now waits for the service
  with a deadline (12 seconds in all, inside the updater's limit) and logs a
  missed deadline. Device Selector also reports a failed Voicemeeter
  startup-shortcut change or client launch instead of showing success. Not
  tested here: a real update with the service changing state
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **The equalizer no longer addresses buffers it did not allocate on the
  first block of a stream whose input and output channel counts differ** (for
  example two inputs and one output). The first configuration took its
  channel count from a different formula than every later one. New tests
  cover such first blocks; no crash from this was reported
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **ASIO wrapper fixes from a code review.** When a driver callback was still
  running while the host freed its buffers, the wrapper could later write
  into the host's freed buffer list; it now lets go of that list before it
  returns. After about 66 days of continuous playback (48 kHz, 64-frame
  blocks) the block counter wraps, and the wrapper could then hand out a
  ring slot that was still in use; the counter is now compared across the
  wrap ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **Loudness correction hears volume changes from Windows instead of
  checking every 10 ms.** It no longer wakes a thread a hundred times a
  second to read the system volume. Not tested here: real hardware volume
  changes ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **Device Selector: a highlight no longer jumps when the pointer leaves
  early.** Moving the pointer off a button, a section header or a device row
  before its highlight had faded in made it jump brighter before it faded
  out. It now fades out from where it was
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

- **Rack skin: Device Selector's device plates show the same brushed grain
  as the Editor's rack cards.** Their fine grain lines blurred across two
  pixel rows, so the plates looked almost flat; the lines are now crisp at
  the cards' 2 px spacing. The grain behind the Editor's rack filter picker
  moved by one row. No other screen changed
  ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423)).

## v2.57.5 — 2026-10-10

- **The Editor no longer stops responding while a slow plugin loads.** With a
  plugin such as Supertone Clear in the config, which takes 3 to 18 seconds
  to load, the Editor stopped responding for that long when it opened and
  whenever a plugin path was changed. The plugin now loads in the
  background: the window opens at once, the plugin's card reads "Loading
  plugin..." until the load ends, and the panel button waits until then.
  With a test plugin that takes 4 seconds to load, the window kept answering
  within about 30 ms the whole time. Not measured: a plugin that is also slow
  to create its instance after loading (that step still runs on the window's
  thread), and a machine where a screen reader or a similar tool talks to the
  Editor window in a way not seen here; either can still freeze the window
  ([#419](https://github.com/115dkk/EqualizerAPO-XT/pull/419)).

- **The Editor no longer loads a slow plugin again on every skin switch,
  undo or device change.** Changing the skin or dark mode, undo and redo,
  pasting several lines, changing the device and the knob range all rebuild
  the card list, and each rebuild loaded every plugin in the config again;
  with a plugin such as Supertone Clear, which takes 3 to 18 seconds to
  load, the window froze that long each time. The Editor now keeps a plugin
  loaded once it has loaded it. While the Editor is open, the plugin's file
  stays in use, so a plugin installer cannot replace it until the Editor is
  closed ([#419](https://github.com/115dkk/EqualizerAPO-XT/pull/419)).

## v2.57.4 — 2026-10-10

- **A plugin that takes seconds to load no longer freezes audio every time
  a stream starts.** Some plugins, such as Supertone (now Antinode) Clear,
  spend 3 to 18 seconds loading, and while one loads, the Windows audio
  engine cannot start a stream on any device. Equalizer APO unloaded a
  plugin when the last stream using it ended and loaded it again for the
  next one, so joining a voice chat or opening the Recording tab of the
  Sound control panel froze audio each time. The audio engine now keeps a
  plugin loaded once it has loaded it, so only the first stream after the
  audio service starts waits. Because the plugin file stays in use, a
  plugin update now needs a restart of the Windows Audio service or of the
  PC before its installer can replace the file
  ([#416](https://github.com/115dkk/EqualizerAPO-XT/pull/416)).

## v2.57.3 — 2026-10-06

- **Fewer lights that mean nothing, and one light colour per part.** The
  card fold button no longer lights up on every open card. In the dark
  Rack skin, buttons under the pointer, pressed, latched or focused now
  light in the same bronze as the selected unit frame; amber stays on the
  lamps. In Studio, a lit card's edge now runs round all four sides, a
  selected card no longer dims under the pointer, a focused band row keeps
  its own colour, and the dark knob shows its track instead of a floating
  arc. Light mode greys now carry their skin's colour temperature, and the
  graph rulers and GraphicEQ nodes follow the editor's light or dark
  choice instead of the Windows setting ([#414](https://github.com/115dkk/EqualizerAPO-XT/pull/414)).
- **The card picker has one highlight, and the pointer moves it.** Moving
  the pointer onto an entry selects it the same way the arrow keys do, in
  every skin ([#414](https://github.com/115dkk/EqualizerAPO-XT/pull/414)).
- **Focus and the scroll position stay put.** Clicking inside a tall card,
  folding a card, undo, paste, removing a card and closing the card picker
  no longer jump the list or send keyboard focus to another card or the
  first control. Scrolling the list with the wheel no longer takes focus
  from a field being typed in ([#414](https://github.com/115dkk/EqualizerAPO-XT/pull/414)).

## v2.57.2 — 2026-10-05

- **The analysis graph redraws about twice as fast after an edit.** With a
  VST3 upmixer and eight convolution lines at an analysis resolution of
  262144, the time from an edit to the new curve dropped from about 1.8 s
  to 0.9 s. A save no longer waits a second debounce before the analysis
  starts, a run that a newer edit made obsolete stops early, and the
  analysis now feeds the chain 16384-frame blocks instead of two blocks as
  long as the resolution, so it processes only the latency plus the
  resolution. The drawn response is the same
  ([#412](https://github.com/115dkk/EqualizerAPO-XT/pull/412)).

## v2.57.1 — 2026-10-04

- **ASIO games can pick 64 or 128 on a device whose fastest exclusive
  period is 3 ms.** An endpoint's ASIO entry (**Use in ASIO apps**) refused
  any buffer below the device's smallest exclusive period rounded up to a
  power of two, so on a USB DAC with a 3 ms minimum a game set to 128
  frames could not open the stream. The entry now accepts buffers down to an
  eighth of that size, never below 32. The device still runs at its own
  smallest period and plays the game's buffers two, four or eight at a time,
  so the sound comes out exactly as late as at that period; what changes is
  that the smaller setting is no longer refused
  ([#410](https://github.com/115dkk/EqualizerAPO-XT/pull/410)). Checked on a
  virtual cable whose smallest size is 128 frames: 64 and 32 frames each
  played every buffer for five seconds. Not tried in a game.

## v2.57.0 — 2026-10-03

- **New command `Send:` hands channels to another playback endpoint.** An
  interface that Windows shows as several stereo endpoints, such as a Topping
  E4x4 Pre (Playback 1/2 and Playback 3/4), can now be driven from one
  configuration: `Send: {GUID of Playback 3/4} L=SUB1 R=SUB2` on Playback 1/2
  plays SUB1 and SUB2 on the outputs of Playback 3/4, through that endpoint's
  own equalizer. By default this endpoint's channels are delayed by the same
  latency so both play in time (`Compensate=`), the received channels are
  mixed into what the receiver plays (`Mode=Replace` overwrites them), and the
  latency is two processing periods (`Latency=` in ms or samples). Send works
  between playback endpoints of the audio service, in the post-mix stage. The
  Device Selector has a new **Send** option for the receiving endpoint: it
  keeps a silent stream open there from logon through `EqualizerAPOHost.exe`,
  so the receiver plays what it is sent even when no program plays on it. The
  Editor has a Send card in every skin with an endpoint list, the routing in
  the skin's routing view, the latency, the compensation switch and the mode
  ([#409](https://github.com/115dkk/EqualizerAPO-XT/pull/409)). Tested
  with unit tests, two engines in one process, and `EqualizerAPO.dll` hosted
  twice by ApoHostProbe for two playback endpoints, where the receiving
  endpoint played the sender's tone at 0.0 dB. It was not run inside the
  audio service with two real endpoints, and whether the audio service runs
  the receiver for the keepalive stream's zero-filled buffers was not
  measured (a registry switch to dither the stream is there if it does not;
  see docs/features/send.md).

## v2.56.0 — 2026-10-03

- **v2.55.0 was not published; this release carries its changes.** GitHub
  moved the ARM64 build machines to a Visual Studio 2026 image that lacks the
  ATL library the ARM64 build used, so the v2.55.0 build failed before any
  installer was made. ARM64 now builds with the same compiler version as x64
  ([#408](https://github.com/115dkk/EqualizerAPO-XT/pull/408)). The `NewChannel:`
  command listed under v2.55.0 ships in this release.

## v2.55.0 — 2026-10-03

- **New command `NewChannel:` creates virtual channels and selects them.**
  `NewChannel: VC VRL VRR` declares silent channels the device does not have
  and adds them to the current selection, so a `VSTPlugin:` line below can
  fill them through `OutputChannels` and a `Copy:` line can mix them back
  into the device's channels. `Copy: VC=0` already made such a channel, but
  it did not select it, the Editor refused to write it, and `Copy: VC=1`
  copies channel 1 instead. Names are upper-cased; a name that starts with a
  digit, is `ALL`, contains a Copy separator or is a channel of the device
  makes the engine skip the whole line and log why. The Editor has a card for
  the line in every skin, with one chip per name and the reason when the
  engine would skip it, and the picker offers it next to Copy
  ([#407](https://github.com/115dkk/EqualizerAPO-XT/pull/407)).
  Tested with engine, Editor-logic and VST3 host unit tests and an audio
  regression case; the cards were checked in the offscreen skin gallery, not
  on a live device.

## v2.54.32 — 2026-09-27

- **Include reads files in the configuration folder again.** From v2.54.23,
  an Include line that named a file in the default configuration folder
  (`%LOCALAPPDATA%\EqualizerAPO-XT\config`), even a file beside config.txt,
  was refused and its filters were not applied; config.txt itself still
  loaded. Giving the LOCAL SERVICE account read access to the folders above
  worked around it, and is no longer needed. The audio engine checks a path
  one folder at a time (#394), and the account it runs as may not open the
  profile folders above the configuration folder (`C:\Users\<name>`,
  `AppData`, `Local`, `EqualizerAPO-XT`), not even to read their attributes,
  so the check stopped at the first of them. It now opens the folder below
  such a folder with the folder's name in the path, and checks from the
  handle it opened that the file is on a local drive. Convolution,
  MultiConvolution, SubwooferRouting profiles and VSTPlugin libraries under
  the profile were refused for the same reason and are fixed with it
  ([#406](https://github.com/115dkk/EqualizerAPO-XT/pull/406)). Tested with
  unit tests that give the test thread the service account's view of the
  disk (a restricted token), and once against an installed configuration
  folder; the audio service itself was not run. If a folder the engine cannot
  open is a link to a network share, the engine follows it and reaches the
  share before refusing it; that case was not tested, for want of a share.

## v2.54.31 — 2026-09-26

- **The ASIO host no longer loses its real-time priority while it waits.**
  On a busy machine the host now and then served a block a period late (3 of
  200 loaded probe runs measured for #391). While waiting for the next block
  the host polled for a whole buffer period instead of sleeping, and Windows
  (MMCSS) takes real-time priority away from a thread that runs through its
  share: by default it keeps 20% of every 10 ms for other programs. Measured
  with every processor busy, the polling host stopped for about 2 ms at a
  time over 3,000 times in 150 runs, and its slowest wake-up took 2272 us
  out of a 2667 us period; at 64 frames it passed the whole period in half
  the runs. The host now sleeps until a block arrives, as it already did
  where MMCSS is off: no such stops, a slowest wake-up of 224 us, and one
  processor core no longer kept busy per stream. Waking from sleep costs
  about 5 us on an idle machine. The late block itself did not recur in
  about 1,500 loaded runs before or after the change, so this removes the
  stops that caused it rather than a reproduced failure
  ([#405](https://github.com/115dkk/EqualizerAPO-XT/pull/405)).

## v2.54.30 — 2026-09-26

- **A plug-in file can no longer be swapped for a link while the engine
  loads it.** The engine checks where a VSTPlugin line's file leads and
  holds every folder on the way, but Windows loads a plug-in by its name, so
  one step was left: an empty file can be given link data in place, and the
  plug-in file allowed writers, so it could be emptied first. The engine now
  reopens the checked file without allowing writers just before loading it,
  and does not load an empty file. A plug-in another program is writing at
  that moment was already refused by Windows; it is now also named in the
  log. Measured on NTFS and on a Dev Drive (ReFS): a file with data and a
  folder with anything in it cannot be made a link, even by an
  administrator, and a folder with held files below it cannot be renamed.
  Plug-ins on the configuration's own network share, and on FAT32 or exFAT
  drives where no file can be a link, load exactly as before
  ([#404](https://github.com/115dkk/EqualizerAPO-XT/pull/404)).

## v2.54.29 — 2026-09-25

- **The rack skin prints short file names in full.** On Include, Convolution
  and VST cards, a name such as `example.txt` could be shortened to
  `exam….txt` although the card had room for it. The label measured the name
  in whole pixels but shortened it against the exact width, so about half of
  all names lost their middle. Names are now shortened only when they really
  do not fit, and the gallery checks this for 288 names
  ([#403](https://github.com/115dkk/EqualizerAPO-XT/pull/403)).

## v2.54.28 — 2026-09-25

- **A VST3 plug-in's saved state reaches it whole.** Restoring the state of
  a VST3 plug-in hands its parameter values to the plug-in's audio side
  through a queue of 1023 entries; a plug-in with more parameters than that
  lost the rest without any message, so some settings came back at their
  old values. The host now empties the queue and continues, so every value
  arrives. When it cannot (audio is playing through the plug-in at that
  moment), it writes to the log how many values did not reach the plug-in
  ([#401](https://github.com/115dkk/EqualizerAPO-XT/pull/401)).
- **The VST3 host refuses calls that break the plug-in protocol.** A plug-in
  that kept the host's handle after its instance was closed and called it
  later reached memory that was already freed; those calls are now refused.
  A plug-in asking the state stream to move to an unreasonable position
  (beyond 256 MiB) made the host allocate that much memory; that request is
  now refused as well
  ([#401](https://github.com/115dkk/EqualizerAPO-XT/pull/401)).

## v2.54.27 — 2026-09-25

- **The ASIO host no longer frees a pipe wait the system is still using.**
  When EqualizerAPOHost stopped waiting for its client to connect, it
  cancelled the wait and released the event and buffer at once, although
  Windows completes a cancelled wait later. It now waits for the
  cancellation to finish, and a failed wait or a failure to create one of
  its events is logged and ends the host cleanly instead of being ignored
  ([#400](https://github.com/115dkk/EqualizerAPO-XT/pull/400)).

## v2.54.26 — 2026-09-25

- **Virtual channels are the channels your device does not have.** The
  channel badges, the Copy routing views and the Copy card's header each
  decided which channels are virtual by their own rule (a name starting with
  V, or a fixed list of sixteen names). They now all ask one rule, the one
  the engine uses when a line names a channel: a channel is virtual when it
  is not one of the device's channels, by name, alias (SL/RL, SR/RR,
  SUB/LFE) or 1-based number. On a stereo device, for example, `Channel: C`
  now shows C as a dotted (virtual) badge, and SBL/SBR on a 5.1 device are
  drawn as virtual in the routing views. When the device is not known, the
  7.1 layout stands in
  ([#399](https://github.com/115dkk/EqualizerAPO-XT/pull/399)).
- **The rack skin's module picker uses the same LED as the cards.** The
  picker drew its lamps with a painter of its own; an unlit lamp now looks
  like an unlit lamp on a card
  ([#399](https://github.com/115dkk/EqualizerAPO-XT/pull/399)).

## v2.54.25 — 2026-09-25

- **The SubwooferRouting card and its dialog name a built-in preset the same
  way.** The card showed "Built-in preset: Issue #246 - Front/Rear 4.1" and
  the dialog "Issue #246 - Front/Rear 4.1"; both now show the preset's own
  name ([#398](https://github.com/115dkk/EqualizerAPO-XT/pull/398)).

## v2.54.24 — 2026-09-25

- **The soft skin's file dialog uses its own icons.** The other four skins
  draw the folder and file pictograms in the Open and Save dialogs
  themselves, but soft still showed the Windows shell icons. Soft now draws
  them as its small rounded pastel tiles: folders, drives and the computer
  on the warm tint of the dialog's folder buttons, files on the Include
  blue, with the file kind (configuration, audio, plug-in, other) told apart
  by the glyph ([#395](https://github.com/115dkk/EqualizerAPO-XT/pull/395)).

## v2.54.23 — 2026-09-25

- **The audio engine opens a file a configuration line names through the
  same handles it checked.** Include, Convolution, MultiConvolution,
  SubwooferRouting profiles and VSTPlugin libraries are checked so that the
  engine never opens a file on a network share (#346, #369). The check and
  the open used to be two separate lookups by name, so a folder on the path
  could be swapped for a link to a share in between. The engine now walks
  the path one folder at a time, each opened relative to the one before and
  kept open until the file is loaded, and reads the file through the handle
  it checked. VST plug-ins are still loaded by name, with every folder and
  the plug-in file held open during the load; on NTFS a folder cannot be
  renamed while something below it is open. A folder or file the engine
  cannot examine is now refused instead of being judged by its final name
  ([#394](https://github.com/115dkk/EqualizerAPO-XT/pull/394)). This was
  tested with unit tests, including a folder the test account may not list;
  the audio service's own account and file systems other than NTFS were not
  tested.

## v2.54.22 — 2026-09-25

- **A channel wears one colour everywhere.** The channel badges in a card's
  header used their own palette, so R was orange there and blue in the Copy
  routing view, and C, SL and the channels after them also differed. The
  badges in the studio, soft, rack and matrix skins now use the routing
  colours, LFE, SBL and SBR get their routing colours in the header too, and
  channels outside the palette (ALL, numbered channels) use one neutral
  slate. The minimal skin's console inks are unchanged
  ([#393](https://github.com/115dkk/EqualizerAPO-XT/pull/393)).
- **Text drawn by the skins' own painters follows the larger type step.**
  The +1 step in #300 raised the sizes set in style sheets but not the 89
  sizes that the skins' painters set in pixels (knob and scale labels, rack
  engravings, matrix board text, meter readouts and similar), so those
  stayed one step smaller than the text next to them. They are now 1 px
  larger. In the rack skin, the red status line under a VST bus or a file
  card now has a line of its own across the unit and wraps when it is long;
  before, it shared the unit row and was cut off with an ellipsis. The
  vertical stencil on the rack channel card's ear now shows the whole word
  CHANNEL in a smaller type, where it used to be cut off
  ([#393](https://github.com/115dkk/EqualizerAPO-XT/pull/393)).
- **The VST channel fill cells fit their labels in every skin.** The width
  of the fill cells was measured with a font no product skin uses, so in the
  soft skin the SR label touched the cell's arrow. Each skin now measures
  with the font it draws in
  ([#393](https://github.com/115dkk/EqualizerAPO-XT/pull/393)).

## v2.54.21 — 2026-09-25

- **The ASIO host keeps a high priority on machines where Windows refuses
  its audio priority.** EqualizerAPOHost serves ASIO streams on a thread
  registered with the Pro Audio class of the Multimedia Class Scheduler
  Service (MMCSS) and busy-waits up to one period for the next block. Where
  MMCSS is turned off (the SystemResponsiveness registry value is 100), that
  registration fails and the thread used to run at normal priority while
  still busy-waiting, which in local tests left 95 of 100 runs with late
  blocks under load. The thread now runs at time-critical priority there and
  does not busy-wait (0 of 150 runs late in the same test), and the host log
  says which of the two applies. The CI check that failed now and then on
  late blocks ran its test threads at normal priority, unlike the host; it
  now runs them the way the host does
  ([#391](https://github.com/115dkk/EqualizerAPO-XT/pull/391)). Whether
  MMCSS is on for real users with SystemResponsiveness 100 was not checked
  on such a machine.

## v2.54.20 — 2026-09-25

- **Copy routing edits follow one rule in every skin.** In the studio skin
  the factor editor refused `INV`, which the other skins accept, and took
  `inf` and `nan`, which are not numbers a filter can use. In the soft skin,
  text that could not be read as a factor left the chip unchanged but still
  marked the configuration as changed. All five skins now commit factor
  edits, added channels and removed channels through one shared model, so
  studio accepts `INV` and refuses non-finite values, and soft no longer
  reports a change when nothing changed
  ([#390](https://github.com/115dkk/EqualizerAPO-XT/pull/390)). The gallery
  renders every scene as before.

## v2.54.19 — 2026-09-25

- **The installer no longer grants permissions recursively, as
  administrator, on a folder a standard user can change.** EqualizerAPO-XT
  installs per user under `%LocalAppData%`. When a standard user installed
  or updated it with an administrator approving the prompt, the elevated
  install step walked that user's folder with `icacls /T` to let the audio
  service read it. A link placed in the folder during that walk could carry
  the grant to another folder. The Editor now grants the audio service and
  users access to its own install folder as the user who owns it, before
  asking for elevation, and the elevated step skips its recursive grants
  when that worked. When the install starts already elevated, nothing
  changes ([#387](https://github.com/115dkk/EqualizerAPO-XT/pull/387)). This was checked with unit tests; an install approved by
  a second, administrator account was not run.

## v2.54.18 — 2026-09-25

- **The configuration folder lands in the installing user's profile.** When
  a standard user installed or updated EqualizerAPO-XT with an administrator
  approving the prompt, the install step ran as the administrator and put the
  configuration folder in the administrator's profile. The Editor now creates
  the folder, sets its permissions and moves the old configuration into it as
  the user, before asking for elevation. The elevated step only checks that
  the folder is a real folder in a local user profile (no links along the
  way) and records it, without creating, re-permissioning or copying
  anything in that folder; if the check fails, it keeps the old behaviour
  ([#384](https://github.com/115dkk/EqualizerAPO-XT/pull/384)). This was checked with unit
  tests on this machine; an install with a second, administrator account
  approving it was not run.

## v2.54.17 — 2026-09-25

- **The Editor's channel lists follow `Device:` and `Stage:` lines.** The
  channels each line offers (a VST row's channel fill, the Channel and Copy
  pickers) were worked out without looking at `Device:` or `Stage:`, so a
  `Channel:` line inside a block for another device still narrowed the lines
  below it in the Editor, though the engine skips it. They now follow the
  engine. Which `If` branch runs cannot be known while editing, so each
  branch starts from the channels at its `If` line and the lines after
  `EndIf` continue from the `If` branch; `docs/FilterListUiPolicy.md`
  describes this.
- **The legacy VST row no longer marks valid channel fills as missing.** A
  fill entry written as a position number (`1`) or an alias (`SL`) was
  painted red on the legacy row although the engine accepts it; the legacy
  row now judges fills the way the card does, and both rows share one plug-in
  session, so a VST feature lands in both ([#381](https://github.com/115dkk/EqualizerAPO-XT/pull/381)).

## v2.54.16 — 2026-09-25

- **Korean and other non-English text in the Device Selector's command-line
  output is readable.** Its headless messages were converted to the ANSI code
  page and came out garbled; they are now written as Unicode to a console and
  as UTF-8 otherwise. Paths ending in a backslash, or containing quotes, now
  survive when the Editor restarts the Device Selector or when a Voicemeeter
  shortcut is written.
- **A configuration folder whose registry value cannot be read is left
  alone.** When the Editor could not read the configured ConfigPath, its
  first-run migration treated the value as if no folder were set; it now
  keeps the configured folder and logs why.
- **More failures reach the log.** Qt warnings and errors are now written to
  `Editor.log` and the Device Selector's log, as are a failed APO
  registration, a failed Velopack update check at restart and a failed
  Device Selector launch on the first run ([#380](https://github.com/115dkk/EqualizerAPO-XT/pull/380)).

## v2.54.15 — 2026-09-25

- **The subwoofer routing screens show the same numbers.** With no device
  selected, the card and the response graph assumed 48 kHz for the headroom
  trim, while the editor dialog showed "Unavailable"; all three now show the
  48 kHz trim. The dialog's gain field, which sets the adjustment before the
  LFE path, is labelled "LFE gain adjustment", and the Minimal card's
  accessible name for its value, which adds up every gain on that path, is
  "Effective LFE gain". The card now reads a group's crossover from the same
  path the dialog does. In the SubwooferRouting VST3 plug-in, the headroom
  trim shown in its controls is computed at the sample rate the host runs,
  instead of always at 48 kHz ([#379](https://github.com/115dkk/EqualizerAPO-XT/pull/379)).

## v2.54.14 — 2026-09-25

- **ASIO: a late block no longer makes the output jump.** With the separate
  host process in pipelined mode, the output runs one block behind. When the
  host fell behind, the ASIO app got the current block's unprocessed input,
  a block early, so the sound skipped forward and back. It now gets a copy of
  the previous block's input, which keeps the timeline. The ASIO host also
  checks the shared stream header more strictly (sample rate between 1 kHz
  and 1 MHz, terminated names, slot layout recomputed from the format), logs
  when it cannot watch the app's process, keeps its buffers when the app's
  callbacks do not finish in time instead of releasing them under the app,
  and refuses an ASIO driver entry whose CLSID is not a GUID ([#378](https://github.com/115dkk/EqualizerAPO-XT/pull/378)).

## v2.54.13 — 2026-09-25

- **v2.54.12 was not published; this release carries its change.** No
  installer was released under v2.54.12. The unplugged-device fix listed
  under v2.54.12 ships in this release.
- **A VST plug-in that reports latency no longer delays its own output a
  second time.** The latency compensation delayed every channel of the
  filter by the plug-in's reported latency, including the channels the
  plug-in had just processed, which were already late by that amount. The
  processed channels came out twice as late, and the channels passed through
  once as late, so the two still did not line up. Now only the channels the plug-in does not
  write (the ones an explicit bus layout or a channel fill passes through)
  are delayed, so they line up with the processed ones ([#377](https://github.com/115dkk/EqualizerAPO-XT/pull/377)).

## v2.54.12 — 2026-09-25

- **An endpoint's "Use in ASIO apps" entry notices an unplugged device.** When
  the device behind the entry disappeared (a USB DAC pulled out), the stream
  kept waiting for it and the ASIO app heard nothing until it was restarted.
  The stream now ends when Windows reports the device invalidated, or after
  four 500 ms waits with no signal from the device, and asks the app to reset
  ([#375](https://github.com/115dkk/EqualizerAPO-XT/pull/375)). This was checked with unit tests on synthetic input; unplugging
  real hardware was not tried.

## v2.54.11 — 2026-09-25

- **Lines below a `MultiConvolution` line can select the channels it
  creates in the Editor.** A `MultiConvolution` line that writes to a new
  channel, such as `Wet=0`, creates that channel in the engine, but the
  channel pickers on the lines below it in the Editor did not offer it. They
  now do, as they already did for channels created by `Copy`. A `Filter` line
  whose type the engine rejects, such as `ON pk` in lower case, is no longer
  drawn as a card of that type, and the Editor no longer writes an
  out-of-range channel number to its log each time it refreshes the channel
  lists ([#370](https://github.com/115dkk/EqualizerAPO-XT/pull/370)).

## v2.54.10 — 2026-09-25

- **`Include` takes quoted file names and environment variables, and a link
  to a network share is refused like the share.** `Include: "my presets.txt"`
  and `Include: %USERPROFILE%\eq\room.txt` now load, as they always did for
  `Convolution`, and the Editor's Include card and its import of a
  configuration folder read such lines the same way. A path that looks local
  but leads through a symbolic link or junction to a network share is now
  refused on its line like a share written out, and the Editor's file cards
  say so instead of showing the file as usable. A configuration kept on a
  share may now name that share in the `\\?\UNC\server\share` form too, a
  local path written as `\\?\C:\...` is no longer refused, and an
  `Include:` with no file name is reported on its line. A file chosen in a
  legacy Convolution or MultiConvolution row is now written the way the
  cards write it: relative to the configuration folder unless it lies more
  than one level above it, so a file in a sibling folder is no longer
  written as an absolute path ([#369](https://github.com/115dkk/EqualizerAPO-XT/pull/369)).

## v2.54.9 — 2026-09-25

- **More configuration mistakes are reported on their line.** A misspelled
  `Stage`, an `ElseIf`, `Else` or `EndIf` with no `If` before it, an `If`
  with no `EndIf` (now on the `If` line itself), and an `Include` nested too
  deep went only to the log; the Editor now shows them on that line's card as
  a tooltip, as it does for other unusable lines. When a filter fails while
  being set up, the configuration is still not applied as a whole, and both
  the log and the Editor now name the line that caused it. The Editor says so
  in plain words: a notice at the bottom of the window names the line and
  file and says the previous settings keep playing, the analysis panel reads
  "Not applied" and draws no curve, and the line's card explains what to
  check. The engine's error text stays in the log
  ([#368](https://github.com/115dkk/EqualizerAPO-XT/pull/368)).

## v2.54.8 — 2026-09-25

- **The Voicemeeter client no longer holds up audio while it sets up strips.**
  When Voicemeeter reported a different set of strips, the client loaded the
  configuration for every strip while the audio callback waited for it; the
  engines are now prepared first and swapped in at once. Applying the Device
  Selector also no longer turns on the debug privilege when no Voicemeeter
  client is running, and turns it back off after checking one
  ([#367](https://github.com/115dkk/EqualizerAPO-XT/pull/367)).

## v2.54.7 — 2026-09-25

- **A driver's own effects keep running when an endpoint's ASIO entry cannot
  be read.** When the audio service starts the EQ on an endpoint, the EQ reads
  the endpoint's install record, which says which of the driver's own effects
  it runs behind. It read the endpoint's ASIO entry in the same step, and when
  that entry could not be read it dropped the whole record: the driver's
  effects stopped and a recording endpoint was treated as a playback one. An
  unreadable ASIO entry now counts as none, and the EQ no longer asks Windows
  for the default device from inside the audio service ([#363](https://github.com/115dkk/EqualizerAPO-XT/pull/363)).

## v2.54.6 — 2026-09-25

- **The device test and ASIO pipes answer only the programs they are for.**
  Any account could add its own instance of the Device Selector's device
  test pipe and receive what the audio service sent, and the ASIO driver
  sent its stream request to whichever program held the engine host's pipe
  name. Both pipes now name who may use them, their servers refuse a name
  another program took first, and the driver checks that the program
  serving the pipe is the engine host. A host that stops answering now fails
  the application's open call within seconds instead of hanging it
  ([#361](https://github.com/115dkk/EqualizerAPO-XT/pull/361)).
- **The 32-bit ASIO driver can start the engine host.** It ships alone in the
  `x86` folder and looked for the host there, so a 32-bit application could
  open an ASIO entry only while the host was already running. It now starts
  the host from the install folder. A unit test covers where it looks; it
  has not been run with a real 32-bit application ([#361](https://github.com/115dkk/EqualizerAPO-XT/pull/361)).

## v2.54.5 — 2026-09-25

- **A device whose driver locks its effect settings is no longer offered for
  an install that loses them.** When a driver kept its endpoint's effect
  settings (the FxProperties key) from being read, the Device Selector took
  that as "no driver effects", and installing there took ownership of the
  key without recording the driver's effects, so uninstalling could not bring
  them back. Such a device is now left out of the device lists in the Device
  Selector and the Editor and written to the log, like any device whose
  registry keys cannot be read. Before, one device whose other keys could
  not be read emptied the Device Selector's whole list with an error
  ([#365](https://github.com/115dkk/EqualizerAPO-XT/pull/365)).

## v2.54.4 — 2026-09-25

- **`LoudnessCorrection` reads an attenuation written with a decimal comma.**
  `Attenuation 0,5` was accepted but read as 0; it now reads as 0.5, like a
  decimal comma everywhere else in the configuration. The commands that read
  numbers now share one reader: `MultiConvolution` no longer takes `inf`,
  `nan` or hexadecimal text as a factor, and `Copy` no longer takes
  hexadecimal text ([#364](https://github.com/115dkk/EqualizerAPO-XT/pull/364)).

## v2.54.3 — 2026-09-25

- **Benchmark.exe on ARM64 applies every filter in the configuration.** The
  ARM64 build was linked without the option that keeps every filter in the
  program, so filters nothing else in it referred to were left out and their
  configuration lines were skipped as unknown commands. Every build of the
  programs that contain the audio engine now takes its link settings from one
  shared file ([#360](https://github.com/115dkk/EqualizerAPO-XT/pull/360)).

## v2.54.2 — 2026-09-24

- **A failed ASIO entry change is put back and reported.** Turning an ASIO
  driver's entry on, off or changing its options wrote the record, the
  driver-list entry in both registry views and the start-at-boot value one
  after another; a failure midway left a record without an entry, and
  nothing was logged. The Device Selector now applies the change in one step
  that it undoes on failure, writes the outcome to its log, and a missing
  install folder is reported the same way for ASIO drivers as for devices
  ([#359](https://github.com/115dkk/EqualizerAPO-XT/pull/359)).

## v2.54.1 — 2026-09-24

- **Benchmark.exe stops with an error instead of hanging on a short read or
  write.** When libsndfile returned no frames before the expected count, the
  input and output loops spun forever; they now print the reason and exit
  with code 1. The `--from` help text now states the real default (1.0 Hz)
  ([#353](https://github.com/115dkk/EqualizerAPO-XT/pull/353)).
- **A VSTPlugin line keeps parameter values written as `-0.5` or `.5`.** In
  the key-value form (`VSTPlugin: Library ... Gain -0.5`), a value that did
  not start with a digit was read as a parameter name, so the parameter was
  dropped and the next token's value was filed under the name `-0.5`. Values
  starting with a sign or a decimal point are numbers now; the
  `ParamName <name> <value>` form still works ([#353](https://github.com/115dkk/EqualizerAPO-XT/pull/353)).
- **ARM64 handles very quiet signals the way x64 does.** On x64 the engine
  flushes subnormal numbers (the tail of a signal decaying below about
  -300 dB, such as a filter's feedback ringing out) to zero; the ARM64 build
  did not, so the same configuration produced slightly different and slower
  output there. ARM64 now sets the matching flush-to-zero mode for each
  processed block ([#353](https://github.com/115dkk/EqualizerAPO-XT/pull/353)).
- **Closing the setup window no longer stops the install.** Closing
  `EqualizerAPO-XT-Setup.exe` during the download used to cancel it, while
  closing it a moment later, during the checksum check, did not, and the
  Velopack installer then appeared behind a window that was already gone.
  Now closing only hides the window at every step: the install carries on,
  and if a step fails afterwards the window comes back with the error. Exit
  code 5 is retired ([#353](https://github.com/115dkk/EqualizerAPO-XT/pull/353)).

## v2.54.0 — 2026-09-24

- **A Windows device's ASIO entry has the options a driver's entry has.**
  Ticking **Use in ASIO apps** for a playback or recording endpoint in the
  Device Selector now unfolds **Remove the buffer** with its **Wait time**,
  **Start the engine host automatically at boot** and **32-bit host
  support** under it, the options an ASIO driver's entry already offered.
  Until now the endpoint's entry always ran with the extra buffer, could not
  start the host at boot, and was not registered for 32-bit applications.
  The command-line option `--exclusive-mode-eq` is now `--asio-entry`; the
  old name still works ([#351](https://github.com/115dkk/EqualizerAPO-XT/pull/351)).

## v2.52.0 — 2026-09-24

- **UpdateChecker.exe is no longer shipped.** The Editor already downloads a
  new release in the background and applies it when it closes. The separate
  notify-only tool had not been started automatically since the NSIS
  installer was removed, and on the `x64-avx` channel it could offer another
  channel's installer, because it matched installer names by prefix. An
  update removes it from the install folder ([#352](https://github.com/115dkk/EqualizerAPO-XT/pull/352)).

## v2.51.2 — 2026-09-24

- **Uninstalling no longer leaves the PC without sound when one audio device
  cannot be read.** The uninstall step stops the Windows audio service, then
  removes the APO from every device; one device whose registry entries could
  not be read stopped it there, with the service still stopped, until a
  reboot. Each device is now handled on its own, a failure is logged and the
  rest are still cleaned, and the audio service is started again on every
  path. Device Selector's `/u` does the same ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **LoudnessCorrection no longer applies a random attenuation at the reference
  volume.** With the system volume exactly at the reference point the filter
  computed its preamp from an uninitialised value, and returning to that
  volume kept the previous volume's attenuation ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **Editing a switched-off line no longer switches it on.** Touching the Copy
  routing grid of a line turned off with the power button dropped the `#` and
  put the copy back into the chain; a VST card writing its plugin state back
  did the same. The routing grid is now disabled on a switched-off line, and
  every card keeps a switched-off line switched off ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **A failed save no longer marks the tab as saved.** The tab lost its `*`
  even when the file could not be written, so closing it did not ask, and
  "Save as" adopted the new name anyway. In instant mode a change made in the
  last 200 ms before closing a tab or the window is now written first ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **The configuration folder is right for user names outside the system code
  page.** The installer derived the folder from an ANSI copy of
  `%LOCALAPPDATA%`, so a character the code page cannot hold became `?` and the
  audio engine read a folder that does not exist. The variable is now read as
  Unicode, and the Editor and its file dialog find the folder by one rule
  ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **Device Selector no longer closes when an install step fails.** An error
  from the ASIO entry or from the device test's fallback reinstall ended the
  program instead of being reported. The command-line device test now reports
  a test that stopped early as a failure instead of "the APO is alive", and a
  translated message on its console is no longer cut at the first non-ASCII
  character ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **Filter lines with a frequency, Q, bandwidth or slope of zero or below are
  reported as errors**, and a band exactly at the Nyquist frequency passes the
  signal through instead of ringing without bound ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **ASIO entries follow the device.** Removing the ASIO entry of an endpoint
  that was renamed after it was created left the old entry in every DAW's
  driver list; a non-ASCII endpoint name (a Korean "스피커") reached the
  engine and the device list garbled, so a `Device:` line naming it never
  matched; and the 32-bit driver needed the x86 Visual C++ runtime, which the
  installer does not provide ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **Opening the panel of a VST2 plugin without an editor no longer crashes the
  Editor**, and a panel that cannot open reports it on the card instead of
  showing an empty window ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- **The bundled fonts come back after the Editor restarts itself** (language
  or interface-mode switch); every skin fell back to the system font until the
  next launch ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).
- The analysis graph's peak gain includes the Nyquist bin; the first session
  after installing opens Device Selector once even when the Editor restarts
  itself; a configuration that reads a registry key that does not exist no
  longer logs the same error every second; `tools/Repair-EqualizerAPO.ps1`
  grants the configuration folder the same Modify right as the installer
  instead of Full control ([#349](https://github.com/115dkk/EqualizerAPO-XT/pull/349)).

## v2.51.1 — 2026-09-19

- **A configuration line can no longer make the audio service open a network
  share or a device path.** `Include`, `Convolution`, `MultiConvolution`,
  `SubwooferRouting: Profile` and `VSTPlugin: Library` opened whatever path
  the line named, and the engine runs as LOCAL SERVICE inside audiodg.exe
  reading a file any user of the PC may edit, so one line naming
  `\\host\share\...` made the service authenticate to that host with the
  machine account. Such a path is now refused with the reason on that line
  (log and Editor card) and the rest of the file still loads; a configuration
  that itself lives on a network share may still reference that share. Local
  paths of every shape are untouched ([#346](https://github.com/115dkk/EqualizerAPO-XT/pull/346)).

## v2.51.0 — 2026-09-03

- **The minimal skin's knob is a register drum, rolled by dragging up and
  down.** The hairline arc read badly as a knob (issue #338). The knob is now
  seen edge-on like an adding machine's register: hairlines spaced as a
  cylinder's surface roll with the value, the figure sits in a two-rule
  window, index ticks against the rims are the reading line, and a travel
  rule on the right shows the position in range (folded when a crowded row
  squeezes the knob, so the figure keeps its size). Because a drum is rolled
  rather than turned, dragging it is vertical: press to grab it where it is,
  drag up to raise the value (200px for the whole range, Shift for a tenth
  of the rate), and the surface moves with the pointer one to one. The
  other skins keep their rotary knobs
  ([#340](https://github.com/115dkk/EqualizerAPO-XT/pull/340)).

## v2.50.8 — 2026-09-02

- **Korean text in the skins stays on the bundled typeface even when a
  same-named font is installed system-wide.** The Editor ships DM Sans, DM
  Mono, Pretendard and Sarasa Mono K, but registered them under their public
  family names, so a Pretendard (or a variable DM Sans) installed on the
  machine merged into the same family and took over its faces: on such a
  machine the studio, soft and matrix skins drew menus, labels and the title
  bar in a Thin Noto Sans KR or in Malgun Gothic while rack looked right. The
  bundled fonts now carry private family names (`EAPO Sans`, `EAPO Mono`,
  `EAPO Sans KR`, `EAPO Mono K`), every skin sheet names the bundled Korean
  fallbacks explicitly, and minimal's Korean text finally lands on the
  monospace Sarasa face it has bundled since v2.2.1.
- **The analysis graph keeps its size across skin switches.** The dock's
  minimum size was whatever the active skin's control bar and title added
  up to, and the skins differed by up to 20px, so a graph dragged down to
  its smallest size grew when switching from rack to minimal (or to any
  other skin). All five skins now share one floor.

## v2.50.7 — 2026-09-01

- **An ASIO entry offers honest buffer sizes after a sample-rate change.**
  The exclusive-mode target converted the device's minimum period into
  frames once, at the endpoint's own rate, so a DAW that switched the
  entry to another rate was offered sizes computed for the old one and
  the stream could fail to open. The minimum is stored as time now and
  converted at the current rate on every query.
- **An ASIO stream that fails to start says so, and one that dies can be
  restarted.** Starting used to report success before the devices
  actually started; a failure there, or a device vanishing mid-stream,
  left the entry claiming it was running while further start calls did
  nothing. The real start result now reaches the app, an abnormal end
  asks the DAW to reset the driver, stopping no longer waits up to half
  a second, a device that cannot be re-activated fails cleanly instead
  of crashing, and the streaming thread no longer allocates memory or
  tears shared counters mid-period.
- **An oversized recording packet no longer breaks the ASIO capture
  path.** The guard for packets larger than the pending queue released
  only part of the packet, which WASAPI rejects, killing the very drain
  it was defending. Packets are now always released whole.
- **Korean device names reach the DAW as Korean.** The ASIO driver name
  folded every non-ASCII character to '?'; it now converts through the
  system codepage.

## v2.50.6 — 2026-08-31

- **The ASIO engine host validates stream geometry before trusting it.**
  The shared audio ring's sizes were computed in 32-bit arithmetic with no
  channel or frame bounds, and the host accepted whatever geometry the
  connecting wrapper announced, so a corrupted or hostile wrapper process
  could make the host write past its mapping. Both sides now enforce
  explicit bounds (64 channels, 65536 frames), recompute sizes in 64-bit,
  and reject a session whose header disagrees, before any audio moves.

## v2.50.5 — 2026-08-31

- **Checking for updates can no longer hang forever on a silent server.**
  The update check armed its 10-second timer but never started it and set
  no transfer timeout, so a server that accepted the connection and never
  answered left an invisible background process waiting indefinitely. Both
  bounds are live now.
- **The Editor family no longer loads GUI plugins from a
  working-directory "qt" folder.** When the executable path could not be
  resolved, the apps fell back to a path relative to whatever directory
  they were started from; they now rely on Qt's default search alone, and
  the five duplicated executable-path lookups were consolidated into one
  shared helper with consistent failure handling.
- **Crash reports capture the last action more reliably.** The note the
  crash reporter records was read without synchronization while the UI
  thread could still be rewriting it; it is now published atomically, so
  the report cannot scan past the end of a half-written note.

## v2.50.4 — 2026-08-31

- **A configuration file locked by another program can no longer freeze the
  audio engine or the Editor forever.** The shared-file retry loop had no
  bound, so a config held exclusively (editor, backup, antivirus) could hang
  audiodg's teardown or the Editor UI indefinitely. The retry now stops
  after 10 seconds and the engine's copy also stops the moment the engine
  shuts down.
- **Closing the device test dialog no longer kills its worker mid-write.**
  The test thread was terminated forcibly, which could leak a stuck pipe
  thread, skip its registry cleanup and abandon COM state. It is now asked
  to stop, given time to unwind, and detached with a log line in the worst
  case.
- **The analysis panel no longer draws a superseded configuration's
  curve.** A result computed for an outdated request is discarded instead
  of flashing on screen for one refresh before the current one replaces it.

## v2.50.3 — 2026-08-31

- **Opening an ASIO stream no longer fails at random right after launch.**
  The wrapper announced its shared audio ring only after asking the engine
  host to attach, so a fast host could inspect the still-empty ring first
  and reject the stream. The host now waits for the announcement (bounded,
  watching the wrapper process) before validating.
- **The default (pipelined) ASIO mode no longer stalls the driver callback
  when the engine host hangs.** The callback used to wait at least 20 ms
  (eight periods) inside the driver's buffer switch before giving up on a
  stalled host. It now checks for the previous block without any kernel
  wait (a pure spin of at most 10% of one period, capped at 0.5 ms),
  passes unprocessed audio through, and writes the stream off only after
  about eight unanswered periods in a row.
- **ASIO teardown and host shutdown are more robust.** Driver callbacks
  that race a stream teardown are fenced per slot, so a stalled callback
  can no longer reach freed memory or another stream's wrapper, and the
  engine host now owns and joins its serving threads on exit instead of
  leaving them detached.

## v2.50.2 — 2026-08-30

- **A switched-off row no longer shows a live "Locate..." button.** When an
  Include, Convolution or VST row whose file is missing was switched off,
  its Locate button kept the lit look of the running row (rack, studio and
  matrix) even though the whole body was disabled, so it invited a click
  that did nothing. Every skin now draws the card's action buttons in its
  own disabled grammar (rack: powered-down cap, studio: unlit glass,
  matrix: dashed cancelled cell, soft: dashed sleeping pill, minimal: the
  sheet's button sleep), and a pointer resting on one cannot relight it.

## v2.50.1 — 2026-08-30

- **The ASIO entry keeps a small buffer on drivers that cannot.** Some
  drivers accept a small exclusive-mode period and then signal at their own
  coarser cycle (a virtual cable: every 10 ms against a 5.8 ms period), so
  most of each cycle went unplayed and the stream sounded gapped and thin at
  small buffers. The entry now asks Windows for a 1 ms timer while it
  streams, as DAWs do, and watches a stream's first signals: a driver that
  signals slower than the period gets its device buffer widened to the
  smallest multiple of the application's buffer that covers its cycle, with
  that many buffers served per signal, so the application keeps its buffer
  size and every sample plays; the added latency is reported to the
  application. `AsioProbe` prints the driver's signal spacing and the bridge
  it settled on.

## v2.50.0 — 2026-08-30

- **Any playback or recording endpoint can be offered to ASIO applications.**
  An application in WASAPI exclusive mode never passes the audio engine, so
  no APO can reach it. The ASIO wrapper now has a second kind of target:
  tick **Use in ASIO apps** on an endpoint's options page in the Device
  Selector, and `<device> - <endpoint> (EQ APO XT)`
  appears in the ASIO driver list. An application that picks it opens the
  endpoint in exclusive mode - no mixing, no resampling, the device's
  smallest period, the rate the application asks for - and the EQ runs on
  the way, as it does for a real ASIO driver. For onboard audio, HDMI, USB
  DACs and headsets that came without an ASIO driver, and virtual cables.
  A playback endpoint gives an output device, a recording endpoint an input
  device; the entry goes with the APO installation
  ([docs/features/asio.md](docs/features/asio.md)). CI opens the entry the
  way a DAW does on a virtual cable and hears the preamp on the far side.
- **Which streams reach the EQ, written down and gated.** Shared streams
  and low-latency shared streams (an application asking the engine for a
  small buffer) pass through; raw streams pass the post-mix stage only;
  exclusive-mode and ASIO streams pass nothing, which the entry above and
  the wrapper are for. The wiki's troubleshooting section says so. The
  capture gate now also measures the playback side at the engine's smallest
  period, fresh and after a running graph switches, with a convolution in
  the configuration; the maintainer's cable answered -20 dB in every case
  at 96 and 128 frames.

## v2.49.0 — 2026-08-29

- **The EQ reaches voice-chat microphone streams on drivers that declare
  processing modes.** A device the Device Selector registered in the stream
  slot was listed for the Default processing mode only. On drivers that
  declare modes (Realtek, Intel SST and the like) a microphone stream tagged
  Communications - Discord, Teams, every voice-chat app - or Speech went past
  the APO untouched while a plain recorder heard the EQ, and the same held
  for playback streams in the Media, Movie and Communications modes. A slot
  Equalizer APO populates is now listed for every mode of its direction
  (Default, Communications, Speech for recording; Default, Media, Movie,
  Communications, Notification for playback; a list the driver wrote stays).
  An existing installation takes the new list after an uninstall and
  reinstall from the Device Selector (untick, OK, tick, OK).
- **Recording devices are no longer marked "(experimental)".** The label
  marked devices whose driver publishes no effect chain - most microphones
  and every virtual cable - because installing has to create the registry
  key the driver never made. That path is now proven on every build: a CI
  gate installs a real virtual cable driver, registers the APO on its
  recording side through the product's own Device Selector, and measures
  that a recording app hears the configured preamp, in the default and the
  communications mode, and unity again after the uninstall. The gate also
  showed why such devices are registered in the legacy pre-mix slot: a
  driver that declares no modes is fed through the legacy slots only, and
  the same APO in the stream slot is never loaded
  ([docs/features/capture.md](docs/features/capture.md)).
- **Device Selector from the command line.** `DeviceSelector
  --install-endpoint {endpoint-guid}` and `--uninstall-endpoint` do what the
  dialog's OK does for one endpoint, run the same device test, and exit 0
  when the APO reported itself alive from inside the audio engine;
  `--install-mode lfx-gfx|sfx-mfx|sfx-efx` pins a slot pair. For support
  sessions over a terminal and for the CI gate. Elevation is required, as
  for the dialog; every line also goes to `DeviceSelector.log`.

## v2.48.1 — 2026-08-29

- **Installers are back to about a quarter of their size.** From v2.38.0 to
  v2.48.0 every installer was about 250 MB because the release packaging
  copied the Qt build's precompiled headers and generated sources (about
  1 GB unpacked) next to the program; nothing used them. They are excluded
  again, the packaging step now fails if any such file gets in, and the
  installation folder shrinks accordingly on the next update.

## v2.48.0 — 2026-08-29

- **The Device Selector opens at a readable size.** It used to open at the
  smallest size its list allowed, which on a fresh install (nothing resized
  yet) left the device names cramped. It now opens at 760 by 640 or the
  screen's room, whichever is smaller, and can still be resized.
- **The license texts are installed with the program.** `License.txt`
  (GPL version 2 or later, the program's license) and `License-gpl-3.0.txt`
  (GPL version 3, which the ASIO wrapper built on the Steinberg ASIO SDK is
  distributed under) now sit in the installation folder; before this the
  installer shipped neither. Fork-authored source files carry an
  `SPDX-License-Identifier: GPL-2.0-or-later` notice, and the README states
  which license covers what.
- **ASIO applications get the same config.txt.** Every ASIO driver on the
  machine now appears in the Device Selector's playback and capture lists,
  marked `ASIO`; ticking it registers a `<driver> (EQ APO XT)` entry that a
  DAW, foobar2000 or any ASIO host can pick instead of the driver itself. The
  wrapper stays thin inside the application: it hands each buffer to
  `EqualizerAPOHost.exe`, a separate process that runs the engine (so FFTW,
  VST hosting and the rest never enter the DAW, and 32-bit hosts get the
  64-bit engine), starts on demand, loads the configuration before the device
  opens so the first buffer is already processed, and leaves a minute after
  the last stream. `Device: ASIO <name> {CLSID}` selects a stream; without a
  `Device:` line filters apply to ASIO and endpoints alike; `Stage: capture`
  covers the input direction. The default hands out the previous buffer (one
  buffer of latency, reported to the host), which on a Topping USB Audio
  Device at 64 frames processed every one of 450,005 buffers in ten minutes,
  all but three round trips under 100 us and the worst 2.5 ms outlier
  absorbed by that buffer; a synchronous mode without the extra buffer is the
  **Remove the buffer** checkbox in the Device Selector's troubleshooting panel, with how long a
  buffer waits for the host (a quarter of the buffer, half, three quarters).
  The same panel has two options that are off by default: start the engine
  host at boot, and 32-bit host support (the entry for 32-bit applications,
  no longer registered unasked). Verified on CI by a fake ASIO driver and a probe
  that hashes what reached the "hardware" against the engine's direct output,
  through the real host process and the real DLLs, plus 500 unit checks on
  the wrapper, the ring and the device records ([#310](https://github.com/115dkk/EqualizerAPO-XT/issues/310),
  [#311](https://github.com/115dkk/EqualizerAPO-XT/pull/311), [#312](https://github.com/115dkk/EqualizerAPO-XT/pull/312),
  [docs/features/asio.md](docs/features/asio.md)). Built against the Steinberg
  ASIO SDK 2.3.4 under its GPLv3 option; the combined work is GPLv3.

## v2.47.1 — 2026-08-28

- **Minimal skin: the Copy and MultiConvolution step list is editable
  again.** Double-clicking a source opened a field the size of the source
  chip, so with the skin's field padding even "L" was cut off, and the field
  only ever read a gain: typing a port ("1") or a channel ("R") into it
  changed nothing, which forced every simple MultiConvolution mapping through
  the raw line editor. The field is now a full-width source editor that shows
  the source exactly as the line writes it ("0.5*L") and reads the same
  grammar back - retype the channel or port, the factor, or both; a bare
  factor keeps the channel, an empty field removes the source - and completes
  channel names from the step's own hint list. The add-channel prompt is
  sized to its line as well. A new offscreen gate (`--routing-edit-test`)
  holds the hint list, the editor width and the retyped-port case, together
  with the ALL behaviour below
  ([#309](https://github.com/115dkk/EqualizerAPO-XT/pull/309)).
- **Channel and Device cards: picking a chip while ALL is on now narrows to
  that chip.** Every skin held the individual chips inert while ALL / All
  devices was checked, so ALL had to be unchecked by hand before any seat
  would take a click. The chips stay live: the first pick releases ALL and
  becomes the selection, later picks accumulate as before
  ([#309](https://github.com/115dkk/EqualizerAPO-XT/pull/309)).

## v2.47.0 — 2026-08-28

- **Plugin panels can now be heard, not just seen.** A VST plugin that
  generates its own signal while its panel is open - the Open XTC RACE
  calibration noise, a test sweep - used to stay mute in the Editor: the
  preview feed ran the audio through the plugin but discarded every
  processed sample. The Editor now plays such self-generated audio through
  the default output device, starting a few seconds after the system has
  gone quiet and stopping as soon as the plugin does. Audio that merely
  passes through the plugin is never played (the audio service already
  plays it), so nothing doubles and nothing feeds back. Setting the
  `EAPO_DISABLE_PANEL_MONITOR` environment variable turns this playback
  off while keeping the panel meters alive
  ([#308](https://github.com/115dkk/EqualizerAPO-XT/pull/308)).

## v2.46.1 — 2026-08-27

- **Card titles are translated in German, French and Chinese too.** The
  filter card titles (peaking, low-pass, notch, ...) and the remaining
  untranslated card heads (Hilbert transform, Velvet decorrelator, IIR
  filter, Subwoofer routing, If / Else if / Else / End if / Eval) now follow
  each catalog's own terms instead of showing English
  ([#307](https://github.com/115dkk/EqualizerAPO-XT/pull/307)).

## v2.46.0 — 2026-08-27

- **The minimal skin drops its resting blue.** The selected and focused rows,
  the checked buttons and the engaged Channel/Stage chips all wore blue at
  rest, against the skin's own "accent only while active" rule. The list
  cursor now reads as a terminal cursor (ink hairline, reverse-video row
  number), engagement is the same ink-and-ground swap the Device chips
  already used, and the header's channel-scope letters print in the same
  designed console inks as the Copy listing instead of colored chips
  ([#303](https://github.com/115dkk/EqualizerAPO-XT/pull/303)).
- **Four skins' light modes are less bright.** After a report that the light

## v2.45.0 — 2026-08-27

- **Every skin's light mode is less bright.** After a report that the light
  backgrounds glare, every near-white surface steps down - deepest in Studio
  and Minimal, mid-step in Signal Matrix, a mild step in Soft, and the
  deepest step in Rack with its chroma held so the warm cream stays a cream
  instead of turning yellow (the maintainer's picks from the judged mockups)
  ([#302](https://github.com/115dkk/EqualizerAPO-XT/pull/302)).
- **Rack dark's selected frame is a warm neutral, Studio dark is darker.**
  The amber frame around the selected Rack unit both popped and glared; it
  is now a warm grey while lamps and buttons keep their amber. Studio's dark
  surfaces (background, cards, borders) step down a third; the inks are
  untouched ([#302](https://github.com/115dkk/EqualizerAPO-XT/pull/302)).

## v2.44.0 — 2026-08-27

- **Larger, heavier type in every skin.** Every text size in the editor is up
  one step (body 10pt to 11pt, the smallest labels 7pt to 8pt) and body text
  renders in the Medium weight instead of Regular, after a report that the
  editor's type read thin and small on a 27-inch screen. Cells that the
  larger type overflowed (the analysis instrument column, the Subwoofer
  Routing dialog's spinboxes, the add-channel fields) grew with it
  ([#300](https://github.com/115dkk/EqualizerAPO-XT/pull/300)).

## v2.43.0 — 2026-08-27

- **Plugin panels now show live audio.** Level meters, analyzers, and other
  audio-reactive displays inside VST plugin panels sat dead because the
  Editor never fed audio into the preview instance behind the panel. While
  a panel is open, the Editor now taps the system output via WASAPI
  loopback and runs it through that instance (the processed copy is
  discarded - the audible path stays in the audio service, unchanged).
  Diagnosed and first patched by Mephistos (DCinside) - see the new
  Special Thanks section in the README. Setting the
  `EAPO_DISABLE_PANEL_FEED` environment variable turns the feed off again
  ([#306](https://github.com/115dkk/EqualizerAPO-XT/pull/306)).
- **VST3 bundles can be picked directly.** The plugin file dialogs treat
  entering a `*.vst3` bundle directory as picking it, instead of only
  browsing into it ([#306](https://github.com/115dkk/EqualizerAPO-XT/pull/306)).
- **Panel auto-apply now defaults to on.** Moving a control in a plugin
  panel applies it to the engine immediately unless auto-apply was
  explicitly turned off before
  ([#306](https://github.com/115dkk/EqualizerAPO-XT/pull/306)).

## v2.42.2 — 2026-08-24

- **Scrolling a maximized window is smooth in the Rack skin again.** The
  brushed-metal grain was drawn as hundreds of full-width translucent
  hairlines on every repaint, which made a wheel step on a maximized QHD
  window cost ~195 ms; it is now a cached one-pixel tile stretched in a
  single blit (~39 ms, in line with the other skins)
  ([#305](https://github.com/115dkk/EqualizerAPO-XT/pull/305)).

## v2.42.1 — 2026-08-24

- **Parametric filter rows have their knob editor back.** Since v2.37.3 every
  plain "Filter:" line (peaking, low/high-pass, band-pass, notch - everything
  except the IIR and all-pass cards) loaded as a collapsed card whose body was
  the raw text instead of the knobs, and toggling the power made it obvious.
  A new CI gate now holds every valid line to a real editor through load and
  a power round trip ([#304](https://github.com/115dkk/EqualizerAPO-XT/pull/304)).
- **Fonts survive switching to the legacy rows and back.** The in-process
  restart behind the interface-mode and language switches dropped the bundled
  fonts (DM Sans, DM Mono, Pretendard) and the editor fell back to the system
  font until a full relaunch
  ([#304](https://github.com/115dkk/EqualizerAPO-XT/pull/304)).

## v2.42.0 — 2026-08-24

- **The card header's controls sit in a fixed column at the left.** Power,
  `+`, `-` and the raw-line editor used to be pushed to the far right edge of
  the window, a long glance away from the content on a wide screen. They now
  follow the row number, the way the original rows laid them out, and the
  type badge, title and summary come after them. The skins' right-edge
  readouts (minimal's watch column, matrix's readout cell, studio's `= value`)
  use the freed edge ([#299](https://github.com/115dkk/EqualizerAPO-XT/pull/299)).

## v2.41.5 — 2026-08-23

- **Adding or removing a card no longer flashes the list or jumps to the
  top.** The + and - in a card's header, and the inline text edit, used to
  rebuild every card in the document, which threw the view back to the top
  on every edit of a long configuration. They now build or remove only the
  affected card. The full rebuild behind multi-row edits, undo and skin
  switches keeps the scroll position too
  ([#298](https://github.com/115dkk/EqualizerAPO-XT/pull/298)).

## v2.41.4 — 2026-08-23

- **The legacy rows offer real channels in a VST row's channel fill again.**
  Under the heritage (legacy rows) presentation, every fill dropdown of a VST
  row listed only "Silence (-)" / "Discard (-)", while the card presentation
  offered every device channel; a stereo-to-5.1 upmixer could not be fed from
  the legacy rows at all. The legacy power-toggle wrapper around each row
  never passed the selected channels on to the row's editor. It does now, so
  the fill dropdowns list the device channels, and a `Channel:` row above the
  VST row narrows them as it should. A powered-off (`#`) `Channel:` row no
  longer narrows the rows below it in either presentation; the card
  presentation used to do that. The VST self-test gate now checks all three
  cases in both presentations
  ([#297](https://github.com/115dkk/EqualizerAPO-XT/pull/297)).

## v2.41.3 — 2026-08-23

- **The APO now ignores a device-test pipe name that could point outside the
  pipe namespace.** The DeviceSelector device test hands the APO a named-pipe
  name through the registry; the APO used to append it to `\\.\pipe\` as
  is. It now accepts only letters, digits, `_` and `-` (up to 128 characters)
  and otherwise behaves as if no test were running. The name DeviceSelector
  writes is unchanged, so the device test works as before. This closes CodeQL
  alerts #9 and #10; the two remaining registry-path alerts (#11 configuration
  directory, #12 Voicemeeter DLL location) are dismissed as false positives,
  because both values live under HKLM, which only administrators can write,
  and every reader runs with less privilege than that.
- **The weekly CodeQL scan sees registry-derived paths again.** Since v2.37.3
  every registry read goes through the `IRegistry` port, which CodeQL's
  built-in Windows models do not follow; a control scan of unchanged code
  reported all four registry alerts as gone. An in-repository model pack now
  declares the port's read methods as registry sources, and a scan with it
  re-detects #11/#12 (still dismissed) while confirming the pipe-name fix
  ([#296](https://github.com/115dkk/EqualizerAPO-XT/pull/296)).

## v2.41.2 — 2026-08-22

- **The rack fill rail speaks one relief language.** v2.41.1's mix of a
  recessed readout, a raised select cap and a machined fold key read as
  three different depths in one row; every cell and the fold now wear the
  same modest latch-down cap as the card's IN/OUT selectors, with the fold
  keeping only its pilot LED and engraved FILL
  ([#295](https://github.com/115dkk/EqualizerAPO-XT/pull/295)).

## v2.41.1 — 2026-08-22

- **The rack skin's channel-fill rails got hardware styling.** The fold
  became a machined key with a pilot LED, the channel dropdowns became
  readout windows with a milled select cap, and the window floors took a
  warm-glass tint instead of a near-black pit, in both light and dark
  ([#294](https://github.com/115dkk/EqualizerAPO-XT/pull/294)). (This
  entry was recorded after the release; the styling was reworked again in
  the next version above.)

## v2.41.0 — 2026-08-22

- **The channel fill got its editor, in every skin.** The per-slot lists
  from v2.40.0 no longer require hand-editing the line: the VST card grows
  two rails inside the card (input under the header, output under the
  body) with one channel dropdown per negotiated slot, dressed in each
  skin's own language, and the legacy row gets plain combo rows. Rails
  exist only for explicitly negotiated sides; when both exist, a fill
  switch folds them away to save space. The dropdowns offer exactly the
  channels selected at that line - `Channel:` restrictions and
  `Copy:`-created channels included - and a saved channel outside the
  selection shows in the danger color
  ([#292](https://github.com/115dkk/EqualizerAPO-XT/pull/292)).

## v2.40.0 — 2026-08-22

- **A forced VST3 bus can now take its channels from anywhere.** `Input`/
  `Output` used to consume the first channels in device order. New
  `InputChannels`/`OutputChannels` lists name the config channel for each
  negotiated slot (`Copy`-style names or numbers, `-` for a silent input
  slot or a discarded output slot), so a stereo-only plug-in can process the
  side pair, or an upmixer can feed a height bed, while every untouched
  channel passes through unchanged
  ([#290](https://github.com/115dkk/EqualizerAPO-XT/pull/290)).
- **The legacy VST row can edit the bus contract.** Plain Input/Output
  dropdowns set or remove the VST3 layout pair without switching to the
  card view ([#290](https://github.com/115dkk/EqualizerAPO-XT/pull/290)).

## v2.39.0 — 2026-08-20

- **The installed app has a readable name now.** It used to appear as
  "EqualizerAPO-XT x64-avx2" in the Start menu, on the desktop shortcut and
  in Apps & Features. New installs show up as "EQ APO XT" (baseline SSE2
  build), "EQ APO XT AVX", "EQ APO XT AVX2", "EQ APO XT AVX-512",
  "EQ APO XT AVX10" or "EQ APO XT Neon". Existing installs migrate by
  themselves: the next update renames the shortcuts and rewrites the
  Apps & Features entry ([#288](https://github.com/115dkk/EqualizerAPO-XT/pull/288)).

## v2.38.0 — 2026-08-19

- **The auto-detect installer got a real window.** Instead of a bare Windows
  progress dialog and message-box errors, EqualizerAPO-XT-Setup.exe now shows
  a dark four-step view: the CPU it detected, download progress with actual
  byte counts, the SHA-256 verification result, and the hand-off to the
  install UI. Errors appear in the window with an "Open releases page"
  button, and closing the window cancels a running download. `--silent` no
  longer shows any dialog, so scripted installs cannot get stuck
  ([#287](https://github.com/115dkk/EqualizerAPO-XT/pull/287)).
- **Fewer Windows Defender false alarms on the installer.** Releases are
  still unsigned, so Defender sometimes flagged a fresh download with the
  generic `Wacatac.B!ml` label. The installer binary is now only republished
  when its code actually changes - so its reputation accumulates on one file
  hash instead of resetting every release - and the build it downloads is
  marked with the same "from the internet" tag a browser would write before
  it runs ([#287](https://github.com/115dkk/EqualizerAPO-XT/pull/287)).

## v2.37.3 — 2026-08-19

- **"Reset all global preferences" now really resets the analysis dock's
  view choices.** The graph metric (Mag/Phase/GD) and the "include base
  delay" toggle were stored in a stray registry location that the reset
  action (and uninstall cleanup) never touched, so they survived a full
  reset. They now live with every other Editor preference; an existing
  value is migrated over once on startup
  ([#277](https://github.com/115dkk/EqualizerAPO-XT/pull/277)).
- **Broken `Filter`, `IIR`, `Delay`, and `Preamp` lines now say what is
  wrong, on the line, in the Editor.** These four command families predate
  the per-line parse reporting the other commands got, so a typo like a
  missing `Coefficients` list either logged a loose message or failed in
  complete silence. They now report through the same per-line channel:
  the Editor marks the exact line and the log records the reason with a
  file and line stamp. An `Include` line's relative path also no longer
  gets silently truncated at 260 characters
  ([#277](https://github.com/115dkk/EqualizerAPO-XT/pull/277)).
- **Installers ship the Qt `generic/` and `networkinformation/` plugin
  folders again.** windeployqt deploys seven plugin folders, but the
  release pipeline's hand-written upload list only knew five, so two were
  silently missing from every release. The folder list now lives in one
  manifest and the build fails loudly if windeployqt ever emits a folder
  the list does not know
  ([#276](https://github.com/115dkk/EqualizerAPO-XT/pull/276)).

## v2.37.2 — 2026-08-14

- **Precision Minimal's Copy and MultiConvolution channel tokens are now
  terminal ink instead of saturated color chips.** The channel colors used
  to be the cross-skin web primaries painted as solid pills, which clashed
  with the skin's monochrome terminal look. Channels are now printed as
  bare colored tokens on a palette designed after real terminal themes:
  desaturated console ink in dark mode, sunken print ink in light mode,
  with the hues re-spaced onto the eight ANSI accent families so that
  channels that used to sit 13–16° apart (rear/LFE, side/side-back) no
  longer look alike at terminal saturation. Virtual channels keep their
  dashed hairline frame
  ([#274](https://github.com/115dkk/EqualizerAPO-XT/pull/274)).

## v2.37.1 — 2026-08-13

- **Signal Matrix cards no longer show lighter speckles floating in their
  bodies.** Every card body is meant to read as one dark board panel, but
  the lighter card face leaked through the layout gaps between the body's
  editor panels, scattering pale flakes across nearly every card type (the
  effect the VST row was already cured of). The body band of every matrix
  card is now flooded with the board ground, so BiQuad, IIR, GraphicEQ,
  Copy, Convolution and the rest render as a single continuous panel in
  both dark and light mode
  ([#271](https://github.com/115dkk/EqualizerAPO-XT/pull/271)).

## v2.37.0 — 2026-08-13

- **The "not readable by the audio service" VST warning stopped being a
  phantom, and an Import button now fixes it in one click.** The warning was
  real - the audio service reads plugins with the LOCAL SERVICE account's
  rights, and a DLL under your user profile (Desktop, Downloads) genuinely
  never loads during playback - but it was only evaluated while a plugin
  panel was open, so it appeared on first load and silently vanished after a
  toggle or restart while the file stayed unreadable. The verdict is now a
  status line on the VST card computed from the path alone, stable across
  toggles, and it comes with an Import button that copies the library into
  the config directory (a location the audio service can always read, and
  one that survives updates - unlike the install directory's VSTPlugins
  folder the old message suggested)
  ([#270](https://github.com/115dkk/EqualizerAPO-XT/pull/270)).
- **Card headers no longer echo the config line's parameters.** A VST row's
  header used to print its entire base64 `ChunkData` blob through a naive
  file-name shortcut, and every other card restated its parameters as a
  small-print summary next to the title. Recognized commands now show a
  clean header (badge, title, chips); the text stays only where it is the
  content itself - notes, unknown lines, and If/Eval conditions. The
  raw-line editor in the header wears a `</>` code mark instead of a pencil
  (the pencil now belongs solely to Include's "edit the included file"),
  and the confusing in-body path pencils on the VST and convolution cards
  are gone ([#270](https://github.com/115dkk/EqualizerAPO-XT/pull/270)).

## v2.36.0 — 2026-08-13

- **Filter cards no longer print the raw config line, and the tall editor
  surfaces got compact.** The "Raw" strip under every card (and Signal
  Matrix's caption echo of the same text) is gone; the verbatim line now
  opens from a pencil button in the card header, replacing the "..." that
  looked like an options menu. A `Delay: 0 ms` line - the insert template's
  own default - opens its knob card again instead of collapsing to raw text.
  The all-pass and Hilbert cards fold their footer rows into the empty space
  beside their controls, the velvet decorrelator drops its tap plot and
  correlation readout and slims every input, the multi-convolution card no
  longer dangles a channel-mapping hint under an empty file slot, and the
  analysis panel's source/channel/resolution/position fields plus the card
  headers take a compact vertical profile, so a short graph dock and a long
  config both show more at once
  ([#268](https://github.com/115dkk/EqualizerAPO-XT/pull/268)).

## v2.35.0 — 2026-08-13

- **VST3 plug-ins can use an explicit asymmetric main-bus contract.** `VSTPlugin:`
  now accepts `Input` and `Output` layouts selected independently from `Auto`,
  mono, stereo, 4.0, 4.1, 5.0, 5.1, 6.1, 7.1, 7.1.2, or 7.1.4. Explicit layouts
  never fall back to another width: a rejected or inconsistent VST3 contract
  leaves every device channel untouched. Loaded VST2 modules quietly ignore the
  two layout keys and continue through the existing VST2 path. In the Editor,
  the VST card now carries Input/Output selectors right beside the plugin name,
  in each skin's own visual language, with a verdict lamp that reports the
  actually negotiated bus. A rejected contract says so on the card, a module
  that loaded as VST2 explains why the selectors are locked and offers to
  remove stale layout keys, and an old `Stereo input` option reopens as
  `Input Stereo, Output Auto`
  ([#265](https://github.com/115dkk/EqualizerAPO-XT/pull/265)).

## v2.34.7 — 2026-08-12

- **The Editor's right-side graph and card focus now stay under control.**
  Moving the analysis graph to the right starts it at a bounded width instead
  of crushing the filter cards into a sliver, and its source/channel controls
  now span the dock instead of stopping at a clipped-looking 250 px header.
  Card selection chrome also follows the live model again: a plain click,
  including one inside an editor field that consumes the mouse event, moves
  selection and focus to that card without leaving old cards highlighted
  ([#266](https://github.com/115dkk/EqualizerAPO-XT/pull/266)).

## v2.34.6 — 2026-08-09

- **The Editor and shared core now have enforceable module boundaries.** The
  update client uses an owned, testable session instead of hidden process
  state; picker and reference-card behavior is shared without flattening the
  five skins; every skin now lives in its own guarded module; and the root
  `helpers/` junk drawer has been replaced by domain-owned audio, DSP, Windows,
  runtime, service, text, and VST modules. This is an internal refactor with no
  intended configuration-format or visual change
  ([#264](https://github.com/115dkk/EqualizerAPO-XT/pull/264)).

## v2.34.5 — 2026-08-09

- **The Subwoofer Routing Editor remains usable when Copy routes expand.**
  Long routing matrices now scroll without pushing the response graph or dialog
  actions out of reach, Enter commits Copy's inline channel editor without
  closing the dialog, and the dark blocks beside speaker and bass crossover
  controls are gone
  ([#263](https://github.com/115dkk/EqualizerAPO-XT/pull/263)).

## v2.34.4 — 2026-08-08

- **Crash reports moved next to the logs.** The Editor's crash dumps now
  land in `%LOCALAPPDATA%\EqualizerAPO\logs\crash`, under the same folder
  the diagnostic logs use, instead of a separate `EqualizerAPO-XT`
  directory nothing else used. Old dumps are not migrated; check the old
  location for reports from earlier versions
  ([#261](https://github.com/115dkk/EqualizerAPO-XT/pull/261)).

## v2.34.3 — 2026-08-08

- **A Hilbert line that goes silent now says so in the log.** When the
  stream's block size changes, convolvers mute rather than re-initialize
  on the audio thread; Convolution and MultiConvolution reported that,
  Hilbert did not - "sound gone, log empty". All three now share one
  diagnostic and report the mute when the filter winds down
  ([#258](https://github.com/115dkk/EqualizerAPO-XT/pull/258)).

## v2.34.2 — 2026-08-08

- **Declining the Device Selector's UAC prompt no longer pops a second
  one.** Opening the Device Selector from the menu or a problem-fix
  prompt used to re-ask for elevation immediately after you said no, and
  a failed launch was silent. It now asks once and shows a short notice
  with the retry path instead
  ([#257](https://github.com/115dkk/EqualizerAPO-XT/pull/257)).

## v2.34.1 — 2026-08-08

- **The Hilbert and Velvet entries in the add-filter picker now explain
  themselves.** Both shipped without a description (the Soft skin's picker
  showed its generic "Choose the details after adding" caption); they now
  carry one like every other command, in English and Korean
  ([#254](https://github.com/115dkk/EqualizerAPO-XT/pull/254)).
- **The subwoofer template's picker entry is translated into Korean.** The
  "Subwoofer routing" template name and its "Speaker management" section
  were missing from the translation files. The rest of the subwoofer
  editor's strings are now registered for translation too, but still show
  English; translating them is scheduled follow-up work
  ([#254](https://github.com/115dkk/EqualizerAPO-XT/pull/254)).

## v2.34.0 — 2026-08-08

- **Channel pills in the Minimal skin's routing views are readable on every
  color.** Names drawn on the light pills (the slate used by non-channel
  path ids, LFE's amber, the cyan/green family) were printed in white and
  washed out - most visibly in the subwoofer dialog's output matrix; those
  pills now switch to dark ink while the darker pills keep white. The hues
  themselves are unchanged.
- **Subwoofer routing is now one configuration line instead of a page of Copy
  chains.** The new `SubwooferRouting:` command (issue
  [#246](https://github.com/115dkk/EqualizerAPO-XT/issues/246)) runs
  per-speaker-group crossovers, dedicated bass paths, preservation of the
  physical LFE input as its own source path, per-path gain/polarity/delay/EQ
  and an output summing matrix from a single JSON state, inline or from a
  `*.swxt.json` profile file. The built-in `Issue #246 - Front/Rear 4.1`
  preset reproduces the reporter's original low-level chain sample for sample
  (verified by an engine-level parity test), automatic headroom keeps the
  summed outputs below 0 dBFS, invalid states log an error instead of muting,
  and unreferenced channels pass through bit-exactly. The Editor shows a
  Subwoofer Routing card with its own badge and summary. The DSP lives in a new
  MIT-licensed SubwooferRoutingCore library shared with the plugin below.
- **A standalone Subwoofer Routing VST3 plugin ships with every release.** The
  MIT-licensed `EAPO XT Subwoofer Routing` plugin (in the `VST3\` folder of the
  install) runs the identical DSP core in any VST3 host, negotiates stereo
  through 7.1 layouts including 4.1, and exchanges the same JSON state as the
  native command, so presets move between Equalizer APO XT and a DAW
  unchanged. It exposes bypass, source-LFE gain/polarity/delay and headroom
  trim as host-automatable parameters; the full routing graph travels through
  the plugin state. It has no custom graphical editor yet - hosts show their
  generic parameter view.
- **VST3 hosting no longer mislabels 4.1 layouts as 5.0.** The host used to
  pick a speaker arrangement from the channel count alone, so five channels
  always negotiated as L/R/C/Ls/Rs and a 4.1 system's LFE was presented to
  plugins as a Center channel. Arrangements are now chosen from the actual
  channel names (`L R LFE RL RR` negotiates k41Music), the accepted
  arrangement is read back from the plugin instead of assumed, and an
  explicit per-arrangement channel mapping routes each engine channel to the
  right plugin bus slot.

## v2.33.1 — 2026-08-08

- **Moving a card up or down is instant again.** Dragging one card to a new
  position stalled for seconds on a loaded configuration (5-6 s reported on
  a fast desktop) because the move rebuilt every card in the list; the move
  now splices only the affected rows, and the moved card keeps its expanded
  state. Measured on a 174-row document: 0.8-0.9 s down to 24-82 ms per
  move, in every skin.
  ([#253](https://github.com/115dkk/EqualizerAPO-XT/pull/253))
- **Drives in the file dialog sidebar show the drive glyph again.** Since the
  sidebar gained the drive roots, every drive rendered with the folder
  pictogram in the skinned dialogs; drives now carry each skin's dedicated
  drive glyph. ([#253](https://github.com/115dkk/EqualizerAPO-XT/pull/253))

## v2.33.0 — 2026-08-07

- **Checked checkboxes show a real check mark in every skin.** They used to
  render as a plain filled accent square, so on/off read through color
  alone; the partially-checked state now shows an accent dash instead of
  looking unchecked, and the square menu indicators of the Minimal and
  Matrix skins carry the same glyph.
  ([#252](https://github.com/115dkk/EqualizerAPO-XT/pull/252))


- **File dialogs accept a pasted path and carry Explorer-style shortcuts.**
  The location dropdown is now editable: paste a path copied from Windows
  Explorer (quotes from "Copy as path" included) and press Enter to jump
  there; a full file path selects that file. The sidebar adds the upstream
  Equalizer APO config folder, the folders of recently opened
  configurations, and every drive root with its Windows display name.
  ([#251](https://github.com/115dkk/EqualizerAPO-XT/pull/251))
- **Settings > Open program folder** shows the install directory in
  Explorer. ([#251](https://github.com/115dkk/EqualizerAPO-XT/pull/251))
- **The pencil button on an Include card now opens the included file in the
  editor.** It used to turn the config line into a raw path text field, while
  opening the file was hidden behind clicking the name. Editing the path as
  text is no longer offered on Include cards; choosing a different file stays
  with Browse/Locate.
  ([#251](https://github.com/115dkk/EqualizerAPO-XT/pull/251))
- **Card rows can be dragged from anywhere on their header.** Reordering by
  drag and drop only worked from the narrow strip around the row number,
  because the summary text consumed the mouse press and the drag hit-test
  area was offset by the card margins.
  ([#251](https://github.com/115dkk/EqualizerAPO-XT/pull/251))
- **Embedded VST3 panels are stable and can be closed.** The host no longer
  force-repaints the plugin view on every idle (the VST 3 view paints
  itself), parameter edits no longer cycle the plugin's activation state on
  every knob tick (the editor holds the documented Processing state for the
  whole session, so set values and the saved state stay consistent), and the
  panel button stays visible as "Close panel" while embedded instead of
  leaving un-embedding hidden in the options menu.
  ([#251](https://github.com/115dkk/EqualizerAPO-XT/pull/251))

## v2.30.2 — 2026-07-30

- **Saving a configuration no longer intermittently fails with "Access is
  denied" while the audio engine reloads it.** The Editor writes through a
  temporary file and atomically replaces the old configuration. Creating that
  temporary file wakes the engine's directory watcher, which could open the old
  file without allowing its directory entry to be replaced; if the Editor
  committed during that short read, Windows rejected the replacement. The
  Editor now retries only that atomic commit for a bounded period, while config
  readers keep rejecting in-place writes and retain a stable view of the bytes
  they opened. A failed save also records its path, error and exact
  open/write/commit stage in
  `%LOCALAPPDATA%\EqualizerAPO\logs\Editor.log`.

## v2.30.0 — 2026-07-27

- **Hilbert phase shifting is now a built-in filter with a complete Editor.**
  `Hilbert: Shift=SL,SR Align=L,R Direction=-90` runs a normalized 1025-tap
  linear-phase FIR on the explicitly shifted channels and applies its
  512-sample latency, without the phase transform, to explicitly aligned
  channels. Its independent card edits both channel roles and ±90° direction,
  reports the fixed FIR/latency contract, and can switch the analysis graph
  directly to phase or group delay.
- **Dynamic velvet-noise decorrelation is now a built-in filter with a complete
  Editor.** Every channel receives an independently seeded, sparse unit-energy
  FIR. Dynamic mode renews preallocated kernel banks at the Evolution interval
  and crosses between them with equal-power weights; Static mode keeps one
  deterministic bank. The independent card exposes amount, time spread and
  evolution up front, a deterministic impulse preview and correlation readout,
  and density, transition, decay and variation in a real expanding Advanced
  section. Frequency-response analysis freezes a Dynamic filter to one
  deterministic bank and labels the graph as a frozen Velvet snapshot.
- Both commands have strict round-tripping grammars, allocation-free real-time
  processing after initialization, independent picker entries, five-skin
  gallery coverage including invalid, expanded and 520 px states, and
  unit/integration/audio-reference tests. A separately distributable
  MIT-licensed VST3 uses the same independently implemented portable Velvet DSP.
- **A failed install's report no longer claims it created a registry key it did
  not.** Device Selector's log lists what an install wrote, and it counted a key as
  created whenever the install touched one - including keys that were already
  there. Nothing behaved differently; the line was simply wrong in the one place
  someone reads to work out what happened ([#243](https://github.com/115dkk/EqualizerAPO-XT/pull/243)).

## v2.29.0 — 2026-07-26

- **A configuration line the engine cannot use now says which line and why.** A
  broken `Convolution:` or `Copy:` line used to produce a log entry that guessed -
  "recognized but produced no filter, likely due to malformed parameters" - and on
  screen it looked exactly like a note somebody had typed into the file. The
  command that owns the line now reports what it expected, so the log names the
  file, the line and the reason, and hovering the card in the Editor shows the same
  sentence. Nothing else changes about how a configuration loads: the lines below a
  broken one still run, because half a configuration is better than none. ([#239](https://github.com/115dkk/EqualizerAPO-XT/pull/239))

## v2.28.0 — 2026-07-26

- **When installing onto a device fails, you can now find out why.** Device
  Selector performs the install, and it wrote no log at all: the error appeared in
  a message box, and the log file people were asked for had nothing about the
  install in it, because the Editor was not the program that ran it. Install,
  uninstall and repair now record what they found on the device, what they wrote,
  and what failed with which Windows error, into
  `%LOCALAPPDATA%\EqualizerAPO\logs\DeviceSelector.log`. The error dialog says
  where that is, and says whether the device was left as it was - or, in the one
  case where undoing the change also failed, that it may be left partly changed
  and needs a reboot before another attempt. ([#238](https://github.com/115dkk/EqualizerAPO-XT/pull/238))
- **`Editor.exe --diagnose` writes an install report.** It covers the install
  path, the COM registration, whether the audio engine (`audiodg.exe`, running as
  LOCAL SERVICE) and ordinary users can read the install and config directories,
  and which audio endpoints currently have Equalizer APO in their chain. The
  report goes to the console if you run it from one, and to
  `%LOCALAPPDATA%\EqualizerAPO\logs\diagnose-<time>.txt` either way. It changes
  nothing and needs no administrator rights, which is the point: the same checks
  previously required downloading `tools/Diagnose-EqualizerAPO.ps1`. Device
  Selector accepts the same switch, but it always asks for elevation, so the
  Editor form is the one to use. ([#238](https://github.com/115dkk/EqualizerAPO-XT/pull/238))
- **A Windows version check was wrong for Windows 10 and 11.** It packed each
  decimal digit of the version into its own group of bits, so a major version of
  10 or above did not compare correctly. Nothing had asked it about a version that
  high, so nothing was misbehaving; the new diagnostics report was the first
  caller to try, which is how it surfaced. ([#238](https://github.com/115dkk/EqualizerAPO-XT/pull/238))

## v2.27.5 — 2026-07-26

- **An installation that fails partway no longer leaves a device half connected.**
  Installing onto an audio endpoint performs around forty registry changes, and
  they used to run in a straight line: if one of them failed - an ACL on a
  property the driver owns, another process holding the endpoint key - whatever
  had already been written stayed written. The device could end up with our
  pre-mix effect in place and the driver's post-mix effect still there, and
  Device Selector reported it as installed, because finding either one is what
  installed means. Repairing an installation had the sharper version of the same
  problem: it removed the installation first, and a failure in the step after
  that left the device with nothing. Install, uninstall and repair now either
  finish or put the endpoint back as they found it. Two things a rollback cannot
  take back are documented rather than hidden: permissions widened to create a
  key on a driver-locked endpoint stay widened, and the `.reg` backup of the
  driver's own effect chain stays on disk, because it is the copy you would need
  to restore it by hand ([#236](https://github.com/115dkk/EqualizerAPO-XT/pull/236)).

## v2.27.0 — 2026-07-25

- The all-pass filter is now something you can see and set. It was always in the
  configuration reference, but everything about the Editor treated it as a row in
  an import-compatibility table: it sat among the level filters, it was created
  at `Q 10`, and the analysis graph - which only ever drew magnitude - showed it
  as a straight line at 0 dB no matter what it was set to. That is the correct
  magnitude, and it is also the whole problem, because level is the one thing an
  all-pass does not change ([#228](https://github.com/115dkk/EqualizerAPO-XT/issues/228)).
  - **The analysis graph switches between magnitude, phase and group delay.** The
    switch is in the analysis control bar. Nothing is measured again when you use
    it: one analysis produces all three readings.
  - **Phase and group delay can include or exclude the configuration's bulk
    delay.** The analyzer removes it before measuring, which is what makes a
    filter's own phase readable; a checkbox puts it back. A configuration that is
    only `Delay: 10 ms` reads as flat with the box off and as exactly 10 ms with
    it on.
  - **An all-pass line written as `BW Oct 1` used to come back as `Q 1`.** The
    engine had always accepted the bandwidth; the Editor's width selector offered
    the all-pass no way to keep it, so the number was read as a Q and saved as
    one. That is a different filter - about a factor of √2 less group delay at the
    centre frequency. Both editors now keep the spelling the line was written in.
  - **All-pass filters get their own card**, with no gain control, a statement
    that the magnitude is fixed at 0 dB, and a switch that puts the analysis graph
    on a reading where the filter is visible.
  - **New: 1st-order all-pass sections**, written `Filter: ON AP Fc 100 Hz Order 1`.
    A 1st-order section turns 180° and passes 90° at Fc; a 2nd-order one turns a
    full circle at any Q, so this was previously impossible to write. `Order` is
    optional and means 2 when absent, so existing configurations are untouched.
  - **`Delay` and the all-pass now live together under "Phase & Time"** in the
    filter picker, away from the filters that change level.
  - New all-pass filters are created at `Q 0.707` instead of `Q 10`. Existing
    configurations are never migrated.
  - Two defects found on the way: the analyzer allocated twice the FFT buffer it
    needed and read the uninitialized half on every run, and an unanalyzed graph
    drew a flat 0 dB response - a measurement that had not been taken.

## v2.26.5 — 2026-07-24

- The audio processing thread no longer waits on a lock, opens a file, or
  allocates memory. Loudness correction used to hand its updated filter
  coefficients across a mutex that a background thread held while calling into
  Windows for the current volume, so the audio thread could be made to wait on a
  lower-priority thread inside the Windows audio engine - the classic recipe for
  a dropout. The handoff is now lock-free. Three filters also wrote a log line
  from inside the audio callback, which opens and closes a file in `%TEMP%`, and
  they only did so at the exact moments least able to afford it: a format change
  or a plugin crash. Those lines now come out after processing stops, at the cost
  of appearing later than they used to
  ([#226](https://github.com/115dkk/EqualizerAPO-XT/pull/226)).
  - Output is unchanged. The nine golden regression cases reproduce their stored
    baselines to the same last digit as before the change.

## v2.26.4 — 2026-07-24

- The Editor and the audio engine now agree on what counts as a command. The
  engine has always been case-sensitive, so `preamp: -6 dB` is inert text to it
  the same way `copy: remember to re-measure` has been inert in Equalizer APO
  since 1.4.2. The Editor used its own looser rule, which meant it drew a live
  card for lines the engine never ran, and touching that card could turn a note
  into a real command. Those lines now show as plain text, matching what
  actually happens to your audio. Three things follow from the same fix
  ([#224](https://github.com/115dkk/EqualizerAPO-XT/pull/224)):
  - Numbered filter lines such as `Filter 1: ON IIR Order 2 Coefficients ...`
    open the IIR card again. REW and Dirac write this form by default, and it
    was falling through to the plain-text editor.
  - A commented-out line is only offered an enable toggle when enabling it
    would actually do something.
  - Keys such as `Channel 2:` are no longer treated as commands. The engine
    never ran them, and the Editor used to rewrite them into ones it would.
- The Preamp card reads and writes gain the way the engine does. `Preamp:
  -6,5 dB` written with a decimal comma is -6.5 dB to both, where the card
  previously read -6.0 dB and silently rewrote the line on the first knob turn.
  Exponent forms are read correctly, precision is no longer truncated
  (`-6.25 dB` stays `-6.25 dB`), and a line the engine cannot parse no longer
  opens a card that would overwrite it.

## v2.26.3 — 2026-07-24

- The Editor now recognises `MultiConvolution:` lines the way the audio engine
  does. Two of the filter's source files were never listed in the Editor's own
  build, so the Editor's copy of the engine had no `MultiConvolution` factory:
  the analysis panel drew the frequency response as if those lines were not
  there, and a commented-out `# MultiConvolution:` line was treated as an
  ordinary note instead of a disabled command, so the enable toggle did not
  bring it back. Playback was never affected, because the audio processing
  object is built from a different project that always had both files. A CI
  lint now compares the two source lists and fails the build when they drift
  ([#223](https://github.com/115dkk/EqualizerAPO-XT/pull/223)).

## v2.26.1 — 2026-07-23

- The real culprit behind "the toolbar quietly empties after switching
  skins a few times" is fixed (the previous release's fullscreen-latch fix
  closed a second, unrelated way to lose the bar). Visiting the Signal
  Matrix skin creates two full-width chrome overlay layers on the toolbar,
  and every skin sheet opens with a universal `QWidget { background }`
  rule: Qt's stylesheet polish makes any widget matching such a rule paint
  a framework-level opaque fill, bypassing the overlays' own do-not-paint
  guard. From the next skin switch on, the top overlay covered every
  toolbar control while all logical state (visibility flags, geometry,
  child order) stayed healthy — which is why flag-based checks kept
  passing while the screen lost the bar. The overlays, rack's rail-ear
  reserves and the toolbar spacers now refuse the framework background
  outright. The CI switch gate additionally judges rendered pixels — a
  toolbar grab that comes back near-uniform fails the build, verified to
  catch exactly this bug when the fix is removed — and a real-window
  diagnostic (`--skin-switch-storm`) drives the actual menus with
  synthesized clicks, screenshots every step, and restores the user's
  preferences afterwards.
  ([#220](https://github.com/115dkk/EqualizerAPO-XT/pull/220))

## v2.26.0 — 2026-07-23

- The main toolbar no longer vanishes for good after a graph-fullscreen
  round trip. Entering fullscreen (Ctrl+Alt+F, right next to the skin
  shortcuts) hides the toolbar, which unchecked View > Toolbar through the
  visibility sync; leaving fullscreen then consulted that same checkbox, so
  the toolbar stayed hidden until the next restart — usually blamed on skin
  switching, since that is what those shortcuts are used for. Leaving
  fullscreen now restores the toolbar from its remembered pre-fullscreen
  state, the Fullscreen graph menu entry shows a check while the mode is on,
  and the toolbar is no longer draggable (an accidental handle drag could
  float it or squeeze it into the overflow popup). The skin-switch CI gate
  now also fails if any toolbar control goes missing across skin revisits.
  ([#219](https://github.com/115dkk/EqualizerAPO-XT/pull/219))
- The Settings menu gained an "APO settings" entry that launches the Device
  Selector, so installing or removing the APO on devices no longer requires
  hunting down the separate executable.
  ([#219](https://github.com/115dkk/EqualizerAPO-XT/pull/219))
- Disabled toolbar and menu actions now look disabled from the glyph itself:
  the shared tinted icons (and soft's colour tiles) bake a faded variant for
  the disabled state, and minimal's text-only commands grey out their type.
  Previously undo/redo on an empty history only dimmed the button chrome
  slightly, so the buttons still read as clickable.
  ([#219](https://github.com/115dkk/EqualizerAPO-XT/pull/219))

## v2.25.2 — 2026-07-23

- Windows builds now define `NOMINMAX` before any direct or transitive
  inclusion of `windows.h`, preventing the legacy `min` and `max` macros from
  breaking standard-library and Highway headers. The local `#undef`
  workarounds are no longer needed.

## v2.25.1 — 2026-07-20

- The stereo-input upmixer option added in v2.25.0 is now reachable from the
  Editor: both the legacy row and the modern card gained a checkable "Stereo
  input" entry in their Options menu. Loading a config restores the checked
  state from `StereoInput 1`, saving serializes it back, and unchecking
  removes the option. Previously the Editor did not know the flag and dropped
  it on save, so a hand-edited `StereoInput 1` disappeared the moment the row
  was re-saved - there was no practical way for ordinary users to enable the
  feature. Round-trip coverage was added to --selftest-vst and the
  VSTPluginCommand tests.
  ([#215](https://github.com/115dkk/EqualizerAPO-XT/pull/215))

## v2.25.0 — 2026-07-20

- Upmixer plugins that want a DAW-style bus layout (a stereo input bus
  feeding the full-width output bus) are now supported. Running the real
  OpenSpatial Upmixer binary on a CI runner (PR #213) showed it accepts a
  symmetric 7.1 layout but leaves its engine disengaged there, only playing
  the front pair; the engine fully engages with the asymmetric layout. Add
  `StereoInput 1` to the VSTPlugin config line to negotiate that layout;
  plugins that declare an Up-Downmix/Spatial/Surround VST3 subcategory get
  it automatically. The layout applies only when the plugin actually accepts
  it, and ordinary multichannel plugins keep symmetric buses so no device
  channels are lost.
  ([#214](https://github.com/115dkk/EqualizerAPO-XT/pull/214))

## v2.24.2 — 2026-07-20

- The VST3 host now negotiates plugin buses from the device's real channel
  count instead of forcing every plugin into stereo at load time. An upmixer
  that expects one 5.1/7.1 bus (stereo signal in L/R, the plugin fills the
  other speakers) used to be split into several stereo instances that each
  saw only two channels, so only the front speakers played. Such plugins now
  get a single full-width instance; setBusArrangements results are verified
  against the bus info the plugin reports, 7.1.2 (10ch) and 7.1.4 (12ch)
  layouts are newly supported, and plugins that reject every proposal fall
  back to their own preferred arrangement. A deterministic upmixer-contract
  test module guards this in CI.
  ([#212](https://github.com/115dkk/EqualizerAPO-XT/pull/212))

## v2.24.1 — 2026-07-17

- Opening a file dialog (Open, Save as, or any of the card file pickers) and
  then closing it hung the Editor whenever the skinned title bar was in use
  (the default). The custom-frame helper kept an application-wide native
  message filter installed while the dialog was being torn down, and its
  per-message window lookup recreated the dialog's native window mid-destroy,
  wedging the message loop. The filter is now removed the moment the dialog
  hides, before Qt destroys the native window. Sessions with the native title
  bar restored were never affected.
  ([#211](https://github.com/115dkk/EqualizerAPO-XT/pull/211))

## v2.24.0 — 2026-07-16

- VST3 hosting fills in the contract pieces many plug-ins depend on, adapted
  from the ripDZL fork's compatibility work
  ([ripDZL#1](https://github.com/ripDZL/EqualizerAPO-XT/pull/1)) and
  restated in this codebase's RAII idiom. GUI parameter edits now actually
  reach audio processing (they used to stop at the controller), a
  single-component plug-in is no longer initialized and terminated twice
  (a crash-grade lifecycle bug), the host manufactures the
  IMessage/IAttributeList objects split plug-ins use to talk between their
  component and controller, controller-private state (UI preferences) is
  saved and restored next to the component state, and the Windows module
  lifecycle (InitDll/ExitDll, factory host context) is honored. A saved
  VST3 chunk that carries controller-private state uses a new combined
  layout: older versions load their own chunks fine here, but such a new
  chunk does not load on older versions. A deterministic VST3 test module
  and 43 host-contract checks guard all of it in CI.
  ([#210](https://github.com/115dkk/EqualizerAPO-XT/pull/210))

## v2.23.0 — 2026-07-16

- The skinned file dialog got its second design round from user review.
  Each skin now answers the folder/file pictograms itself instead of
  borrowing the shell set: studio engraves thin receded strokes into the
  glass, minimal draws square hairline glyphs that feel like a terminal
  without being ASCII art, rack shelves skeuomorphic objects (a manila
  folder, paper sheets with a real turned corner, a metal drive slab), and
  matrix renders chamfered CRT glyphs over its faint board grid. Rack's
  navigation row also wears the same machined transport caps as its main
  toolbar. The dialog's native Windows caption is replaced by the same
  skinned title strip the main window wears — title text plus the
  conventional close X — with move, snap and edge-resize staying native
  (the registry escape hatch that restores the native caption applies to
  dialogs too).
  ([#208](https://github.com/115dkk/EqualizerAPO-XT/pull/208))
- The Editor finally sheds its 2005-era notepad-and-pencil application
  icon: a new response-curve badge (a peaking curve with a node handle,
  the card view's own identity) ships as a multi-resolution icon on the
  executable — window, taskbar, Explorer — and on the installer produced
  by Velopack.
  ([#208](https://github.com/115dkk/EqualizerAPO-XT/pull/208))

## v2.22.0 — 2026-07-16

- Every file dialog in the Editor — Open and Save as, plus the impulse
  response, Include, VST and frequency-response pickers on the cards — now
  follows the active skin instead of popping the stock Windows dialog.
  Under a skin the dialog switches to Qt's widget implementation, so it
  wears the skin's surfaces and typography, and each skin answers the
  navigation buttons in its own language (the shared stroke icons by
  default, soft's pastel tiles, studio's receded ink). The sidebar starts
  with the active configuration root pinned first, then Downloads,
  Documents, Desktop and Home; the Detail columns finally get readable
  widths; and the dialog speaks the app's language (Korean included)
  instead of the OS locale only. The legacy-rows heritage presentation
  keeps the untouched native dialog on purpose.
  ([#207](https://github.com/115dkk/EqualizerAPO-XT/pull/207))

## v2.21.0 — 2026-07-16

- The main toolbar's skin dressing no longer depends on a skin switch
  actually happening: sessions that started on their saved skin came up
  with the legacy Windows-era icons and without the skin's toolbar chrome
  (rack's rail, MASTER label, ear zones, and the instant-mode pilot lamp),
  seemingly at random — dressed only if a skin or dark toggle had run since
  launch. The dressing now also runs directly on every preferences pass,
  and rack re-shows its rail zones without relying on a style-change event.
  A saved window state carrying a hidden toolbar (e.g. the app was closed
  while the graph was fullscreen) also stopped eating the save/tools row:
  every session now starts with the toolbar visible.
  ([#205](https://github.com/115dkk/EqualizerAPO-XT/pull/205))
- Undo/redo for the filter list is finally visible: the main toolbar
  carries undo/redo buttons after New/Open/Save (nudging the instant-mode
  toggle right), and both the buttons and the Edit-menu entries now grey
  out when the active tab's history has nothing to step to — previously
  they only lived in the Edit menu and always rendered enabled, silently
  doing nothing on an empty history.
  ([#205](https://github.com/115dkk/EqualizerAPO-XT/pull/205))
- After a config migration, restored tabs, recent files, and their per-file
  view preferences kept pointing into the old legacy folder — the one the
  audio pipeline no longer reads, so editing a restored tab silently changed
  nothing. Saved paths under the migrated folder now remap to their copies
  in the new configuration root on startup, copying a file over on demand
  when the migration's referenced-set import did not carry it.
  ([#205](https://github.com/115dkk/EqualizerAPO-XT/pull/205))

## v2.20.0 — 2026-07-16

- EqualizerAPO-XT now has its own configuration root:
  `%LOCALAPPDATA%\EqualizerAPO-XT\config`. The fork used to keep reading the
  registry config path a legacy Equalizer APO install had claimed, so edits
  to the XT install's own `config\config.txt` did nothing while the old
  `Program Files` folder kept driving the audio — even after the legacy APO
  was uninstalled. On install and on every update, the hook now classifies
  the trusted path: a legacy Equalizer APO folder has its `config.txt`
  imported with everything it references (Include chains at any depth,
  Convolution and MultiConvolution impulse responses, VST references,
  folder structure preserved) and the trust is repointed, after which the
  old folder is no longer read; a config folder inside a Velopack
  `current\` dir is rescued wholesale, since updates recreate `current\`
  and would have deleted it; a folder the user chose on purpose is left
  alone. The Editor shows a one-time notice after a migration, and
  `Editor.exe --migration-dry-run` prints what would happen on a machine
  without changing anything. The import scanner also learned
  `MultiConvolution:` lines and quoted convolution paths.
  ([#204](https://github.com/115dkk/EqualizerAPO-XT/pull/204))
- Opening a large configuration in the card view took over ten seconds on
  older CPUs (reported on an i7-7700K). The Editor was resolving its skin
  stylesheet against every card widget several times over: cards were built
  parentless and re-styled when moved into the table, the finished table was
  re-styled again when inserted into the tab bar, each card re-dressed its
  frame after its ~40 child widgets already existed, and the startup path
  re-applied the identical skin over the fully built window. Cards are now
  built in place, dressed before their children exist, and a same-skin
  re-apply is skipped, cutting a 300-row load from about 4.5 s to 1.5 s and
  a full skin switch over 138 rows from 1.8 s to 0.7 s on the same machine
  (proportionally larger on older CPUs). The whole-table channel scan also
  no longer walks the layout quadratically, and the CI skin-switch
  regression gate tightened from 4 s to 2.5 s.
  ([#203](https://github.com/115dkk/EqualizerAPO-XT/pull/203))

## v2.19.0 — 2026-07-16

- The channel badges at the top right of a filter card sat on an opaque
  app-background rectangle (nearly black in dark skins) that cut into the
  card surface — an unnamed container picked up every skin's global widget
  background rule. The strip is now transparent in all skins. Rows inside a
  Channel: selection (other than ALL) also inherit the selection's badges,
  so which channels a group member affects is readable on the row itself;
  rows that name their own channels, like Copy, keep their own badges, and
  toggling a Channel:/If: line's power now refreshes the indent and badges
  of the rows below it immediately.
  ([#202](https://github.com/115dkk/EqualizerAPO-XT/pull/202))
- Device Selector launched right after changing the Editor skin came up in
  the previous skin, because the choice was only saved when the Editor
  closed. The skin and dark-mode choice is now persisted the moment it
  changes. Devices can also be selected by double-clicking anywhere on the
  row — previously only the painted toggle at the row's right edge reacted,
  and nothing told you that. ([#202](https://github.com/115dkk/EqualizerAPO-XT/pull/202))
- GraphicEQ now transforms its synthesized impulse response once instead of
  once per output channel. Convolution and MultiConvolution likewise build one
  immutable frequency-domain filter bank per distinct referenced IR channel,
  while channel histories, mix buffers, and FFTW execution plans remain
  independent. Shared ownership keeps the bank alive without changing the
  AVRT path, DSP order, or output arithmetic.
  ([#201](https://github.com/115dkk/EqualizerAPO-XT/pull/201))
- Convolution, GraphicEQ, MultiConvolution, and large multi-channel IR
  preparation now use bounded multicore workers while a configuration is
  loading. Modern Cards prepare each row's parsed descriptor/scope once and
  cache fixed regexes and tinted SVG badges, reducing repeated work during
  skin rebuilds. HConv ownership now supports out-of-order initialization and
  rollback; the AVRT audio callback, DSP order, and output arithmetic are
  unchanged. CI covers worker exception cleanup and enforces a 4-second
  ceiling for the 138-row offscreen skin-switch stress test.
  ([#200](https://github.com/115dkk/EqualizerAPO-XT/pull/200))

## v2.18.6 — 2026-07-16

- Configuration saving is now atomic and partial reads are rejected instead
  of being applied as valid audio graphs. Filter factories, HybridConv/FFTW
  plans, IR data, Copy/IIR state, VST instances, COM apartments, and VST3 DLL
  factories now have explicit RAII ownership and checked external sizes.
  Failed filter initialization rolls back the whole reload and keeps the
  active configuration, so an allocation failure or malformed plug-in cannot
  escape the loader and terminate the Windows audio service. The DSP hot path
  and its operation order are unchanged. ([#198](https://github.com/115dkk/EqualizerAPO-XT/pull/198))

## v2.18.5 — 2026-07-15

- The Soft skin's add-filter picker described each template with the raw
  config line it would insert (`Filter: ON PK Fc 100 Hz Gain 0 dB Q 10`
  under "Peaking filter", `Delay: 0 ms` under "Delay"), which is noise to
  anyone not editing the syntax by hand. Every template now carries a
  one-line, translated description of what it does ("Boosts or cuts a band
  around a center frequency"), keyed off the command token so it stays
  correct as the catalog grows; the raw line still lives in the row's
  tooltip. ([#197](https://github.com/115dkk/EqualizerAPO-XT/pull/197))

## v2.18.4 — 2026-07-13

- Six confirmed CodeQL findings were fixed: allocation sizes computed from
  external data are validated against overflow before memory is requested,
  and exceptions no longer cross COM boundaries.
  ([#195](https://github.com/115dkk/EqualizerAPO-XT/pull/195))

## v2.18.3 — 2026-07-12

- Backend hot-path optimizations; output is bit-identical to before (the
  audio regression references did not change). Stereo — and any channels
  left over from a SIMD group — now run through a dual-chain biquad kernel
  instead of one latency-bound channel at a time, which the AVX2/AVX-512
  builds had been leaving fully scalar (a stereo 20-filter chain drops from
  0.44% to 0.25% of one core at 48 kHz). Convolution partition spectra
  moved from hundreds of per-partition heap blocks into two contiguous
  64-byte-aligned slabs, pre-touched at load so the audio thread's first
  block takes no soft page faults. The 1-4 channel interleaved float/double
  conversions now use explicit Highway SIMD (stereo: read 195→64 ns, write
  195→122 ns per 480-frame block on AVX2). Each fix is pinned by a new
  regression test, and the benchmark scenarios plus the measurement record
  are committed under `Benchmark/scenarios/` and `docs/perf/`.
  ([#192](https://github.com/115dkk/EqualizerAPO-XT/pull/192))
- The ARM64 build's interleaved write conversions had been running at scalar
  speed. The NEON kernel now writes full-width vectors, matching the read
  direction. ([#193](https://github.com/115dkk/EqualizerAPO-XT/pull/193))

## v2.18.1 — 2026-07-11

- Uninstalling on Windows 11 24H2/25H2 (and Server 2025, OS build 26100+)
  no longer fails on endpoints whose `FxProperties` key this installation
  created. The OS now puts its own subkeys below `FxProperties`, so the old
  whole-key delete threw a registry error: `DeviceSelector /u` blocked on a
  modal error dialog (forever when run unattended) and the app uninstall
  silently left the removed EQ APO CLSIDs dangling in the device's
  `FxProperties`. The uninstall now removes only the values it wrote and
  deletes the key only when nothing else lives in it, and `/u` reports
  registry errors through stderr and the exit code instead of a dialog.
  Reproduced and guarded by the live CI harness
  (`audio-live-repro.yml` with `runner=windows-2025`, issue
  [#189](https://github.com/115dkk/EqualizerAPO-XT/issues/189)).
  ([#191](https://github.com/115dkk/EqualizerAPO-XT/pull/191))

## v2.18.0 — 2026-07-11

- `MultiConvolution` mappings now take a per-file-channel factor with
  `Copy:`'s grammar: `L=0.5*0+1` halves file channel 0's convolution
  result before the sum, `-1` inverts the phase, `-0.5` does both, and dB
  values (`-6dB*0`) work. The Editor card opens the routing views' factor
  editing for these mappings, and an equivalence battery in
  AudioRegressionTests proves the one-liner bit-identical (SHA-256) to
  the manual Copy → Channel → Convolution → Copy fan-out it compresses,
  factors and stacked lines included - verified against real Impulcifer
  hrir.wav captures via `--equiv-ir`.
  ([#187](https://github.com/115dkk/EqualizerAPO-XT/pull/187))

## v2.17.0 — 2026-07-10

- Lines whose parameters hold an inline `` `expression` `` keep their card
  now. The Preamp and Delay cards open in a dynamic mode - the knob powers
  down and the value position shows the expression as written, with the
  computed value appearing in the analysis readouts - and every other editor
  stands down to the raw body instead of misreading the text. This also
  fixes a hazard where such a Preamp line displayed 0.0 dB and a single
  knob turn silently erased the expression.
  ([#184](https://github.com/115dkk/EqualizerAPO-XT/pull/184))

## v2.16.0 — 2026-07-10

- The programmatic commands are insertable from the filter picker: Eval joins
  Control, the If family gets its own Branching section, and both close the
  catalog after the processing filters. If/Eval rows carry their own
  pictograms - a flowchart decision diamond and an fx formula mark - instead
  of letter badges. ([#183](https://github.com/115dkk/EqualizerAPO-XT/pull/183))
- Custom-coefficient IIR filter lines ("Filter: ON IIR Order N Coefficients
  ...") got their own card: the header reads the order and coefficient count,
  and the body edits the order and both coefficient vectors directly. Other
  Filter lines keep their familiar knobs. ([#183](https://github.com/115dkk/EqualizerAPO-XT/pull/183))
- Korean translations cover the whole campaign, and the friendly condition
  sentences in the Soft skin are translated as complete sentences per
  comparison so the wording stays natural.
  ([#183](https://github.com/115dkk/EqualizerAPO-XT/pull/183))

## v2.15.0 — 2026-07-10

- Each skin now presents `If` blocks and `Eval` lines with its own
  instrument, and the analysis run reports what the engine actually decided:
  which branch ran, what an `Eval` computed, and which lines a false branch
  skipped. Rack runs a relay-switched power bus down the block with pilot
  lamps, Studio a gate beam of light, Minimal prints a TRUE/FALSE readout
  column and sinks skipped rows one background step behind dashed indent
  guides, Soft reads simple conditions as friendly sentences held by a pastel
  bar, and Matrix posts gate lamps, a printed bracket and cancelled-departure
  styling on skipped rows.
  ([#182](https://github.com/115dkk/EqualizerAPO-XT/pull/182))
- The Delay card body was modernized to match the Preamp card: a knob with
  the classic logarithmic sweep, a Time/Samples selector standing as the
  caption, and an editable value that now shows milliseconds with two
  decimals (0.25 ms no longer displays as 0.3 ms). The old body repeated the
  word "Delay" next to the dial, flush against the card edge.
  ([#182](https://github.com/115dkk/EqualizerAPO-XT/pull/182))

## v2.14.0 — 2026-07-10

- The programmatic config commands (`If:`/`ElseIf:`/`Else:`/`EndIf:`/`Eval:`)
  are cards now instead of anonymous raw-text rows: each line carries a badge
  for its branch kind (IF/ELIF/ELSE/ENDIF/EVAL) with the condition or
  expression as the card summary, and the rows inside an `If` block are
  indented like a channel group, nesting included. The per-skin presentations
  decided in the concept round (gate beam, watch readout, bracket rule and
  friends) come next; until they land the line body keeps the familiar raw
  editor. ([#178](https://github.com/115dkk/EqualizerAPO-XT/pull/178))

## v2.13.0 — 2026-07-09

- Copy cards stopped growing with the device. Every routing view used to lay
  the whole channel layout out flat, so on a 7.1 endpoint two lines of actual
  routing sat on an 8-row grid of empty cells. The views now fold: only the
  channels the command involves are shown (an empty Copy shows L/R as
  representatives), and the rest of the layout waits behind a reveal control
  in each skin's own grammar — a `+N CH` caption cell on the Matrix board, an
  expansion latch on the Rack faceplate, a pager fold line in the Minimal
  listing, a quiet "show more" pill in Soft, a ghost `+N` chip on the Studio
  glass. ([#175](https://github.com/115dkk/EqualizerAPO-XT/pull/175))
- Virtual channels can now be created and removed from every skin's Copy
  card, not just Studio's: each view gained an add-channel entry (Matrix
  `+BUS`, Rack `ADD`, Soft "Add channel", and Minimal's console prompt now
  actually takes input — click it and type the name), and hovering a virtual
  channel reveals a small remove target. Device channels never get one; they
  fold instead of leaving.
  ([#175](https://github.com/115dkk/EqualizerAPO-XT/pull/175))
- Fixed a card never growing when its body content grew: the editor's
  height-pinning wrapper updated itself but the row above it kept a stale
  minimum, which left the expanded routing view clipped.
  ([#175](https://github.com/115dkk/EqualizerAPO-XT/pull/175))

## v2.12.0 — 2026-07-09

- The GraphicEQ filter — the first thing a clean install shows — was rebuilt
  as a modern card. The response is a skin-painted instrument now, not a
  tinted stock plot: Studio draws a glowing glass analyzer, Minimal a 1px
  ink record on paper, Soft a rounded pastel well with boost/cut colours,
  Rack a genuine oscilloscope window (dark phosphor glass in both finishes),
  Matrix a cyan trace on the board's crisp grid. The full 20 Hz–20 kHz range
  always fits the card, the view frames itself around the response, and the
  old side table gave way to a selected-band readout strip (drag nodes on
  the plot, type exact values below). The Legacy rows mode keeps the
  original GUI untouched.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- The card header's `+` now inserts the new filter BELOW its card (it used to
  insert above, which read backwards), and inserting at the very top has its
  own entry: a slim insertion seam that appears when you hover just above the
  first card. The green legacy toolbar at the end of the list became a real
  skin-drawn "add card" row — a ghost glass slot, a terminal prompt line, a
  friendly pill slot, an empty rack bay or a vacant board cell depending on
  the skin. ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- Raw text lines (bare notes and programmatic commands like `If:`/`EndIf:`)
  stopped echoing a parameterless command twice, and each skin now presents
  them deliberately (Rack burns the line into a programming LCD, Matrix posts
  it as a board remark). A dedicated editor for the programmatic commands is
  planned separately.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- The automatic update finally announces itself: when a new release has been
  downloaded in the background, a small notice appears at the bottom of the
  editor saying it will be applied on exit.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- Device Selector now wears the Editor's skin (Studio by default) instead of
  the stock Windows dialog, and its troubleshooting options open with a
  chevron disclosure and a short slide instead of a checkbox.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- The Device Selector then went a step further: instead of a tinted stock
  list, every skin presents its own device-selection instrument, painted
  form-first with live hover on the rows, the dialog buttons and the
  disclosure. Hardware Rack is a literal patch bay (checking a device seats
  a plug in its 1/4" jack and patches a cable to the APO bus rail; hovering
  pre-heats the jack), Precision Minimal is a terminal device menu whose
  reverse-video cursor sweeps the hovered line, Signal Matrix is a
  target-acquisition board (corner brackets close in on the hovered node,
  checked ports energize their trace), Soft Lab is fear-free cards whose
  hover previews the exact outcome of a press, and Studio Glass is a glowing
  glass console. A `--skin-shots` harness renders all of it offscreen from
  canned devices for review and regression.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- Fixed skin switches getting slower and slower on configs with Copy lines:
  every rebuild leaked an invisible legacy Copy editor per Copy row, and
  every later switch restyled the growing pile. Thirty switches over a
  126-row config used to climb from 1.3 s to 18 s per switch; they now stay
  flat. CI gained a skin-switch stress gate that replays the live switch
  sequence and fails on a crash or a slow switch, so neither regression
  class can ship again.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- The analysis panel's response graph - the panel's last palette swap - became
  five instruments. Studio Glass monitors through a glowing glass pane whose
  over-0dB region warms with danger; Precision Minimal prints a plotter sheet
  (1px ink line, the overshoot marked as a terminal's reverse-video error
  block, crosshair annotation); Soft Lab shows a friendly pastel landscape
  (boost hills, cut valleys, and a plain-language warning that the sound may
  distort above 0 dB - no jargon); Hardware Rack seats a SPECTRUM MONITOR
  scope (green phosphor trace that burns danger-red above zero, a red PEAK
  lamp); Signal Matrix reads board telemetry (cyan trace, a hazard zone that
  densifies exactly where the response exceeds the bus, an OVER tag at the
  peak). The graph also gained a pointer readout: hover it to read the exact
  frequency and dB under the cursor, in each skin's own voice.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- Fixed the title bar's minimize/maximize/close buttons going near-invisible
  after switching between light and dark: the switch never re-tinted the
  caption glyphs (or the toolbar and Edit-menu icons), so a light-to-dark
  switch left dark glyphs on the dark strip. Every chrome icon now follows
  the switch, the application palette follows it too (menus and popups used
  to keep the startup palette), the analysis graph's response curve and the
  toolbar overflow arrow now follow the skin's dark flag instead of the OS
  theme, and the CI switch gate verifies the caption ink on every switch.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))
- Fixed the Legacy rows mode coming up dressed in the last skin's stylesheet
  on startup: the preference loader re-applied the saved skin over the
  freshly applied heritage presentation, which is exactly the
  modern-chrome-around-legacy-rows mixture v2.9.2 removed. A heritage
  session also no longer overwrites the saved skin choice.
  ([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172))

## v2.11.0 — 2026-07-05

- Reworked the Soft skin around its pastel grammar, following community
  feedback ("apart from the corner radius its identity is vague"): the accent
  and semantic colours are now pastel themselves, and every on/selected state
  is an opaque pastel fill carrying the deep warm ink instead of a translucent
  blue wash, in both dark and light modes.
  ([#170](https://github.com/115dkk/EqualizerAPO-XT/pull/170))
- Raised the dark-mode state contrast the same feedback called out: Studio's
  lit Device/Channel/Stage chips climb one brightness step, and Minimal's
  selection ground rises from #1f3554 to #2A4878. Rack and Matrix are
  unchanged. ([#170](https://github.com/115dkk/EqualizerAPO-XT/pull/170))
- Moved the analysis-panel controls from a full-width strip above the graph
  into a compact settings cell beside it, the original Equalizer APO panel's
  shape; a right-side dock stacks the cell above the graph instead.
  ([#170](https://github.com/115dkk/EqualizerAPO-XT/pull/170))
- The filter cards' type badges now carry the picker's pictograms (EQ shapes
  get their response-curve glyphs) instead of English letter chunks like PK
  or DEV, inked in each skin's own badge colour; the letters survive only as
  the fallback for unrecognised lines.
  ([#170](https://github.com/115dkk/EqualizerAPO-XT/pull/170))

## v2.10.1 — 2026-07-04

- Renamed the Korean Edit-menu labels for undo/redo from 실행 취소/다시 실행
  to 수정 취소/다시 수정: the stock Windows wording can read as if it were
  about launching a program, the new labels say what happens to the edits.
  ([#168](https://github.com/115dkk/EqualizerAPO-XT/pull/168))

## v2.10.0 — 2026-07-04

- The Editor's filter list supports undo and redo (Edit menu, Ctrl+Z /
  Ctrl+Y). Every edit counts: adding, deleting, pasting and dragging rows,
  knob drags, text edits and enable toggles, in both the Modern cards and
  Legacy rows modes. A knob drag or a typing run undoes as one step, and
  text fields keep their own in-field undo while focused.
  ([#166](https://github.com/115dkk/EqualizerAPO-XT/pull/166))

## v2.9.2 — 2026-07-04

- Restored the Legacy rows mode to the true heritage editor. It used to render
  the old rows inside the modern skinned chrome; it now starts with the native
  Windows style, standard title bar, system fonts, classic knobs and the
  original Copy node graph, with skins disabled while active. Switching between
  Modern cards and Legacy rows now restarts the editor to apply the whole
  presentation.
  ([#165](https://github.com/115dkk/EqualizerAPO-XT/pull/165))

## v2.9.1 — 2026-07-04

- Fixed a data race in the VST2 host: plugins running in different audio
  streams shared one global time-info structure, so a plugin asking for the
  current time could read a value another stream was writing. Each plugin
  instance now has its own.
  ([#163](https://github.com/115dkk/EqualizerAPO-XT/pull/163))

## v2.9.0 — 2026-07-04

- Device Selector and Update Checker now speak Korean (complete catalogs,
  including Qt's own dialogs) and follow the language you picked in the
  Editor instead of always using the Windows display language.
  ([#157](https://github.com/115dkk/EqualizerAPO-XT/pull/157))

## v2.8.1 — 2026-07-03

- Fixed a crash path inside the Windows audio engine: if EqualizerAPO could
  not load any configuration (for example an unreadable `ConfigPath` registry
  value), processing dereferenced a null configuration inside audiodg.exe and
  killed system audio. Audio now passes through unchanged instead.
  ([#150](https://github.com/115dkk/EqualizerAPO-XT/pull/150))
- `MultiConvolution` now shares the impulse-response cache with `Convolution`:
  a configuration reload reuses the decoded IR instead of re-reading every
  BRIR file from disk.
  ([#150](https://github.com/115dkk/EqualizerAPO-XT/pull/150))
- VST plugin setup survives out-of-memory conditions: a failed buffer
  allocation now degrades to passing audio through instead of crashing the
  audio service.
  ([#150](https://github.com/115dkk/EqualizerAPO-XT/pull/150))

## v2.8.0 — 2026-07-03

- Comment and Stage rows became real cards. A note line gets an in-place
  editor (and stays editable even though a comment row counts as disabled -
  a defect that had locked the body in every skin), and Stage rows pick
  their stages in two captioned pipeline lanes - Playback holds pre-mix →
  post-mix in signal order, Recording holds capture - writing the same
  bytes the old checkbox editor did; selectors the engine does not know
  survive as an inert chip instead of being dropped. Card bodies now hug
  their editor's height instead of padding compact cards with dead space.
  ([#141])
- The Device, Channel, Comment and Stage cards now wear each skin's own
  grammar instead of the neutral Phase 1 look: studio lights glass chips
  from within, minimal boxes mono tokens in hairline cells and inverts an
  engaged device seat like a console selection, soft reads on/off/sleeping
  as stadium pills, rack splits one machine into switch caps that press in
  and latch down, assign keys, insert-point jewels and a Dymo tape for
  notes, and matrix ranks the board's cells by material and type - its
  comment rows are remarks posted in sunken board cells, not amber
  "bypassed" flights. ([#141])
- The studio skin's Copy routing was redrawn as Light Trace: the 2015-era
  node graph (opaque candy pills, black wiring) gave way to lit glass chips
  joined by glowing curves of the skin's one accent light, with sunken
  factor readouts and a drawn ghost + for virtual outputs. Channels-to-
  channels lines stay; everything else is new. The MultiConvolution card
  inherits the look automatically. ([#141])
- The rack skin's Copy routing became a hardware routing-matrix button
  field: each crosspoint is a small square illuminated latching button in
  a recessed sub-panel - a routed point sits latched down, and only a
  non-unity gain is printed as the lit button legend (INV for a polarity
  flip, the bare coefficient otherwise, the danger lamp for negative
  gain); a unity routing lights a round LED lamp window with no legend,
  so nothing on the panel can be misread as a mute or a minus sign.
  Deliberately a different control from the filter cards' rotary dials.
  MultiConvolution's factor-less patch points use the same lamp window.
  ([#141])
- The minimal skin's Copy step list is staged as a console session
  instead of a bare table: zero-padded line numbers behind a gutter
  hairline, and a prompt with a steady block cursor closing the listing.
  ([#141])
- The skin gallery's judged set grew to 610 shots: Channel, comment, Stage,
  a populated Copy scene and two Device scenes over synthetic endpoints
  (a named selection and the all-devices master) now render for every skin
  in both modes. ([#141])

## v2.7.1 — 2026-07-03

- Fixed the Signal Matrix filter picker not highlighting the entry or
  category under the mouse. The hover pre-light was painted at roughly 3.5%
  brightness over the board - below what an eye can see - so only this
  skin's picker appeared to ignore the cursor. The pre-light now reads as
  an addressed cell at a glance while engagement (fill plus accent rule,
  band and patch trace) stays clearly above it. ([#142])

## v2.7.0 — 2026-07-03

- MultiConvolution no longer depends on the Channel command. The new mapping
  form `MultiConvolution: L=0+1 R=2+3 brir.wav` convolves each target
  channel's own signal with the listed 0-based channels of the impulse
  response file and sums back into that target, with several outputs and
  Copy-style virtual targets in one line; the one-token form
  (`MultiConvolution: L brir.wav`) stays valid and now means "every channel
  of the file", gated by the file itself. Behavior change from
  v2.5.0-v2.6.0, which read the channels selected by a preceding `Channel:`
  line - that pattern is still expressible with `Copy:` helpers, and the
  rewritten configuration reference shows the crossfeed recipe. ([#139])
- The MultiConvolution card edits the mapping in the same per-skin routing
  views Copy gets - studio's node graph, minimal's step list, soft's
  equation blocks, rack's patch-bay knobs, matrix's crosspoint grid - with
  the file's channels as fixed source ports and no gain factors (a patch
  point is either connected or not). Output ports are the channels in scope
  plus virtual channels added from the card; without a readable file the
  card explains itself instead of offering an edit. ([#139])

## v2.6.0 — 2026-07-02

- Reworked the file-reference rows (Include, Convolution, MultiConvolution,
  VST plugin) as per-skin reference cards. Every skin now presents the same
  facts - the target's name first, the location as a containing prefix
  (`Surround\`), a broken reference as a state transition with a Locate
  recovery entry, and an impulse-response readout - through its own
  construction: studio sets the identity over a sunken glass data window,
  minimal prints one terminal line, soft leads the row with a pictogram tile,
  rack builds a service-condition unit (status lamp, engraved captions, LCD
  readout window), and matrix runs a board feed line with an in-view port
  strip for VST. ([#137])
- Added a pictogram set (18 icons in the shared stroke grammar) covering the
  filter catalog: the eight biquad response curves, a distinct layered mark
  for MultiConvolution, and feature glyphs for Channel, Comment, Copy, Delay,
  Device, GraphicEQ, Loudness, Preamp and Stage. The Soft skin's filter
  picker and reference tiles now show these pictures instead of two-letter
  English monograms. ([#137])
- Fixed the rack skin painting an app-background rectangle under every custom
  faceplate widget (knobs, lamps, engraved labels, LCD wells), which made
  them look like stickers instead of parts of the brushed plate - worst
  around the Preamp knob. Also removed the value window that sat across the
  rack knob cap and cut the pointer line; the value already lives in the LED
  display beside the knob. The patch defect predates this rework and was
  visible in released rack builds. ([#137])
- The skin gallery's judged set grew to 460 shots: a Preamp row, nested and
  missing Include scenes and a resolvable Convolution scene now render for
  every skin in both modes. ([#137])

## v2.5.2 — 2026-07-01

- The MultiConvolution card now picks the output channel from a dropdown of the
  channels that exist at that point in the config, instead of a free-text box.
  The filter sums several inputs into one channel (one ear of a BRIR), so its
  output is almost always a channel that is already in play; the card presents
  those and still lets you type a custom or virtual channel name. The legacy row
  editor gets the same picker. ([#136])

## v2.5.1 — 2026-07-01

- Fixed the MultiConvolution filter's Editor UI, which shipped broken in 2.5.0.
  In the Insert menu it appeared under its own untranslated "Advanced filters"
  group instead of joining the existing one: the picker groups filters by their
  translated category name, and the new filter's category string had no
  translation, so it stayed in English while Convolution and Loudness correction
  showed the localized name. The German, French, Korean and Simplified Chinese
  catalogues now translate it, so the three share one Advanced filters group.
  Inserting the filter also produced a blank row, because the freshly dropped
  `MultiConvolution:` template has no channel or path yet: the Editor builds a
  filter card only once a legacy editor claims the line, and the strict parser
  rejected the empty line. The Editor now claims a `MultiConvolution` line by its
  keyword, the same way it already does for `Convolution`, and the card header
  shows a MultiConvolution badge instead of a generic text one. ([#132])

## v2.5.0 — 2026-07-01

- Added a MultiConvolution filter for BRIR (Binaural Room Impulse Response)
  playback. The existing Convolution filter only convolves each channel with
  its own in-place impulse response, so a stereo IR could not route one input
  into the other output channel; that collapses the crossfeed a BRIR needs
  (sound from one virtual speaker reaching the opposite ear). MultiConvolution
  convolves several selected input channels against the matching channels of
  one multichannel IR file and sums the results into a single output channel,
  so crossfeed survives. Config syntax is `MultiConvolution: <output channel>
  <multichannel IR path>`, where the first token names the output channel and
  the rest of the line is the IR path; a full binaural BRIR needs two of these
  filters plus a Copy to duplicate the input, one MultiConvolution per ear. The
  Editor gained both a modern card editor (output channel field, IR path field
  with a file picker, supported by all five skins) and a legacy row widget for
  this filter. ([#130])

## v2.4.2 — 2026-06-30

- The Editor now renders text with FreeType's grayscale antialiasing instead of
  Windows ClearType. The bundled Korean font (Pretendard) is a CFF/OpenType face,
  which ClearType draws with subpixel colour fringing that looks blurry on
  ordinary-density monitors; high-DPI panels (4K at 150%, say) packed enough
  pixels to hide it, so the blur only showed on lower-resolution screens.
  Switching the Editor to Qt's FreeType font engine removes the fringing and
  keeps text consistent from monitor to monitor. The device selector and update
  checker are unchanged: they use the system font, which ClearType renders
  cleanly. To go back to the old ClearType rendering, set the QT_QPA_PLATFORM
  environment variable to `windows`. ([#129])

## v2.4.1 — 2026-06-28

- Polished the Editor translations that shipped in 2.3.0. The channel
  configuration's "From device" option now reads as following the device's
  configuration in Korean, German and Chinese (it previously looked like a
  clipped fragment), a French string that had stayed in English ("VST plugin")
  is now translated, and several German/French/Chinese terms were made
  consistent (loudness vs volume, the Copy filter's assignment count, and the
  file-not-found wording). ([#128])

## v2.4.0 — 2026-06-27

- The Editor's translation catalogs now cover the whole interface in all four
  shipped languages (Korean, German, French, Simplified Chinese). Earlier builds
  translated only the menu bar and a handful of dialogs, so most of the modern
  card UI, the filter pickers, the per-filter editors (Channel, Copy, Device,
  Convolution, Include, VST, Graphic EQ, Loudness), the import dialog and the
  device/stream-format status messages stayed in English. Those strings are now
  filled in every catalog, and the filter-card titles and summaries (`Preamp`,
  `Copy`, `%1 bands`, ...) were made translatable so they localise too. Unit
  suffixes, numeric formats and the skin brand names are left in English on
  purpose. ([#126])

## v2.3.0 — 2026-06-26

- The Convolution filter row now has a modern card editor, matching the in-place
  style of the other filter cards instead of the old inline widget. It shows the
  impulse response's length and sample rate as soon as you pick a file and warns
  when that sample rate does not match the playback device. It also gains the
  same "import into the config directory" button the Include row already had:
  when the chosen impulse response sits outside the config folder - where the
  audio service has no read access - one click copies it in and repoints the path
  at the copy, so the convolution loads instead of silently failing on a file the
  service cannot read. ([#125])
- Fixed the dropdown and up/down arrows on combo boxes and spin boxes (the
  analysis bar's channel/position pickers and the resolution box, among others)
  rendering as a flat "-" instead of a triangle. The skins drew these arrows with
  a CSS-border triangle that collapses to a dash on Qt 6.10; they now use a
  chevron icon that renders reliably on every skin. ([#125])
- Korean text in the skins' monospace contexts now renders in a true fixed-width
  CJK face. The redesign's mono font (DM Mono) carries no Korean glyphs, so Korean
  used to fall back to the proportional Pretendard and broke the monospace grid.
  Sarasa Mono K (subset to Hangul + ASCII, OFL-1.1) is now bundled and sits ahead
  of Pretendard in the mono fallback chain, so monospace Korean stays on the grid.
  ([#125])

## v2.2.1 — 2026-06-21

- Fixed a memory-visibility data race on ARM64 where reloading the config during
  playback could hand the audio thread a partially-constructed filter
  configuration. The loader now publishes the new configuration to the real-time
  thread through a release/acquire flag, so the audio thread never reads it
  before its construction is visible. x86/x64 builds are unaffected (their memory
  model already ordered this). ([#124])

## v2.2.0 — 2026-06-21

- Hardened several security-audit findings on the Windows-facing surface. The
  Device Selector and Update Checker now load their Qt plugins from the
  executable's own folder instead of a path relative to the current working
  directory, closing a DLL search-order hijack that could run code with the
  elevated Device Selector's privileges. In the real-time audio engine a
  malformed config can no longer crash the audio service: an out-of-range
  `Delay:` value is clamped and its ring buffers are allocation-checked (audio
  passes through undelayed if allocation fails), and a `Convolution:` impulse
  response with no frames, no channels, or an implausible length is rejected
  before processing instead of dereferencing an empty buffer or spinning
  forever. ([#123])

## v2.1.0 — 2026-06-20

- Device filter rows now pick endpoints inline. Choosing which playback or
  capture devices a `Device:` line applies to no longer opens a separate
  dialog: the card body shows one checkable chip per endpoint plus an "All
  devices" chip, with devices that do not have the APO installed kept behind a
  "Show all" reveal. The chips are styled by each skin like the rest of the
  card instead of the native Windows device tree, and the written line stays
  byte-identical with what the old change-button dialog produced (a regression
  test in `EditorLogicTests` locks that serialization). ([#120])

## v2.0.1 — 2026-06-19

- Fixed a start-up crash (access violation) where the Editor failed to launch on
  some saved window layouts. `loadPreferences()` re-homed the analysis dock with
  `removeDockWidget()` + `addDockWidget()` both before and after
  `QMainWindow::restoreState()`; removing a dock that `restoreState()` had just
  laid out freed a layout item the dock area still referenced, and the first
  window show then dereferenced the dangling item (use-after-free). This was the
  #54/#75 start-up crash recurring on heavy or stale saved layouts. The analysis
  dock is now re-homed only when it is not already in the target area, removing
  the redundant churn without resetting anyone's saved layout. ([#118])

## v2.0.0 — 2026-06-18

- Fixed VST3 plugin editor windows being mis-sized on high-DPI (scaled)
  displays. The editor handed the plugin's physical-pixel size straight to a Qt
  widget that measures in logical (device-independent) pixels, so on a 150% or
  200% monitor the host frame came out too large and the plugin (for example
  FabFilter Pro-Q) rendered against a mismatched canvas, so a flat 0 dB EQ
  curve looked distorted and the panel had empty margins. The embedded panel,
  the "Open panel" dialog and the card embed now convert the plugin's physical
  size to logical pixels with the frame's device pixel ratio, keep the native
  host window in physical pixels, and tell DPI-aware plugins the host scale via
  `IPlugViewContentScaleSupport`. At 100% nothing changes. ([#108])
- Fixed a critical bug where uninstalling EqualizerAPO-XT could make all audio
  devices disappear from Windows until a reboot. The uninstaller restarted only
  the Windows Audio service, which left Windows Audio Endpoint Builder holding a
  stale endpoint graph that still referenced the just-removed APO, so an in-use
  endpoint became unusable until a reboot rebuilt the graph (the registry was
  already clean - the original driver effects were restored). The uninstaller
  now restarts Windows Audio Endpoint Builder to rebuild the live graph, so
  audio devices are no longer lost. A dispatch-only CI workflow reproduces this
  on a real virtual endpoint with audio in use and validates the fix. ([#105])
- Fixed the system effect never actually loading on current Windows, which
  left the EQ silently inactive and made the Device Selector install test fail
  on some endpoints with `Initialize failed for device "..." (the parameter is
  incorrect)`. Once the APO began exposing `IAudioSystemEffects2`, the audio
  engine started passing `Initialize` the larger `APOInitSystemEffects2`
  struct, but the APO still required the exact size of the base
  `APOInitSystemEffects` and rejected every init with `E_INVALIDARG`, so it
  bailed before loading. It now accepts the larger struct (all
  `APOInitSystemEffects` versions share the same leading fields), so the effect
  loads and processes audio again and the device test passes. ([#107])
- Fixed the editor crashing when switching to the minimal, soft, or rack skin,
  and intermittently on a plain restyle or dark-mode toggle. A skin switch
  tears the filter rows down before swapping the global stylesheet for speed,
  and the relayout the stylesheet triggers could re-enter the filter table's
  size-hint update while its grid layout was momentarily gone, dereferencing a
  null pointer. The update now does nothing while the rows are being
  rebuilt. ([#107])

## v1.27.1 — 2026-06-13

- Fixed a flaky start-up crash that could hit configs opened from an older
  version: the editor restored a saved window layout that no longer matched the
  current window structure (changed when the custom title bar moved the menu
  bar), and crashed during the first paint. The saved layout is now
  version-checked and ignored when it does not match, so the window simply opens
  with the default layout once. Also anchored the Qt plugin search to the
  executable's folder, so launching the editor from a working directory other
  than its install folder no longer fails with "no Qt platform plugin could be
  initialized". ([#98])

## v1.27.0 — 2026-06-13

- Adversarial design review round 1: the parameter area now belongs to each
  skin. Native spinbox arrows are gone from command rows (values drag-scrub),
  gain knobs read as bipolar with a 0 dB detent, and every skin reworked its
  rows and picker - studio band colors per filter type, minimal value-first
  hairline knobs with page-ordered picker numbering, soft warm-graphite dark
  identity, rack engraved captions with LCD value wells, matrix bus
  coordinates with a spec-echo caption strip. The offscreen gallery grew to
  250 captures and now fails the render on horizontal row overflow. ([#94])

## v1.26.0 — 2026-06-12

- The Editor draws its own window chrome: the native Windows caption is
  replaced by a skinnable title bar (dragging, snapping, edge resizing and
  double-click maximize stay native), and the menu bar plus every dropdown
  menu now follow each skin's design language — lit glass with luminous
  separators (Studio Glass), a terminal title line with icon-free mono menus
  (Precision Minimal), a calm rounded header and menu cards (Soft Lab), an
  engraved brushed panel with LED checks (Hardware Rack), and a grid masthead
  with cell menus (Signal Matrix). The Edit menu's remaining 2005-era icons
  were replaced with modern stroke icons. A "Native title bar" toggle in the
  Interface menu restores the stock caption after a restart. The offscreen
  gallery now captures title bar, menu bar and an open menu per skin with
  Korean sample text, guarding against the Hangul clipping reported from the
  field. ([#88])

## v1.24.0 — 2026-06-12

- The main toolbar lost its stock Windows look and 2005-era icons. A new
  `ISkin::styleMainToolbar` hook dresses it per skin: the top edge of the
  glass with light pooling under unboxed buttons (Studio Glass), a terminal
  command line with NEW/OPEN/SAVE as mono text commands (Precision Minimal),
  a calm header band with pastel tiles and a real stadium toggle (Soft Lab),
  a brushed master rail with transport buttons, screws and an LCD save-state
  well (Hardware Rack), and a board header of square function cells with a
  status lamp (Signal Matrix). The save-state badge is now styled by each
  skin (the old hardcoded pill is gone), and the offscreen gallery captures
  every toolbar. ([#85])

## v1.22.0 — 2026-06-12

- The "add filter" picker is no longer one flat list of every template: it is
  a compact dropdown anchored at the add button, and each skin presents the
  catalog in its own design language — a frosted-glass panel (Studio Glass),
  a numbered terminal index with digit-jump (Precision Minimal), a rounded
  settings menu (Soft Lab), a 1U module preset browser with an LCD search
  strip (Hardware Rack), and a two-axis crosspoint instrument (Signal
  Matrix). Skins contribute their picker through the new
  `ISkin::createFilterPicker` hook; the offscreen gallery captures every
  picker. ([#81])

## v1.21.0 — 2026-06-12

- Gain knobs (the Preamp card knob and the biquad gain dial) now turn across
  a configurable ±range, default ±20 dB, set via View > Interface > Knob gain
  range. Typed values still accept each command's full range and simply peg
  the knob; the previous fixed ±100 dB preamp span made small turns jump by
  tens of dB. ([#78])
- The analysis panel starts at a more modest height, docks at the bottom by
  default like the original Equalizer APO, and its position is picked from a
  Pos dropdown (Top / Bottom / Right) in the panel's control bar instead of
  the implicit Ctrl+Alt+G cycling. ([#78])
- A deliberately emptied Copy command can be refilled from the GUI in every
  skin. The crosspoint grid (Signal Matrix) and patch-bay (Hardware Rack)
  always offer the full device channel surface; the step list (Precision
  Minimal) and equation blocks (Soft Lab) seed a row per device channel and
  gained a per-row [+] menu for adding sources, and clearing a factor removes
  that source. Seeded empty rows write nothing to the config line. ([#78])

## v1.20.0 — 2026-06-12

- The Editor now writes a crash minidump and a small text report (version,
  exception address, the last skin switched to) to
  `%LOCALAPPDATA%\EqualizerAPO-XT\crashdumps` whenever it dies unexpectedly,
  instead of disappearing without a trace. This was added to hunt a
  machine-specific crash when selecting certain skins ([#75]); CI now also
  keeps debug symbols for every released binary so those dumps can be
  analyzed. ([#76])

## v1.19.0 — 2026-06-12

- The five Editor skins are now fully differentiated visual identities
  instead of palette variations. Each answers command-type marking, hover,
  disabled state, Include/VST presentation, corner language and hierarchy
  with its own shapes, textures and typography — glass cards with glowing
  arc knobs (studio), a zero-radius hairline terminal (minimal), a roomy
  rounded settings look (soft), skeuomorphic rack hardware with painted
  screws, nameplates and pointer knobs (rack), and a grid instrument panel
  with LED-ring encoders and crosspoint hover (matrix). Built by five
  isolated implementation agents and integrated after a differentiation
  review; the full record is in docs/skin-integration-report.md. ([#73])

## v1.18.0 — 2026-06-12

- Channel rows on the modern cards now edit their selection in place with
  checkable chips (device channels, ALL, custom/virtual names, plus a field
  to add new names) instead of requiring the raw-text editor or the legacy
  dialog flow. Equivalent selections serialize byte-identically to what the
  old dialog wrote. ([#70])
- Dropdowns no longer render undersized: all skins share a readable sizing
  floor, the toolbar dropdowns follow the system font size, and popup lists
  widen to their longest entry instead of eliding it. ([#70])
- Skin program Phase 0 plumbing landed for the five-skin overhaul
  (issues #66–#68): knob painting and command-row chrome are now delegated
  through `ISkin` hooks with appearance-preserving defaults (proven
  pixel-identical), and a headless screenshot gallery
  (`Editor --skin-gallery`) renders every skin's representative rows; CI
  uploads the images as the `skin-gallery` artifact. ([#70])

## v1.17.2 — 2026-06-12

- All accumulated cppcheck findings were triaged. Real defects fixed: a
  resource leak on the throwing paths of the file-access check used by the
  Include GUI, ARM64-native VST libraries being misreported as having the
  wrong architecture, and a `log10(0)` call in Benchmark for silent output.
  The rest of the tree received mechanical hardening (default member
  initializers, const-reference passing, explicit `wstring::npos` checks),
  and CI now runs a pinned cppcheck 2.21.0 as a blocking gate at a zero
  baseline. ([#64])
- The remaining filter config grammars (Stage, Include, Device,
  If/ElseIf/Else/EndIf, Eval and inline backtick expressions, IIR,
  LoudnessCorrection) moved into shared command codecs used by both the
  engine and the Editor, completing the migration started in #57. Each codec
  has round-trip tests, and the unused ParameterArchive helper was
  removed. ([#63])
- The `Channel:` and `Convolution:` config grammars moved into shared command
  codecs used by both the engine and the Editor, with round-trip tests. This
  fixed the Channel GUI ignoring comma-separated selectors. The
  `IFilterFactory` consumption contract and the intentional Editor/UpdateChecker
  update-path separation are now documented in the code. ([#57])
- The biweekly audit now runs on a Windows runner with Git Bash and a
  pre-provisioned buildable tree, so audits can compile and execute the test
  suites instead of reading the code blind. ([#58])
- `main` pushes that do not bump the version cannot produce a new release, so
  they now skip the build matrix entirely; a full-matrix build stays available
  via `workflow_dispatch`. ([#61])
- README refreshed to the current project state, this changelog added, and
  Korean translations of both provided. ([#60], [#62])

## v1.17.1 — 2026-06-11

First round of fixes from biweekly audit issue #53.

- The auto-detect installer now verifies downloaded setups against a
  `SHA256SUMS.txt` release asset before launching them; CI publishes the
  checksum file with every release. ([#56])
- libHybridConv buffer ownership moved from unguarded process-global maps into
  the convolution structs themselves, removing a latent data race between APO
  instances. Audio output is bit-identical. ([#56])
- New `EngineOrchestrationTests` suite covers channel-name routing, `Copy`
  semantics, and config-swap crossfading through the public engine API. ([#56])
- The CI build matrix is generated from the `.github/simd-variants.psd1`
  manifest, binary dependency downloads are tag-pinned and SHA-256-verified,
  and a lint step fails CI when installer channel names drift from the
  manifest. Pull requests now genuinely build only the primary avx2 variant
  (the old PR filter silently built all six). ([#55])
- The biweekly audit runs on Claude Fable 5. ([#54])

## v1.17.0 — 2026-06-10

- **Auto-detect installer**: a new front-door `EqualizerAPO-XT-Setup.exe`
  detects the CPU (architecture and AVX level) and downloads the matching
  build, so users no longer pick a SIMD variant by hand. The ARM64 update
  channel was aligned with the published `arm64-neon` name. ([#52])
- Second round of fixes from audit issue #48: a shared test harness with new
  regression/helper/parser coverage, a runtime VST2 host test built around a
  self-built test plug-in, the `VSTPluginInstance` god-file split into cohesive
  units, one owning parse routine for BiQuad config lines, a config-file codec
  extracted from MainWindow, shared parse/serialize codecs for the Preamp,
  Delay, GraphicEQ, Copy, and VSTPlugin GUIs, the SIMD variant set defined once
  in `simd-variants.psd1`, and qmake failing loudly when no SIMD flag is
  passed. ([#51])

## v1.15.3 — 2026-06-09

First round of fixes from audit issue #48. ([#50])

- The convolution IR cache is size-bounded and `ConvolutionFilter` resource
  handling was hardened.
- Filter factories register through a central registry, allocations go through
  a typed checked allocator, and the engine warns when a recognized command
  produces no filter. VST plug-in initialization failures are logged with
  reasons.
- The Editor's known-command list is derived from the factory registry instead
  of a hand-maintained copy, and the legacy filter-list UI path is frozen and
  documented. Release-notes SIMD channel tables are driven from one table.

## v1.15.2 — 2026-06-09

- Audit workflow actions updated for Node 24. ([#49])

## v1.15.1 — 2026-06-08

- Added a biweekly automated code-audit workflow that runs Claude against the
  codebase and files its findings as a GitHub issue. ([#46], [#47])
- The B-plan epic for runtime SIMD dispatch is recorded in
  `docs/RuntimeDispatchEpic.md`. ([#45])

## v1.15.0 — 2026-06-08

- **Portable SIMD with Google Highway**: the four hand-written SIMD sites
  (convolution kernels, BiQuadFilter, PreampFilter, float↔double conversion)
  were ported from per-ISA intrinsics to single Highway kernels compiled per
  variant. ARM64 moves from scalar fallbacks to real NEON. A new
  `convolution_short` regression case with a committed reference gates the
  port; output stays within the regression tolerance on all variants.
  ([#43], [#44])
- CI fails the build when a Qt application executable is missing instead of
  packaging an incomplete release. ([#44])

## v1.13.1 — 2026-06-08

- VST plug-in library load/unload is thread-safe. ([#42])
- User documentation was rewritten in English and Korean and is published to
  the GitHub Wiki by CI. ([#36], [#37], [#38], [#39])
- Audio regression reference data is committed, and cross-variant comparison
  fails on missing outputs instead of passing silently. ([#40], [#41])

## v1.13.0 — 2026-06-07

- **Native VST3 hosting** through the Steinberg VST3 SDK pluginterfaces, with
  double-precision processing where the plug-in supports it. ([#35])

## v1.12.x — 2026-06-03 ~ 2026-06-06

- Skin and theme switching no longer re-polishes the whole widget tree, making
  it near-instant. (v1.12.5, [#34])
- Modern filter card icons render correctly and Copy gain labels no longer
  overlap. (v1.12.4, [#33])
- The filter knob is a true rotary control that tracks the cursor, and release
  pipelines are serialized with a CI concurrency group. (v1.12.3, [#32])
- CI moved to the `windows-2025-vs2026` runner image with per-runner platform
  toolsets, GitHub Actions moved off deprecated Node.js 20, and
  `velopack_libc.dll` ships under the name the app actually loads — fixing
  startup of packaged builds. (v1.12.2, [#29], [#30], [#31])
- Legacy filter cards use the modern AudioKnob, channel selection badges are
  colour-coded, and Qt high-DPI scaling is enabled so the UI is not tiny on 4K
  displays. (v1.12.0, [#28])

## v1.11.0 — 2026-06-03

- **Automatic updates**: the Editor downloads new releases in the background
  through the Velopack SDK and applies them when the Editor exits. ([#27])
- Font weights render correctly and the Copy routing renderer swaps when the
  skin changes. ([#27])

## v1.10.x — 2026-06-02

- The APO reports its effect through `IAudioSystemEffects2::GetEffectsList`,
  so Windows can show what processing is active. (v1.10.0, [#25])
- Copy routing editors are seeded with the device channel list instead of an
  empty canvas. (v1.10.1, [#26])

## v1.8.0 — 2026-05-31 ~ 2026-06-02

- **Per-skin Copy routing renderers**: each of the five Editor skins renders
  channel routing with its own visual language, driven by a new `ISkin`
  delegation engine. DM Sans, DM Mono, and Pretendard fonts are embedded and
  QSS fonts are tokenized. ([#22])
- A flaky Editor startup crash was fixed by serializing FFTW planner access.
  ([#22])
- Non-realtime COM/Win32 resources are wrapped in RAII, and the APO registers
  itself in-process instead of shelling out to regsvr32. ([#23])

## v1.6.0 — 2026-05-26 ~ 2026-05-27

- The APO passes audio through unchanged when the sample format is not
  IEEE_FLOAT 32/64 instead of corrupting it, and the Editor surfaces the
  passthrough status so users can see when EQ is inactive. ([#21])
- Three Modern Card rendering bugs found by variant diagnostics were fixed,
  and the Modern Card right header toolbar is visible again. ([#19], [#20])

## v1.5.x — 2026-05-24 ~ 2026-05-25

- **Five distinct Editor skins** (studio, minimal, soft, rack, matrix) with
  per-skin token QSS, plus automated version bumping from Conventional
  Commits. (v1.5.0, [#11], [#12])
- All filter factories link from Common.lib (some filters silently did
  nothing before) and FFTW wisdom is cached. (v1.5.1, [#13])
- Performance passes over the DSP hot path, Editor analysis panel, and
  convolution: decoded impulse responses are cached per filter type, only the
  toggled row refreshes on enable/disable, and the Velopack update check is
  deferred 60 s from startup. (v1.5.1, [#14], [#15], [#16], [#17])
- Commented-out rows no longer grey the whole card and BiQuad cards show a
  richer summary. (v1.5.2, [#18])

## v1.4.3 — 2026-05-22 ~ 2026-05-24

- **Velopack migration (phases 1–5)**: headless APO registration, Velopack
  install/update/uninstall hooks in the Editor, raw binaries packed directly
  into Velopack, a runtime helper that triggers background updates, and the
  NSIS installer with its scheduled-task update path removed. ([#4])
- **AudioRegressionTests**: a regression suite that renders DSP scenarios and
  compares output against committed references, run in CI with cross-variant
  comparison and cppcheck; PR and push builds were split. ([#6])
- SSE2 and AVX release channels were added (threaded FFTW in lower SIMD
  builds), Velopack feed assets for AVX are recognized, legacy card editors
  were replaced, and default Qt styling was swept out of the Editor UI
  ([#3]).
- A stage-level profiler measures the audio pipeline in Benchmark. ([#5])
- An import-to-config flow scans a referenced config's dependencies and copies
  them into the config directory from the Include card. ([#7])
- The install directory grants LOCAL SERVICE access so audiodg can load the
  APO, with diagnostics and recovery scripts under `tools/`. ([#9], [#10])
- `setup-build.ps1` provisions a local build environment. ([#8])

## v1.4.2 — 2026-05-22

Fork bootstrap on top of TheFireKahuna's tree.

- **Convolution tail fix**: reverb tails no longer cut out around the 1000 ms
  mark after frame size changes, guarded by new hybrid-convolution regression
  tests. ([#2])
- Broad modernization refactor: RAII for filter configuration storage and COM
  objects, `nullptr`/typed casts/typed buffer copies, large implementation
  files split by responsibility, filter factories registered outside
  FilterEngine, and FilterEngine synchronization modernized. ([#1], [#2])
- Convolution file path handling was tightened and path parsing expanded.
  ([#2])
- A Velopack release workflow and update feed integration were added ([#1],
  [#2]). GitHub Actions builds were stabilized: dependencies download from
  release assets, Qt installs directly in CI, actions run on Node 24, and
  ARM64 builds use a native MSVC environment.
- First version of the modern card-based Editor UI.

[#1]: https://github.com/115dkk/EqualizerAPO-XT/pull/1
[#2]: https://github.com/115dkk/EqualizerAPO-XT/pull/2
[#3]: https://github.com/115dkk/EqualizerAPO-XT/pull/3
[#4]: https://github.com/115dkk/EqualizerAPO-XT/pull/4
[#5]: https://github.com/115dkk/EqualizerAPO-XT/pull/5
[#6]: https://github.com/115dkk/EqualizerAPO-XT/pull/6
[#7]: https://github.com/115dkk/EqualizerAPO-XT/pull/7
[#8]: https://github.com/115dkk/EqualizerAPO-XT/pull/8
[#9]: https://github.com/115dkk/EqualizerAPO-XT/pull/9
[#10]: https://github.com/115dkk/EqualizerAPO-XT/pull/10
[#11]: https://github.com/115dkk/EqualizerAPO-XT/pull/11
[#12]: https://github.com/115dkk/EqualizerAPO-XT/pull/12
[#13]: https://github.com/115dkk/EqualizerAPO-XT/pull/13
[#14]: https://github.com/115dkk/EqualizerAPO-XT/pull/14
[#15]: https://github.com/115dkk/EqualizerAPO-XT/pull/15
[#16]: https://github.com/115dkk/EqualizerAPO-XT/pull/16
[#17]: https://github.com/115dkk/EqualizerAPO-XT/pull/17
[#18]: https://github.com/115dkk/EqualizerAPO-XT/pull/18
[#19]: https://github.com/115dkk/EqualizerAPO-XT/pull/19
[#20]: https://github.com/115dkk/EqualizerAPO-XT/pull/20
[#21]: https://github.com/115dkk/EqualizerAPO-XT/pull/21
[#22]: https://github.com/115dkk/EqualizerAPO-XT/pull/22
[#23]: https://github.com/115dkk/EqualizerAPO-XT/pull/23
[#25]: https://github.com/115dkk/EqualizerAPO-XT/pull/25
[#26]: https://github.com/115dkk/EqualizerAPO-XT/pull/26
[#27]: https://github.com/115dkk/EqualizerAPO-XT/pull/27
[#28]: https://github.com/115dkk/EqualizerAPO-XT/pull/28
[#29]: https://github.com/115dkk/EqualizerAPO-XT/pull/29
[#30]: https://github.com/115dkk/EqualizerAPO-XT/pull/30
[#31]: https://github.com/115dkk/EqualizerAPO-XT/pull/31
[#32]: https://github.com/115dkk/EqualizerAPO-XT/pull/32
[#33]: https://github.com/115dkk/EqualizerAPO-XT/pull/33
[#34]: https://github.com/115dkk/EqualizerAPO-XT/pull/34
[#35]: https://github.com/115dkk/EqualizerAPO-XT/pull/35
[#36]: https://github.com/115dkk/EqualizerAPO-XT/pull/36
[#37]: https://github.com/115dkk/EqualizerAPO-XT/pull/37
[#38]: https://github.com/115dkk/EqualizerAPO-XT/pull/38
[#39]: https://github.com/115dkk/EqualizerAPO-XT/pull/39
[#40]: https://github.com/115dkk/EqualizerAPO-XT/pull/40
[#41]: https://github.com/115dkk/EqualizerAPO-XT/pull/41
[#42]: https://github.com/115dkk/EqualizerAPO-XT/pull/42
[#43]: https://github.com/115dkk/EqualizerAPO-XT/pull/43
[#44]: https://github.com/115dkk/EqualizerAPO-XT/pull/44
[#45]: https://github.com/115dkk/EqualizerAPO-XT/pull/45
[#46]: https://github.com/115dkk/EqualizerAPO-XT/pull/46
[#47]: https://github.com/115dkk/EqualizerAPO-XT/pull/47
[#49]: https://github.com/115dkk/EqualizerAPO-XT/pull/49
[#50]: https://github.com/115dkk/EqualizerAPO-XT/pull/50
[#51]: https://github.com/115dkk/EqualizerAPO-XT/pull/51
[#52]: https://github.com/115dkk/EqualizerAPO-XT/pull/52
[#54]: https://github.com/115dkk/EqualizerAPO-XT/pull/54
[#55]: https://github.com/115dkk/EqualizerAPO-XT/pull/55
[#56]: https://github.com/115dkk/EqualizerAPO-XT/pull/56
[#57]: https://github.com/115dkk/EqualizerAPO-XT/pull/57
[#58]: https://github.com/115dkk/EqualizerAPO-XT/pull/58
[#60]: https://github.com/115dkk/EqualizerAPO-XT/pull/60
[#61]: https://github.com/115dkk/EqualizerAPO-XT/pull/61
[#62]: https://github.com/115dkk/EqualizerAPO-XT/pull/62
[#63]: https://github.com/115dkk/EqualizerAPO-XT/pull/63
[#64]: https://github.com/115dkk/EqualizerAPO-XT/pull/64
[#70]: https://github.com/115dkk/EqualizerAPO-XT/pull/70
[#73]: https://github.com/115dkk/EqualizerAPO-XT/pull/73
[#75]: https://github.com/115dkk/EqualizerAPO-XT/issues/75
[#76]: https://github.com/115dkk/EqualizerAPO-XT/pull/76
[#78]: https://github.com/115dkk/EqualizerAPO-XT/pull/78
[#81]: https://github.com/115dkk/EqualizerAPO-XT/pull/81
[#85]: https://github.com/115dkk/EqualizerAPO-XT/pull/85
[#88]: https://github.com/115dkk/EqualizerAPO-XT/pull/88
[#94]: https://github.com/115dkk/EqualizerAPO-XT/pull/94
[#98]: https://github.com/115dkk/EqualizerAPO-XT/pull/98
[#105]: https://github.com/115dkk/EqualizerAPO-XT/pull/105
[#107]: https://github.com/115dkk/EqualizerAPO-XT/pull/107
[#108]: https://github.com/115dkk/EqualizerAPO-XT/pull/108
[#118]: https://github.com/115dkk/EqualizerAPO-XT/pull/118
[#124]: https://github.com/115dkk/EqualizerAPO-XT/pull/124
[#123]: https://github.com/115dkk/EqualizerAPO-XT/pull/123
[#120]: https://github.com/115dkk/EqualizerAPO-XT/pull/120
[#125]: https://github.com/115dkk/EqualizerAPO-XT/pull/125
[#126]: https://github.com/115dkk/EqualizerAPO-XT/pull/126
[#128]: https://github.com/115dkk/EqualizerAPO-XT/pull/128
[#129]: https://github.com/115dkk/EqualizerAPO-XT/pull/129
[#130]: https://github.com/115dkk/EqualizerAPO-XT/pull/130
[#132]: https://github.com/115dkk/EqualizerAPO-XT/pull/132
[#136]: https://github.com/115dkk/EqualizerAPO-XT/pull/136
[#137]: https://github.com/115dkk/EqualizerAPO-XT/pull/137
[#139]: https://github.com/115dkk/EqualizerAPO-XT/pull/139
[#141]: https://github.com/115dkk/EqualizerAPO-XT/pull/141

[#142]: https://github.com/115dkk/EqualizerAPO-XT/pull/142
