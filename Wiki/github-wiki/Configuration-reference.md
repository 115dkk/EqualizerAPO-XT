# Configuration reference
This page describes the configuration file format and the commands EqualizerAPO-XT understands. It is meant for advanced users. For an introduction or troubleshooting, see the [user documentation](Documentation). XT keeps the original Equalizer APO syntax, so configurations written for upstream Equalizer APO work unchanged.
## Configuration file format
Configuration files are read line by line. Each meaningful line has the form:

```
Command: Parameters
```

Lines that do not name a supported command are inert text. That is how comments work — a line starting with `#` is simply not a recognised command — and unknown command names are ignored too. Command names are case-sensitive: `Preamp` is active, while `preamp` is not. Every filtering command — `Preamp`, `Filter`, `IIR`, `Delay`, `Copy`, `GraphicEQ`, both convolution commands, `VSTPlugin`, `Hilbert`, `Velvet`, `Contour`, `BassShape`, `TrebleLift`, `Harmonics`, `StereoWidth`, `Compressor`, `Limiter`, `SubwooferRouting` and `LoudnessCorrection` — reports the file, line and reason for malformed input in `EqualizerAPO.log` and on the line itself in the Editor. Later lines still load. Only the control commands (`Include`, `Device`, `Stage`, `If`, `Eval`) report through their own messages.

File paths in a configuration (`Include`, `Convolution`, `MultiConvolution`, `SubwooferRouting: Profile`, `VSTPlugin: Library`) may point anywhere on a local drive, absolute or relative to the file that names them. Network shares (`\\server\share\...`, also when written `\\?\UNC\server\share\...`), network drives and device paths (`\\.\pipe\...`, `\\?\GLOBALROOT\...`) are not opened: the audio service runs as LOCAL SERVICE and would authenticate to whatever host a configuration line names, so such a line is reported as an error on that line and skipped while the rest of the file still loads. A path is judged by where it leads: a symbolic link or junction on the way that points at a share is refused like the share. A local path written in the verbatim form (`\\?\C:\...`) counts as local. The one exception is a configuration that itself lives on a network share, which may reference files on that same share.

Example:

```
Device: High Definition Audio Device Speakers; Benchmark
#All lines below will only be applied to the specified device and the benchmark application
Preamp: -6 db
Include: example.txt
Filter  1: ON  PK       Fc     50 Hz   Gain  -3.0 dB  Q 10.00
Filter  2: ON  PEQ      Fc     100 Hz  Gain   1.0 dB  BW Oct 0.167

Channel: L
#Additional preamp for left channel
Preamp: -5 dB
#Filters only for left channel
Include: demo.txt
Filter  1: ON  LS       Fc     300 Hz  Gain   5.0 dB

Channel: 2 C
#Filters for second(right) and center channel
Filter  1: ON  HP       Fc     30 Hz
Filter  2: ON  LPQ      Fc     10000 Hz  Q  0.400

Device: Microphone
#From here, the lines only apply to microphone devices
Filter: ON  NO       Fc     50 Hz
```

## Filtering commands
These commands change the audio on the currently selected channels directly.

### Preamp
**Syntax:** `Preamp: <gain> dB`

Sets a preamplification value in decibels. Positive values raise the level, negative values lower it, and zero is neutral. A negative preamp is commonly used when filters add positive gain, to keep the signal from clipping. When several preamps apply to the same channel, the effective preamp is their sum in dB.

```
Preamp: -6.5 dB
```

### LoudnessCorrection
**Syntax:** `LoudnessCorrection: State <0|1> ReferenceLevel <integer dB> ReferenceOffset <integer dB> [Attenuation <0..1>] [LowShelfFreq <Hz> LowShelfSlope <Q> LowShelfGainRatio <0..1> HighShelfFreq <Hz> HighShelfSlope <Q> HighShelfGainRatio <0..1>] [SubsonicState <0|1> SubsonicCutoff <Hz> SubsonicOrder <1..8> SubsonicQ <Q>]`

Tracks the Windows master volume of the default multimedia playback device and changes a 75 Hz low shelf and a 10 kHz high shelf to compensate for level-dependent hearing. The effective reference is `ReferenceLevel - ReferenceOffset`. Below it, the command increases low- and high-frequency compensation and reduces headroom to accommodate the bass boost; at the reference it is neutral.

`ReferenceLevel` is the Windows master-volume level, in dB, that produces 75 dB at the listening position. The Editor's **Calibrate** dialog plays pink noise and helps set it with a sound-level meter. `ReferenceOffset` moves the effective reference without repeating calibration. `Attenuation` scales the correction from none (`0`) to full (`1`) and defaults to `1`. `State 0` bypasses the filter. After calibration, adjust listening volume with the Windows volume control so the command can follow it.

The shelf and subsonic parameters are optional; a line without them keeps the hardcoded defaults (75 Hz / 0.52 / 0.55 and 10 kHz / 0.9 / 0.225; subsonic 25 Hz, order 2). `LowShelfFreq` and `HighShelfFreq` move each shelf's corner frequency, `LowShelfSlope` and `HighShelfSlope` set the shelf "S" factor the RBJ cookbook formula divides by (larger means a gentler shelf), and `LowShelfGainRatio` and `HighShelfGainRatio` scale how much of the loudness correction each shelf carries. Values that would make the shelves' output non-finite are rejected: a low shelf gain ratio of 1 or above, a shelf slope of 0 or less, a shelf frequency of 0 or less.

`SubsonicState 1` adds a high-pass cascade that runs even when the shelves sit at their neutral point. `SubsonicCutoff` sets the corner frequency, `SubsonicOrder` the steepness at 6 dB/oct per step - the same unit as `Order`, built from 2nd-order sections plus a 1st-order tail when the order is odd - and `SubsonicQ` a fixed section Q. Without a `SubsonicQ` the sections spread Butterworth Q factors, which keeps the cutoff the -3 dB point of the whole cascade.

In the Android and other POSIX builds there is no endpoint-volume tracking, so the line is accepted but passes the signal through unchanged.

```
LoudnessCorrection: State 1 ReferenceLevel -20 ReferenceOffset 0 Attenuation 1.0
```

### LinkwitzTransform
**Syntax:** `LinkwitzTransform: f0 <frequency Hz> Q0 <q> fp <frequency Hz> Qp <q>`

Reshapes the bass of a closed speaker system. A driver whose free-air resonance sits at `f0` with Q factor `Q0` behaves like one in a bigger box tuned to `fp` with Q factor `Qp` (`f0` is a frequency, not a volume). Picking `fp` below `f0` extends the bass; the boost at 0 Hz is `40*log10(f0/fp)` dB, so watch the headroom. The keys are case-sensitive (`f0`, `Q0`, `fp`, `Qp`). The Editor exposes the four values as F0, Q0, Fp and Qp fields on the card.

```
LinkwitzTransform: f0 50 Q0 0.7 fp 30 Qp 0.7
```

### Filter
**Syntax:**
```
Filter <n>: ON <Type> Fc <Frequency> Hz Gain <Gain value> dB Q <Q value>
Filter <n>: ON <Type> Fc <Frequency> Hz Gain <Gain value> dB BW Oct <Bandwidth value>
```

Adds a filter of the given type, frequency, gain and Q / bandwidth. The first form (with Q) matches Room EQ Wizard's "Generic" equalizer type; the second (with bandwidth) matches "FBQ2496". The filter number `<n>` is not interpreted and may be omitted.

The table below lists the supported filter types. In the parameter columns, **X** marks a required parameter and **O** an optional one. These cover every filter of the "Generic" and "FBQ2496" types; other equalizer types may also work if their text format matches. Note one difference: the band-pass filter here is a true band-pass with no gain (like the low/high-pass filters), unlike the DCX2496's "BP", which is really a peaking filter.

Matching those export formats is why the table exists, but it is not what the
table is limited to. The all-pass in particular is a phase tool with its own
section below, not a row kept here for an importer's sake.

| Type | Description | Fc | Gain | Q/BW | Example |
| --- | --- | --- | --- | --- | --- |
| PK<br>Modal<br>PEQ | Peaking filter (parametric EQ) | X | X | X | `ON PK Fc 50.0 Hz Gain -10.0 dB Q 2.50`<br>`ON Modal Fc 100 Hz Gain 3.0 dB Q 5.41 T60 target 100 ms`<br>`ON PEQ Fc 100 Hz Gain 1.0 dB BW Oct 0.167` |
| LP<br>LPQ | Low-pass filter | X |  | O | `ON LP Fc 8000 Hz`<br>`ON LPQ Fc 10000 Hz Q 0.400` |
| HP<br>HPQ | High-pass filter | X |  | O | `ON HP Fc 30.0 Hz`<br>`ON HPQ Fc 20.0 Hz Q 0.500` |
| BP | Band-pass filter (not from DCX2496) | X |  | O | `ON BP Fc 1000 Hz Q 0.100` |
| LS<br>LSC *x* dB | Low-shelf filter (with centre freq.; *x* dB per octave for LSC) | X | X | O (1.2.1) | `ON LS Fc 300 Hz Gain 5.0 dB`<br>`ON LSC 10.8 dB Fc 300 Hz Gain 5.0 dB`<br>`ON LSC Fc 300 Hz Gain 5.0 dB Q 0.6473` |
| HS<br>HSC *x* dB | High-shelf filter (with centre freq.; *x* dB per octave for HSC) | X | X | O (1.2.1) | `ON HS Fc 1000 Hz Gain -3.0 dB`<br>`ON HSC 6 dB Fc 100 Hz Gain -6.0 dB`<br>`ON HSC Fc 100 Hz Gain -6.0 dB Q 0.4272` |
| LS 6dB<br>LS 12dB | Low-shelf filter (6 / 12 dB per octave, corner freq.) | X | X |  | `ON LS 6dB Fc 50.0 Hz Gain 7.2 dB`<br>`ON LS 12dB Fc 2000 Hz Gain -5.0 dB` |
| HS 6dB<br>HS 12dB | High-shelf filter (6 / 12 dB per octave, corner freq.) | X | X |  | `ON HS 6dB Fc 12000 Hz Gain 10.0 dB`<br>`ON HS 12dB Fc 500 Hz Gain 5.0 dB` |
| NO | Notch filter | X |  | O | `ON NO Fc 800 Hz` |
| AP | All-pass filter (see below) | X |  | X for `Order 2` | `ON AP Fc 900 Hz Q 0.707`<br>`ON AP Fc 900 Hz Order 1` |

#### Order

Every type except the all-pass accepts an `Order` token, a number from 1 to 16
that turns the single 2nd-order section into a cascade:

```
Filter <n>: ON HP Fc 30.0 Hz Order 4
Filter <n>: ON PK Fc 100 Hz Gain 6 dB Q 1.0 Order 8
```

One order is 6 dB/oct of ideal asymptotic slope, so a low-pass written
`ON LP 24dB Fc 100 Hz` is the same filter as `ON LP Fc 100 Hz Order 4`. Orders
above 2 are implemented as a cascade of 2nd-order sections (a cascade of odd
order starts with one 1st-order section). A low-pass or high-pass cascade
without an explicit `Q` / `BW Oct` distributes Butterworth section Q factors,
which keeps Fc the -3 dB point of the whole filter; an explicitly given Q or
bandwidth is used by every section. A band-pass or notch cascade keeps the
line's own width in every section instead, so Fc is not the -3 dB point of a
multi-section band-pass or notch. Gain-type filters (PK/LS/HS) split their
gain between the sections, so the cascade peaks at the written gain, and an
odd order on them realizes exactly the next even order's cascade - the engine
rounds up and logs the rounding, and the Editor only offers even orders. A
band-pass or notch is built from 2nd-order sections only, so its order is
rounded down to an even number. The Editor's filter row exposes the order as
a spin box next to the width controls.

#### All-pass

The all-pass is in this table because it is written the same way as the filters
around it, but it does something none of them do. It does not change level at
any frequency. What it changes is *when* each frequency arrives: its phase and
its group delay. That is what it is for - aligning drivers, correcting the phase
a crossover introduced, shaping a transient.

Because it is flat, a magnitude plot cannot show it. The Editor's analysis graph
switches between **Mag**, **Phase** and **GD** for exactly this reason; on
Magnitude an all-pass is a straight line no matter what it is set to.

```
Filter <n>: ON AP Fc <frequency> Hz Order 1
Filter <n>: ON AP Fc <frequency> Hz Q <q> Order 2
Filter <n>: ON AP Fc <frequency> Hz BW Oct <bandwidth> Order 2
```

`Order` chooses the section. It is optional, and a line without it is a
2nd-order section - so every configuration written before `Order` existed
behaves exactly as it did.

|  | Total rotation | Phase at Fc | Width | Group delay at Fc |
| --- | --- | --- | --- | --- |
| `Order 1` | 180° | −90° | none | 1 / (2π·Fc) |
| `Order 2` | 360° | −180° | `Q` or `BW Oct` | 2Q / (π·Fc) |

The two group-delay figures hold while Fc is well below Nyquist; the exact
2nd-order value is 4Q / sin(2π·Fc/rate) samples.

A 1st-order section is not a 2nd-order one with some particular Q. A 2nd-order
section always turns a full circle, so no setting of it produces a 90° crossing.
Two 1st-order sections at the same frequency are exactly a 2nd-order section at
`Q 0.5`, and below that they separate onto two different frequencies.

`Order 1` takes no width; a `Q` or `BW Oct` on such a line is ignored. `Order 2`
requires one. An order that is neither 1 nor 2 is an error.

The Editor creates a new all-pass at `Q 0.707` and leaves an existing one at
whatever it was written with. The width form the line was written in (`Q` or
`BW Oct`) is the form it is saved in. Switching the card between the two forms
converts the number exactly, but the engine's bandwidth branch carries a factor
the conversion does not, so the filter itself is not preserved exactly: the
difference is negligible at low Fc and grows with it (about 0.3 % at 1 kHz,
35 % at 10 kHz), the same as peaking filters have always behaved. The all-pass
opens its own card and offers to switch the analysis graph to Phase or GD.


### Filter with custom coefficients
**Syntax:** `Filter <n>: ON IIR Order <m> Coefficients <b0> <b1> ... <bm> <a0> <a1> ... <am>`

Adds a generic IIR filter of the given order and coefficients. The number of coefficients must be `2·(order+1)`. The transfer function is shown below.

<img src="Transfer-function.png"><br><em>IIR transfer function</em>

Because the coefficients usually depend on the sample rate, combine this with the [If](#if--elseif--else--endif) command or [inline expressions](#eval-and-inline-expressions) to supply the right values for the current rate. You *can* reproduce the BiQuad filters of the other types this way, but it runs slower, so it is not advisable.

```
# A lowpass biquad filter with Fc 3000 Hz for the sample rate 48 kHz
Filter: ON IIR Order 2 Coefficients 0.0380602 0.0761205 0.0380602 1.2706 -1.84776 0.729402
```

### Delay
**Syntax:**
```
Delay: <t> ms
Delay: <n> samples
```

Delays the selected channels by `t` milliseconds or `n` samples. Prefer milliseconds — they give the same delay regardless of sample rate.

```
# Delays the audio by 50.5 ms independent of sample rate
Delay: 50.5 ms
# Delays the audio by 480 samples (10 ms at 48 kHz)
Delay: 480 samples
# Half a sample later than 100 samples
Delay: 100.5 samples
```

The delay does not have to end on a sample. At 44.1 kHz one sample is 0.0227 ms, a phase shift of 41 degrees at 5 kHz, which matters between the bands of an active crossover.

- A delay that comes to a whole number of samples (within a thousandth of one) moves the samples and changes nothing in them.
- Any other delay is interpolated. From 31 samples up (0.7 ms at 44.1 kHz) the result stays within 0.001 dB up to 20 kHz.
- From 11 to 31 samples the interpolator has less room and gets less accurate: at 11 samples the level is off by up to 0.25 dB below 20 kHz.
- Below 11 samples (0.25 ms at 44.1 kHz) the delay is rounded to a whole sample.

These figures are for sample rates of 44.1 kHz and above. The interpolation never adds delay of its own. Only the differences between channels matter in a crossover, so to delay a band by less than 31 samples precisely, add the same 1 ms to every channel.

### Copy
**Syntax:**
```
Copy: <Target channel>=<Factor>*<Source channel>+...
Copy: <Target channel>=<Source channel>+...
Copy: <Target channel>=<Constant value>+...
```

Replaces the target channel with the sum of the listed source channels, each with an optional factor. To add to the target instead of replacing it, include the target as one of the sources. A factor may be given in dB by appending `dB`. Several assignments can share one line if separated by spaces, so a single assignment must not contain spaces. A bare `0` is a constant; every other constant must contain a decimal point to distinguish it from a numeric channel index. A target that is not a channel of the device becomes a new virtual channel; to create an empty one and select it in one step, use [NewChannel](#newchannel). Thus `L=2` copies channel 2, while `L=2.0` writes the constant 2. See the [Channel](#channel) command for channel identifiers.

```
# Adds the audio on channel R multiplied by 0.5 to channel L
Copy: L=L+0.5*R
# Replaces L by R plus C attenuated by 6 dB
Copy: L=R+-6dB*C
# Replaces channel 1 by the audio previously on R, and sets R to the constant 0.5
Copy: 1=R R=0.5
# Attention: sets L to the audio on channel 2 (not the constant 2 — no decimal point)
Copy: L=2
# Replaces the LFE channel with the left channel while muting the rest of a 5.1 system
Copy: LFE=L L=0.0 R=0.0 C=0.0 RL=0.0 RR=0.0
```

### GraphicEQ
**Syntax:** `GraphicEQ: <Frequency> <Gain (dB)>; <Frequency> <Gain (dB)>; ...`

Adds a graphic equalizer with the given bands and gains. Gains are interpolated linearly across the logarithmic frequency axis (so the curve looks straight in a log view), and the response is flat outside the specified bands.

```
# A 15-band graphic equalizer with ISO bands
GraphicEQ: 25 6; 40 4.5; 63 3; 100 1.5; 160 0; 250 0; 400 0; 630 0; 1000 0; 1600 0; 2500 0; 4000 0; 6300 1.5; 10000 3; 16000 3
```

### Convolution
**Syntax:** `Convolution: <File name>`

Adds a convolver that processes the signal with the impulse response in the named file. The file must be one of the formats supported by [libsndfile](https://libsndfile.github.io/libsndfile/) (WAV, FLAC, OGG and others). If it has several channels, they are mapped round-robin onto the selected channels (a stereo file across four channels maps L→1, R→2, L→3, R→4). A file whose sample rate differs from the device's is converted when it is loaded. A response that starts after a quiet stretch (a room or binaural response, a linear-phase filter) and a minimum-phase equalizer response keep their timing exactly. Any other response, for example a room response cut right at its first sample, is also converted exactly but starts about 2.4 ms later; like the quiet start of any impulse response, that time is part of the response and is not counted as engine latency. The method is chosen once per file, so the timing between the channels of one file does not change. A rate that is not a whole number of hertz, or a pair whose ratio is too fine (a 44100 Hz file on a 44102 Hz device), cannot be converted, and the file is refused with a message that names it. Latency and CPU cost depend on the length and phase of the impulse response (linear-phase costs half the file length in latency; minimum-phase is lower but inconsistent). The file name is relative to the configuration file, may be quoted, and may contain environment variables such as `%USERPROFILE%`. Impulse responses kept inside the config folder (or a subfolder) trigger an automatic reload when changed, so edits apply immediately. EqualizerAPO-XT removes the original length cap on impulse responses. A convolver is built for the block length the audio engine locked the APO with; if a block of another length arrives it mutes rather than re-initialize on the audio thread, and says so in the log (the same diagnostic serves `MultiConvolution` and `Hilbert`). When an application switches an endpoint to a small period, the engine locks the APO again and the convolver follows.

The silent end of an impulse response is dropped when the file is loaded, because a silent tail costs as much processing as sound and a long one can cause dropouts. Samples count as silent when every channel is more than 140 dB below the file's peak; silence at the start is kept, so the timing does not change. This applies to `MultiConvolution` too, and the log says how many frames were dropped. To process files exactly as they are, untick **Ignore silence in convolution** in the Editor's **Settings** menu. Windows asks for administrator approval each time it changes. The setting covers every device.

```
# Convolve with a recorded impulse response for a reverberation effect
Convolution: church.wav
```

### MultiConvolution
**Syntax:** `MultiConvolution: <channel>=[<factor>*]<file channel>[+[<factor>*]<file channel>...] [<channel>=... ...] <multichannel impulse response>`
**Syntax:** `MultiConvolution: <channel> <multichannel impulse response>`

Adds a convolver for true-stereo, BRIR (Binaural Room Impulse Response) and crossfeed setups, where `Convolution`'s in-place 1:1 mapping is not enough. Each mapping convolves the named channel's own signal with the listed channels of the single multichannel impulse-response file (0-based) and sums the results back into that channel. It compresses the Copy → Channel → Convolution → Copy fan-out/sum pattern into one line and is independent of the `Channel:` command: the channel selection neither feeds it nor is changed by it. All mappings read the signal as it was before the line, like `Copy:`. Every file channel in a mapping is applied to that channel's own signal: `L=0+1` is `L × file channel 0 + L × file channel 1`, and no other channel's signal enters `L`. A speaker BRIR, where each ear hears both speakers, therefore needs the crossfeed form below; one line such as `L=0+1 R=2+3` never lets the right speaker reach the left ear. The one-token form means "every channel of the file": with a 2-channel file, `MultiConvolution: L brir.wav` equals `MultiConvolution: L=0+1 brir.wav`. Whitespace around `=` and `+` is accepted.

Each file channel may carry a factor with `Copy:`'s grammar: `L=0.5*0+1` halves file channel 0's convolution result before the sum, `-1` inverts the phase, `-0.5` does both, and a dB value such as `-6dB*0` attenuates by that amount. Without a factor the result is used as-is.

A mapping target may name a channel that does not exist yet; it is created as a virtual channel (silent unless an earlier line wrote to it). A file-channel index beyond the file's channel count contributes silence and leaves a note in the log. The same path and sample-rate rules as `Convolution` apply: the file name is relative to the configuration file, may be quoted, may contain environment variables such as `%USERPROFILE%`, and must be in a format supported by libsndfile; a file at another sample rate than the device's is converted when it loads, as with `Convolution`. A bad path, a sample rate that cannot be converted, or an unusable file still creates the mapped channels, just silent, so later channel selections do not shift. In the Editor, the card shows the file next to a channel-mapping view in every skin: the sources are the file's channels, the outputs are the config's channels plus any virtual channel you add. The signal each output reads is that output channel itself, not a source in the view.

Channels that no mapping names pass through unchanged, whatever `Channel:` selected before the line. That makes it the shorter way to correct some speakers of a large layout and leave the others alone. On a 7.1 device, with a file that holds one correction response per corrected speaker:

```
# Correct five speakers; LFE, RL and RR are not named and stay as they are
MultiConvolution: L=0 R=1 C=2 SL=3 SR=4 correction.wav
```

`Convolution` needs a `Channel:` line for the same job, assigns the file's tracks to the selected channels in order, and leaves that selection in place for the lines after it. Here each speaker names its own track, the tracks may be in any order, and the selection is not touched.

When an ear also needs the other speaker's signal (a full crossfeed matrix, which is what a 4-track speaker BRIR is), copy it into a helper channel first; the helper's own signal is then the right input. The file channel numbers depend on the order of the tracks in the file. For a file ordered by ear (FL→left ear, FR→left ear, FL→right ear, FR→right ear):

```
# Full crossfeed: XL/XR carry the opposite speaker's signal
Copy: XL=R XR=L
MultiConvolution: L=0 XL=1 XR=2 R=3 brir.wav
Copy: L=L+XL R=R+XR
```

Impulcifer's `jamesdsp.wav` is ordered by speaker (FL→left ear, FL→right ear, FR→left ear, FR→right ear), so the two crossfeed tracks swap:

```
# Impulcifer jamesdsp.wav
Copy: XL=R XR=L
MultiConvolution: L=0 XL=2 XR=1 R=3 jamesdsp.wav
Copy: L=L+XL R=R+XR
```

### VSTPlugin bus layouts
**Syntax:** `VSTPlugin: Library "<plug-in path>" [ChunkData "<state>" | <parameter name or ID> <value> ...]`
**With explicit VST3 buses:** `VSTPlugin: Library "<plug-in path>" Input <layout> Output <layout> [ChunkData "<state>" | <parameter name or ID> <value> ...]`
**With per-slot channel fill:** `VSTPlugin: Library "<plug-in path>" Input <layout> [InputChannels <ch,ch,...>] Output <layout> [OutputChannels <ch,ch,...>] ...`

Loads a 64-bit VST2 (`.dll`) or VST3 (`.vst3`) plug-in and processes the currently selected channels. A relative library path is resolved under EqualizerAPO-XT's `VSTPlugins` folder; an absolute path may point elsewhere. The audio service reads the plug-in with the LOCAL SERVICE account's rights, so a library under a user profile (Desktop, Downloads) never loads during playback even though the Editor can open it; the VST card says so from the path alone and offers **Import**, which copies the library into the config directory, a location the audio service can always read and one that survives updates. The Editor can choose the module (a `.vst3` bundle directory can be picked directly), open or embed its panel, and save its state; while a panel is embedded the host keeps the plug-in in its processing state for the whole session and the button reads **Close panel**, and moving a control applies it to the engine at once unless auto-apply was turned off. State is written either as quoted `ChunkData` or as numeric parameter key/value pairs, not both in one canonical line.

`Input` and `Output` add an explicit main-bus contract to the existing `VSTPlugin` command. Use them for VST3 upmixers, downmixers, height expanders, and other plug-ins whose input and output layouts differ. If either key is present, both are mandatory; write `Auto` explicitly when one direction should use the normal host negotiation.

Supported layouts are `Auto`, `Mono`, `Stereo`, `4.0`, `4.1`, `5.0`, `5.1`, `6.1`, `7.1`, `7.1.2`, `7.1.4`, and `13.1`. `13.1` is the 7.1 floor with the top centre and five heights, 14 channels named `L R C LFE RL RR SL SR TC TFL TFC TFR TRL TRR`; a plug-in that spells its rear pair as the rear-centre pair (zAuro Pro's widest bus) is matched as well. Where VST3 defines multiple arrangements for the same logical layout, the host proposes the Windows-like Music arrangement first and then the matching Cine alternative. It may change the arrangement within that logical layout, but never the channel count of an explicitly selected direction.

```
# Stereo upmixer feeding an eight-channel device
VSTPlugin: Library "C:\Program Files\Common Files\VST3\Upmixer.vst3" Input Stereo Output 7.1

# Let the plug-in/device negotiate the input, but require a 7.1.4 output bus
VSTPlugin: Library "C:\Program Files\Common Files\VST3\Height Expander.vst3" Input Auto Output 7.1.4
```

If a VST3 plug-in rejects the contract, reports a different arrangement or bus width, or supplies invalid metadata, the filter is disabled and every input channel passes through unchanged. It does not retry with a different explicit width or create repeated stereo instances. When the loaded module is VST2, the backend ignores `Input` and `Output` and continues with ordinary VST2 processing.

`InputChannels` and `OutputChannels` choose which configuration channels occupy the negotiated slots. Without them, an explicit contract consumes the first channels in device order: `Input 5.1` reads channels 1–6 and `Output 5.1` writes channels 1–6. With a fill list, each negotiated slot names its channel explicitly, one entry per slot in the layout's channel order (for `5.1`: L, R, C, LFE, RL, RR). Entries accept the same channel names, aliases and 1-based numbers as `Copy`; `-` makes an input slot silent or discards an output slot. Each list requires an explicit (non-`Auto`) layout on its side, and its length must equal that layout's channel count. One channel may feed several input slots, but two output slots cannot write the same channel.

With a fill present, reading a channel into an input slot does not consume it: every channel that no output slot targets passes through unchanged, and nothing is zero-filled.

A channel name in a fill reaches every channel that exists at that line: the device's, and the virtual channels that `Copy:`, `NewChannel:` or `MultiConvolution:` lines above created, whether or not a `Channel:` line selected them. On a device that reports no channel layout, whose channels are named `1`, `2`, ..., `Copy: L=1 R=2` followed by `InputChannels L,R` therefore works without a `Channel:` line. A channel number in a fill counts only the channels selected at that line, and a side without a fill uses the first selected channels. A named channel that is not selected passes through like a selected one when no output slot writes it, delayed by the plug-in's latency. If a fill names a channel that exists nowhere, or a number beyond the selection, the filter logs which entry, is disabled, and passes all audio through, like a rejected contract.

```
# Process the side pair through a stereo-only plug-in; everything else passes through
VSTPlugin: Library "C:\Program Files\Common Files\VST3\StereoVerb.vst3" Input Stereo InputChannels SL,SR Output Stereo OutputChannels SL,SR

# Upmix the rear pair to a 7.1 bed, keep the plug-in's LFE out of the device LFE
VSTPlugin: Library "C:\Program Files\Common Files\VST3\Upmixer.vst3" Input Stereo InputChannels RL,RR Output 7.1 OutputChannels 1,2,3,-,5,6,7,8
```

The older `StereoInput 1` spelling remains accepted. With no `Input`/`Output` pair and a stream wider than stereo, it marks a VST3 as an upmixer and asks the legacy automatic path for two input channels and the full device-width output. The card-based Editor maps that intent to `Input Stereo Output Auto`, shows a migration notice, and writes the explicit pair on its next save. From that save onward the strict contract behavior above applies: one contract instance, with unchanged passthrough if the pair is rejected. The **Legacy editor** instead preserves `StereoInput 1` verbatim. Do not combine `StereoInput` with `Input`/`Output`. Existing `ChunkData` and parameter state keep their normal `VSTPlugin` key/value form.

The card-based Editor now provides **Input** and **Output** selectors beside the plug-in identity. For VST3 it probes the same negotiation as the audio engine, displays the actual pair when either side is `Auto`, and reports rejection as unchanged passthrough. When you choose a VST3 plug-in that by default has a stereo input and a wider output, as upmixers do, and it accepts that at this row, the card starts the line with `Input Stereo Output Auto`; change it if that is not what you want. Lines that already exist keep their layouts, and so does a line whose layouts you set yourself. The selectors lock while the plug-in is missing, loaded as VST2, or its panel is embedded. If a line carries layouts but the module loads as VST2, use **Options → Remove Input/Output layouts** to return to ordinary automatic negotiation.

The **Legacy editor** has plain **Input** and **Output** dropdowns for the same contract. Setting both back to `Auto` removes the keys from the line, and an explicit pair disables the legacy Stereo input toggle (the two spellings cannot be combined).

The channel fill has its own editor in both modes: two rails inside the card (the input rail under the header, the output rail under the body; plain combo rows in the Legacy editor), one dropdown per negotiated slot. A side with an `Auto` layout has no rail. The dropdowns offer exactly the channels selected at that line - a `Channel:` line above restricts them, channels created by `Copy:` appear once a `Channel:` line selects them, and channels declared by [`NewChannel:`](#newchannel) appear at once - plus the `-` silence/discard entry. A saved name that is not selected but exists at that line shows normally, because the engine reaches it; a saved name that exists nowhere at that line, or a number beyond the selection, stays visible in the danger color, because the engine would disable the plug-in over it. The Editor does not read included files, so a channel created inside one is flagged even though the engine reaches it. When both rails exist, a fill switch on the input rail folds them away to save space (a card with a single rail does not fold). The first edit on a side writes the full list into the line; **Options → Remove channel fill** returns to the implicit first-channels default, which is not the same thing as an identity list (an explicit fill changes untargeted channels to passthrough). A side's list also drops automatically when that side's layout changes.

### Hilbert
**Syntax:** `Hilbert: [Shift=<channel>[,<channel>...]] [Align=<channel>[,<channel>...]] [Direction=-90|+90]`

Applies a fixed 1025-tap linear-phase Hilbert transform to the channels named by `Shift`. `Direction` selects a -90° (default) or +90° phase shift. The transform has 512 samples of latency and a unity-gain mid-band response. `Shift=ALL` is the default and addresses every channel that exists at this line.

`Align` applies only the matching 512-sample delay to explicitly named channels, without phase shifting them. A channel cannot appear in both roles, `Align=ALL` is not accepted, and `Align` cannot be used together with `Shift=ALL`. Channel names in this command are explicit and do not depend on the current `Channel:` selection. Unknown names are ignored and reported in the log.

```
Hilbert: Shift=SL,SR Align=L,R Direction=-90
```

The Editor exposes the two channel roles separately and plots the phase and group-delay response of the transform.

### Velvet
**Syntax:** `Velvet: [Mode=Dynamic|Static] [Amount=0%..100%] [Length=1ms..100ms] [Density=100/s..4000/s] [Evolution=0.1s..60s] [Transition=1ms..2000ms] [Decay=-120dB..0dB] [Variation=1..4294967295]`

Runs an independently generated sparse velvet-noise FIR on every currently selected channel. The [Effects](Effects#velvet-decorrelator) page describes it in plain words. It decorrelates input audio; it does not add a continuous noise signal. `Amount` is the dry/wet mix, `Length` is the FIR time spread, `Density` is the average impulse density, `Decay` sets the end-of-window gain, and `Variation` is the deterministic seed stored in the configuration.

`Mode=Dynamic` is the default. A new deterministic bank is generated every `Evolution` interval and replaces the active bank through an equal-power `Transition`; the transition may not exceed 90% of the evolution interval. `Mode=Static` keeps one bank. Each channel receives a separately generated, unit-energy sparse response, and processing performs no allocation after initialization.

```
Velvet: Mode=Dynamic Amount=100% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136
```

The Editor keeps the primary controls compact, reveals dynamic controls only when they apply, and puts density, transition, decay and variation in an Advanced fold. The former impulse-tap preview and correlation readout have been removed. Frequency-response analysis freezes a dynamic filter to its deterministic static snapshot and labels the graph accordingly, so an evolving response is never presented as a stationary measurement.

### Contour, BassShape, TrebleLift, Harmonics and StereoWidth
Five effects that can be used alone or one after another. The [Effects](Effects) page explains in plain words what each one does and when it helps. Each takes whitespace-separated `Key=value` settings in any order; a setting that is left out keeps its default, and a line without settings uses all defaults. They work on the currently selected channels. Values beyond the range of a card's knob are accepted.

**Syntax:** `Contour: [Amount=50%] [Frequency=3500Hz]`

Lowers the mids and lifts the highs. `Frequency` sets where the lift begins; the lower it is, the brighter the sound. At `Amount=100%` and 3500 Hz the response is about 5 dB down at 2 kHz and 4 dB up at 20 kHz.

**Syntax:** `BassShape: [Mode=Deep|Punch] [Amount=30%] [Compression=0%]`

Boosts the low end. `Deep` is a wide lift around 50 Hz. `Punch` is smaller, reaches into the low mids and turns the phase by about 180° near 50 Hz. The boost is large at high settings: `Deep` peaks at about +7 dB at 30%, +12 dB at 50% and +23 dB at 100%, so lower [`Preamp:`](#preamp) to match. The analysis panel shows the peak.

`Compression` turns down the low end that this line adds while it is loud, and nothing else. All selected channels follow the loudest of them. From 0% to 100% the level where it begins falls from -12 to -40 dBFS, and the added low end above that level is reduced by that percentage of the excess in dB. It reacts within about 10 ms and lets go over about 200 ms, without delaying the sound. Values above 100% work like 100%. The analysis panel shows the curve for quiet sound.

**Syntax:** `TrebleLift: [Amount=30%] [Frequency=8000Hz]`

Lifts the highs above `Frequency`, with a slight dip just below it. `Amount=100%` lifts by about 8 dB.

**Syntax:** `Harmonics: [Amount=30%] [Drive=0dB] [From=3000Hz]`

Adds even harmonics of the sound above `From`; `From=0Hz` uses the whole signal. `Amount` is how loud the added harmonics are. `Drive` is the level into the harmonic generator: raising it brings harmonics out of quieter passages. The original sound passes through unchanged and without delay, so nothing is compressed. Because the result depends on how loud the sound is, a `Preamp:` above this line changes the effect.

**Syntax:** `StereoWidth: [Width=130%] [Above=0Hz]`

Scales the difference between left and right. 100% changes nothing, 0% is mono, and more than 100% widens the image; the sum of left and right stays the same. `Above` limits the change to what lies above that frequency, which keeps the bass centred. It works on the pairs L/R, SL/SR, RL/RR, TFL/TFR and TRL/TRR among the selected channels. If none of these is complete and exactly two channels are selected, those two are the pair. Other channels pass through.

```
BassShape: Mode=Deep Amount=20%
Contour: Amount=40% Frequency=3500Hz
Harmonics: Amount=30% Drive=0dB From=3000Hz
StereoWidth: Width=130% Above=150Hz
```

The analysis panel shows Contour, BassShape and TrebleLift exactly. It measures with one impulse on every channel, so it cannot show Harmonics (left out of the measurement) or StereoWidth (left and right are the same there). At `Width=200%` a sound on one side only gets up to 3.5 dB louder, and one that is opposite in both channels 6 dB.

These effects are derived from DDALKKAK EQ by tetomikubobim and are licensed under GPL version 3 or later.

### Compressor and Limiter
**Syntax:** `Compressor: Threshold <dB> dB [Ratio 3] [Attack 3 ms] [Release 120 ms]`
**Syntax:** `Limiter: Ceiling <dB> dB [Release 70 ms]`

The compressor turns loud passages down. Above `Threshold` the level rises only by one `Ratio`-th: at 3, a steady sound 12 dB over the threshold comes out 4 dB over it. The sound below the threshold stays as it is, and nothing is turned up to make good for the difference; add a [`Preamp:`](#preamp) line after it for that. The limiter lets no sample go over `Ceiling`.

Both look at the loudest of the currently selected channels and turn all of them down by the same amount, so the stereo image stays where it is. For separate control, write one line under each `Channel:`. Neither delays the sound.

The settings may be in any order. The threshold or the ceiling has to be there; what else is left out has the value shown above. `Ratio` is at least 1, and `4:1` means the same as `4`. Levels above 0 dB are allowed, for instance when a later `Preamp:` turns the sound down. `Attack` is how fast the compressor reacts to a louder sound and `Release` how fast the level comes back. Both are time constants: after that time about 63% of the way is done. 0 ms is at once. With an attack above 0 the start of a sudden sound gets through, and a very short release distorts low notes.

Put the limiter last: what follows it can raise the level again. It limits samples, so the analog wave between two samples can still be a little higher, and it cannot undo clipping that happened earlier.

```
Preamp: 6 dB
Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms
Limiter: Ceiling -1 dB
```

The analysis panel leaves both out. It shows how the level of each frequency changes, and here the change depends on how loud the sound is.

### SubwooferRouting
**Syntax:** `SubwooferRouting: State <compact JSON state>`
**Syntax:** `SubwooferRouting: Profile <profile file (*.swxt.json)>`

Runs a complete subwoofer-routing stage in one line: per-speaker-group crossovers, dedicated bass paths, preservation of the physical LFE input as its own source path, per-path gain/polarity/delay/EQ, and an output matrix that sums the processed paths back onto the physical channels. It replaces the `Copy` → `Channel` → `Filter` → `Copy` chains that such setups otherwise need. The command sees all channels regardless of the current `Channel:` selection, and channels the state does not reference pass through untouched.

The state is a JSON document with schema `equalizerapo.xt.subwoofer-routing`. `State` carries it inline; `Profile` reads the same JSON from a UTF-8 file, relative to the configuration file, optionally quoted, with environment variables such as `%USERPROFILE%` allowed. The state names physical inputs, mixes them into named main/bass/source-LFE paths (a source-LFE path reads the original LFE input even when the output matrix later rewrites the LFE output), processes each path, and mixes the paths onto the outputs. Headroom is either automatic (the compiled response is analyzed from 20 Hz to Nyquist and a common trim keeps the predicted peak at or below 0 dBFS) or a manual trim in dB.

```
SubwooferRouting: Profile "SubwooferRouting\Issue 246 Front Rear 4.1.swxt.json"
```

The built-in preset `Issue #246 - Front/Rear 4.1` reproduces the front/rear 4.1 configuration from issue #246: front mains high-passed at 80 Hz with a 4th-order 80 Hz front bass path (delayed 2.5 ms), rear mains at 100 Hz with a 60 Hz rear bass path (delayed 2.0 ms), the LFE input preserved as a source-LFE path at +10 dB, and a summing matrix with -14 dB feeds from the front-bass and source-LFE paths into the LFE output. Its output matches the original low-level filter chain sample for sample. The per-path EQ slots are empty; `Filter:` lines can be imported into them and become the state's biquad list (a profile never executes an `Include:`).

An invalid or unreadable state never mutes audio: the line reports its error in the log and the analysis panel, and the rest of the configuration keeps running. The Editor edits the same state as a card; writing changes back into a linked `Profile` file is not implemented yet, so editing such a row from the card turns it into an inline `State`. The standalone `EAPO XT Subwoofer Routing` VST3 plug-in ships in the installation's `VST3\` folder as `EapoXtSubwooferRouting.vst3` with its MIT `LICENSE`, runs the identical DSP core, exchanges the same JSON via its plug-in state (so presets move between the two unchanged), negotiates stereo through 7.1 layouts including 4.1, exposes bypass, source-LFE gain, polarity and delay, and the headroom trim as host-automatable parameters, and has no custom editor: hosts show their generic parameter view.

### Dither
**Syntax:** `Dither: <TPDF|NJAD|Naturalize|Off> [auto|8..32]`

Reduces the output to a PCM depth with dither. Wherever the line appears, the dither runs once, after every other filter, on every output channel. The last `Dither` line that applies wins, so a `Dither: Off` further down turns it off; lines skipped by `Device`, `If` or `Stage` do not count.

The depth is `auto` when it is omitted: the PCM depth the device receives, read from the endpoint's shared-mode format (the default format in the Sound control panel) or, for an ASIO entry, from the driver's sample type. On a device that takes float samples `auto` does nothing. An explicit depth from 8 to 32 bits is used as written.

- `TPDF`: triangular dither. It turns quantization distortion into a steady noise floor.
- `NJAD`: Airwindows NotJustAnotherDither, ported from its double-precision code (MIT). It adds no random noise; the rounding error is fed back so that its noise moves toward high frequencies. Low-level harmonics are not fully removed.
- `Naturalize`: Airwindows NaturalizeDither, ported the same way. Airwindows ships it at 24 bits only; at other depths it runs the same method at that step size.

Digital silence stays silent: a block whose peak stays below -120 dBFS on every channel comes out as exact zeros, and a channel that carries only exact zeros stays that way while the others play. The Editor's analysis graph leaves the dither out.

On a playback device whose shared-mode format is 16-bit, Windows applies TPDF dither itself when it converts the output, so the equalizer skips its own dither there and says so in its log. ASIO entries are not affected.

```
Dither: TPDF auto
Dither: NJAD 16
```

### SpatialObjects
**Syntax:** `SpatialObjects: Layout <5.1|7.1|5.1.4|7.1.4|9.1.6> [LowFrequency <0..1>] [Gain <dB> dB] [Bed <dB> dB] [Objects <dB> dB]`
**Syntax:** `SpatialObjects: Speakers <name> <azimuth> <elevation> ... [options as above]`

Renders the sound objects of spatial sound to a speaker layout you choose. When spatial sound is turned on for a device (Windows Sonic, for example), a game or app can hand Windows its sounds as objects with positions, and Windows renders them itself, normally to headphones. With this line, Equalizer APO takes those objects, renders them to the layout, and Windows' own rendering of them goes silent. The lines after it receive the channels, so this is where a BRIR or a downmix goes.

- `Layout` picks one of five layouts. The channels are `L R C LFE` plus `SL SR` (5.1) or `RL RR SL SR` (7.1), the four tops `TFL TFR TRL TRR` for the `.4` layouts, and `WL WR TSL TSR` on top of 7.1.4 for 9.1.6.
- `Speakers` lists your own speakers instead: a channel name, an azimuth and an elevation in degrees for each. Azimuth 0 is straight ahead, negative is to the left (`L` is at -30) and elevation is positive upwards (the tops of the named layouts are at 45). `LFE` takes two numbers like the others, but they are not used. A name follows the rules of [NewChannel](#newchannel), and a set of speakers that cannot enclose a position (all on one side, for example) is rejected with the reason on the line.
- A layout channel the device does not have becomes a virtual channel. The rendered sound is added to what is already on the channels.
- `LowFrequency` evens out the bass of a sound that sits between speakers, which is otherwise louder there than on a single speaker. `0` (the default) turns it off, `1` is the full correction, `0.5` is half. It adds no delay.
- `Gain`, `Bed` and `Objects` are levels in dB: for everything, for the objects that stay on a fixed channel, and for the objects that move. The unit is required (`Gain -3 dB` or `Gain -3dB`).
- Options come after the layout or the speaker list, and each may be given once.

```
# Game objects to 7.1.4, then down to headphones with a twelve-channel BRIR
SpatialObjects: Layout 7.1.4
Include: brir_714.txt

# Four speakers of your own, with the low end evened out
SpatialObjects: Speakers L -45 0 R 45 0 RL -135 0 RR 135 0 LowFrequency 0.5
```

Only objects are taken. Ordinary playback (music, video, a game that outputs stereo or 5.1) does not travel as objects and passes through unchanged.

A Dolby Atmos file or stream becomes objects only when the device's spatial sound is set to Dolby Atmos for Headphones (the Dolby Access app, which needs its licence) and the player decodes it through Windows' own Dolby decoder (Windows' media playback does; the Media Player and Films & TV apps are built on it and are expected to behave the same, but were not tried). Equalizer APO then renders those objects to your layout like a game's. Their positions are places in a room, so the corners of the room are put on your layout's own speakers: front left and right on L and R, the rear corners on the rearmost pair, the ceiling corners on the top speakers. With Windows Sonic selected, or in a player that brings its own decoder, the file plays as ordinary channels and passes through. If a block carries something Equalizer APO does not understand (an object gain other than unity, or a field it has not seen), it leaves that block alone and Dolby plays it as before.

It works on Windows 11 24H2 (audio engine `audiodg.exe` 10.0.26100.9587 to 10.0.26100.10248), x64, on one device at a time. Windows delivers objects at 48 kHz. At other device rates, Equalizer APO converts the rendered channels to the device rate, delaying only the spatial sound (2.42 ms at 44.1 kHz, 2.22 ms at 96 kHz) and leaving ordinary playback undelayed. In practice that means 44.1 kHz: with the device set to 96 or 192 kHz, Windows itself turned spatial sound off in our test with Windows Sonic, so no objects arrive there. On unsupported systems or when the object and device buffers cover different lengths of time, Windows plays spatial sound as before; the Editor's Spatial objects card says which case applies, and shows where the objects are while they play. A Windows update that changes the audio engine switches this off until a release supports the new build.

Measured with Windows Sonic and with Dolby Atmos for Headphones. Not verified yet: a real game (the tests used a test program that plays moving objects), two devices passing the role between them while both play, DTS spatial formats, and for Dolby Atmos files anything beyond two Dolby Digital Plus files played through Windows' media playback (Dolby TrueHD, more than 16 objects, other players).

## Control commands
These do not change the audio directly; they control which commands run and how they apply.

### Include
**Syntax:** `Include: <File name>`

Loads the named file as a configuration file. Splitting the actual filter definitions into a separate file (rather than editing `config.txt` directly) lets you, for example, set a preamp before pulling them in. A relative path is resolved against the including file and is no longer cut at 260 characters. As with `Convolution`, the file name may be quoted and may contain environment variables such as `%USERPROFILE%`.

```
Include: example.txt
```

### Device
**Syntax:** `Device: <Device pattern 1>; <Device pattern 2>; ...`

Matches the pattern against the connection name, device name and GUID of the current device: a playback endpoint, a recording endpoint, or an ASIO stream, whose string is `ASIO <driver name> {driver CLSID}` (so `Device: ASIO` selects every ASIO stream and `Device: Topping` one interface; an endpoint offered in exclusive mode keeps the endpoint's own name and GUID, so `Device: {endpoint GUID}` matches its APO and its ASIO entry alike). Without a `Device:` line a filter applies to endpoints and ASIO streams alike. If it does not match, every following command except another `Device` is ignored. A pattern is a set of space-separated words that must all appear in the string "*Device_name Connection_name GUID*". Separate alternative patterns with `;`, of which one must match. The special pattern `all` always matches. The benchmark application reports device name "Benchmark" and connection "File output". The easiest way to produce a correct `Device` line is the button in the Device Selector.

```
# Matches "High Definition Audio Device" with connection "Speakers",
# and also "Benchmark" used by the benchmark application
Device: High Definition Audio Device Speakers; Benchmark
```

### Channel
**Syntax:** `Channel: <Channel position 1> <Channel position 2> ...`

Selects the channels that subsequent ordinary filtering commands apply to, including `Preamp`, `Filter`, `Delay`, `GraphicEQ`, `Convolution`, `VSTPlugin`, `Velvet` and `LoudnessCorrection`. Commands that name their own channels — `Copy`, `MultiConvolution`, `Hilbert` and `SubwooferRouting` — follow their own rules instead. Positions may be given by identifier (a 1–3 letter acronym) or by number (counted from 1). The supported configurations are listed below; for an unsupported configuration, channels can only be selected by number. Separate several channels with spaces. The special position `all` selects every channel. An ASIO stream names its channels from the channel count the same way (2 → `L R`, 6 → 5.1, 8 → 7.1, more than 8 → `L R C LFE SL SR` and then numbers from 7), and the engine sees every physical channel of the interface, so the names do not move when the application opens only some of them. On an interface with more than 8 channels `RL RR` mean the same channels as `SL SR` (5 and 6); write 7 and 8 as numbers.

| Configuration | L | R | C | LFE | RL | RR | RC | SL | SR |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Mono |  |  | 1 |  |  |  |  |  |  |
| Stereo | 1 | 2 |  |  |  |  |  |  |  |
| Quadraphonic | 1 | 2 |  |  | 3 | 4 |  |  |  |
| Surround | 1 | 2 | 3 |  |  |  | 4 |  |  |
| 5.1 Surround | 1 | 2 | 3 | 4 |  |  |  | 5 | 6 |
| 5.1 Surround (alt.) | 1 | 2 | 3 | 4 | 5 | 6 |  |  |  |
| 7.1 Surround | 1 | 2 | 3 | 4 | 5 | 6 |  | 7 | 8 |

A playback endpoint with height speakers names them from its Windows speaker mask: `TFL`, `TFC` and `TFR` for top front left, centre and right, `TRL`, `TRC` and `TRR` for top rear left, centre and right, and `TC` for top centre. A 7.1.4 endpoint therefore has the 7.1 channels above followed by `TFL TFR TRL TRR` (channels 9 to 12), the same names and order as the `7.1.4` layout of `VSTPlugin`. Windows defines no top side speakers, so the middle height pair of a 7.1.6 system cannot be named from the mask; such channels keep their numbers. Numbers keep working for named channels too.


**Attention:** it is tempting to send low-frequency filters only to the LFE channel, but this often does not work as expected. Many systems apply bass redirection *after* Equalizer APO, so LFE-only filters miss the redirected sound; and because crossover filters fade in gradually, low frequencies may play across several speakers, not just the subwoofer. **Apply low-frequency filters to all channels** to avoid this.

```
# Selects the left channel and the rear left channel
Channel: L RL
# Selects the first, second and center channel
Channel: 1 2 C
```

### NewChannel
**Syntax:** `NewChannel: <Name 1> <Name 2> ...`

Creates virtual channels and adds them to the current channel selection. A virtual channel is silent at the start of every block and never reaches the device; it exists so that later lines can write to it and read from it. Use it to hold the output of an upmixer before you mix it back into the real channels.

Separate names with spaces or commas. Names are upper-cased, so `vc` and `VC` are the same channel and a `Channel:` line can select it. A name must not start with a digit, must not be `ALL`, must not contain `=`, `*`, `+`, `-`, `.` or a backtick, and must not be a channel of the device (including the aliases `SL`/`RL`, `SR`/`RR` and `SUB` for `LFE`). If one name breaks a rule, the whole line is skipped and the log says which name and why. Naming a virtual channel that already exists is allowed and only adds it to the selection.

The selection after the line is the selection before it followed by the new names. `Copy: VC=0` also creates a silent channel, but it does not select it, and `Copy: VC=1` copies channel 1 instead.

```
# A stereo device: give an upmixer plug-in three more outputs
NewChannel: VC VRL VRR
VSTPlugin: Library "Upmixer.vst3" Input Stereo InputChannels L,R Output 5.1 OutputChannels L,R,VC,-,VRL,VRR
# Fold the extra outputs back into the real channels
Copy: L=L+0.5*VC+0.7*VRL R=R+0.5*VC+0.7*VRR
```

### Send
**Syntax:** `Send: {<endpoint GUID>} <Target channel>=<Source sum> ... [Latency=<ms>|<n>ms|<n>samples] [Compensate=true|false] [Mode=Mix|Replace]`

Hands channels of this configuration to the equalizer of another playback endpoint. It is meant for interfaces that Windows shows as several stereo endpoints although they are one device, such as a Topping E4x4 Pre showing up as Playback 1/2 and Playback 3/4: a configuration on Playback 1/2 can build a subwoofer feed and send it to the outputs of Playback 3/4.

- The first word is the GUID of the receiving endpoint, in braces. The Editor's Send card picks it from a list, so you rarely type it.
- Each assignment uses the grammar of [Copy](#copy): the left side is a channel name **of the receiving endpoint** (`L`, `R`, `LFE`, a number), the right side a sum of channels **of this configuration**, real or virtual, with optional factors (`0.5*SUB1`, `-6dB*L`). A channel this configuration does not have, or a constant, rejects the assignment.
- `Latency` is how far the receiving endpoint plays behind the moment the audio was sent, in milliseconds by default (`Latency=20`, `Latency=13.33ms`) or in whole samples (`Latency=960samples`). Without it the engine uses two processing periods of this endpoint. If the log reports underruns, raise it.
- `Compensate` (default `true`) delays this endpoint's own channels by the same latency, so both endpoints play in time. Turn it off only when the timing does not matter.
- `Mode` (default `Mix`) says whether the received channels are added to what the receiving endpoint already plays or replace it on the targeted channels.

The receiving endpoint needs no line of its own; filters in a `Device:` block for it apply to what it receives. Send works only between endpoints of the audio service on the same computer, in the post-mix stage, and only one configuration may send to a given endpoint at a time. Turn on the **Send** option of the receiving endpoint in the Device Selector: it keeps a silent stream open there (through `EqualizerAPOHost.exe`, started at logon), so the receiving equalizer runs even when no program plays on that endpoint. Without it the sent audio is heard only while something else plays there.

```
Device: Playback 1/2
NewChannel: SUB1 SUB2
Copy: SUB1=0.5*L+0.5*R SUB2=0.5*L+0.5*R
Include: room_correction.txt
Send: {01234567-89ab-cdef-0123-456789abcdef} L=SUB1 R=SUB2
```

The Send line sits below the room correction so that the subwoofer feed carries it.

### Stage
**Syntax:** `Stage: <stage 1> <stage 2>`

Chooses which stage(s) the following filtering commands run on. Output devices have two stages, **pre-mix** and **post-mix**; input devices have only **capture**. An ASIO stream has no mix: `Stage: capture` blocks apply to its input direction and everything else to its output direction.

<img src="Stages.png" width="500"><br><em>Pre-mix and post-mix stages of an output device</em>

The selected stages start as post-mix and capture, so filtering runs exactly once for output and input devices. Post-mix is preferred over pre-mix because pre-mix filtering happens per-application and costs more CPU. Pre-mix is needed for specific tasks such as upmixing, where filtering must depend on the number of input channels.

```
Stage: pre-mix
# do upmixing
If: inputChannelCount == 2
# note that there may be audio on SL, SR from another APO
Copy: SL=SL+L SR=SR+R
EndIf:
# ...
Stage: post-mix
# do room correction
# ...
```

## Expression commands
These commands use expressions to vary the processing at runtime. Expressions are a tiny embedded language whose syntax is closer to scripting languages, built from constants, variables, operators and functions.

**Constants:**

| Name | Description |
| --- | --- |
| e, pi | Mathematical constants |
| inputChannelCount | Number of channels input to the current APO stage |
| outputChannelCount | Number of channels output from the current APO stage |
| sampleRate | Sample rate (Hz) of the audio being processed |
| deviceName | Name of the audio device |
| connectionName | Name of the connection on the audio device |
| deviceGuid | GUID of the audio device endpoint |
| stage | Current APO stage (pre-mix, post-mix or capture) |


**Variables:** user-defined variables, valid while the configuration loads, are created with the assignment operator (`=`). They are not kept between reloads; they only carry temporary values for use later in the same file.

**Operators:**

| Name | Description |
| --- | --- |
| `+ - * / ^` | Arithmetic operators |
| `= += -= *= /=` | Assignment operators |
| `and or xor` | Logical operators |
| `== != < > <= >=` | Comparison operators |
| `& \| << >>` | Bit-wise / bit-shift operators |
| `+` | String concatenation (at least one operand must be a string) |
| `(float) (int)` | Type conversion (from a numeric type) |
| `condition ? then : else` | Conditional (ternary) operator |
| `{1,2}` | Array creation |
| `array[0]` | Array access |


**Functions:**

| Name | Description |
| --- | --- |
| abs | Absolute value |
| sin, cos, tan,<br>sinh, cosh, tanh | Trigonometric functions |
| ln, log, log10, exp | Logarithmic / exponential functions |
| sqrt | Square root |
| min, max, sum | Minimum / maximum / sum of arguments |
| str2dbl | String to float |
| strlen | Length of a string |
| tolower, toupper | Lower / upper case conversion |
| sizeof | Length of an array |
| regexSearch | First match of a regular expression (first argument) in a string (second). Empty if no match; otherwise an array whose first value is the whole match and whose further values are capturing groups. |
| regexReplace | Replaces every match of a regular expression (first argument) in a string (second) with a string (third). Returns the result string. |
| readRegString | Reads a string value (second argument) from a registry key (first). Monitors the key and reloads on change. |
| readRegDWORD | Reads an integer value (second argument) from a registry key (first). Monitors the key and reloads on change. |


The expression types are string, boolean, int, float and matrix/array (abbreviated *s*, *b*, *i*, *f*, *m* in error messages). String constants use double quotes; backslashes and quotes inside them are escaped with a backslash. Booleans are `true` / `false`. Numbers use no thousands separator and a point for the decimal. Arrays use the `{}` operator. Combine several expressions with semicolons; the result is the value of the last one.

```
# User-defined variables
Eval: a=0; b=pi
# Comparison
Eval: a > b ? "a is larger" : "b is larger"
# Trigonometric functions and the exponentiation operator
Eval: sin(a)^2 + cos(a)^2 == 1
# Matching the device name with a regular expression
Eval: a=regexSearch("High Definition .*", deviceName); sizeof(a) > 0 ? "found" : "not found"
# Reading the configuration path from the registry
Eval: readRegString("HKEY_LOCAL_MACHINE\\SOFTWARE\\EqualizerAPO", "ConfigPath")
```

### If / ElseIf / Else / EndIf
**Syntax:**
```
If: <expression>
ElseIf: <expression>
Else:
EndIf:
```

Runs the commands between `If` and `EndIf` conditionally, like an if/else statement. `If` evaluates its expression as a boolean and runs the following commands when it is true. `ElseIf` after a branch that was already true is skipped; otherwise its expression is evaluated and its block runs when true. `Else` behaves like an `ElseIf` that is always true. `EndIf` ends the block. Conditionals can be nested, and `ElseIf`/`Else` always bind to the nearest open `If`. Lines may be indented for readability. For technical reasons, `If` cannot be used to run `Device` commands conditionally, because `Device` has higher priority.

```
If: sampleRate == 44100
	...
ElseIf: sampleRate == 48000
	...
	If: inputChannelCount == 1
		...
	ElseIf: inputChannelCount == 2
		...
	EndIf:
Else:
	...
EndIf:
```

### Eval and inline expressions
**Syntax:**
```
Eval: <expression>
<Command>: ... `<expression>` ...
```

`Eval` evaluates an expression and discards the result; it is mainly for defining variables or testing. An **inline expression** embeds a result into a command's parameter string: everything from the first backtick to the second (inclusive) is replaced by the expression's value converted to a string. Inline expressions cannot be used in `Device` or `If`/`ElseIf` commands, but they can be used inside `Eval`.

```
# Specify gain linearly
Eval: linGain = 0.5
Filter: ON PK Fc 1000 Hz Gain `20*log10(linGain)` dB Q 10.0
```

## See also
* [Documentation](Documentation) — installation, first configuration and troubleshooting.
* [Developer documentation](Developer-documentation) — building XT and writing your own APO.
* [이 문서의 한국어판 (Korean)](Korean-Configuration-reference)
