# ASIO

EqualizerAPO-XT applies the same `config.txt` to ASIO streams. An ASIO
application (a DAW, foobar2000's ASIO output, a game with an ASIO backend)
picks the driver entry `<your driver> (EQ APO XT)` instead of `<your driver>`,
and everything the config says for that device runs on the way to the
hardware and, for inputs, on the way back from it. Nothing else changes: the
same Device Selector installs it, the same Editor edits it, the same file
configures it. The design and its measurements are in
[docs/architecture/asio-host-study.md](../architecture/asio-host-study.md).

## Turning it on

1. Open the Device Selector. Every ASIO driver on the machine appears in the
   playback list and in the capture list, in the same groups as the Windows
   endpoints, as `ASIO <driver name>`; the leading word is the only marker.
2. Tick the playback entry to process what the application sends to the
   interface, the capture entry to process what the interface records, or
   both. Confirm.
3. In the application, choose `<your driver> (EQ APO XT)` as the ASIO driver.
   The original entry stays available and bypasses EqualizerAPO-XT.

The first time the application opens the device, `EqualizerAPOHost.exe`
starts, loads `config.txt`, and only then does the device open: the first
buffer that reaches the hardware is already processed. The host leaves a
minute after the last stream ends.

## Endpoints without an ASIO driver

Any Windows playback or recording endpoint can appear in the ASIO driver
list too: onboard audio, HDMI, a USB DAC or headset that came without an
ASIO driver, a virtual cable. Select the endpoint in the Device Selector,
open the troubleshooting options and tick **Use in ASIO apps**; the entry
is `<device> - <endpoint> (EQ APO XT)`. An
application that picks it opens the endpoint in WASAPI exclusive mode: no
audio engine, no mixing or resampling, the device's own smallest period,
the sample rate the application asks for. The engine host processes the
stream on the way, exactly as for a real ASIO driver, and `config.txt`
sees the stream as the endpoint itself, so `Device: {endpoint GUID}`
matches both the APO and the entry.

The names an application sees are printable ASCII: the entry, the driver
name it reports and the channel names. ASIO applications read these as
narrow strings in a code page of their own choosing, and REW (through
JAsioHost) and Adobe Audition listed an entry over an endpoint with a
Cyrillic name as unreadable characters and could not open it
([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575)). A name that
is not ASCII is transliterated with the ICU that Windows 10 1903 and later
ship: `Eitr 2 - Динамик` becomes `Eitr 2 - Dinamik (EQ APO XT)`, and a
Korean or Japanese name becomes Latin letters. A name that is ASCII already
is kept exactly. Where Windows has no ICU the letters outside ASCII are left
out, and an endpoint of which nothing remains is listed as `Endpoint` and
the first group of its GUID. When two endpoints end up with the same name,
the second entry gets a number (`... 2 (EQ APO XT)`). `Device:` lines are
not affected: the engine still names the stream after the endpoint itself.
An entry that v2.97.0 or earlier wrote under a name that is not ASCII is an
upgrade for the Device Selector ("APO will be upgraded"): OK writes it again
under the new name and keeps its options.

This is how a listener who uses exclusive mode keeps the EQ. An APO cannot
reach an exclusive stream (the audio engine is not in its path;
[docs/architecture/wasapi-exclusive-study.md](../architecture/wasapi-exclusive-study.md)),
but a player with an ASIO output can be pointed at the entry instead. A
playback endpoint gives an output-only device, a recording endpoint an
input-only one, unless the playback endpoint takes its inputs from a
recording endpoint (see
[Measuring with a separate microphone](#measuring-with-a-separate-microphone)).
The entry belongs to the endpoint's installation: it is
written with the APO and removed with it, and the install report names it.
`DeviceSelector --install-endpoint {guid} --asio-entry` does the same from
a terminal (`--exclusive-mode-eq`, the option's first name, is still
accepted).

Ticking **Use in ASIO apps** unfolds the entry's own options under it, the
same ones an ASIO driver's entry has: **Remove the buffer** with its
**Wait time**, **Start the engine host automatically at boot**,
**32-bit host support** and **Use 64-bit float samples** (see
[Latency and the two modes](#latency-and-the-two-modes)
and [Options in the Device Selector](#options-in-the-device-selector)).
Unticking it folds them away again.

What the entry offers: buffer sizes in powers of two up to 2048, the
sample rates the device accepts in exclusive mode, and the sample type the
device takes there. The preferred size is the first power of two at or
above the smallest exclusive period the driver declares (a virtual cable at
48 kHz: 128 frames; a USB DAC with a 3 ms minimum: 256). Smaller sizes are
offered down to an eighth of that, and never below 32: a game that offers
only 64 or 128 still opens on the DAC. The device then runs at the
preferred size and each of its periods serves two, four or eight of the
application's buffers back to back (the bridge described below, taken from
the start). The application's smaller number therefore changes neither the
latency nor the timing step, which stay those of the preferred size; it
only stops the entry from refusing the setting, as it did until v2.57.0.
Most hardware takes 32-, 24- or 16-bit integers rather than float; the
entry tries the endpoint's own device format first and the wrapper converts
at its edge. The reported latency is the device period plus one buffer plus
the driver's own on output (two buffers when the buffer is the device
period) and the device period plus the driver's on input. `AsioProbe
--target wasapi:{playback guid}[,{recording guid}]` opens the same target
without any registration, for support sessions and for CI.

Each channel is named after the device it belongs to: `TOPPING USB DAC Out 1`,
`UMIK-2 In 1`. The name is the adapter's own (what Windows shows as the
device under the endpoint, not the localized "Speakers" or "Microphone"),
in ASCII as above, shortened to fit the 31 characters ASIO gives a channel
name; the direction and the number are never cut. Measurement software that recognises a
microphone by its channel name can find it there: REW is reported to apply a
UMIK's calibration file this way
([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575)), which has
not been checked with REW itself. Until v2.91.2 the channels were `Out 1`,
`In 1` and so on, as they still are for an endpoint that reports no adapter
name. `AsioProbe` prints the first input's and output's names.

The buffer size an application picks is the period the endpoint is asked
for. Two things stand between a small period and a driver keeping it.
The system timer: at its default 15.6 ms resolution a virtual cable
accepted a 5.8 ms period and signalled every 15.9 ms, so the entry asks
Windows for a 1 ms timer while it streams, as DAWs and ASIO drivers do,
and releases it when the stream stops. And the driver's own cycle: some
drivers accept a small period and then signal at their own coarser one
(the same cable: every 10 ms), consuming a whole cycle's worth per
signal, which would leave the rest of each cycle unplayed. The entry
watches the first dozen signals of a stream; when they come well over
the period, it reopens the device side at the smallest multiple of the
application's buffer that covers the cycle and serves that many buffers
per signal, back to back. The reopened stream is watched the same way and
the multiple raised again if it is still too small, never past eight. The
application keeps its buffer size, the audio keeps every sample, and the
added latency is reported through
`kAsioLatenciesChanged`. `AsioProbe --target wasapi:{guid} --frames <n>`
shows what a driver did: `event-interval` is its real signal spacing,
`slow-events` how many came late, `bridge` how many buffers each signal
ended up serving (1 on a driver that honours its period).

Measured on the maintainer's VB-CABLE: 128 frames at 48 kHz, 2,256 buffers
in six seconds, none late or missed, and a recording app on the far side
heard the preamp and the peak filter of the test configuration. Below the
cable's 128-frame preferred size, 64 frames opened with a bridge of 2 and
32 frames with a bridge of 4: five seconds each, every buffer served, the
device signalling every 2.667 ms (128 frames) in both, no miss; duplex
(both sides of the cable in one device) and recording-only ran the same
way through the wrapper DLL and the real host. On CI the capture gate
installs the cable's playback endpoint with the entry, activates the
entry's CLSID through COM the way a DAW does, and hears the preamp on the
far side. With **32-bit host support** ticked, the entry is registered
for 32-bit applications too, and the 32-bit wrapper opens the endpoint the
same way; that combination has not been run against a real 32-bit
application yet.

## Measuring with a separate microphone

Measurement software such as REW opens one ASIO driver for both directions.
A DAC without an ASIO driver and a USB measurement microphone (a UMIK-2,
say) are two devices, so until #575 there was no single entry that played
through the configuration and recorded the microphone. A playback
endpoint's entry can now take its inputs from a recording endpoint, of the
same device or of another: select the playback endpoint in the Device
Selector, tick **Use in ASIO apps**, and pick the microphone under
**Inputs**. From a terminal: `DeviceSelector --install-endpoint {playback
guid} --asio-entry --asio-inputs {recording guid}` (`--asio-inputs none`
removes it). The entry keeps the playback endpoint's name, and its input
channels carry the microphone's (`UMIK-2 In 1`).

The inputs reach the application as the microphone recorded them: the
configuration does not process them.

Two devices run on two clocks, typically some tens of parts per million
apart. The playback device stays the clock and nothing is resampled. The
microphone is opened at its own period (Windows' default for it), not the
application's buffer size, and it is read whenever it has a packet ready, not
only when the playback device asks for the next buffer. An exclusive-mode
recording stream holds one period and the next one overwrites it, so a
microphone that delivers every 10 ms under a longer playback buffer lost
packets until v2.101.0 (#658). The stream thread does both jobs, so an
application that spends most of a playback period in its callback can
still make it miss a packet; the log line below counts those: at 96 kHz one lost packet is 960 samples, which
a 1024k sweep timed against its own playback shows as a clock about 915 ppm
off.

The entry keeps the microphone's audio a fixed distance behind the playback
side: one playback period, the most the microphone hands over at once, and a
margin. The margin is half of that amount, or more where the playback
device's events come irregularly: an event 2 ms off its period is expected
from the start, and a later one seen in the first second raises the margin.
A microphone that hands over one packet per event counts by its packet. One
that hands over several packets at once (some virtual cables do) counts by
everything it delivers between two playback events.

At every start, and when the device period changes, the inputs are silent
until the microphone's audio has filled that distance (a few tens of
milliseconds). The stream then settles for a second. Where it settled is
kept as it is when that is safe, even if it is not exactly the distance
above: a start is never corrected sample by sample, because one sample per
buffer for some hundred buffers is seconds of an input that runs a
thousandth off the output clock. Only a start that would run dry, or one
more than a whole delivery too full, is aligned, once, by a stretch of
silence or by dropping the excess. After that the entry drops or repeats a
single sample whenever the distance drifts by more than two samples, or a
sixteenth of what the microphone hands over at once, or a quarter of how far
a playback event came off its period, whichever is most. At
100 ppm and 48 kHz that is about five single-sample steps a second; at
20 ppm and 96 kHz about two, and none at all until the drift has crossed
that band, which takes half a minute. A sweep that has to be free of even
those steps needs one clock (the same device for both directions) or the
input buffering below.

**Input buffering** (the checkbox beside **Inputs** in the Device Selector,
off by default; `--asio-input-reserve` from a terminal) keeps 50 ms more of
the microphone's audio queued and times the microphone by the two devices'
own clocks (#658): the playback device's position and time from
`IAudioClock`, and each recording packet's device position and time.

- **The same delay at every start.** Before the application receives its
  first recorded frame, the entry places the queue so that the time from
  recording a frame to playing the output frame beside it is the same fixed
  figure at every start, to within a frame. It does not depend on when the
  stream thread happened to wake for a playback event. A loopback timing
  reference (an EQ ASIO Loopback channel) therefore sees the microphone at
  the same distance in every measurement.
- **No stretch.** The recording is resampled continuously onto the playback
  clock (a 64-tap windowed-sinc interpolator, 32 frames of delay, included in
  the reported input latency), at the ratio of the two clocks measured over
  the last half minute plus a correction of at most 20 ppm that keeps the
  delay on its figure. No sample is dropped or repeated, and a measurement
  timed against a loopback sees one clock. The ratio a run measured is kept
  for the next start while the application has the driver loaded, so the
  second measurement starts on it. The first run after loading starts at the
  ratio 1 and needs about ten seconds to measure it; in the simulation the
  delay stayed within 2 frames meanwhile.
- **A late playback event or a lost packet** is brought back in one step
  when the delay stays off by more than the jump tolerance for a quarter of a
  second, or at once when it leaves the 50 ms reserve.
- **Without packet times.** A microphone whose packets carry no valid time
  cannot be placed. After two seconds of silence the entry falls back to the
  queue-only behaviour: the distance may move up to 50 ms either way without
  a correction, which at 18 ppm lasts about 46 minutes, and is then brought
  back in one step. The log line says which of the two ran.

The cost is latency: the inputs reach the application about 50 ms later than
without it. All of this was checked in a simulation of the reporter's devices
(96 kHz, 2048-frame periods, 960-frame packets, 18.8 ppm, playback events up
to 4 ms late) and with the fake endpoints, not on real hardware.

What a start learned about the microphone's deliveries and the playback
device's events is kept while the application has the driver loaded. A
microphone that delivers in bursts teaches the entry that during its first
second, and that first start may be aligned once, a second in; the starts
after it begin on the right distance.

The reported input latency is the distance plus the driver's own share. A
microphone that hands over more at once than expected raises it, early, and
so does a start that settled clearly higher than announced; the application
hears about it through `kAsioLatenciesChanged`. A start that settles lower
than the last one is not announced, so an application that keeps the figure
from an earlier start can be off by up to one delivery until it asks again.

Each run writes one line to the log when it stops, starting with `ASIO two
devices:`. It names the buffer and packet sizes, where the input level
settled, how many samples were held silent, dropped and repeated after
settling, and how often the input ran dry, the output was missed, a playback
event came late or the microphone skipped samples. A measurement that came
out wrong can be told there from one the entry left alone. The log is
`EqualizerAPOAsio.log` under `%LOCALAPPDATA%\EqualizerAPO\logs`.

Two endpoints share a clock, and the input is passed on as it comes, only
when they belong to one adapter: the same container id and the same
adapter name (both sides of a virtual cable, one onboard codec's speakers
and microphone, one USB interface). The container id alone does not tell:
every device built into the computer and every virtual device carries the
computer's own container, `{00000000-0000-0000-FFFF-FFFFFFFFFFFF}`.

Both devices have to accept one sample rate in exclusive mode. The entry
opens at the playback device's rate when the microphone accepts it, and
otherwise at the first rate both accept among the microphone's own rate,
48, 44.1, 96, 88.2, 192 and 176.4 kHz. With none in common it refuses to
open and says why.

`AsioProbe --target wasapi:{playback guid},{recording guid}` prints the
follower's state: `follower=on`, its target, whether it has settled, and the
samples it dropped, repeated and held silent. A microphone that delivers
nothing shows as a follower that never settles while the held count grows.
`--follower-trace-ms 100` prints those numbers every 100 ms while the stream
runs, and with it `--follower-starts 5` stops and starts the stream five
times on one driver, as a measurement program does.

Measured on the maintainer's PC (2026-12-15, a USB DAC playing, virtual
recording endpoints, 48 kHz and once 96 kHz): a recording endpoint that
delivers one packet per event lost no sample, never ran dry and was not
corrected in more than 40 starts at 256 to 2048 frames, where v2.101.0 lost 7%
of the recording at 512 frames and half of it at 1024. Three endpoints that
deliver in bursts were aligned once in most first starts and ran dry up to
once in the first tenth of a second of some; from the second start on the
same driver, 24 starts needed no alignment and no correction.

Not checked: REW, a UMIK or any other real microphone, and how a real USB
microphone delivers its packets. The follower was measured in a simulation
of two clocks up to 200 ppm apart at eight phases, and run on test
endpoints.

## What the config sees

An ASIO stream is a device like any other for `Device:` lines. Its string is
`ASIO <driver name> {driver CLSID}`, so `Device: ASIO` selects every ASIO
stream and `Device: Topping` selects one interface. Without a `Device:` line a
filter applies to ASIO streams as well as to endpoints. Channel names follow
the channel count (`ChannelLayout::getAsioChannelMask`): 2 -> `L R`, 4 -> quad,
6 -> 5.1, 8 -> 7.1. An interface with another count names its first channels
and numbers the rest: 7 or more than 8 -> `L R C LFE SL SR 7 8 ...`, 3 or
5 -> `L R 3 ...`. Numbers work beside the names on every interface. The engine
sees every physical channel of the interface, so `Channel:` names do not move
when the application opens only some of them.

A wide interface has one surround pair, on channels 5 and 6, and `RL`/`RR` mean
the same two channels as `SL`/`SR`. A 7.1 set on such an interface has to
address its channels 7 and 8 by number.

`Stage: capture` blocks apply to the input direction, everything else to the
output direction.

The Editor lists an installed ASIO device in its device menu; its toolbar
badge shows the rate and channel count of the last stream once one has run
(the host records them then), and says so when none has.

## Channel limit

The stream ring carries at most **64 channels per direction** (64 inputs and
64 outputs), as defined by `maxRingChannels` in `asio/StreamRing.h`.
The wrapper uses the driver's full channel count for each direction enabled
for processing, even when the application selects fewer channels. A driver
exposing more than 64 channels in an enabled direction, such as a MADI or Dante
interface, cannot open a processed stream through this wrapper.

`RingGeometry::validFormat` in `asio/StreamRing.cpp` rejects that format.
`asio/DaemonProcessor.cpp` reports "EQ APO XT cannot serve this channel count or
buffer size", and `AsioWrapper::createBuffers` in `asio/AsioWrapper.cpp` returns
`ASE_InvalidMode`. The application receives a driver error; whether it displays
that message depends on the application.

## Latency and the two modes

By default the wrapper hands each buffer to the host and plays the previous
one: one buffer of extra latency (1.3 ms at 64 frames and 48 kHz), reported
to the application through the driver's latency query. The callback checks
for the previous result with a pure spin for 10% of one period, capped at 500
microseconds, and never enters a kernel wait for the host. An incomplete
result passes through; sustained silence for about eight periods latches the stream
as Gone until it is reopened. Measured on a Topping USB Audio Device at 64 frames over
ten minutes (450,005 buffers), this mode processed every buffer; all but three
round trips took under 100 microseconds and the worst, 2.5 ms, was absorbed by
the one-buffer pipeline.

The synchronous mode waits for the host inside the buffer callback instead
and adds no latency, but a buffer whose answer misses the deadline passes
through unprocessed. On the same interface a few buffers per minute missed,
from the operating system preempting one of the two threads, so it is not the
default. It can be selected per entry in the Device Selector: select the
driver's entry, or an endpoint with **Use in ASIO apps** ticked, open the
troubleshooting options and tick **Remove the buffer**; it applies to both
directions. The measurements in this section are from a driver's entry;
the synchronous mode on an endpoint's entry has not been measured yet. Once ticked, **Wait time** unfolds
beside it: how long a buffer waits for the host before it comes out without
the EQ, up to a quarter of the buffer (the default), half, or three
quarters. A longer wait misses fewer buffers and leaves the application less
of the buffer for its own work. The two remaining options sit side by side
under that row.

## Sample precision and 64-bit float

The engine computes in 64-bit float, and samples stay 64-bit float between
the driver's buffers and the engine: the wrapper converts the device's
sample type to doubles, the shared memory between the wrapper and the
engine host carries doubles, and the host hands them to the engine as they
are. What comes back is rounded once, to the device's own format. A 32-bit
integer or 64-bit float device therefore receives what the filters
computed, to the last bit its format holds. Through v2.80.1 that stretch
was 32-bit float, so a 32-bit integer device lost its lowest 8 bits on the
way through the entry even with no filter active.

By default the application sees the device's own sample type and converts
its mix to that type before the wrapper receives it. An entry can instead
present 64-bit float samples (`ASIOSTFloat64LSB`) on every channel, inputs
and outputs alike, while the device keeps its own format. An application
that mixes in 64-bit float then hands its buffers over unconverted, and
the only conversion left is the wrapper's, to the device's format, after
the filters; an integer device clamps at full scale there, as it does
without the option.

The option is off by default, and it stays an option, because not every
application can use a 64-bit float device. An application brings its own
conversion for each sample type a driver may report, and ASIO has no step in
which the two agree on a type: the driver states one and the application
either has code for it or does not. The entry cannot tell which in advance.

Read from the current sources of libraries that applications are built on
(November 2026; none of this was run here):

- JUCE has no conversion for 64-bit float. Its ASIO code skips the copy in
  both directions for such a device, so what an application built on it
  plays never reaches the entry.
- NAudio refuses to open the device (`ArgumentException`: "ASIO Buffer Type
  Float64LSB is not yet supported.").
- PortAudio and RtAudio handle the type. PortAudio converts it to 32-bit
  float on the way, so an application built on it gains nothing from the
  option.
- cpal opens the device only for an application that asks for 64-bit float
  itself.

Applications with their own ASIO code, which includes most DAWs and
players, were not checked. If an application refuses the device, stays
silent or the sound is wrong with the option on, turn it off again; the
entry then reports the device's own type as before.

With the option off, the application rounds its mix to the device's own
format before the filters, and the result is rounded to that format again
after them. With it on, only the second rounding happens. The first one is
at the resolution the device plays at.

To turn it on, select the driver's entry in the Device Selector, or an
endpoint with **Use in ASIO apps** ticked, open the troubleshooting options
and tick **Use 64-bit float samples**. It applies to both directions of the
entry. Two other ways reach the same setting:

- For an endpoint's entry, from an elevated terminal: `DeviceSelector
  --install-endpoint {guid} --asio-entry --asio-float64`.
- For any entry, the `Float64Samples` value (DWORD) of the entry's record,
  1 or 0; the record is described under
  [Options in the Device Selector](#options-in-the-device-selector).

The application reads the option when it opens the driver, so reopen the
device (or restart the application) after changing it.

Checked on CI with the fake driver, bit for bit against the engine's own
double output: in process, across the shared memory to the real host
process, and through the wrapper DLL, for 32-bit and 24-bit integer devices
with and without the option and for a 64-bit float device. The capture gate
also registers a virtual cable's entry with the option on, opens it the way
an application does, and requires the driver to report 64-bit float and the
configured preamp to arrive on the far side. Not yet run under a DAW or
player that outputs 64-bit float.

## Holding the device at one sample rate

An entry can keep the device at the sample rate it is set to whatever rate
the application plays at: the **Allow resampling** option. The device's rate
is the one set in the driver's control panel (for an endpoint's entry, the
default format in Windows' sound settings). The application opens the entry
at its own rate (a player usually follows the file: 44.1 kHz for a CD rip,
48 kHz for a film soundtrack) and the wrapper converts between that rate and
the device's, in both directions, without changing the device's rate. The
engine runs at the device's rate, so the configuration sees one rate however
the source changes. That matters for convolution: the engine refuses an
impulse response whose sample rate differs from the stream's, so without the
option a configuration built on 48 kHz impulse responses loses its
convolution filters whenever a 44.1 kHz file plays.

When the application asks for the device's rate itself, nothing is
converted and the device receives exactly what it receives without the
option. Without the option the device follows the application, as before.

**Which rates.** Any rate in whole hertz, as long as the larger of the two
rates divided by their greatest common divisor is 4096 or less. Every pair
among 44.1, 48, 88.2, 96, 176.4 and 192 kHz qualifies.

**Buffer size.** The application picks its buffer size from what the device
offers, as without the option. The device runs at the size it allows that
is nearest to the application's buffer scaled by the ratio of the rates, and
each device period calls the application as many times as the device needs
output for: once in most periods, sometimes twice or not at all.

**Quality.** One linear-phase filter (a Kaiser-windowed sinc, computed in
64-bit float), flat to 20 kHz when the lower of the two rates is 44.1 kHz and
to the same fraction of its Nyquist frequency at other rates. Everything
above the lower rate's Nyquist frequency is suppressed by at least 150 dB.
Measured on 44.1, 48, 88.2, 96 and 192 kHz pairs in both directions: passband
error under 0.0000002 dB, the residual of passband tones at -159 dB or lower,
images and aliases at -154.7 dB or lower. The output does not depend on how
the audio is cut into buffers.

**Latency.** Conversion adds the filter's delay in each direction: 2.41 ms
for 44.1 kHz audio on a 48 kHz device, 2.42 ms for 48 kHz audio on a
44.1 kHz device, and 2.22 ms for 48 or 96 kHz audio on a device at another
rate of that family. The input direction also waits one application buffer
and two frames. The application is called at the moments the device needs
output, and those can come up to a buffer before the device has delivered
that much input. Both delays are part of what the entry reports through the
driver's latency query, so an application that compensates for latency
keeps recordings in place. The device's own latency comes on top, and in
the default mode one buffer of the engine host. Measured with the test
driver, 44.1 kHz audio on a 48 kHz device:

| Application buffer | Added on output | Added on input |
|---|---|---|
| 64 frames | 2.4 ms | 3.9 ms |
| 512 frames | 2.4 ms | 14.1 ms |
| 2048 frames | 2.4 ms | 48.9 ms |

The application's sample position moves on by its own buffer size at each
call, and its time stamps are those positions placed on the device's clock.

**Rate changes.** If the application changes its rate while it has the
device open, the entry asks it to reset, and the new rate applies when it
reopens the device. Some applications close the driver on that reset and
load it again: Adobe Audition opens the device at the rate the driver
reports, asks for the document's rate only then, and closes and reloads the
driver when it is asked to reset. The entry keeps the rate an application
chose, so the driver it loads next reports that rate, as a hardware driver
whose clock was set would. The rate is not kept when the entry no longer
resamples or cannot convert between it and the device's rate; the driver
then starts at the device's rate.
([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575))

The choice also outlives the application. When Audition starts it opens the
device at the rate the driver reports and sets none, so the entry stores the
last rate each program chose, with the device's rate at that moment, under
`HKEY_CURRENT_USER\SOFTWARE\EqualizerAPO\ASIO Rates\{entry CLSID}\<program
file name>` (values `SampleRate` and `DeviceRate`). The next time that
program loads the entry, the driver reports the stored rate if the device
still runs at the rate it ran at then. If the device's rate has changed
since, the stored rate is ignored and the driver starts at the device's new
rate. Each program has its own value, so a player that chooses 44100 Hz does
not change the rate Audition starts at. Deleting the key forgets the choices.
If the device's rate changes (in its control panel, or
because another program opened the device's own entry at another rate), the
entry asks the application to reset as well and follows the new rate when
the application reopens it. A configuration built for one rate then needs
the device set back to that rate.

Until the application reopens the device, the entry is silent in both
directions: audio converted for the old device rate would play at the wrong
speed and pitch (twice as fast after a change from 48 kHz to 96 kHz). The
entry notices the change from the driver's rate notification, and also from
the rate the driver reports with each buffer, since some drivers report a
change only there (the ASIO SDK's sample driver does). A reported rate within
2 percent of the stream's counts as unchanged, because drivers on an
external clock may report a measured value such as 47999.8 Hz. When the
application closes the stream, the log names the rate the device reported.
An application that ignores the reset request stays silent until it closes
and reopens the device. ([#558](https://github.com/115dkk/EqualizerAPO-XT/pull/558))

**Turning it on.** Select the driver's entry in the Device Selector, or an
endpoint with **Use in ASIO apps** ticked, open the troubleshooting options
and tick **Allow resampling**. Two other ways reach the same setting:

- For an endpoint's entry, from an elevated terminal: `DeviceSelector
  --install-endpoint {guid} --asio-entry --asio-allow-resampling`.
- For any entry, the `AllowResampling` value (DWORD, 1 or 0) of the entry's
  record, described under
  [Options in the Device Selector](#options-in-the-device-selector).

The application reads the setting when it opens the driver. v2.87.0 held
the device at a rate given in hertz (the record's `DeviceSampleRate`, or
`--asio-device-rate`); a record that still has a nonzero `DeviceSampleRate`
and no `AllowResampling` reads as the option ticked.

Checked on CI with the test driver and a test endpoint: the rate calls, a
1 kHz tone at 44.1 kHz arriving on a 48 kHz device with its level (through
no processing, through the engine in the same process, and through the real
engine host in both modes), the input direction against an independent
conversion, the reported latencies against an impulse, equal rates bit for
bit, the device's rate left alone, the device's rate changing under the
entry, the device's buffer size, and the sample position and time stamps,
also across a stop and start on a driver that carries its own position on
instead of returning it to zero as asio.h asks. Not yet run with a real
device, DAW or player.

## Looping the outputs back

Measurement software such as REW can time a measurement against a loopback:
the signal it sends to an output comes back on an input, and the
microphone's delay is measured against that copy. With a DAC and a separate
measurement microphone there is no output to cable back into an input, so an
entry can offer the loopback itself (#575).

**Loop back the outputs** in the entry's options adds one input per output,
after the device's own inputs, named after the output it copies with
` Loopback` added (`Speakers Out 1 Loopback`; a long output name is cut so
the name fits ASIO's 32 bytes). Until v2.109.0 they were named
`Loopback Out 1`, `Loopback Out 2`, which REW users took for the input end of
an EQ ASIO Loopback pair (#658).
Each carries what its output played, one application buffer later, on the
same clock as the outputs, so it never drifts. The option names the outputs
because they are what is looped back; the application sees the copies as
inputs. While the box is ticked, a choice beside it sets which signal comes
back, before the EQ unless changed:

- **Before the EQ** carries the application's own output, sample for sample.
- **After the EQ** carries what the device was handed in the previous buffer,
  the configuration's processing included (with the buffer kept, that is the
  processed audio of the buffer before; a buffer that missed its deadline
  passes through unprocessed and comes back that way).
- While the entry converts the sample rate (**Allow resampling** with an
  application rate other than the device's), the after-the-EQ inputs are
  silent: that signal exists only at the device's rate. Before the EQ still
  works.

The loopback does not go through the DAC and back in the way a cable does. A
delay measured against it therefore includes the output and input latencies
of the two devices, less one buffer. Relative timing (one speaker against
another, a subwoofer against the mains) is not affected. The configuration
never sees these inputs: `Channel:` names, the 64-channel limit and the
reported latency stay as they were. From a terminal:
`DeviceSelector --install-endpoint {guid} --asio-entry --asio-loopback
before|after|off`. `AsioProbe --loopback before|after` opens a target with
them. Exercised with the test driver only; not yet run with REW.

### Loopback channels that reach no device

The inputs above copy a real output, so on a two-channel interface a timing
reference has to be played on a channel a speaker is connected to (#662: two
monitors chained on one AES cable cannot be switched off one at a time).
**EQ ASIO Loopback channels** in the Editor's Settings menu adds up to eight
pairs that exist only in the driver entry: outputs named
`EQ ASIO Loopback Out 1`, `EQ ASIO Loopback Out 2` and so on after the
device's outputs, and inputs `EQ ASIO Loopback In 1`, `EQ ASIO Loopback In 2`
after every other input. Until v2.109.0 both ends had the same name
(`EQ ASIO Loopback 1`). What an application writes to output
*k* comes back on input *k*, sample for sample, one application buffer
later. Nothing of it reaches the device, the EQ or the configuration, and the
reported latencies do not change.

The number is one setting for the user and applies to every EQ APO XT ASIO
entry. It is read when an application opens the driver, so reopen the driver
(or restart the application) after changing it. Existing channel numbers do
not move: the new channels are always last in both lists. An input opened
without its output reads silence.

This exists for ASIO only. A device that every Windows program could see
would have to be a kernel-mode audio driver, which Windows loads only when
Microsoft has signed it; an APO processes the stream of a device that already
exists and cannot create one. The value is
`HKEY_CURRENT_USER\SOFTWARE\EqualizerAPO\ASIO\LoopbackChannels` (0 to 8).
`EapoAsioCreateWrapper` takes it as `channels=N`. Exercised with the test
driver only; not yet run with REW.

### The buffer size the entry suggests

An ASIO host is meant to choose its buffer size between the minimum and the
maximum a driver reports. Some take the size the driver prefers and offer no
way to change it (REW, #658), and the wrapper has no control panel.
**ASIO buffer** in the Editor's Troubleshooting menu sets that preferred
size for every EQ APO XT ASIO entry: **Follow the device and the host**
(the default) passes the device's own preferred size on, and 16 to 4096
frames in powers of two replace it. A size the device cannot run is moved to
the nearest one it can: clamped to its range, and on a device with a fixed
step to the nearest step. A device that runs one size only keeps it. The
minimum, the maximum and the step the host is told stay the device's, and a
host that asks for another size in that range still gets it.

The value is `HKEY_CURRENT_USER\SOFTWARE\EqualizerAPO\ASIO\BufferFrames`
(0 follows the device), read when an application opens the driver.
`EapoAsioCreateWrapper` takes it as `buffer=N`. Both this menu and **EQ ASIO
Loopback channels** are shown only on a machine with at least one EQ APO XT
ASIO entry. Exercised with the test driver only; not yet run with REW.

## Options in the Device Selector

Besides the synchronous mode and its wait time, an ASIO entry's
troubleshooting panel has five options, all off by default. A driver's
entry shows them on its own page; an endpoint's entry shows them under
**Use in ASIO apps**.

- **Start the engine host automatically at boot** writes one `Run` value for
  the machine so the host is up before any application opens the driver.
  Otherwise the first application starts it and it leaves a minute after the
  last one closes the driver. The value stays while any entry asks for it;
  after the option is turned off, a host already running stays until
  sign-out.
- **32-bit host support** also registers the driver entry where 32-bit
  applications look for it (`WOW6432Node`). Unavailable on the ARM64 build,
  which ships no 32-bit wrapper.
- **Use 64-bit float samples** tells the application that every channel
  carries 64-bit float while the device keeps its own format (see
  [Sample precision and 64-bit float](#sample-precision-and-64-bit-float)).
  Turn it off again if the application cannot open the device or the sound
  is wrong.
- **Allow resampling** keeps the device at the rate it is set to and
  converts the application's audio when it plays at another rate (see
  [Holding the device at one sample rate](#holding-the-device-at-one-sample-rate)).
  At the device's own rate nothing is converted.
- **Loop back the outputs** adds one input per output that carries what the
  output played, one buffer later; the choice that unfolds beside it takes
  the signal before or after the EQ (see
  [Looping the outputs back](#looping-the-outputs-back)).

The record behind an entry lives under
`HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO\ASIO\<wrapper CLSID>`: `Mode`,
`DeadlinePercent`, `DeadlineUs` (an explicit microsecond budget, normally 0),
`AutoStart`, `Register32`, `Float64Samples` (see
[Sample precision and 64-bit float](#sample-precision-and-64-bit-float)),
`AllowResampling` (see
[Holding the device at one sample rate](#holding-the-device-at-one-sample-rate)),
`Loopback` (0 none, 1 before the EQ, 2 after it; see
[Looping the outputs back](#looping-the-outputs-back)).

## When something is off

- An application lists the entry as not working, and `EqualizerAPOAsio.log`
  (and `%TEMP%\EqualizerAPOAsio.log`) has no line from it at all. Up to
  v2.97.3 the 64-bit wrapper used the Visual C++ runtime the application had
  loaded, and an `msvcp140.dll` older than 14.40 that the application ships
  in its own folder crashed the wrapper before it wrote its first line
  ([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575)). The wrapper
  now links its runtime in on every platform, and the packaging step fails a
  build whose wrapper imports the runtime (`.github/scripts/PeImports.psm1`).
- An application cannot open the entry at some sample rate, or reports that
  the device could not be opened or is not responding:
  `EqualizerAPOAsio.log` under `%LOCALAPPDATA%\EqualizerAPO\logs` starts
  each application's lines with the program that loaded the driver and its
  process number. It then lists what the application asked and what the
  entry answered, each answer once: `init`, the channels and their sample
  types, the buffer sizes, each rate it asked about (`canSampleRate`,
  `setSampleRate`, with the device's own rate), `createBuffers` with both
  rates and the device buffer, and `start`. The rate it reads back after
  choosing one is logged again, and a driver loaded after the application
  chose a rate says which rate it carried over. When the application stops, a
  line written before the device is asked to stop gives how many buffers the
  device delivered, and how many times the application's callback was
  entered and returned. One more entry than returns means a callback was
  running when the stop came; if no `stop:` line follows, it never returned.
  No buffers means the device never called back. With resampling the device
  delivers a different number of buffers than the application gets, so that
  difference means nothing. A line the log file
  cannot take goes to `EqualizerAPOAsio.log` in the temporary folder
  (`%TEMP%`), with the reason. `EqualizerAPOHost.log` names the program
  behind every stream it serves.
- The application refuses to open the device with a driver error: the host
  could not start or did not load the configuration in time. The reason is
  in `EqualizerAPOAsio.log` and `EqualizerAPOHost.log` under
  `%LOCALAPPDATA%\EqualizerAPO\logs`.
- The application refuses to open the device with "EQ APO XT driver and
  engine host are different versions; restart this application": the
  wrapper it has loaded and the engine host that answered come from
  different versions, which can happen when the application kept the
  driver loaded across an update. Restart the application. (The updater
  stops a running engine host itself; this state has not been reproduced
  on a real update.)
- The interface's sample rate changes while a stream runs: the wrapper asks
  the application to reopen the device, and buffers pass through unprocessed
  until it does. With **Allow resampling** ticked the entry is silent until
  then instead (see the rate changes paragraph under
  [Holding the device at one sample rate](#holding-the-device-at-one-sample-rate)).
- The host crashes mid-stream: buffers pass through unprocessed for the rest
  of that session; reopening the device starts a fresh host. The DAW is not
  affected beyond that.
- 32-bit applications see the entry only with **32-bit host support** ticked
  for the driver or the endpoint; x64 builds ship the 32-bit wrapper, which talks to the
  same 64-bit host. The ARM64 build has no 32-bit
  wrapper, and its wrapper is ARM64-native: an x64 application running under
  emulation on an ARM64 machine cannot load it (the 64-bit registry view is
  shared, so one entry cannot serve both architectures without an ARM64X
  binary, which this build does not produce).
- DSD streams are not supported; the device refuses to open in a DSD mode.
- An endpoint entry refuses to open with a driver error: another
  application holds the endpoint in exclusive mode, or Windows' exclusive
  mode permission for the device is off (Sound settings, Advanced), or the
  device accepts no exclusive-mode format at the requested rate. The
  message names which; `EqualizerAPOAsio.log` has the HRESULT.

## License

The wrapper is built against the Steinberg ASIO SDK 2.3.4 under the SDK's
GPL version 3 option, so `EqualizerAPOAsio.dll` and the installers that ship
it are distributed under GPL version 3; the text is installed as
`License-gpl-3.0.txt` next to the program. ASIO is a trademark and software
of Steinberg Media Technologies GmbH.

## What is not covered

The wrapper has been exercised with the fake driver on CI and with a Topping
USB Audio Device on the maintainer's machine. It has not been run under every
DAW; hosts that process outside the buffer callback without calling
`ASIOOutputReady` get their first buffer committed early once, before the
wrapper learns their habit. The 64-bit float option has been exercised by
the probe standing in for the application, not by an application that
outputs 64-bit float. Holding the device at one sample rate has been run
with the test driver and a test endpoint only. The looped-back outputs have been
run with the test driver only, not with REW.
