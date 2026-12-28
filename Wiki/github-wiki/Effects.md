# Effects

What each card in the Effects section does to the sound. If you have been using one because it seemed to sound good, without knowing what it is, start with this table.

<img src="skinshot_en_studio_dark_picker_effects.png" width="330"><br><em>The Effects section when adding a filter</em>

| Card | What it does | Try it when |
| --- | --- | --- |
| [Contour](#contour) | Lowers the mids and lifts the very highest frequencies. | voices and instruments crowd the front and it sounds congested |
| [Bass shape](#bass-shape) | Boosts the low end. | there is not enough bass |
| [Treble lift](#treble-lift) | Raises everything above a chosen frequency. | the sound is dark or muffled |
| [Harmonics](#harmonics) | Creates high frequencies that were not there and mixes them in. | there is little treble left to raise |
| [Stereo width](#stereo-width) | Increases or reduces the difference between left and right. | the image is too narrow or too wide |
| [Compressor](#compressor) | Turns loud passages down. | the difference between quiet and loud is too large, as in films at night |
| [Limiter](#limiter) | Keeps every peak below a level you set. | something you added pushes the sound past full scale |
| [Velvet decorrelator](#velvet-decorrelator) | Scatters each channel over a short time, differently for each one. | several speakers play the same sound and it collapses to a point |

## How is this different from an equalizer?

An **equalizer** changes the level of frequencies that are already in the sound. Raising 100 Hz by 3 dB makes what is near 100 Hz louder. It creates nothing new, moves nothing from left to right, and treats loud and quiet sounds alike. You decide which frequencies change and by how much, which is why an equalizer is the right tool for correcting speakers or headphones from a measurement.

An **effect** gives you one fixed result on one or two knobs. How far it goes beyond an equalizer depends on the card.

| Card | Could an equalizer do the same? |
| --- | --- |
| Contour, Bass shape, Treble lift | Nearly. These three also change the level of frequencies. Their curves are ready-made, so you turn one Amount knob instead of fitting several filters. |
| Harmonics | No. It creates frequencies the sound did not have, and louder sound gets more of them. |
| Stereo width | No. It compares left and right and changes their difference. An equalizer handles each channel on its own. |
| Compressor, Limiter | No. They follow how loud the sound is from moment to moment. An equalizer changes quiet and loud alike. |
| Velvet decorrelator | No. It spreads the sound over many moments in time. |

So effects are for taste, not for correction. If accuracy is the goal, correct with the equalizer first and then add only as much effect as you want.

## Before you switch one on

**Louder usually seems better.** Bass shape and Treble lift make the sound louder. If it seems improved, you cannot tell whether you like the tone or just the extra level. To compare fairly:

1. Add the effect and set it as you like.
2. Add a Preamp card above it and lower it until the loudness is close to what you hear with the effect off.
3. Switch the Preamp and the effect off and on together, and listen to the same passage several times.
4. If you hear no difference, or prefer it off, you can delete the effect.

**If the sound distorts, lower the preamp.** What an effect adds can push the sound past full scale. Bass shape adds the most.

**Add one at a time.** Contour, Treble lift and Harmonics all add treble. With all three on, it is hard to tell which one is making it harsh.

**Cards run from top to bottom.** An effect receives the sound as the cards above left it. Harmonics, Compressor and Limiter are the most sensitive to order: what they do depends on how loud their input is, so changing a Preamp above them changes the effect. A limiter belongs at the very end.

## Contour

<img src="skinshot_en_studio_dark_effect_contour_normal.png" width="640">

Lowers a wide range of mids and lifts the very highest frequencies. Voices and instruments step back, and both ends of the range stand out by comparison. It is the kind of change headphone users call V-shaped. It does not really boost the bass; the bass is only lowered less than the mids.

<img src="Effect-contour-en.png" width="640"><br><em>Change by Amount, at 3500 Hz</em>

* **Amount** sets how far the mids go down and the highs go up. Near 2 kHz it is about 2 dB down at 50% and 5 dB at 100%.
* **Frequency** is where the highs begin to rise. The lower it is, the brighter the sound.

It does not suit videos or calls where speech has to be clear, because it lowers a range that matters for speech.

Configuration line: `Contour: Amount=50% Frequency=3500Hz`

## Bass shape

<img src="skinshot_en_studio_dark_effect_bassshape_normal.png" width="640">

Boosts the low end, in one of two ways.

* **Deep** raises the range around 50 Hz and leaves almost everything above 200 Hz alone. The lowest notes get bigger.
* **Punch** raises less, but reaches into the low mids. Bass and drums get more body.

<img src="Effect-bass-en.png" width="640"><br><em>Change by Mode and Amount</em>

A small turn goes a long way here. The peak of Deep is about 7 dB at 30%, 12 dB at 50% and 23 dB at 100%. Unless you lower the [Preamp](Configuration-reference#preamp) to match, music with strong bass will distort. Small speakers and laptops can hardly play 50 Hz at all, so a high Deep setting strains them without much audible bass.

**Compression** keeps heavy notes from sticking out. While the bass is loud it turns down what this card added, and only that: the bass that was in the recording and everything above it stay as they are. Soft bass still gets the whole boost. With Deep at 50%, a soft 50 Hz tone (-40 dBFS) comes out about 12 dB louder at any setting up to 50%, and a loud one (-10 dBFS) about 12 dB louder at 0%, 5 dB at 50% and hardly at all at 100%. Turn it up when one bass line booms over the rest of a song. The analysis graph shows the boost that soft bass gets.

Configuration line: `BassShape: Mode=Deep Amount=30%` (or `Mode=Punch`), with `Compression=40%` for the compressor

## Treble lift

<img src="skinshot_en_studio_dark_effect_treblelift_normal.png" width="640">

Raises the sound above the chosen frequency and dips a little just below it. High sounds such as cymbals, breath and the scrape of strings stand out.

<img src="Effect-treble-en.png" width="640"><br><em>Change by Amount, at 8000 Hz</em>

* **Amount** sets how much it raises: about 3 dB at 30% and 8 dB at 100%.
* **Frequency** is where the rise begins. Lower values raise a wider range and easily make "s" and "ts" sounds sharp.

If the recording has almost no treble, as with low-bitrate files, there is nothing to raise. Try Harmonics instead.

Configuration line: `TrebleLift: Amount=30% Frequency=8000Hz`

## Harmonics

<img src="skinshot_en_studio_dark_effect_harmonics_normal.png" width="640">

A harmonic is a sound at a whole multiple of another sound's frequency. This effect makes even harmonics (twice, four times and so on) from the sound and mixes them in. A 4 kHz tone, for example, gains a new one at 8 kHz. Treble lift raises what is there; Harmonics creates what is not. Effects like this are often called exciters.

* **Amount** is how loud the added harmonics are.
* **Drive** is the level going into the part that makes them. Raising it brings harmonics out of quieter passages.
* **From** limits the source to the sound above that frequency. Lower values bring harmonics down into the mids, and 0 Hz uses the whole signal.

The original sound passes through unchanged and only the harmonics are added. They were not in the recording, though, so strictly speaking they are distortion. If you want to stay faithful to the recording, leave this one out.

It does not appear in the analysis graph. The graph shows how much the level changes at each frequency, and newly created sound cannot be shown that way.

Configuration line: `Harmonics: Amount=30% Drive=0dB From=3000Hz`

## Stereo width

<img src="skinshot_en_studio_dark_effect_stereowidth_normal.png" width="640">

Increases or reduces the difference between left and right. Vocals and kick drums are usually identical on both sides and stay as they are; instruments placed to one side and reverberation change.

* **Width** changes nothing at 100%. 0% is mono, and more than 100% is wider.
* **Above** limits the change to frequencies above that value. Around 150 Hz, the bass stays centred and the rest widens. 0 Hz applies it to everything.

Too much width leaves the centre hollow. A mono recording does not change at all, because there is no difference to increase. If hard-panned stereo is tiring on headphones, try less than 100%.

This one does not appear in the analysis graph either, because the analysis feeds both sides the same sound.

Configuration line: `StereoWidth: Width=130% Above=0Hz`

## Compressor

<img src="skinshot_en_studio_dark_effect_compressor_normal.png" width="640">

Turns the sound down while it is loud and leaves it alone while it is quiet, so the two come closer together. In a film at night you can then turn the volume up until speech is clear without the explosions becoming too loud.

* **Threshold** is where it begins. Louder sound is turned down, quieter sound is not touched.
* **Ratio** is how strongly. At 3 : 1, a sound 12 dB over the threshold comes out 4 dB over it.
* **Attack** is how fast it reacts. A short attack also softens drum hits; a longer one lets them through.
* **Release** is how fast the level comes back. If you hear the background swell after every loud sound, make it longer.

The result is quieter than before. If you want the loudness back, add a Preamp card below it, and a Limiter below that.

All selected channels are turned down together, so the position of instruments does not move. It does not appear in the analysis graph, because its effect depends on how loud the sound is.

Configuration line: `Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms`

## Limiter

<img src="skinshot_en_studio_dark_effect_limiter_normal.png" width="640">

Lets no peak go over the level you set. Put it at the very end when an equalizer, a Preamp or an effect raises the sound and it sometimes distorts.

* **Ceiling** is the level no sample goes over. -1 dB is a common choice.
* **Release** is how fast the level comes back after a peak.

It works best when it only has to catch single peaks. If it is busy all the time, the sound becomes flat and rough; lower the Preamp instead. It cannot repair distortion that is already in the sound it receives. It does not appear in the analysis graph either.

Configuration line: `Limiter: Ceiling -3 dB Release 70 ms`

## Velvet decorrelator

<img src="skinshot_en_studio_dark_velvet_dynamic_normal.png" width="640">

When several speakers play exactly the same sound, it collapses to a single point. This effect scatters each channel within a very short time (about 28 ms by default), differently for each channel, and loosens that point. The name comes from velvet noise, a signal made of sparse pulses. No noise is mixed into the sound.

* **Amount** is the balance between the original and the scattered sound. At 100% you hear only the scattered sound.
* **Time spread** is how long the scattering lasts. Longer values spread more but soften attacks.
* **Mode**: with Dynamic, the pattern changes gradually at every Evolution interval; with Static it stays the same.

It suits rear or height speakers when stereo is spread to more channels. At 100% on the two front channels you listen to music with, it blurs the position of instruments.

The configuration line is described under [Velvet in the Configuration reference](Configuration-reference#velvet).

## First settings to try

If in doubt, pick one effect and start with an Amount of 10 to 20%. An effect that is striking the moment you switch it on is often too much for long listening. To use several in a row, this is a reasonable start:

```
Preamp: -6 dB
BassShape: Mode=Deep Amount=20%
Harmonics: Amount=15% Drive=0dB From=3000Hz
StereoWidth: Width=115% Above=150Hz
```

The format of each setting and the rules for choosing channels are in the [Configuration reference](Configuration-reference#contour-bassshape-treblelift-harmonics-and-stereowidth).

## Credits

The compressor and the limiter were written by [xing-cg](https://github.com/xing-cg). Contour, Bass shape, Treble lift, Harmonics and Stereo width are derived from [DDALKKAK EQ](https://github.com/tetomikubobim/DDALKKAK-EQ_Customization_AutoEQ_Tool) by tetomikubobim and are distributed under GPL version 3 or later.
