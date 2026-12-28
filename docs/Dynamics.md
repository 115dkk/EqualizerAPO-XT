# Compressor and Limiter

In the modern Editor, add **Compressor** and **Limiter** from **Basic filters**.
To use them in a text configuration, put these lines after the gain and EQ
they should control. Either line works on its own.

```text
Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms
Limiter: Ceiling -3 dB Release 70 ms
```

Both commands follow the current channel selection. The largest absolute
sample across those channels drives a shared gain, so a peak on the left
also lowers the right by the same factor. Each filter has its own detector.
Neither filter buffers samples or adds lookahead.

Only the threshold or ceiling is required. These shorter lines produce
the same settings as the examples above.

```text
Compressor: Threshold -16 dB
Limiter: Ceiling -3 dB
```

Write the level first, then add any optional fields in any order, once each.
Units are case-insensitive. Both decimal points and decimal commas work.
Positive dB levels are valid in the floating-point chain. For example, a
limiter can precede a negative preamp that brings the signal below full scale.
Use finite values. The level must convert to a finite, positive linear gain.

## Compressor

The ratio must be at least 1 and defaults to 3.
At 3:1 a steady level 12 dB above threshold settles 4 dB above it.
There is no automatic makeup gain. Attack (default 3 ms) controls how quickly
the detector follows a rising peak. Set it to zero for an immediate response.
A nonzero attack lets short peaks through.

## Limiter

The detector rises immediately when the signal exceeds the ceiling.
Place this filter last if subsequent gain or mixing would exceed the ceiling.
It limits sample peaks. Inter-sample peaks and clipping earlier in the
signal chain are outside its scope.

## Timing

Release controls how quickly the detector falls after a peak. It defaults
to 120 ms for the compressor and 70 ms for the limiter. Both attack and
release accept nonnegative times, including fractions of a millisecond.
Zero means an immediate response. Positive times are one-pole time constants on linear
amplitude. The detector covers about 63% of a step in one time constant.
Very short release times can distort low frequencies.
