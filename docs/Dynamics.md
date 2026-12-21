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

## Compressor

The threshold runs from −96 to 0 dBFS. The ratio runs from 1 to 100.
At 3:1 a steady level 12 dB above threshold settles 4 dB above it.
There is no automatic makeup gain. Attack (0–1000 ms) controls how quickly
the detector follows a rising peak. Set it to zero for an immediate response.
A nonzero attack lets short peaks through.

## Limiter

Set the ceiling between −96 and 0 dBFS. The detector rises immediately.
Place this filter last if subsequent gain or mixing would exceed the ceiling.
It limits sample peaks. Inter-sample peaks and clipping earlier in the
signal chain are outside its scope.

For both commands, release (1–5000 ms) controls how quickly the detector
falls after a peak. Attack and release are one-pole time constants on linear
amplitude. The detector covers about 63% of a step in one time constant.
Very short release times can distort low frequencies. Use the parameter
order and units shown above.
