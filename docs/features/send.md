# Send: handing channels to another endpoint

`Send:` lets the configuration of one playback endpoint hand some of its
channels to the equalizer of another playback endpoint. It exists for
interfaces that Windows shows as several stereo endpoints although they are
one device. The case that started it is a Topping E4x4 Pre, which appears as
Playback 1/2 and Playback 3/4, so a 2.2 setup with two subwoofers on outputs
3 and 4 cannot be built from one configuration. With Send it can:

```
Device: Playback 1/2
NewChannel: SUB1 SUB2
Copy: SUB1=0.5*L+0.5*R SUB2=0.5*L+0.5*R
Include: secs_room_correction.txt
Send: {GUID-of-Playback-3/4} L=SUB1 R=SUB2
```

The receiving endpoint has no command. A `Device: Playback 3/4` block may
hold filters, and they apply to what it receives. No virtual cable and no
kernel driver are involved.

The user-facing grammar is in the configuration reference
(`Wiki/github-wiki/Configuration-reference.md`, section Send). This document
describes how it works and what was and was not measured.

## Where it runs

Both endpoints' APO instances run in the audio engine process (`audiodg.exe`,
session 0, LOCAL SERVICE). Send uses a shared-memory ring and an event named
in the `Local\` namespace of that session, so it works only between
endpoints of the audio service. It is inactive in every other host of the
engine: the ASIO engine host runs in the user session and cannot see
session 0's `Local\` names, and the Editor's analysis engine must not create
kernel objects. Those hosts recognize the line and do nothing with it
(`EngineSetup::host`).

Sending and receiving happen only in a post-mix APO instance. A pre-mix
instance exists once per stream, so two programs playing on one endpoint
would make two senders, or receive the same audio twice. On an endpoint
without a post-mix APO the Send line is refused with a log line.

## The ring (`runtime/ipc/SendRing`)

One mapping per receiving endpoint, named
`Local\EAPO.Send.{receiving endpoint GUID}`, and a manual-reset event with the
same name plus `.ready`. Whichever side comes first creates them; the size is
fixed, so it does not matter which. The region is a 2048-byte header and 16
float32 planes of 32768 frames (2 MiB). The specification planned a 512-byte
header; the 16 target channel names alone take 1024 bytes.

The header carries the sender's identity, its sample rate, the channel count,
the latency D in frames, the target channel names, the mix mode, a
generation that changes whenever any of these change, and two per-block
cursors: `writePos` (frames ever written) and `writeQpc` (when the last block
was written). The receiver writes its diagnostics (read position, underruns,
drift steps) on a separate cache line the sender never reads.

The pure part (header, cursors, attach arithmetic, drift correction) runs on
any block of memory and is pinned by
`Tests/EngineOrchestrationTests/SendRingTests.cpp` with explicit clock
values. The Win32 part only opens the mapping and the event.

## Sending

`SendFilter` sits where its line is in the chain, so every filter above it is
in what it sends. Each block it computes the assignments' sums and writes them
to the ring. The ring and its cursor belong to `SendLinks`, which lives as
long as the engine, so a configuration reload does not restart the ring.
While a reload crossfades, the old and the new configuration both process the
block; the writer takes only the first write of a block (`blockCounter()`
token), which comes from the configuration being faded out. What is sent
therefore switches to the new configuration when the crossfade ends, without
a crossfade of its own. A failure to create the ring refuses that Send line
only; on the receiving side it leaves the endpoint playing without receiving,
and in both cases the reason is logged.

**Latency D.** Unless the line says otherwise, D is twice the sending
engine's maximum block length. The receiver reads at the position D frames
behind the sender's write position at the moment it attaches (corrected for
the wall-clock time since the sender's last block), so the two endpoints'
outputs are D apart in every session, give or take scheduling jitter. A
receiving endpoint with a longer period than the sender can need more than
the default; the receiver counts underruns and the log suggests a larger
`Latency=`.

**Compensation.** With `Compensate=true` (the default) the sending engine
delays its own device channels by D, so both endpoints play in time. This is
one delay filter appended at the end of the chain, with the largest D of the
compensating lines; the ring gets the undelayed signal. This matters for
room-correction filters that align mains and subwoofers together: without
it the subwoofers would play D late. The delay is not reported to Windows
through `GetLatency`, like `Delay:`.

**One sender per target.** A sender that finds another live sender in the
ring (a different identity whose last block is under a second old) refuses
its line, and so does a second line in one configuration naming the same
target. A sender that has been idle for a second is not live, so a line in
another endpoint's configuration can take the ring over; the idle sender then
stops writing to it for good, and only the newer one is heard.

## Receiving

On a post-mix APO's engine, `SendLinks` installs an input tap
(`engine/IInputTap.h`). The engine applies it to every configuration's
channels after the virtual channels are zeroed and before any filter runs,
which is why filters in the receiving endpoint's `Device:` block apply to the
received audio. During a reload crossfade the tap is applied to both
configurations with the same block token; it reads the ring once and adds the
same samples twice.

`Mode=Mix` adds the received channels to what the endpoint already plays;
`Mode=Replace` overwrites the targeted channels. Targets are resolved
against the receiving endpoint's own channel names (aliases included); a name
it does not have is ignored and logged once.

**Attaching.** The receiver opens the ring and attaches when its engine
initializes, when its configuration reloads, and when the ready event is
signalled: the sender signals it whenever it publishes a new header, and the
configuration watcher treats the signal like a change to `config.txt`.

**Leaving.** When the sender writes `Closing` or publishes a different
identity or generation, the receiver adds nothing until it attaches again;
both come with a signal on the ready event, so that happens on its own.

**Idle senders.** Windows calls the sending APO only while something plays on
the sending endpoint. While the sender has not written for a second (or has
not written at all yet), the receiver stays attached and adds nothing; this is
not counted as an underrun, and `Mode=Replace` leaves the channels as they
are. On the first block the sender writes again, the receiver sets its read
position by the same rule as attaching (D behind the sender, corrected for
the time since that block). It does the same when it finds itself a whole
block ahead of the sender, which happens when the sender skipped blocks
without going idle; those blocks count as underruns.

**Drift.** Sibling endpoints of one device share a clock and do not drift.
For endpoints on different clocks the receiver measures how far behind the
writer it reads (the average over the first 50 blocks after attaching) and
keeps a slow average of it afterwards; when the average moves more than half
a block away, the read position steps by one frame (a repeated or dropped
sample, inaudible in the subwoofer band). Steps are counted.

### Resampling (optional)

A receiving endpoint can instead use a fractional, drift-correcting resampler.
It runs only when the sender's sample rate differs from the receiver's; at
equal rates the option changes nothing and the direct read above (with its
one-frame drift step) is used. It accepts a sender at a different sample rate
and continuously trims the sender/receiver ratio by up to 1000 ppm, changing
it by at most 200 ppm per second, so endpoints on independent clocks keep
their distance without repeated or dropped frames. Non-finite input is
replaced with silence.

**What it holds.** The receiver plays D behind the sender's position, the
same rule as the direct read. The sender's position is its write position
moved on by the time since its last block (by the sender's own timestamp), so
it does not jump by a block each time the sender writes. The controller's
input is that distance, smoothed over half a second, and not the number of
frames queued: the queue is filled a block at a time, and how full it is when
a read starts depends on where in the sender's period the read falls. The
receiver takes its position at its first read, and again after an underrun or
when an idle sender resumes.

The Blackman-windowed sinc kernel has 1024 fractional phases and at least 96
taps. Its group delay is 48 source frames when the rates are equal or the
receiver rate is higher. Downsampling uses
`ceil(48 * senderRate / receiverRate)` source frames. This delay is part of D,
not added after it. `Latency` and `Compensate` therefore keep the same total
timing as without resampling.

**The latency it needs.** When a read starts, the sender can be a whole block
ahead of what it has written, and the read then takes one receiver block; the
kernel delay comes on top. And while the controller catches up with a
receiver whose clock is faster than the sender's, the output runs ahead of
its target for a moment: by 0.5 ms at 200 ppm, 1.3 ms at 500 ppm and 2.7 ms
at 1000 ppm, measured on the reader. D therefore has to be at least the
kernel delay plus one sender block plus one receiver block (counted in sender
frames, with 0.1 percent to spare) plus 3.3 ms, the error at which the
controller asks for its largest correction. With a smaller D the receiver
holds that sum instead and says so in the log, with the `Latency=` value to
write on the Send line; until the line has it, the receiving endpoint plays
later than the sender's compensation allows for, by the difference. The
default D (twice the sender's block) is such a case when both endpoints have
the same period: it is 196 frames short at 44.1 kHz, 4.4 ms. A latency no
larger than the kernel delay is refused.

Checked on the reader with explicit clock values (sender 44.1 kHz in
441-frame blocks every 10 ms, receiver 48 kHz in 480-frame reads, reads
placed from 0.02 to 9.9 ms after the sender's writes): every read was
delivered from the first one on, and the output stayed within half a sender
frame of the held latency. With 0.3 ms of jitter on the read times it stayed
within 23 frames (the jitter itself is 13). With the receiver's clock 500 ppm
off it stayed within 59 frames while the controller settled and within a
fifth of a frame afterwards. With the default D and the receiver's clock 500
or 900 ppm fast, with and without jitter, no read ran dry in two minutes;
without the 3.3 ms, the 500 ppm case ran dry six times in that time. Through
v2.86.5 the reader emptied its queue
whenever the queue was not yet full, so it started only when a read came
within half a sender frame of one of the sender's writes (on the same
timeline with reads 5 ms after the writes, none of 6000 reads was delivered),
and once it ran it played later than D by half a receiver block plus the
time since the sender's last block (5 to 10 ms on these timelines).

Resampling is off by default. While it runs it costs CPU, the kernel delay
occupies a few milliseconds at low sample rates, and its output is not
bit-transparent. It is meant for a receiving endpoint whose sender may run at
another sample rate; with equal rates it stays out of the way.

## The keepalive stream

Windows runs an endpoint's APO only while a stream plays there. The Device
Selector's **Send** option on the receiving endpoint therefore:

1. writes `ReceiveFromEndpoints = true` under
   `HKLM\SOFTWARE\EqualizerAPO\Child APOs\{guid}`,
2. turns on *Allow silent buffer modification* for it, because the
   keepalive stream's input is silence and without that option the APO
   discards its output on silent input,
3. starts `EqualizerAPOHost.exe --resident` right away after applying changes,
   after every update (the update ends the running host with every other
   process under the install folder) and at every logon (`Run` value),
   unless a host already serves the session.

Any running host, resident or started on demand by an ASIO application,
keeps a shared-mode, event-driven render stream open on every receiving
endpoint, at the engine's default period, and submits buffers of zeros
**without** `AUDCLNT_BUFFERFLAGS_SILENT`. It picks up newly enabled receivers
and stays as long as any endpoint receives; `--resident` also prevents idle
exit when none receives.

The same host opens the same kind of stream on playback endpoints that allow
silent buffer modification, but only while other applications play there and
until the APO's output has gone quiet, so that delayed sound and tails play
out after the last application stops (`docs/features/tails.md`). A receiving
endpoint keeps its stream open all the time and needs nothing more.

Before anyone logs on there is no host and therefore no receiving.

On the capture gate's runner a stream of zero-filled, unflagged buffers kept a
post-mix APO running every period, and so did one of silent-flagged buffers
(`docs/features/tails.md`, "Measured"). `HKLM\SOFTWARE\EqualizerAPO`
`SendKeepaliveFill` (REG_SZ) set to `dither` still makes the host fill about
-100 dBFS TPDF dither instead; the value is read when a stream opens.

## Tests

- `Tests/EngineOrchestrationTests/SendRingTests.cpp`: the ring alone, with
  explicit clock values (attach arithmetic, idle and resuming senders, drift
  steps, underruns, a second sender taking the ring over, and the resampling
  reader on timelines where the reads fall anywhere in the sender's period,
  with jitter and with clocks 500 ppm apart).
- `Tests/EngineOrchestrationTests/SendTests.cpp`: two engines in one process
  over the real Win32 mapping and event (routing, compensation, both modes,
  crossfades, refusals, a receiver that starts before the sender writes).
- `Tests/ApoHostProbe --send-to`: `EqualizerAPO.dll` hosted twice in one
  process for two playback endpoints, with the real registry and the real
  configuration file, the way audiodg hosts them but without it. On the
  development machine (CABLE-A Input sending to CABLE-B Input, a block
  `Device: {CABLE-A}` / `Send: {CABLE-B} L=L R=R Compensate=false` appended
  to the configuration for the run) the receiving instance played the
  sender's tone at 0.000 dB. The receiver attached before the sender's first
  block, which is the order the audio service produces when the receiving
  endpoint runs first.
- The capture gate in CI runs that probe round when the runner shows a second
  active playback endpoint besides VB-CABLE's `CABLE Input`, and lists the
  runner's active playback endpoints in its summary either way. Without a
  second one the round is skipped and the summary says so. The first run
  (PR #409, windows-2022 runner, VB-CABLE Driver Pack 43) showed one active
  playback endpoint, `CABLE Input`, so the round is skipped on hosted
  runners as they are today.

## Not measured

The following were not measured on the development machine, which has one
active endpoint with the APO installed (`CABLE Input`). Each has a fallback
built in or a place in this document to record the result.

- **The time difference between the two physical outputs across sessions**
  (it should equal D every time).
- **Resampling between two real endpoints.** What the section on resampling
  says was run on the reader with explicit clock values, not on two audio
  devices at different sample rates.
- **Topping E4x4 Pre**: which endpoint wins when the two run at different
  sample rates, and whether the hardware offset between its endpoints is the
  same in every session. If it is not, `SubwooferRouting:` path delays have
  to be re-measured per session on that device.

Only one `audiodg.exe` process ran on the development machine, so the two
APO instances share one process as assumed; a machine with the APOs in two
processes of one session would still share the `Local\` namespace.

## Decisions recorded

- The Device Selector option is named **Send** (Korean 전송).
- `Latency` takes milliseconds by default, and whole samples with the
  `samples` suffix attached (`Latency=960samples`); a detached unit would be
  read as a broken assignment.
- Mix or replace is chosen per Send line (`Mode=`), shown as a two-way switch
  on the Send card; mixing is the default.
- The Send card shows the default latency at all times, under the latency
  value (2026-12-05 rework). The number is twice the sending endpoint's
  default processing period as Windows reports it
  (`IAudioClient::GetDevicePeriod`, asked off the UI thread). The engine uses
  twice its own maximum block, which is that period unless a program runs the
  audio engine at a shorter one; this was not measured. Where Windows cannot
  be asked (an absent endpoint), the card assumes 10 ms. Turning the knob
  keeps the unit the line writes; a double-click returns to the default and
  removes `Latency=` from the line.
- Send sits with Device and Channel in the picker's Control group.
- **Latency negotiation** (D following the receiver's period) is a follow-up.
  It belongs on the Send line as `Latency=Auto`, because the sender owns D and
  each route can differ. The default stays the fixed rule until the
  negotiation is measured. It is not implemented here because the receiver's
  period is unknown until it attaches, and a D that changes at run time means
  reloading the sender's configuration to rebuild the compensation delay.
