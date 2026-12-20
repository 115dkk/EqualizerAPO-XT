# Processing options

Apart from the filters in `config.txt`, a few options decide how the engine processes audio. This page covers the options in three places:

* **Convolution processing options** and **CPU management options** in the Configuration Editor's **Settings** menu
* the **Troubleshooting options** of the Device Selector
* the Configuration Editor's **Troubleshooting** menu

Most of them are best left at their defaults. Look here when audio drops out, when a driver conflicts, or when you want to leave CPU time to another program.

## The four options in the Settings menu

<img src="skinshot_en_studio_dark_menu_convolutionoptions.png" width="330"> <img src="skinshot_en_studio_dark_menu_cpuoptions.png" width="330"><br><em>"Convolution processing options" and "CPU management options" under Settings</em>

The four options have this in common:

* **They apply to every device.** They are not set per device.
* **Changing one asks for administrator approval.** The value is stored where only an administrator may write. If you decline, nothing changes.
* **A change takes effect at once.** The engine reads the new value while audio plays; the audio service does not have to restart.
* **They are not stored in the configuration file.** Copying `config.txt` to another PC does not carry them over.

| Option | Default | When to change it |
| --- | --- | --- |
| Ignore silence in convolution | On | Turn it off to process an impulse response file exactly as it is, silent end included. |
| Multi-core convolution processing | On | Turn it off if it causes dropouts. |
| Adjust the minimum CPU speed while audio plays | On | Turn it off if the engine should not change a value of the Windows power plan. |
| Process audio on efficiency cores only | Off | Turn it on to leave the performance cores to other programs. |

### Ignore silence in convolution

Cuts the silent end off the impulse responses that `Convolution` and `MultiConvolution` load. The end counts as silent where it stays more than 140 dB below the file's peak.

Convolution computes over the whole length of an impulse response, and a silent stretch costs as much as sound does. A file with a long digital silence after the response therefore sounds the same and only uses more CPU. A 6.7-second BRIR with nothing after 1.8 seconds, for example, cost as much as 6.7 seconds of sound, and that alone caused dropouts.

Silence at the start is kept. It sets when the sound arrives, so the time alignment between channels does not change.

### Multi-core convolution processing

Spreads the work of `Convolution` and `MultiConvolution` over several CPU cores. Without it, one audio thread processes the convolution of every channel in turn, so many channels with long impulse responses load a single core.

* **The sound and the latency stay the same.** The output is bit-identical to single-core processing and no latency is added.
* **Small jobs are not split.** With a short impulse response or few channels, splitting costs more than it saves, and one core does the work as before.
* **It starts extra audio threads.** At most one fewer than the CPU's logical processors; they rest when there is nothing to do. On some PCs these threads may cause dropouts, which is why the option can be turned off.

On the developer's PC (a 2-second BRIR on 22 channel pairs, 48 kHz, blocks of 480 frames) the typical time per block fell by about 30%. Whether the longest block became shorter could not be confirmed, because that value varied widely from run to run.

### Adjust the minimum CPU speed while audio plays

**The symptom it is for.** CPU load is low, yet a heavy chain (long convolution, heavy VST plug-ins) drops out now and then.

**The cause.** Audio processing works for a moment every 10 ms or so and rests in between. Windows slows down a core that rests, and the core does not return to full speed the instant the next block arrives. Processing right after the core wakes takes about twice as long as processing back to back. The average leaves plenty of headroom, but one block that misses its deadline is a dropout.

**What it does.** Every two seconds the engine looks at the longest block and raises the "minimum processor state" of the Windows power plan, only as far as needed.

* When the longest block exceeds 50% of the time available, the value goes up one step (40, 60, 80, 100%); above 80% it goes straight to 100%.
* After 30 seconds with headroom, the engine tries one step lower.
* When audio stops, your value is put back.
* A light chain changes nothing, because its longest block stays under 50%.
* The value is not raised on battery.
* It never goes below the value you set yourself. If you change the value while the engine has it raised, your new value becomes the one it returns to.
* If a program ended abnormally before it could put the value back, the engine puts it back the next time it starts.

**Power.** The CPU draws more power while the value is raised. On the developer's PC (i5-12600KF, "Balanced" power plan), playing a heavy chain drew up to 2 W more at 60% and about 4 W more at 100%. A light chain, and no audio at all, showed no difference.

**Effect.** On the same PC, the time within which 99.9% of the blocks finished fell from 9.5 ms to 3.4 ms (with the value raised to 100%).

**Where it applies.** The APO inside the Windows audio service, the ASIO engine host (`EqualizerAPOHost.exe`) and the Voicemeeter client.

**Checking that it works.** With trace output (`EnableTrace`) on, the engine log records what this option does: `Processor minimum management: ready` once the engine is able to adjust the value, and a line such as `Processor minimum raised to 60%` when it raises it. A problem that keeps it from adjusting the value, such as an account that may not change the power plan, is recorded in a line containing `unavailable` with trace output off as well. How to turn trace output on, and where the APO's log is, is under [Log files](Documentation#log-files).

**Not verified.** The measurements come from one PC. The effect and the power draw on AMD CPUs and on other Intel generations have not been measured.

### Process audio on efficiency cores only

Keeps the engine's audio processing on the efficiency cores (E-cores). **It does not improve performance.** It is for the case where another program, a game or a renderer, should have the performance cores (P-cores) to itself.

* **Processing takes longer.** Efficiency cores are slower, so a heavy chain has less headroom. On the developer's PC, 99.9% of the blocks finished within 3.4 ms on performance cores and 5.3 ms on efficiency cores (both with the minimum speed raised to 100%). Turn it off if audio drops out.
* **Two other options follow it.** With it on, multi-core convolution uses the efficiency cores only, and the minimum CPU speed option adjusts the value of the efficiency cores instead of the performance cores.
* **On a CPU without separate performance and efficiency cores, the option is not in the menu.**

## The Device Selector's troubleshooting options

**Settings > APO settings** in the Configuration Editor runs the Device Selector. Click the name of one checked device, then expand **Troubleshooting options (only use in case of problems)** below the list. Unlike the four options above, these are set **per device** and apply when you press OK.

As the name says, change them only when there is a problem.

### Where and how the APO is installed

* **Install APO (Pre-mix / Post-mix):** Windows processes audio once per program (pre-mix) and once after all programs are mixed (post-mix). Normally the APO is installed in both. Some drivers disable their own features when they detect another APO; installing in one stage only can bring those features back in the other.
* **Use original APO (Pre-mix / Post-mix):** Keeps the effects that came with the sound card driver running next to Equalizer APO. Uncheck it if there is noise or unstable playback; the driver's effects are then gone. See [Original APOs and the Device Selector](Documentation#original-apos-and-the-device-selector).
* **Install mode (LFX/GFX, SFX/MFX, SFX/EFX):** The kinds of slot Windows offers an APO. Which one works depends on the driver. With **Automatically adjust install mode if problems with current mode are detected** checked, the Device Selector checks after installing that the APO really runs, and tries another mode if it does not.

### Stretches without sound

* **Allow silent buffer modification:** While a program sends silence, Windows tells the APO so, and the APO normally outputs nothing for that stretch. With this on, it does. Delayed audio and convolution tails need it to play out after playback stops. Some sound card drivers produce unwanted sounds with it, so it is off by default.

### Receiving audio another device sends

* **Send:** Plays what [`Send:`](Configuration-reference) lines in other devices' configurations hand to this device. So that it plays even when no program plays here, `EqualizerAPOHost` plays silence on this device from logon. Turning it on also allows silent buffer modification.
* **Resample received audio:** Converts received audio when the sending and the receiving device run at different sample rates. Without it, a sender at another sample rate is refused. While it converts it uses CPU and a little latency, and the result is no longer bit-identical to what was sent.

### Options of the ASIO entries

* **Use in ASIO apps:** Adds `<device> - <endpoint> (EQ APO XT)` to the ASIO driver list. A program that picks it uses the device in WASAPI exclusive mode with the EQ applied.
* **Remove the buffer, Wait time:** By default, waiting for the EQ adds one buffer of latency. Removing the buffer removes that latency; a buffer whose processing does not finish in time then passes without the EQ. The wait time sets how long to wait for processing.
* **Use 64-bit float samples:** Tells the program that all channels use 64-bit float, so a program that mixes in that format sends its audio without converting it. Turn it off if the program cannot use the device or the sound is wrong.
* **Allow resampling:** Keeps the device at its own sample rate and converts when a program plays at another. One configuration, convolution included, then serves every source rate. Conversion adds about 2.4 ms in each direction.
* **Inputs, Loop back the outputs:** Let a measurement program such as REW play through the EQ and record a microphone through one ASIO driver, or get back what it played as a timing reference.
* **Input buffering:** For an entry that records from another device than it plays to. The two devices run on slightly different clocks, and the entry normally drops or repeats a single sample now and then to keep them together. With this on it keeps more of the recording queued, starts the microphone at the same delay in every measurement by reading both devices' clocks, and resamples the recording continuously onto the playback device's clock. No sample is dropped or repeated, so a loopback timing reference (such as an EQ ASIO Loopback channel) works with two devices. The inputs reach the application about 50 ms later than without it. A microphone that gives no timestamps gets the previous behaviour after two seconds: the recording is left untouched for the length of a measurement (about 46 minutes at 18 ppm). Off by default.
* **EQ ASIO Loopback channels (Editor, Settings menu):** Adds up to eight outputs to every EQ APO XT ASIO entry that never reach the device and come back as inputs one buffer later: what is sent to `EQ ASIO Loopback Out 1` returns on `EQ ASIO Loopback In 1`, and so on. (**Loop back the outputs** in the Device Selector is a different option: its inputs copy the device's real outputs and are named after them, such as `Speakers Out 1 Loopback`.) Use one as a timing reference when every real output has a speaker on it. Reopen the driver in the program after changing the number. ASIO only: a loopback device for all of Windows would need a driver signed by Microsoft.
* **ASIO buffer (Editor, Troubleshooting menu):** The buffer size every EQ APO XT ASIO entry suggests to a program that does not choose one itself (REW is one). **Follow the device and the host** suggests the device's own size. A size the device cannot run is replaced by the nearest one it can. Reopen the driver in the program after changing it. Both ASIO settings are shown only when at least one EQ APO XT ASIO entry is installed.
* **Start the engine host automatically at boot, 32-bit host support:** Start the engine host at boot, and also register the driver entry where 32-bit programs look for it.

Behavior and measurements of each are under [ASIO and WASAPI exclusive mode](Documentation#asio-and-wasapi-exclusive-mode).

## The Configuration Editor's Troubleshooting menu

Use **Troubleshooting** to restart Windows audio or choose when to retry a plug-in after a crash.

* **Restart Windows audio service:** Asks, then restarts the Windows audio service. Sound stops for a few seconds. Use it when the audio engine has to load the APO afresh, for example when the engine still runs the previous version after an update.
* **Reload plug-ins that crashed while processing:** Off by default. A plug-in that crashes stays off until you change its settings, replace its file or restart the audio service. Turn this on to retry it whenever the configuration changes. Each crashed copy keeps its memory until the service restarts. Plug-ins that crash during startup are never retried with the same file and settings in that process. A plug-in that crashed before you turned this on also stays off until the audio service restarts.
* **Check for updates:** Checks for a new version now.
* **Report a problem:** Shows the repository's new-issue page in your browser. Please attach the logs from the locations given under [Log files](Documentation#log-files).

## See also

* [Documentation](Documentation): installation, first setup, troubleshooting
* [Interface and skins](Interface-and-skins): how the Configuration Editor's screen is built
* [Configuration reference](Configuration-reference): the syntax of `Convolution`, `MultiConvolution`, `Send` and the other commands
