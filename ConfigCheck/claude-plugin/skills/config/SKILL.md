---
name: config
description: Write, change, check or explain configurations for Equalizer APO and Equalizer APO XT (EQ APO, config.txt), the system-wide equalizer for Windows. Covers parametric and graphic EQ, preamp, channel routing, delay, crossovers, convolution, VST lines and per-device blocks. Use it for any request about Equalizer APO, also when the user pastes Room EQ Wizard or AutoEq filter text or asks for headphone, speaker or room correction to use with it.
---

# Equalizer APO XT configurations

A configuration is a text file of lines in the form `Command: parameters`. The engine is forgiving: it passes over most mistakes without a message and without effect, and a line that half works sounds wrong with no trace of why. Do not write this syntax from memory or by analogy with other equalizers. Use what is below and the command reference; a command that is in neither does not exist.

## Before you write

1. Run `"${CLAUDE_PLUGIN_ROOT}/programs/eqapo-xt.exe" info` (in PowerShell with `& ` in front). It prints the configuration folder and the devices on this computer.
2. Run `"${CLAUDE_PLUGIN_ROOT}/programs/eqapo-xt.exe" reference`. It prints every command that the installed version knows. If it cannot run here or says that the equalizer is not installed, read [reference.md](reference.md) instead, which describes the newest version, and tell the user that nothing was checked.
3. Read `config.txt` there and the files it includes. They are the user's setup; keep what you were not asked to change.
4. **Saving is applying.** The engine reloads `config.txt` and every included file the moment it is saved, while sound is playing. Never raise the level by surprise: put a negative `Preamp:` in front of filters that boost, at least as large as the highest total boost.

Put a new correction into a file of its own in the configuration folder and add one `Include:` line to `config.txt`. That is easy to switch off: the user puts `#` in front of the line.

## While you write

- A hook checks what Write and Edit are about to save with the engine itself. If it refuses a file that is playing, nothing was saved: correct the lines it names and save the whole change again. Make edits that belong together, such as `If:` and its `EndIf:`, in one save.
- After a shell command or a script wrote a configuration, run `"${CLAUDE_PLUGIN_ROOT}/programs/eqapo-xt.exe" check <file>` yourself. The hook sees only some of those.
- The check knows whether the engine does what the line says. It does not know whether that sounds good. Say what you changed and let the user listen.
- Save as UTF-8. In Windows PowerShell 5.1, `>` and `Out-File` write UTF-16, and the engine ignores such a file entirely.

## The rules that catch people out

| Do not write | Write | Why |
| --- | --- | --- |
| `preamp: -6 dB` | `Preamp: -6 dB` | Commands are case-sensitive |
| `Filter 1: PK Fc 100 Hz ...` | `Filter 1: ON PK Fc 100 Hz ...` | A filter needs `ON` in capitals |
| `Filter: ON PK Fc 1 kHz ...` | `Filter: ON PK Fc 1000 Hz ...` | Frequencies are in `Hz`, spelled that way |
| `Fc 62.125 Hz` | `Fc 62.13 Hz` | Three digits after the point are read as thousands: 62125 Hz |
| `Filter: ON LP Fc 80 Hz 24 dB` | two lines, `Q 0.5412` and `Q 1.3066` | A low or high pass is 12 dB per octave; stack them for more |
| `Copy: L=0.5*L + 0.5*R` | `Copy: L=0.5*L+0.5*R` | A blank ends the assignment |
| `Copy: L=0.5` | `Copy: L=0.5*L` | A number with a point is a constant (DC), and a whole number is a channel. Neither is a gain |
| `Channel: FL FR` | `Channel: L R` | Channel names are L R C LFE RL RR SL SR (list in the reference) |
| `Preamp: -6 dB # quiet` | `# quiet` on its own line | `#` only starts a comment at the start of a line |
| `EndIf` | `EndIf:` | Every command needs its colon |

`Channel:` and `Device:` stay in force until the next line of the same kind. End a block for one channel with `Channel: all`, and one for a device with `Device: all`. `Copy:`, `MultiConvolution:`, `Hilbert:`, `Send:`, `Dither:`, `SpatialObjects:` and `SubwooferRouting:` ignore `Channel:`.

## The usual shapes

Headphone or speaker correction:

```
# Boosts reach +5 dB, so the preamp makes room for them
Preamp: -5.5 dB
Filter 1: ON LSC Fc 105 Hz Gain 5.0 dB Q 0.70
Filter 2: ON PK Fc 2100 Hz Gain -3.2 dB Q 1.41
Filter 3: ON HSC Fc 9000 Hz Gain 2.0 dB Q 0.70
```

Different correction per channel:

```
Preamp: -3 dB
Channel: L
Filter: ON PK Fc 63 Hz Gain -6 dB Q 4
Channel: R
Filter: ON PK Fc 71 Hz Gain -4 dB Q 4
Channel: all
```

Only for one device. The words are looked for in the names that `info` prints:

```
Device: Headphones
Preamp: -4 dB
GraphicEQ: 25 4; 100 2; 1000 0; 8000 -2; 16000 0
Device: all
```

A subwoofer feed on a 2.1 or 5.1 device, 24 dB per octave (Linkwitz-Riley) at 80 Hz:

```
Copy: LFE=LFE+0.5*L+0.5*R
Channel: LFE
Filter: ON LPQ Fc 80 Hz Q 0.7071
Filter: ON LPQ Fc 80 Hz Q 0.7071
Channel: L R
Filter: ON HPQ Fc 80 Hz Q 0.7071
Filter: ON HPQ Fc 80 Hz Q 0.7071
Channel: all
```

Filter text exported by Room EQ Wizard or AutoEq can be saved as it is and included. The check covers it too: a frequency such as `62.125 Hz` in an export means 62125 Hz to the engine.

Look into the command reference before you use a command or a filter type that is not shown here.
