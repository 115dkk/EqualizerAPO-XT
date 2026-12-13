# Benchmark

EQ APO XT Benchmark answers one question: **does this configuration play on this device without dropouts?** It processes the configuration at the pace of real playback and shows how long each buffer took.

Look here when audio drops out and you want to know whether the configuration is the cause, or before you add a long convolution or a heavy VST plug-in to a configuration you use every day.

<img src="benchshot_en_bench_studio_dark_passed.png" width="700"><br><em>A configuration that plays without dropouts</em>

## Opening it

In the Configuration Editor choose **Troubleshooting > Open benchmark**. The window opens with the configuration you have open and the device chosen in the Editor's analysis panel, and starts measuring at once.

* **The configuration is measured as it is saved.** The Editor offers to save unsaved changes first.
* **Nothing plays.** The benchmark processes a test signal by itself; the device stays silent and whatever you are listening to is not touched.
* **The device sets the conditions.** The sample rate, the channel count and the buffer size are the device's own, shown under the configuration's name.

## Reading the result

The panel at the top is the verdict.

| Verdict | What it means | What to do |
| --- | --- | --- |
| This configuration plays without dropouts | Every buffer was processed well within its time. | Nothing. |
| It plays, with little time to spare | The slowest buffer took more than 80% of its time. Another program taking CPU time at the wrong moment is enough for a dropout. | Make the configuration lighter if you hear dropouts. |
| The sound drops out | At least one buffer took longer than its time. Each such buffer is a dropout in real playback. | Remove the filters that take long to process, or replace them with lighter ones. With an ASIO device, a larger buffer in the application also helps. |
| It plays without dropouts, but the output clips | Samples went over full scale. Clipping is also reported inside the two verdicts above when it happens with them. | Lower the preamp by the amount the panel names. |

<img src="benchshot_en_bench_studio_dark_dropouts.png" width="700"><br><em>A configuration that drops out: the chart shows which buffers went over the limit</em>

The chart shows the slowest buffer of each tenth of a second against the limit, the time one buffer may take. A device that asks for buffers of 480 samples at 48000 Hz gives each buffer 10 ms.

The six values under the chart:

| Value | Meaning |
| --- | --- |
| Average time | The mean time one buffer took. |
| Slowest time | The longest time one buffer took. This is the value that decides dropouts. |
| CPU, one core | The share of one CPU core the processing used. |
| Peak memory | The most memory the benchmark held during the run. |
| Delay | The latency the configuration adds, in milliseconds and samples. |
| Peak output | The loudest output sample. Above 0 dB the output clips. |

### Lines left out

When the engine cannot use a line (a `Convolution` whose file is missing, a mistyped parameter), real playback leaves that line out, and so does the measurement. The panel lists those lines by file and line number, with the lines themselves, so the verdict is not taken for the whole configuration.

<img src="benchshot_en_bench_studio_dark_skipped.png" width="700"><br><em>Lines the engine could not use</em>

## Conditions

**Conditions** at the bottom unfolds three choices.

| Choice | Default | Meaning |
| --- | --- | --- |
| Length | 30 seconds | How much audio is measured: 10, 30, 60 or 300 seconds. A dropout that happens once a minute needs a longer run to show. |
| Buffer | As the device asks | Only for ASIO devices, where the application chooses the buffer. Choose the size your application uses. |
| Impulse response up to | 10 seconds | The longest impulse response **Save impulse response** writes: 5, 10, 30 or 60 seconds. |

<img src="benchshot_en_bench_studio_dark_conditions.png" width="700"><br><em>Conditions unfolded</em>

## Saving the configuration as an impulse response

**Save impulse response...** measures what the whole configuration does to an impulse and writes it as a 32-bit float WAV, with a small configuration file of the same name beside it. A configuration that holds `Include: <that file>` and not the original filters plays the saved response with `Convolution`. Added to the configuration that was measured, it would apply everything twice.

* **What it reproduces.** Filters that treat every sample the same way: equalizer bands, delay, gain, channel routing, convolution. A configuration that mixes channels is saved as one response per input and output pair and played back with `MultiConvolution`.
* **What it cannot reproduce.** Processing that depends on the signal, such as a compressor or a limiter in a VST plug-in, or dither. The saved response is what such a filter did to one impulse.
* **The response is cut at the limit.** When sound remains after the limit under Conditions, the panel says so; raise the limit and save again.
* **Disk space.** While it measures, the benchmark writes the response to a temporary file in the folder you chose and removes it when it is done. Many channels with a long limit need several gigabytes for that time; when the drive runs short, nothing is saved and the temporary files are removed.

## Saving a record

**Save record...** writes the finished run as a JSON file: the configuration, the device, the conditions, the verdict, the six values and the lines left out. Attach it to a problem report, or keep it to compare with a later run.

## What it does not tell you

* **It measures this PC as it is now.** Another program using the CPU during the run shows up in the result, and a run on a quiet PC does not promise the same on a busy one.
* **It is not the audio service.** Real playback runs inside the Windows audio service with its own priority. The benchmark uses the same engine and the same CPU options, but a verdict near the limit can differ.
* **On a device with XT in both stages**, lines under `Stage: pre-mix` are not part of the measured cost.

## For AI agents

`BenchmarkApp.exe --mcp` runs the benchmark as a [Model Context Protocol](https://modelcontextprotocol.io) server over standard input and output. It opens no window; an agent such as Claude Code or Claude Desktop starts it and calls its tools.

It has to be registered with the agent once. `BenchmarkApp.exe` prints what to register, with its own path filled in:

* **Claude Code.** In the installation folder, run this in PowerShell, then run the command it prints and start a new session:

  ```powershell
  .\BenchmarkApp.exe --mcp-command | Out-String
  ```

  Or ask the agent to do it: "Find Equalizer APO's installation folder (`InstallPath` under `HKLM\SOFTWARE\EqualizerAPO`), run `BenchmarkApp.exe --mcp-command` there and run the command it prints."
* **A client that reads an `mcpServers` block** (Claude Desktop and others). Paste what `BenchmarkApp.exe --mcp-config | Out-String` prints into the client's configuration file. It looks like this:

  ```json
  {
    "mcpServers": {
      "eqapo-benchmark": {
        "command": "C:\\path\\to\\BenchmarkApp.exe",
        "args": ["--mcp"]
      }
    }
  }
  ```

A chat in a web browser cannot start a program on your PC, so it cannot use the benchmark.

| Tool | What it does |
| --- | --- |
| `list_devices` | Lists playback and recording devices with their GUID, kind, and whether XT processes them. Voicemeeter strips have no GUID and are not listed. |
| `measure` | Measures a configuration and answers with the record **Save record** writes. `config` and `device` default to the installed `config.txt` and the default playback device; `format` (sample rate, channels, buffer frames) measures without a device; `seconds` is 1 to 300, 10 by default. |
| `save_impulse_response` | Saves the configuration's impulse response to `wavPath`, with the file to `Include`. `maxSeconds` is 1 to 60, 10 by default. The file name may not contain `%` or a backtick. |

One measurement runs at a time and takes as long as the seconds asked for. A cancelled measurement stops at the next buffer.

The console program `Benchmark.exe` in the installation folder is unchanged; scripts that use it keep working.
