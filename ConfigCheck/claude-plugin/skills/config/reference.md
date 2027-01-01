# Commands of Equalizer APO XT

Every command there is, in the version this file came with. Square brackets mark optional parts. The full documentation is the [configuration reference](https://github.com/115dkk/EqualizerAPO-XT/wiki/Configuration-reference).

Write numbers with a point as decimal mark and without thousands separators. File names may be relative to the file that holds the line and may be quoted. The audio service reads them with its own account, so `%USERPROFILE%` is not the user's folder there; write the path out. Network paths are refused.

## Level and equalization

These work on the channels selected by `Channel:`.

### Preamp

`Preamp: <gain> dB`, from -200 to 200. Several add up.

```
Preamp: -6.5 dB
```

### Filter

`Filter [<n>]: ON <type> Fc <frequency> Hz [Gain <gain> dB] [Q <q> | BW Oct <octaves>]`

The number is not used. `OFF` instead of `ON` turns the line off.

| Type | Filter | Gain | Width |
| --- | --- | --- | --- |
| `PK` | Peak or dip | required | `Q` or `BW Oct` required |
| `LP`, `LPQ` | Low pass, 12 dB per octave | none | `Q` or `BW Oct`, 0.7071 when left out |
| `HP`, `HPQ` | High pass, 12 dB per octave | none | `Q` or `BW Oct`, 0.7071 when left out |
| `BP` | Band pass | none | `Q` or `BW Oct`, 0.7071 when left out |
| `LSC`, `HSC` | Low or high shelf, `Fc` is the centre of the slope | required | `Q`, or a slope right after the type: `LSC 10.8 dB` |
| `LS`, `HS` | Low or high shelf, `Fc` is the corner with a slope or `Q` | required | `LS 6dB`, `LS 12dB` or `Q` |
| `NO` | Notch | none | `Q`, 30 when left out |
| `AP` | All pass, changes phase only | none | `Q` or `BW Oct` with `Order 2`, nothing with `Order 1` |

```
Filter 1: ON PK Fc 1000 Hz Gain -3.0 dB Q 1.41
Filter 2: ON PK Fc 125 Hz Gain 2.0 dB BW Oct 0.5
Filter 3: ON LSC Fc 105 Hz Gain 4.0 dB Q 0.7
Filter 4: ON HS 6dB Fc 8000 Hz Gain -2.0 dB
Filter 5: ON HPQ Fc 25 Hz Q 0.7071
Filter 6: ON AP Fc 900 Hz Q 0.707 Order 2
Filter 7: ON AP Fc 900 Hz Order 1
```

For steeper slopes stack passes at the same `Fc`. Butterworth 24 dB per octave: `Q 0.5412` and `Q 1.3066`. Linkwitz-Riley 24 dB per octave: `Q 0.7071` twice.

A section with your own coefficients, for one sample rate only: `Filter: ON IIR Order <m> Coefficients <b0> ... <bm> <a0> ... <am>`

```
Filter: ON IIR Order 2 Coefficients 0.0380602 0.0761205 0.0380602 1.2706 -1.84776 0.729402
```

### GraphicEQ

`GraphicEQ: <Hz> <dB>; <Hz> <dB>; ...` Any number of points. The curve is straight between them on a logarithmic frequency axis and flat outside. Frequencies must be above 0.

```
GraphicEQ: 25 6; 63 3; 160 0; 4000 0; 10000 3; 16000 3
```

### Delay

`Delay: <t> ms` or `Delay: <n> samples`. There are no distances. Sound travels 1 m in about 2.9 ms.

```
Delay: 2.5 ms
```

### Convolution

`Convolution: <file>` applies an impulse response (WAV, FLAC and others). The channels of the file go to the selected channels in turn.

```
Convolution: room.wav
```

### MultiConvolution

`MultiConvolution: <channel>=<file channel>[+<file channel>...] ... <file>` Each named channel's own signal goes through the listed channels of the file, counted from 0, and the results are added. No other channel's signal gets in, so crossfeed needs helper channels:

```
# A binaural response with the channels FL-left, FR-left, FL-right, FR-right
Copy: XL=R XR=L
MultiConvolution: L=0 XL=1 XR=2 R=3 brir.wav
Copy: L=L+XL R=R+XR
```

### LoudnessCorrection

`LoudnessCorrection: State <0|1> ReferenceLevel <dB> ReferenceOffset <dB> [Attenuation <0..1>] [LowShelfFreq <Hz> LowShelfSlope <Q> LowShelfGainRatio <0..1> HighShelfFreq <Hz> HighShelfSlope <Q> HighShelfGainRatio <0..1> SubsonicState <0|1> SubsonicCutoff <Hz> SubsonicOrder <1..8> SubsonicQ <Q>]` Raises bass and treble as the Windows volume goes down. `ReferenceLevel` is the volume in dB at which the sound is 75 dB loud; the Editor calibrates it, so do not guess it. The two levels are whole numbers. The shelf parameters move where and how strongly each shelf corrects (defaults: 75 Hz / 0.52 / 0.55 and 10000 Hz / 0.9 / 0.225). `SubsonicState 1` adds a high-pass cascade (12 dB/oct per order) that also runs when the shelves sit at their neutral point.

```
LoudnessCorrection: State 1 ReferenceLevel -20 ReferenceOffset 0 Attenuation 1.0
LoudnessCorrection: State 1 ReferenceLevel -20 ReferenceOffset 0 SubsonicState 1 SubsonicCutoff 25 SubsonicOrder 2
```

### LinkwitzTransform

`LinkwitzTransform: f0 <Hz> Q0 <Q> fp <Hz> Qp <Q>` Reshapes the bass of a closed speaker system: a driver in a box of volume `f0` with Q factor `Q0` behaves like one in a bigger box tuned to `fp` with Q factor `Qp`. Pick `fp` below `f0` to extend the bass; the boost at 0 Hz is `40*log10(f0/fp)` dB, so watch the headroom. The keys are case-sensitive (`f0`, `Q0`, `fp`, `Qp`).

```
LinkwitzTransform: f0 50 Q0 0.7 fp 30 Qp 0.7
```

### Liveprog

`Liveprog: <script.eel> [key=value ...]` Runs an EEL script (a "liveprog" script) as a filter. The script's `@sample` section runs once per frame: the channel samples arrive in the `spl0`, `spl1`, ... variables (write the processed samples back into them), and `srate` holds the device sample rate. An optional `@init` section runs once when the configuration loads. The script path is relative to the configuration file; quote it when it contains spaces.

A script declares editable parameters in its header, one per line, and the config line assigns them with `key=value` (a decimal point or comma):

```
Liveprog: bass.eel gain=-4 freq=80
Liveprog: "my booster.eel" gain=0.5
```

A script without an `@sample` section fails its own line; a script that later fails to compile (or produces NaN/inf) passes the signal through untouched and reports the reason in the log.

### Contour, BassShape, TrebleLift, Harmonics, StereoWidth

Ready-made tone effects. Settings are `Key=value` without blanks, in any order; one that is left out keeps its default, shown here.

```
Contour: Amount=50% Frequency=3500Hz
BassShape: Mode=Deep Amount=30%
TrebleLift: Amount=30% Frequency=8000Hz
Harmonics: Amount=30% Drive=0dB From=3000Hz
StereoWidth: Width=130% Above=0Hz
```

`BassShape` boosts a lot: `Deep` peaks at about +7 dB at 30% and +12 dB at 50%. `Mode` is `Deep` or `Punch`. It also takes `Compression=<0..100>%` (default 0), which turns only the added bass down while it is loud. `StereoWidth` at 100% changes nothing; at 0% everything over `Above` is mono.

### Compressor and Limiter

`Compressor: Threshold <dB> dB [Ratio <n>] [Attack <ms> ms] [Release <ms> ms]` Turns the selected channels down together while the loudest of them is over the threshold. The ratio is at least 1.

`Limiter: Ceiling <dB> dB [Release <ms> ms]` Keeps every sample at or below the ceiling. Put it after everything that makes the sound louder.

The settings may be in any order. The threshold or the ceiling has to be there; what else is left out has the value shown here. Neither adds delay, and the compressor does not make up the level it takes away.

```
Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms
Limiter: Ceiling -3 dB Release 70 ms
```

### Velvet

Makes channels less alike, for a wider or more diffuse sound. Every setting is optional and needs its unit.

```
Velvet: Mode=Static Amount=100% Length=27.5ms Density=1088/s Decay=-60dB Variation=1
```

`Mode=Dynamic`, the default, also takes `Evolution=5s Transition=250ms`.

### Hilbert

Turns the phase of the channels in `Shift` by 90 degrees and delays those in `Align` by the same 512 samples. Without `Shift` it is every channel; `Align` needs a `Shift` that names other channels. Lists are separated by commas without blanks. `Direction` is `-90` or `+90`.

```
Hilbert: Shift=SL,SR Align=L,R Direction=-90
```

### VSTPlugin

`VSTPlugin: Library "<path>" [<parameter> <value> ...]` Loads a 64-bit VST2 (`.dll`) or VST3 (`.vst3`) effect. Only use a plug-in the user has, with its full path: a relative one is looked for in the `VSTPlugins` folder of the installation, and variables are not replaced. Do not invent parameter names or `ChunkData`: the user sets the plug-in up in the Editor, which writes its state into the line. Leave the `ChunkData` of existing lines as it is.

For a VST3 whose input and output differ, add both layouts: `Input <layout> Output <layout>` with `Auto`, `Mono`, `Stereo`, `4.0`, `4.1`, `5.0`, `5.1`, `6.1`, `7.1`, `7.1.2`, `7.1.4` or `13.1`. `InputChannels L,R` and `OutputChannels L,R,...` name one channel per slot and need a layout other than `Auto` on their side.

## Channels

### Channel

`Channel: <name> ...` or `Channel: all` selects the channels for the lines below, until the next `Channel:`. Names: `L R C LFE RL RR RC SL SR`, on devices with height speakers also `TFL TFC TFR TC TRL TRC TRR`. Numbers count from 1. Names are read in capitals. A device has only the channels it has: stereo is `L R`, 7.1 is `L R C LFE RL RR SL SR`.

```
Channel: L R
```

### Copy

`Copy: <target>=<sum> ...` with a sum such as `0.5*L+0.5*R`, `R+-6dB*C` or `L`. No blanks inside an assignment; blanks separate assignments. All of them read the signal as it was before the line. The target is replaced, so name it in its own sum to add to it. A target that is not a channel of the device becomes a new channel that is not played, for use by later lines; write its name in capitals.

```
# Mono
Copy: L=0.5*L+0.5*R R=0.5*L+0.5*R
# Swap left and right
Copy: L=R R=L
```

### NewChannel

`NewChannel: <name> ...` creates silent channels and adds them to the selection. A name does not start with a digit, is not `ALL` or a channel of the device, and contains none of `= * + - .`

```
NewChannel: SUB1 SUB2
```

### Send

`Send: {<endpoint GUID>} <target>=<sum> ... [Latency=<n>ms|<n>samples] [Compensate=true|false] [Mode=Mix|Replace]` Hands channels to the equalizer of another playback device of the same computer, whose **Send** option has to be on in the Device Selector. Targets are channels of the receiving device.

```
Send: {01234567-89ab-cdef-0123-456789abcdef} L=0.5*L+0.5*R R=0.5*L+0.5*R Latency=20ms
```

### SubwooferRouting

A whole crossover and bass management stage in one line, as JSON (`State`) or from a file (`Profile`). The Editor writes it. Change existing ones only in the Editor; for new ones use `Copy`, `Channel` and `Filter`.

### SpatialObjects

`SpatialObjects: Layout <5.1|7.1|5.1.4|7.1.4|9.1.6> [LowFrequency <0..1>] [Gain <dB> dB] [Bed <dB> dB] [Objects <dB> dB]` Renders the objects of Windows spatial sound to a speaker layout. Instead of `Layout`, `Speakers <name> <azimuth> <elevation> ...` lists speakers in degrees.

```
SpatialObjects: Layout 7.1.4 Gain -3 dB
```

### Dither

`Dither: <TPDF|NJAD|Naturalize|Off> [auto|8..32]` Runs once, after everything else, whatever its place. The last one counts. `auto` takes the depth of the device and does nothing where that is unknown or not whole numbers. On a 16-bit device Windows adds its own, so the line does nothing there.

```
Dither: TPDF auto
```

## Control

### Include

`Include: <file>` reads another configuration there. What `Channel:`, `Device:` and `Stage:` set inside ends with the file.

```
Include: headphones.txt
```

### Device

`Device: <words> [; <words> ...]` The lines below apply when all words of one group occur in the device's name, connection or GUID, in any order and case. No quotes. A GUID keeps its braces. Ends at the next `Device:`; `Device: all` matches everything.

```
Device: Speakers Realtek; ASIO Fireface
```

### Stage

`Stage: post-mix`, `pre-mix` or `capture`, or several separated by blanks. The default is `post-mix capture`: once per device. Leave it alone unless the user asks for something that depends on the number of channels an application plays.

```
Stage: post-mix capture
```

### If, ElseIf, Else, EndIf

A condition on numbers or texts. Every one of the four needs its colon and every `If:` its `EndIf:`. Known values: `sampleRate`, `inputChannelCount`, `outputChannelCount`, `deviceName`, `connectionName`, `deviceGuid`, `stage`. A name that is misspelled has no value and makes the condition false without a message. `Device:` lines do not go inside.

```
If: sampleRate == 44100
Convolution: room44.wav
ElseIf: sampleRate == 48000 and outputChannelCount == 2
Convolution: room48.wav
Else:
Preamp: -3 dB
EndIf:
```

### Eval and expressions in backticks

`Eval: name = value` sets a variable for the lines below. An expression in backticks is replaced by its value in any line except `Device` and the four of `If`. Operators `+ - * / ^ == != < > <= >= and or`, functions such as `sin cos log10 ln exp sqrt abs min max`, constants `pi` and `e`.

```
Eval: target = 3
Preamp: `-target` dB
Filter: ON PK Fc 60 Hz Gain `target` dB Q 1
```
