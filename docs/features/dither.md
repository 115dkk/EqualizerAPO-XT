# Dither

`Dither: <TPDF|NJAD|Naturalize|Off> [auto|8..32]` reduces the processed signal to
the PCM depth the device receives, with dither, after every other filter
(issue #597). The syntax and the user-facing rules are in the configuration
reference ([English](../../Wiki/github-wiki/Configuration-reference.md#dither),
[Korean](../../Wiki/github-wiki/Korean-Configuration-reference.md#dither)). This
page records how it is built and what was measured.

## Where it runs

`DitherFilterFactory` (`filters/DitherFilterFactory.cpp`) consumes every
`Dither:` line the load reaches and remembers the last one; the engine's line
dispatch has already skipped lines that a `Device:`, `If:` or `Stage:` gate
excludes. In `endOfConfiguration`, after every other factory (its priority, 20,
comes after Send's compensation filter, 19), it emits one `DitherFilter` that
sees every output channel. So the dither is the last processing step of the
instance whatever the line's position, `Channel:` selections included.

- **APO on a playback endpoint (post-mix):** the normal case. The Windows audio
  engine converts the APO's float output to the device's PCM format afterwards.
- **APO pre-mix or on a recording endpoint:** the dither still applies, and the
  log line says that Windows mixes or scales after this instance.
- **ASIO entry:** the engine runs on the output lane right before the wrapper
  converts to the driver's sample type (`AsioWrapper` pops the device output
  from the rate bridge, runs the engine, then `targetCodec.fromDouble`). The
  codec scales by 2^(bits-1) and rounds with `lrint`
  (`asio/SampleCodec.cpp`), so a dithered value, which already sits on a step,
  reaches the driver unchanged.
- **The Editor's analysis engine:** the factory emits nothing, so the response
  graph never contains dither noise.

`auto` reads `FilterEngine::getOutputPcmBits()`. The APO fills it at
`Initialize` from the endpoint's shared-mode device format
(`PKEY_AudioEngine_DeviceFormat`, read by `DeviceAPOInfo::readEndpointFormat`):
plain PCM gives its bits per sample, WAVEFORMATEXTENSIBLE PCM its valid bits, and
float or an unreadable value gives 0. An ASIO output lane gets the coarsest
integer depth among the driver's output channels, carried in `StreamFormat`'s
former tail padding (offset 236, the size stays 240 bytes). With 0, `auto` does
nothing and the log says why.

## Silence

A block whose processed samples all stay below 1e-6 (-120 dBFS) comes out as
exact zeros, and NJAD's error feedback is cleared. Dither noise at 16 bits peaks
near -87 dBFS, above the tail beacon's audible level (`kAudibleLevel` in
`runtime/ipc/TailBeacon.h`), so without this rule the playback tail keepalive
(PR #599) would never see the output go quiet, and Windows' silent-buffer path
would never apply. At 16 bits a signal at -120 dBFS is 24 dB below the dither
noise, so nothing audible is lost.

While other channels play, a channel whose block is all exact zeros also comes
out as exact zeros and skips the kernel (issue #696). On an interface with 20
outputs that plays on six, the other 14 used to carry one or two steps of dither
noise and cost as much as the six. The test here is for exact zeros and not for
-120 dBFS, because that level is 8 steps at 24 bits and a quiet passage on one
channel would be cut while the others play. The skip leaves the random state and
the digit counts where they were, so a channel that goes on after a silent
stretch gets other one-step choices than a kernel that kept running would give.

## The algorithms

- **TPDF** (`filters/dither/DitherKernels.cpp`) is written from the textbook:
  `round(x * S + u1 - u2) / S` with `S = 2^(depth-1)` and two uniform numbers
  from a 32-bit xorshift per channel. Airwindows' TPDFDither floors after adding
  `r1 + r2 - 1`, which leaves a mean error of -0.5 step; this one has none.
- **NJAD** and **Naturalize** (`filters/dither/AirwindowsDither.cpp`) are ports
  of one channel of Airwindows' `processDoubleReplacing`, with the MIT notice in
  the file and in `ThirdPartyNotices.txt`. The float function is not used: in
  NJAD it never writes the quantized value to the output. Changes from the
  original: the 16/24-bit switch is replaced by `S`, so Naturalize also runs at
  depths other than 24 bits; the random state is seeded from a fixed value per
  channel instead of `rand()` (Naturalize's original constructor leaves it
  uninitialized); the output is clamped to `[-1, (S-1)/S]` instead of `[-1, 1]`.
  `Tests/HybridConvTests/DitherTests.cpp` compares both ports bit for bit with a
  verbatim copy of the original loop.

  In both originals the "Benford" choice between rounding down and up rarely
  decides anything: each candidate's score is a sum of (target - count) over the
  nine leading-digit bins, which drops by one whichever bin is incremented, so
  the two scores tie whenever both candidates have a leading digit, and a tie
  rounds up. In a port of NJAD fed one second of a -20 dBFS sine, 23,991 of the
  23,992 samples where both candidates were valid tied. Naturalize's own source
  says its "scaling back" code does nothing and is kept for the known sound. The
  ports keep the tie rule and leave the no-op out.

## Cost

The loops above give the original's samples but not its arithmetic. The original
finds each candidate's leading digit by dividing by ten until the value drops
below one, up to seven divisions per candidate at 24 bits, and adds up both
scores for every sample. The port looks the digit up from the value's exponent,
and adds up the scores only when the two candidates have different digits. Rounding
does not call the C library, which has no single instruction for it in the SSE2
build.

One channel at 24 bits, a -20 dBFS sine, compiled for SSE2, on the E-cores of an
i5-12600KF (nanoseconds per sample, best of nine passes):

| | before | now |
|---|---|---|
| NJAD | 40.3 | 17.4 |
| Naturalize | 35.5 | 14.9 |
| TPDF | 18.0 | 8.6 |

Every sample was equal to the old kernels' output (sines at -20 and -100 dBFS and
full-scale noise). The digit lookup was compared with the original's loop for
every whole number up to 2^31. The reporter's Celeron N5100 was not available for
a measurement.

The Benchmark window plays its test signal on every channel of the device, so it
shows the faster kernels but not the skipped channels.

## Measured distortion

A 1 kHz sine at -80 dBFS (3.3 steps at 16 bits), 48 kHz, one second, one seed,
quantized to 16 bits by plain rounding, by TPDF and by the NJAD port:

| | 2nd | 3rd | 5th harmonic (dB re tone) | median noise bin |
|---|---|---|---|---|
| rounding | -214.6 | -31.9 | -27.3 | no noise |
| TPDF | -58.1 | -54.1 | -62.0 | -56.9 |
| NJAD | -36.1 | -39.7 | -37.6 | -68.3 |

TPDF's harmonic figures are noise bins: the harmonics are gone. NJAD lowers the
3rd and 5th by 8 to 10 dB against rounding and moves its noise up in frequency,
but its harmonics stay about 30 dB above its noise floor. Naturalize was not
measured this way.

## What Windows does after the APO

The capture gate's `quantization` phase (PR #604,
[capture.md](capture.md#the-quantization-round)) plays exact sample values into
VB-CABLE with no APO and reads the recording side.

- **16 bits:** the engine applies TPDF dither when it converts the float mix (in
  exclusive mode, which bypasses that conversion, every value came back unchanged). A
  3.3-step sine came back with a residual of 0.498 steps RMS (TPDF plus rounding
  leaves 0.5) and its harmonics at -51 to -56 dB, and 23% of samples that already
  sat on a step moved by one (TPDF noise on every sample moves 25%). A second
  dither in the APO would only add noise, so on a playback device whose
  shared-mode format is 16-bit the factory skips the dither and logs it
  (`resolveDitherDepth`, maintainer's decision). ASIO is not affected.
- **Near full scale** the engine's limiter lowers the signal: a pattern with
  values at full scale minus 768 steps came back scaled by 0.985, small values
  in the same blocks included. A dither of a signal that reaches 0 dBFS is
  therefore not preserved bit for bit on any depth.
- **24 bits:** the values came back rounded down to multiples of 32 steps, with
  no noise; a different VB-Audio cable on another machine gave the same numbers
  to the last digit. The floor is the cable driver's: with the probe writing
  PCM to the cable in exclusive mode (the engine's conversion skipped), and with
  the recording side in exclusive mode, VB-Audio Cable B on the maintainer's
  machine and VB-CABLE on the hosted runner still returned 12345 as 12320. What the engine itself does below 32 steps at 24 bits cannot be
  read through this cable. A 24-bit dither in the APO is applied as written.

During the 10 ms crossfade after a configuration reload the engine mixes the
outputs of the old and the new configuration, so for those 10 ms the output is
not on PCM steps.

## Not checked

The dither has not been listened to or measured on a real DAC. The NJAD and
Naturalize ports are pinned to the original loops, not to a listening test. The
Editor card was checked in rendered pictures and model tests; clicking through
it was not tried.
