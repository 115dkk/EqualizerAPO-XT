# Delayed sound and tails after playback stops

*Allow silent buffer modification* (Device Selector, `AllowSilentBufferModification`
under `HKLM\SOFTWARE\EqualizerAPO\Child APOs\{guid}`) promises that delayed
sound and reverb tails play out after the input goes silent. On a playback
endpoint that promise used to hold only while some application kept a stream
running. When the last application stopped (a paused browser tab, a closed
player), the tail stopped with it: an 11-second convolution reverb went
silent at the moment of the pause.

## Why it was cut

Windows calls an endpoint's post-mix APO (GFX, MFX or EFX slot) only while a
stream plays on that endpoint. *Allow silent buffer modification* decides
what the APO does with a silent buffer it is handed; when the last stream
stops, the audio engine hands it nothing at all, so nothing inside the APO
can play the rest of the tail. What happens to the unplayed tail depends on
the engine: it stays in the filters and comes out when the next stream
starts, or it is discarded when the engine rebuilds the endpoint's pipeline.
The capture gate's `render-tail` phase records which one a runner shows.

## What keeps it playing

The engine host (`EqualizerAPOHost.exe`, the process that also serves ASIO
entries and keeps Send receivers running) keeps a silent shared-mode stream
open on the endpoint for as long as the tail needs it:

1. It watches the endpoint's audio sessions. When a session of another
   process becomes active, it opens its stream right away, so the stream is
   already running at the moment that application stops.
2. While the stream is open, the endpoint's post-mix APO instance writes the
   time of every block it processes, and of every block whose output peak is
   above -120 dBFS, into a shared section named
   `Global\EqualizerAPO-XT.Tail.{endpoint guid}` (`runtime/ipc/TailBeacon.h`).
3. After the last other session has stopped, the host closes its stream once
   the output has been quiet for 2 seconds, measured from the later of the
   stop and the last audible block. Two seconds is longer than the gap a
   reverb's pre-delay or a spaced echo leaves inside a response, so a tail
   that falls silent for a moment and comes back is not cut at the gap. Without the section (no APO instance on the
   endpoint) it closes after one second, and never later than 60 seconds
   after the stop (`EqualizerAPOHost/TailKeepalivePolicy.h`).

The stream submits zeros without `AUDCLNT_BUFFERFLAGS_SILENT`, like the Send
keepalive (`docs/features/send.md`), so the APO runs every period.

Which endpoints: playback endpoints whose record says
`AllowSilentBufferModification = true` and whose FxProperties hold the APO in
a post-mix slot. A Send receiver already keeps its stream open all the time.
The host is started when Device Selector applies changes, after every update,
and at every logon (`Run` value) while any such endpoint exists.

## What it costs

- The device keeps running for the length of the tail after playback stops
  (plus 2 seconds), then idles as before. While it runs, Windows does not put
  the computer to sleep automatically, as with any playing stream.
- The APO keeps processing silence for that time, which costs what the
  configuration costs while playing.
- One host process per session, idle when nothing plays.

## What it does not cover

- A tail produced in the pre-mix stage (`Stage: pre-mix`, or an endpoint with
  the pre-mix APO only) belongs to the application's own stream and ends with
  it.
- A sound shorter than the time the host needs to open its stream (a few tens
  of milliseconds after the application starts) can end before the stream
  runs; its tail is then cut as before.
- A response with a silence of more than 2 seconds inside it (an echo more
  than 2 seconds after a short sound) closes the stream at the silence.
- Before anyone logs on there is no host.
- Recording endpoints: an application that stops recording wants no tail.

## Tests

- `Tests/EngineOrchestrationTests/TailBeaconTests.cpp`: the section's name,
  publication, reading, sharing between two writers, and the audible level.
- `Tests/AsioTests/TailKeepaliveTests.cpp`: the open and close rules,
  including counters that wrap during a tail; which endpoints the host keeps
  running; the logon `Run` value.
- The capture gate's `render-tail` phase (`.github/scripts/Invoke-CaptureGate.ps1`)
  puts the APO on VB-CABLE's playback side with the option on and a
  configuration that convolves with a click every 250 ms up to 6.5 s, plays a
  short burst with `CaptureProbe --tail-timeline` and stops the stream while
  recording the cable's other side. Without the host it records what the
  audio engine does on its own (stop alone, stop and restart, and a second
  stream of zeros, of silent-flagged buffers and of dither held open); with
  the host the clicks must go on after the stop.

## Measured

On the capture gate's hosted runner (windows-2022, VB-CABLE driver pack 43,
the APO in CABLE Input's LFX and GFX slots, playback at 48000 Hz; PR #599,
run 47241884992), with the click train described under Tests:

- Without the host, the clicks stopped about 350 ms after the application
  stopped its stream, out of 6.5 s. That is the audio already in the engine
  and the device; nothing was processed after it.
- A second stream held open on the endpoint kept the tail playing to its last
  click, whether it submitted zeros, silent-flagged buffers or -100 dBFS
  dither. The audio engine calls the post-mix APO every period while any
  stream runs there, including one whose buffers are all flagged silent.
- With the host running, the tail played to its last click: 46 of the 50 ms
  windows between 0.3 and 6 s after the stop carried a click, the same count
  as with a held stream. The host opened its stream when the probe's session
  went active and closed it 2 s after the output went quiet.
- Whether a stopped tail is kept or discarded when the same stream starts
  again was not determined: a sound the probe did not play reached the cable
  during both restart runs.

## Not measured

- A real playback device and a browser as the stopping application.
