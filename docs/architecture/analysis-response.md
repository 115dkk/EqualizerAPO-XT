# The analysis response

How a configuration becomes the curve in the Editor's analysis dock, and why
the pieces are split where they are.

```
AnalysisThread            FilterEngine + FFTW, on a worker thread
        │  publishes shared_ptr<const AnalysisResponse>
        ▼
AnalysisResponse          complex bins, sample rate, stripped latency
        │  buildAnalysisCurve(response, request)
        ▼
AnalysisCurve             one value per pixel column, fitted range, ticks, labels
        │  buildCurveSegments(...) → QVector<QPolygonF>
        ▼
EqGraphView               geometry, cursor, hover; fills AnalysisGraphState
        │  ISkin::paintAnalysisGraph
        ▼
the active skin           every pixel
```

## Why the response is complex

The analyzer has always computed a complex spectrum. It used to convert it to
magnitude one step later and throw the phase away, which is why a configuration
that only shifts phase — an all-pass, a delay — drew as a straight line at 0 dB.

Keeping the complex numbers means one analysis answers all three readings.
Switching the graph between magnitude, phase and group delay re-derives the
curve from numbers already in hand: no `FilterEngine` run, no FFT, and nothing
that waits on the analysis thread.

## AnalysisResponse

`Editor/analysis/AnalysisResponse.h`. Qt-free, so the thread, the curve builder
and the tests can agree on one representation without dragging widgets into the
dependency.

It holds `fftSize / 2 + 1` bins, which is exactly what a real-to-complex
transform produces. It used to hold `fftSize`, and the publish step copied all
of them, so every run read the uninitialized half.

`latencyFrames` is the leading silence the analyzer stripped before
transforming. That strip is what makes a filter's own phase readable at all —
without it a configuration containing a convolution buries every filter under a
ramp thousands of turns deep. The bins therefore describe the configuration
with its bulk delay removed, and a view that wants the delay back reapplies the
linear phase this implies rather than asking for a second analysis.

## Plug-in lifecycle

The analysis worker still builds its own FilterEngine and performs negotiation,
state restoration, preparation and processing there. In the Editor process,
instance initialization and final destruction instead use the UI-thread runner
so analysis cannot bind a plug-in's message thread to the worker before its
panel opens. Retirements are queued; a later worker initialization follows them
in the same FIFO. No analysis request/result mutex is held across these calls.

AnalysisThread's destructor services the runner while waiting for the worker,
using its existing five-second deadline. This avoids waiting on a worker that
is itself waiting for UI initialization. The deadline cannot interrupt a
third-party initialization or destructor that hangs inside the UI drain.

## Publication

The thread builds the response outside the mutex — the copy out of the FFTW
buffer is unavoidable and the UI should not wait behind it — and publishes it as
a `shared_ptr<const>` under the lock. The object is never modified after
publication, so a reader takes a snapshot for the price of a refcount and can
drop the lock before building anything from it.

The pointer is never null. An unfinished or failed run publishes an empty
response rather than nothing, so the graph clears instead of keeping the
previous configuration's curve, and no caller needs a null check.

## ResponseCurveBuilder

`Editor/analysis/ResponseCurveBuilder.h`. Derives one metric.

Values are computed per bin first and interpolated per pixel column second.
That order is what makes phase and group delay possible at all: both are
defined across neighbouring bins, not at a single one, so neither can be
computed from a pixel's frequency alone.

**Magnitude** reproduces `GainCurveIterator`, the path it replaced, exactly — same
bracketing bins, same log-frequency parameter, same short circuit when both ends
are equal (which is how `-inf` used to survive), same `-120 dB` display floor.
A test runs both across all 905 pixel columns of the real graph width and
requires the same doubles, not a tolerance.

**Phase** is unwrapped. The raw argument sawtooths every half turn and a
2nd-order all-pass turns a full circle, so without unwrapping the one thing the
view exists to show would be shredded into stripes.

**Group delay** is differentiated from that same unwrapped series rather than
computed separately. That is what makes the two views agree about the base
delay: subtracting a linear phase adds exactly the latency to the derivative,
which is the relation the two modes are supposed to have.

### Holes

A bin whose magnitude falls below 1e-9 of the response's peak carries no phase
worth reading — what is left is the transform's own round-off, whose argument
wanders at random, and it is where an unguarded group delay explodes. Those bins
become holes. The curve breaks across them and the unwrap restarts on the far
side rather than carrying an offset it cannot know. Group delay goes missing one
bin wider than phase, because a difference taken across a hole measures the
hole.

A hole reaches the skins as a break between two entries of
`AnalysisGraphState::curves`. Joining them would claim the configuration passed
through readings it never had.

## What the skins are given

`AnalysisGraphState` carries finished strings, not numbers plus a unit: the two
ends of the value axis, a combined span, both ends of the frequency axis, and
the cursor readout. A skin prints them. The point is that adding a fourth
reading later does not mean editing five skins again.

`clipping` is only ever true for magnitude. A positive phase or a long group
delay is not a danger state.

`zeroVisible` says whether the metric's zero is inside the fitted range. The
older test — is `zeroY` inside `plotRect` — was always true, because the
value-to-y mapping clamps.

## Two parts of one picture

A skin's trace is the expensive part of the picture: several of the skins
stroke it more than once for a glow. Painting the whole picture on every
pointer move made the cursor readout trail the pointer by a tenth of a second
and more on a large, busy graph.

`AnalysisGraphState::layer` therefore names the part a call paints. `Resting`
is everything that is the same wherever the pointer is and whether or not it is
there. `Pointer` is the rest: the rule, the mark on the response, the readout,
and anything that only answers the pointer's presence. `All` is both in one
call, and `Resting` followed by `Pointer` must give the same pixels as `All`.

While the pointer is over the graph, `EqGraphView` keeps the resting part as an
image and paints the pointer part over it on each move. It makes the image in
its pointer handlers, not in the paint event, so an analysis result arriving
with no pointer over the graph still costs one drawing. The image is drawn
through `QWidget::render` of the parent, restricted to the graph: that gives it
the ground the window has under the graph and the painter a direct paint has
(the widget's font above all), which is what makes it equal to the direct
picture. It lies on whole device pixels with the painter's own transform, so a
fractional display scale changes nothing.

A pointer call receives no trace (`curves` is empty); the response's height
under the cursor is `curveYAtCursor`. The hover fade redraws the resting part
on every step, so a picture that takes more than a frame to draw lands on the
fade's end value in one drawing.

`Editor --analysis-pointer-test` compares the layered picture with the one-pass
picture byte for byte in every skin, at 1x, 1.5x and 2x, and counts the resting
drawings across 200 pointer moves.

## The frequency axis

20 Hz to 20 kHz, capped at Nyquist. Above Nyquist there is no response, and the
previous path held the last bin's value across the rest of the axis, drawing a
flat line the configuration never produced. Only visible below a 40 kHz sample
rate.

## What is not here

The graph shows the digital response of the EqualizerAPO configuration. It does
not measure speakers, headphones, the room, or a microphone.
