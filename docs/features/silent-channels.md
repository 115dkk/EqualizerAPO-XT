# Channels that carry nothing

An audio interface offers every output it has. One with 20 outputs that plays on
six hands each filter 14 channels of zeros, and the filters used to compute them
like the others (issue #696). They no longer do.

## The rule

A filter skips a channel for a block when both of these hold:

- every sample of the block is exactly zero, and
- the filter's own state for that channel is exactly zero.

The result would be zero whatever the finite coefficients are, so the output does
not change. There is no level below which sound counts as silence, and no waiting
time. A reverb tail or a filter that still rings has state left, so it is
computed until the last sample has gone.

`silence::isSkippable` (`dsp/SilentChannels.h`) reads the block. A channel with
sound leaves that scan at its first samples.

## Where it applies

| Filter | State that must be zero |
|---|---|
| Convolution, GraphicEQ, MultiConvolution, Hilbert | See below. |
| Parametric filters | The two last inputs and outputs of every channel in the SIMD group. A group is skipped whole or computed whole, because a channel moved to another kernel could round differently. |
| IIR | The channel's input and output history. |
| Contour, BassShape, TrebleLift | Both states of every section. |
| BassShape with compression | Both states of every section in the steady and boosted branches. The shared compressor still tracks the loudest channel. |
| Harmonics | Its two filters and the four oversampling histories. |
| Loudness correction | Both shelves. |
| Velvet | The delay line. The pattern keeps renewing for skipped channels. |
| Delay between two samples | The interpolator's history. |
| Dither | None: exact zeros stay exact zeros ([dither.md](dither.md)). |

The convolver (`libHybridConv-0.1.1/libHybridConv_eapo.cpp`) does not wait until
all of its state is zero. It marks which of its buffers hold sound: the input
block, each frequency-domain slot, the overlaps and the queued output. It leaves
out a transform or a product when what goes in is marked empty. A channel that
has just stopped therefore gets cheaper block by block while its tail plays. The
position counters move with every block as before, so a channel that starts again
is computed on the same schedule as one that never stopped, with the same
rounding.

Not covered, on purpose:

- Preamp, Copy and a whole-sample Delay cost about as much as looking for the
  zeros.
- VST plug-ins may produce sound without input, and the host cannot see their
  state.
- Subwoofer Routing only computes the channels its paths name.
- SpatialObjects renders objects, not its input channels.
- StereoWidth mixes the difference between left and right into both outputs.
  A silent input can therefore have a nonzero output.
- Compressor and Limiter use one peak detector and one gain for the whole
  selection. The detector must follow every sample, including its release
  while the inputs are silent.

## A new filter

If the filter computes each channel on its own, check
`silence::isSkippable(input, frameCount)` first and the channel's state after it.
Write the zeros, also when the output is the input buffer. Then add the filter's line
to `testSilentChannelsChangeNoSample`
(`Tests/EngineOrchestrationTests/SilentChannelEngineTests.cpp`), which compares
the whole engine with the skipping on and off.
