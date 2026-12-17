<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="en">
<context>
    <name>DeviceSelector</name>
    <message>
        <source>Multi-core convolution processing</source>
        <translation type="vanished">Multi-core convolution processing</translation>
    </message>
    <message>
        <source>Spreads the work of Convolution and MultiConvolution over several CPU cores, so long impulse responses on many channels no longer load a single core. The sound and the latency stay the same.

It is optional because it starts extra audio threads. Turn it off if it causes dropouts on your system. Applies to every device.</source>
        <translation type="vanished">Spreads the work of Convolution and MultiConvolution over several CPU cores, so long impulse responses on many channels no longer load a single core. The sound and the latency stay the same.

It is optional because it starts extra audio threads. Turn it off if it causes dropouts on your system. Applies to every device.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="+184"/>
        <source>Resample received audio</source>
        <translation>Resample received audio</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Converts audio that Send: lines in other endpoints&apos; configurations hand to this endpoint when their sample rate differs from this endpoint&apos;s, and keeps the two clocks aligned. Without it, a sender at another sample rate is refused. At equal sample rates nothing changes.

It is optional because while it converts it uses CPU and a little latency, and the result is no longer bit-identical to what was sent.</source>
        <translation>Converts audio that Send: lines in other endpoints&apos; configurations hand to this endpoint when their sample rate differs from this endpoint&apos;s, and keeps the two clocks aligned. Without it, a sender at another sample rate is refused. At equal sample rates nothing changes.

It is optional because while it converts it uses CPU and a little latency, and the result is no longer bit-identical to what was sent.</translation>
    </message>
    <message>
        <source>Ignore silence in convolution</source>
        <translation type="vanished">Ignore silence in convolution</translation>
    </message>
    <message>
        <source>Cuts the silent end off impulse responses that Convolution and MultiConvolution load. A long silent tail costs as much processing as sound does and can cause dropouts. Applies to every device.</source>
        <translation type="vanished">Cuts the silent end off impulse responses that Convolution and MultiConvolution load. A long silent tail costs as much processing as sound does and can cause dropouts. Applies to every device.</translation>
    </message>
    <message>
        <location line="-117"/>
        <location line="+44"/>
        <source>Playback devices</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-39"/>
        <location line="+43"/>
        <source>Capture devices</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-35"/>
        <location line="+17"/>
        <source>Error while accessing the registry</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-5"/>
        <location line="+523"/>
        <source>Info</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-523"/>
        <source>A registry value that is required for the operation of Equalizer APO was not set correctly. This might have been caused by a driver installation or uninstallation. The value has been corrected. A reboot may be required so that the changes can take effect.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+6"/>
        <source>The registry repair did not finish. Reinstall Equalizer APO or see DeviceSelector.log for details.</source>
        <translation>The registry repair did not finish. Reinstall Equalizer APO or see DeviceSelector.log for details.</translation>
    </message>
    <message>
        <location line="+62"/>
        <source>OK</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+648"/>
        <source>Cancel</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <source>Undoing the change did not finish either, so this device may be left partly changed. Reboot before trying again, and see the log for details.</source>
        <translation type="vanished">Undoing the change did not finish either, so this device may be left partly changed. Reboot before trying again, and see the log for details.</translation>
    </message>
    <message>
        <source>The device was left as it was before.</source>
        <translation type="vanished">The device was left as it was before.</translation>
    </message>
    <message>
        <source>Details are in %1.</source>
        <translation type="vanished">Details are in %1.</translation>
    </message>
    <message>
        <location line="-454"/>
        <source>None (playback only)</source>
        <translation>None (playback only)</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>A recording device that is not connected</source>
        <translation>A recording device that is not connected</translation>
    </message>
    <message>
        <location line="+215"/>
        <source>Upgrades available</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+0"/>
        <source>The APO installation of some devices should be upgraded. Do you really want to cancel?</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+24"/>
        <source>This dialog can be reopened anytime by launching Device Selector from the start menu.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Reboot</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+0"/>
        <source>To apply the changes, Windows should be rebooted. Reboot now?</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+193"/>
        <source>Close</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+196"/>
        <source>APO will be installed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>APO will be uninstalled</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>APO will be upgraded</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>APO installation will be changed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Audio enhancements will be enabled</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>APO is already installed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+0"/>
        <source>APO can be installed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Voicemeeter was uninstalled</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Default device</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Disabled</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Unplugged</source>
        <translation type="unfinished"></translation>
    </message>
</context>
<context>
    <name>DeviceSelectorClass</name>
    <message>
        <location filename="../DeviceSelector.ui" line="+177"/>
        <source>Use in ASIO apps</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-3"/>
        <source>Adds `&lt;device&gt; - &lt;endpoint&gt; (EQ APO XT)` to the ASIO driver list. An application that picks it opens this device in WASAPI exclusive mode with the EQ applied.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-132"/>
        <source>Please select exactly one activated device by clicking on its name</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+14"/>
        <location line="+30"/>
        <source>Install APO</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-23"/>
        <location line="+81"/>
        <source>Use original APO</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-68"/>
        <source>Pre-mix:</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+39"/>
        <source>Post-mix:</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Install as LFX/GFX</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Install as SFX/MFX</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Install as SFX/EFX</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Automatically adjust install mode if problems with current mode are detected</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Auto:</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Allows to change silent input buffers to audible output buffers, so that delayed audio can be played.
On a playback device, the device also keeps running after playback stops, until delayed audio and tails have played out.

CAUTION: Some sound card drivers can produce unwanted sounds when this is enabled.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Allow silent buffer modification</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+17"/>
        <source>Plays what Send: lines in other endpoints&apos; configurations hand to this endpoint, even when no program plays here. EqualizerAPOHost keeps a silent stream open on it from logon, and silent buffer modification is turned on with it.</source>
        <translation>Plays what Send: lines in other endpoints&apos; configurations hand to this endpoint, even when no program plays here. EqualizerAPOHost keeps a silent stream open on it from logon, and silent buffer modification is turned on with it.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Send</source>
        <translation>Send</translation>
    </message>
    <message>
        <location line="+28"/>
        <source>Removing the buffer reduces latency. But when processing occasionally does not finish in time, sound without the EQ applied may come out for a moment. Applies to both input and output.</source>
        <translation>Removing the buffer reduces latency. But when processing occasionally does not finish in time, sound without the EQ applied may come out for a moment. Applies to both input and output.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Remove the buffer</source>
        <translation>Remove the buffer</translation>
    </message>
    <message>
        <location line="+23"/>
        <location line="+10"/>
        <source>Sets how long to wait for processing once the buffer is removed. The longer the wait, the less sound without the EQ, but the more latency.</source>
        <translation>Sets how long to wait for processing once the buffer is removed. The longer the wait, the less sound without the EQ, but the more latency.</translation>
    </message>
    <message>
        <location line="-7"/>
        <source>Wait time:</source>
        <translation>Wait time:</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Up to a quarter of the buffer</source>
        <translation>Up to a quarter of the buffer</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Up to half of the buffer</source>
        <translation>Up to half of the buffer</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Up to three quarters of the buffer</source>
        <translation>Up to three quarters of the buffer</translation>
    </message>
    <message>
        <location line="+28"/>
        <source>Unchecked, the first application that opens the driver starts the host, and it leaves a minute after the last one closes it.</source>
        <translation>Unchecked, the first application that opens the driver starts the host, and it leaves a minute after the last one closes it.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Start the engine host automatically at boot</source>
        <translation>Start the engine host automatically at boot</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Also registers the driver entry where 32-bit applications look for it. Unavailable when this build ships no 32-bit wrapper.</source>
        <translation>Also registers the driver entry where 32-bit applications look for it. Unavailable when this build ships no 32-bit wrapper.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>32-bit host support</source>
        <translation>32-bit host support</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Tells the application that all channels use 64-bit float, so an application that mixes in that format can send its audio without converting it first. The device keeps its own format; the conversion happens after the EQ. If the application cannot open the device or the sound is wrong, turn this off.</source>
        <translation>Tells the application that all channels use 64-bit float, so an application that mixes in that format can send its audio without converting it first. The device keeps its own format; the conversion happens after the EQ. If the application cannot open the device or the sound is wrong, turn this off.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Use 64-bit float samples</source>
        <translation>Use 64-bit float samples</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Keeps the device at the sample rate it is set to (in the driver&apos;s control panel, or Windows&apos; default format for an endpoint) and converts the application&apos;s audio when it plays at another rate. One configuration then serves every source rate, convolution included. Conversion adds about 2.4 ms in each direction, and on input one more buffer. At the device&apos;s own rate nothing is converted.</source>
        <translation>Keeps the device at the sample rate it is set to (in the driver&apos;s control panel, or Windows&apos; default format for an endpoint) and converts the application&apos;s audio when it plays at another rate. One configuration then serves every source rate, convolution included. Conversion adds about 2.4 ms in each direction, and on input one more buffer. At the device&apos;s own rate nothing is converted.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Allow resampling</source>
        <translation>Allow resampling</translation>
    </message>
    <message>
        <location line="+40"/>
        <location line="+13"/>
        <source>Offers a recording device&apos;s channels as this entry&apos;s inputs, so a measurement program such as REW plays through the EQ and records a microphone through one ASIO driver. The recording device may be another device: when its clock runs slightly fast or slow, a single sample is dropped or repeated now and then. Its audio reaches the application without the EQ.</source>
        <translation>Offers a recording device&apos;s channels as this entry&apos;s inputs, so a measurement program such as REW plays through the EQ and records a microphone through one ASIO driver. The recording device may be another device: when its clock runs slightly fast or slow, a single sample is dropped or repeated now and then. Its audio reaches the application without the EQ.</translation>
    </message>
    <message>
        <location line="-10"/>
        <source>Inputs:</source>
        <translation>Inputs:</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Keeps 50 ms more of the recording device&apos;s audio waiting and, inside that reserve, leaves the difference between the two devices&apos; clocks uncorrected, so no sample is dropped or repeated during a measurement. The inputs arrive up to 100 ms later.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Input buffering</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+28"/>
        <source>Adds one input per output that carries what the output played, one buffer later, so a measurement program such as REW can use it as a timing reference. The choice beside it sets which signal comes back. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation>Adds one input per output that carries what the output played, one buffer later, so a measurement program such as REW can use it as a timing reference. The choice beside it sets which signal comes back. While the entry converts the sample rate, the after-the-EQ inputs are silent.</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Loop back the outputs</source>
        <translation>Loop back the outputs</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Before the EQ: the application&apos;s own output, sample for sample. After the EQ: what the device was given, the configuration&apos;s processing included. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation>Before the EQ: the application&apos;s own output, sample for sample. After the EQ: what the device was given, the configuration&apos;s processing included. While the entry converts the sample rate, the after-the-EQ inputs are silent.</translation>
    </message>
    <message>
        <source>Adds one input per output that carries what was played, one buffer later, so a measurement program such as REW can use it as a timing reference. Before the EQ: the application&apos;s own output. After the EQ: what the device was given. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation type="vanished">Adds one input per output that carries what was played, one buffer later, so a measurement program such as REW can use it as a timing reference. Before the EQ: the application&apos;s own output. After the EQ: what the device was given. While the entry converts the sample rate, the after-the-EQ inputs are silent.</translation>
    </message>
    <message>
        <source>Loopback inputs:</source>
        <translation type="vanished">Loopback inputs:</translation>
    </message>
    <message>
        <source>None</source>
        <translation type="vanished">None</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Before the EQ</source>
        <translation>Before the EQ</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>After the EQ</source>
        <translation>After the EQ</translation>
    </message>
    <message>
        <location line="+62"/>
        <source>Please select the devices for which Equalizer APO is to be installed:</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Copy Device command to clipboard</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="-875"/>
        <source>Troubleshooting options (only use in case of problems)</source>
        <translation type="unfinished"></translation>
    </message>
</context>
<context>
    <name>DeviceTestThread</name>
    <message>
        <location filename="../DeviceTestThread.cpp" line="+143"/>
        <source>Could not initialize COM for device testing.</source>
        <translation>Could not initialize COM for device testing.</translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+2"/>
        <source>COM initialization failed (0x%1).</source>
        <translation>COM initialization failed (0x%1).</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Restarting audio service...</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+50"/>
        <source>Restart failed.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-47"/>
        <source>Checking APO installation...</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+45"/>
        <source>Could not prepare the device test.</source>
        <translation>Could not prepare the device test.</translation>
    </message>
    <message>
        <location line="-6"/>
        <location line="+4"/>
        <source>Could not remove the device test registration: %1</source>
        <translation>Could not remove the device test registration: %1</translation>
    </message>
    <message>
        <location line="-33"/>
        <source>Received unknown device GUID %1.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+3"/>
        <location filename="../DeviceTestView.cpp" line="+517"/>
        <source>Check failed for %n device(s).</source>
        <translation>
            <numerusform>Check failed for %n device.</numerusform>
            <numerusform>Check failed for %n devices.</numerusform>
        </translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Setting install mode for %1 %2 to %3.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Trying other configurations...</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+33"/>
        <source>Checks done. No problems were detected.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+2"/>
        <location filename="../DeviceTestView.cpp" line="+1"/>
        <source>Checks done. Problems were detected for %n device(s).</source>
        <translation>
            <numerusform>Checks done. Problems were detected for %n device.</numerusform>
            <numerusform>Checks done. Problems were detected for %n devices.</numerusform>
        </translation>
    </message>
</context>
<context>
    <name>DeviceTestView</name>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="+77"/>
        <source>Reinstalling %1 %2</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+80"/>
        <location line="+204"/>
        <location filename="../DeviceTestView.cpp" line="-47"/>
        <source>Checking</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-191"/>
        <location line="+413"/>
        <source>Details are in %1.</source>
        <translation type="unfinished">Details are in %1.</translation>
    </message>
    <message>
        <location line="-245"/>
        <location line="+42"/>
        <location filename="../DeviceTestView.cpp" line="-1"/>
        <source>The APO works</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-34"/>
        <source>Trying another install mode</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <location filename="../DeviceTestView.cpp" line="+12"/>
        <source>Pre-mix works. Checking post-mix</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Post-mix works. Checking pre-mix</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+71"/>
        <location line="+165"/>
        <location filename="../DeviceTestView.cpp" line="+58"/>
        <source>Windows audio</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-47"/>
        <location line="+86"/>
        <location filename="../DeviceTestView.cpp" line="-8"/>
        <source>Not checked</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-23"/>
        <source>Install undone</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="-444"/>
        <source>APO installation check</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+53"/>
        <source>Record</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Stop</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Reinstall</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Close</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+79"/>
        <location line="+4"/>
        <source>The APO does not work</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Filters of the post-mix stage are not applied. Turn off post-mix install for this device, or try another install mode.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Filters of the pre-mix stage are not applied. Try another install mode.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+7"/>
        <source>The install mode could not be changed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Not changed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Not checked: the device is disabled</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Not checked: the device is unplugged</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Not checked: the device could not be opened</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Nothing could be played through this device, so the APO on it could not answer.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Restart the computer.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+15"/>
        <source>The list of audio devices could not be read, so no device was checked.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+94"/>
        <source>Checking that the APO works on each device (%1 of %2)</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Restarting Windows audio</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Windows audio restarts during the check, so sound stops for a few seconds.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+6"/>
        <source>The APO does not work on %n device(s).</source>
        <translation type="unfinished">
            <numerusform></numerusform>
            <numerusform></numerusform>
        </translation>
    </message>
    <message>
        <location line="+2"/>
        <source>The other devices are not affected.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+5"/>
        <source>%n device(s) could not be changed.</source>
        <translation type="unfinished">
            <numerusform></numerusform>
            <numerusform></numerusform>
        </translation>
    </message>
    <message>
        <location line="+2"/>
        <source>The APO works on the devices that were checked.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-173"/>
        <source>All three install modes were tried and the APO was not installed.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The cause is not known. Update the device&apos;s driver, then reinstall. Some drivers load no APO at all.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The APO was not installed in the selected install mode (%1).</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Select another install mode. The automatic install mode can be tried as well.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Post-mix does not work. Pre-mix works</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The post-mix APO does not work. The pre-mix APO works.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Pre-mix does not work. Post-mix works</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The pre-mix APO does not work. The post-mix APO works.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The original APO did not start. The APO works</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The APO of the device&apos;s maker did not start, so the device&apos;s own sound effects are missing. The EQ APO works.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The install in another mode was refused by Windows. The install was stopped.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+4"/>
        <source>Close programs that manage audio devices, then reinstall.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-1"/>
        <source>Windows refused the change to this device. The install was stopped.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Undo failed</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Windows refused the change, and undoing it failed as well.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+20"/>
        <source>Restart the computer, then reinstall.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-17"/>
        <source>This device is disabled in Windows, so the APO cannot be installed on it.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Enable the device.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Nothing is plugged into this device, so the APO cannot be installed on it.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Plug the device in.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <location line="+16"/>
        <location line="+4"/>
        <source>Reinstall.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="-17"/>
        <source>Windows audio could not be restarted. The EQ APO works only after Windows audio restarts.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>A Windows error kept the installation check from starting.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>The EQ APO install was refused.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close security programs that block changes to system settings, then reinstall.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The connection to the APO was lost.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+121"/>
        <source>%n device(s) have something to look at. The APO works.</source>
        <translation type="unfinished">
            <numerusform></numerusform>
            <numerusform></numerusform>
        </translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The APO is not installed on any device.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The APO works on every device that could be checked.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>No device could be checked.</source>
        <translation type="unfinished"></translation>
    </message>
    <message numerus="yes">
        <location line="+1"/>
        <source>%n device(s) could not be checked.</source>
        <translation type="unfinished">
            <numerusform></numerusform>
            <numerusform></numerusform>
        </translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The APO works on every device.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The equalizer is applied from now on.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The install was stopped.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+4"/>
        <source>The check did not finish.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Whether the APO works is not known.</source>
        <translation type="unfinished"></translation>
    </message>
</context>
<context>
    <name>TitleBar</name>
    <message>
        <location filename="../../Editor/widgets/TitleBar.cpp" line="+120"/>
        <source>Restore</source>
        <translation>Restore</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Maximize</source>
        <translation>Maximize</translation>
    </message>
</context>
</TS>
