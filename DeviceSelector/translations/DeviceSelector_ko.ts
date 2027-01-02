<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="ko_KR">
<context>
    <name>DeviceSelector</name>
    <message>
        <source>Multi-core convolution processing</source>
        <translation type="vanished">멀티코어 컨볼루션 처리</translation>
    </message>
    <message>
        <source>Spreads the work of Convolution and MultiConvolution over several CPU cores, so long impulse responses on many channels no longer load a single core. The sound and the latency stay the same.

It is optional because it starts extra audio threads. Turn it off if it causes dropouts on your system. Applies to every device.</source>
        <translation type="vanished">Convolution과 MultiConvolution의 연산을 여러 CPU 코어에 나누어 처리하므로, 많은 채널에서 긴 임펄스 응답을 처리할 때 한 코어에 부하가 몰리지 않습니다. 소리와 지연은 그대로 유지합니다.

이 옵션을 켜면 오디오 스레드를 추가로 시작합니다. 사용 중인 PC에서 이 옵션 때문에 소리가 끊기면 끄십시오. 모든 장치에 적용됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="184"/>
        <source>Resample received audio</source>
        <translation>전송된 오디오 리샘플링</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="186"/>
        <source>Converts audio that Send: lines in other endpoints&apos; configurations hand to this endpoint when their sample rate differs from this endpoint&apos;s, and keeps the two clocks aligned. Without it, a sender at another sample rate is refused. At equal sample rates nothing changes.

It is optional because while it converts it uses CPU and a little latency, and the result is no longer bit-identical to what was sent.</source>
        <translation>다른 장치의 설정에 있는 Send: 줄이 이 장치로 보내는 소리의 샘플레이트가 이 장치의 샘플레이트와 다르면 변환하고, 두 장치의 클록 차이도 계속 보정합니다. 이 옵션을 끄면 샘플레이트가 다른 장치의 전송은 받지 않습니다. 샘플레이트가 같으면 달라지는 것은 없습니다.

이 옵션을 켜면 변환하는 동안 CPU를 사용하고 지연이 조금 늘어납니다. 변환한 오디오는 전송된 원본과 비트 단위로 같지 않습니다.</translation>
    </message>
    <message>
        <source>Ignore silence in convolution</source>
        <translation type="vanished">컨볼루션 무음 부분 무시</translation>
    </message>
    <message>
        <source>Cuts the silent end off impulse responses that Convolution and MultiConvolution load. A long silent tail costs as much processing as sound does and can cause dropouts. Applies to every device.</source>
        <translation type="vanished">Convolution과 MultiConvolution이 불러오는 임펄스 응답의 끝부분에서 무음을 잘라냅니다. 무음 부분도 소리가 있는 부분만큼 연산이 필요하므로 끝부분의 무음이 길면 소리가 끊길 수 있습니다. 모든 장치에 적용됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="69"/>
        <location filename="../DeviceSelector.cpp" line="113"/>
        <source>Playback devices</source>
        <translation>재생 장치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="74"/>
        <location filename="../DeviceSelector.cpp" line="117"/>
        <source>Capture devices</source>
        <translation>녹음 장치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="82"/>
        <location filename="../DeviceSelector.cpp" line="99"/>
        <source>Error while accessing the registry</source>
        <translation>레지스트리에 접근하는 중 오류가 발생했습니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="94"/>
        <location filename="../DeviceSelector.cpp" line="617"/>
        <source>Info</source>
        <translation>알림</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="94"/>
        <source>A registry value that is required for the operation of Equalizer APO was not set correctly. This might have been caused by a driver installation or uninstallation. The value has been corrected. A reboot may be required so that the changes can take effect.</source>
        <translation>Equalizer APO 동작에 필요한 레지스트리 값이 올바르게 설정되어 있지 않았습니다. 드라이버 설치나 제거 때문일 수 있습니다. 값을 바로잡았으며, 변경 사항을 적용하려면 재부팅이 필요할 수 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="357"/>
        <source>None (playback only)</source>
        <translation>없음(재생만)</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="378"/>
        <source>A recording device that is not connected</source>
        <translation>연결되지 않은 녹음 장치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="593"/>
        <source>Upgrades available</source>
        <translation>업그레이드 가능</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="593"/>
        <source>The APO installation of some devices should be upgraded. Do you really want to cancel?</source>
        <translation>일부 장치의 APO 설치를 업그레이드해야 합니다. 정말 취소하시겠습니까?</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="617"/>
        <source>This dialog can be reopened anytime by launching Device Selector from the start menu.</source>
        <translation>이 창은 시작 메뉴에서 Device Selector를 실행해 언제든지 다시 열 수 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="623"/>
        <source>Reboot</source>
        <translation>재부팅</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="623"/>
        <source>To apply the changes, Windows should be rebooted. Reboot now?</source>
        <translation>변경 사항을 적용하려면 Windows를 재부팅해야 합니다. 지금 재부팅하시겠습니까?</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="163"/>
        <location filename="../DeviceSelector.cpp" line="811"/>
        <source>Cancel</source>
        <translation>취소</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="100"/>
        <source>The registry repair did not finish. Reinstall Equalizer APO or see DeviceSelector.log for details.</source>
        <translation>레지스트리 복구를 끝내지 못했습니다. Equalizer APO를 다시 설치하거나 DeviceSelector.log에서 자세한 내용을 확인하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="162"/>
        <source>OK</source>
        <translation>확인</translation>
    </message>
    <message>
        <source>Undoing the change did not finish either, so this device may be left partly changed. Reboot before trying again, and see the log for details.</source>
        <translation type="vanished">변경을 되돌리는 작업도 끝내지 못해 이 장치에 변경 사항이 일부 남아 있을 수 있습니다. 다시 시도하기 전에 재부팅하십시오. 자세한 내용은 로그를 확인하십시오.</translation>
    </message>
    <message>
        <source>The device was left as it was before.</source>
        <translation type="vanished">장치는 변경 전 상태를 유지합니다.</translation>
    </message>
    <message>
        <source>Details are in %1.</source>
        <translation type="vanished">자세한 내용은 %1에서 확인하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="816"/>
        <source>Close</source>
        <translation>닫기</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1012"/>
        <source>APO will be installed</source>
        <translation>APO를 설치합니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1015"/>
        <source>APO will be uninstalled</source>
        <translation>APO를 제거합니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1019"/>
        <source>APO will be upgraded</source>
        <translation>APO를 업그레이드합니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1021"/>
        <source>APO installation will be changed</source>
        <translation>APO 설치를 변경합니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1023"/>
        <source>Audio enhancements will be enabled</source>
        <translation>오디오 향상 기능을 켭니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1026"/>
        <source>APO is already installed</source>
        <translation>APO가 이미 설치되어 있습니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1026"/>
        <source>APO can be installed</source>
        <translation>APO를 설치할 수 있습니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1031"/>
        <source>Voicemeeter was uninstalled</source>
        <translation>Voicemeeter가 제거되었습니다</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1033"/>
        <source>Default device</source>
        <translation>기본 장치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1039"/>
        <source>Disabled</source>
        <translation>사용 안 함</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="1041"/>
        <source>Unplugged</source>
        <translation>연결 끊김</translation>
    </message>
</context>
<context>
    <name>DeviceSelectorClass</name>
    <message>
        <location filename="../DeviceSelector.ui" line="177"/>
        <source>Use in ASIO apps</source>
        <translation>ASIO 앱에서 사용</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="174"/>
        <source>Adds `&lt;device&gt; - &lt;endpoint&gt; (EQ APO XT)` to the ASIO driver list. An application that picks it opens this device in WASAPI exclusive mode with the EQ applied.</source>
        <translation>ASIO 드라이버 목록에 `&lt;장치&gt; - &lt;엔드포인트&gt; (EQ APO XT)` 항목을 만듭니다. ASIO를 지원하는 앱에서 그 항목을 고르면 이 장치를 WASAPI 독점 모드로 열면서 EQ까지 적용합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.cpp" line="166"/>
        <source>Troubleshooting options (only use in case of problems)</source>
        <translation>문제 해결 옵션 (문제가 있을 때만 사용)</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="42"/>
        <source>Please select exactly one activated device by clicking on its name</source>
        <translation>이름을 클릭해 활성화된 장치를 하나만 선택하십시오</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="56"/>
        <location filename="../DeviceSelector.ui" line="86"/>
        <source>Install APO</source>
        <translation>APO 설치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="63"/>
        <location filename="../DeviceSelector.ui" line="144"/>
        <source>Use original APO</source>
        <translation>원본 APO 사용</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="76"/>
        <source>Pre-mix:</source>
        <translation>믹스 전:</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="115"/>
        <source>Post-mix:</source>
        <translation>믹스 후:</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="126"/>
        <source>Install as LFX/GFX</source>
        <translation>LFX/GFX로 설치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="131"/>
        <source>Install as SFX/MFX</source>
        <translation>SFX/MFX로 설치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="136"/>
        <source>Install as SFX/EFX</source>
        <translation>SFX/EFX로 설치</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="151"/>
        <source>Automatically adjust install mode if problems with current mode are detected</source>
        <translation>현재 모드에 문제가 감지되면 설치 모드를 자동으로 조정</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="154"/>
        <source>Auto:</source>
        <translation>자동:</translation>
    </message>
    <message>
        <source>Allows to change silent input buffers to audible output buffers, so that delayed audio can be played.

CAUTION: Some sound card drivers can produce unwanted sounds when this is enabled.</source>
        <translation type="vanished">무음 입력 버퍼를 소리가 나는 출력 버퍼로 바꿀 수 있게 하여, 지연된 오디오를 재생할 수 있습니다.

주의: 일부 사운드 카드 드라이버에서는 이 옵션을 켜면 원치 않는 소리가 날 수 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="167"/>
        <source>Allow silent buffer modification</source>
        <translation>무음 버퍼 수정 허용</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="184"/>
        <source>Plays what Send: lines in other endpoints&apos; configurations hand to this endpoint, even when no program plays here. EqualizerAPOHost keeps a silent stream open on it from logon, and silent buffer modification is turned on with it.</source>
        <translation>이 장치에서 재생하는 프로그램이 없어도 다른 장치의 설정에 있는 Send: 줄이 보내는 소리를 재생합니다. EqualizerAPOHost가 로그인할 때부터 이 장치에 무음 스트림을 열어 둡니다. 이 옵션을 켜면 무음 버퍼 수정도 허용합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="187"/>
        <source>Send</source>
        <translation>전송</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="218"/>
        <source>Remove the buffer</source>
        <translation>버퍼 제거</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="244"/>
        <source>Wait time:</source>
        <translation>대기 시간:</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="345"/>
        <source>Tells the application that all channels use 64-bit float, so an application that mixes in that format can send its audio without converting it first. The device keeps its own format; the conversion happens after the EQ. If the application cannot open the device or the sound is wrong, turn this off.</source>
        <translation>모든 채널의 형식을 64비트 부동소수점으로 애플리케이션에 알리므로, 이 형식으로 믹싱하는 애플리케이션은 오디오를 먼저 변환하지 않고 보냅니다. 장치의 형식은 그대로 유지하며, EQ를 적용한 뒤 변환합니다. 애플리케이션에서 장치를 열지 못하거나 소리가 이상하면 이 옵션을 끄십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="348"/>
        <source>Use 64-bit float samples</source>
        <translation>64비트 부동소수점 사용</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="375"/>
        <source>Keeps the device at the sample rate it is set to (in the driver&apos;s control panel, or Windows&apos; default format for an endpoint) and converts the application&apos;s audio when it plays at another rate. One configuration then serves every source rate, convolution included. Conversion adds about 2.4 ms in each direction, and on input one more buffer. At the device&apos;s own rate nothing is converted.</source>
        <translation>드라이버 제어판이나 Windows의 엔드포인트 기본 형식에서 설정한 장치의 샘플레이트를 유지하고, 애플리케이션이 다른 샘플레이트로 재생하면 오디오를 변환합니다. 따라서 원본의 샘플레이트와 관계없이 컨볼루션까지 하나의 설정으로 처리합니다. 변환하면 입력과 출력에 각각 약 2.4 ms의 지연이 생기며, 입력에는 버퍼 하나 분량의 지연이 더해집니다. 장치와 같은 샘플레이트에서는 변환하지 않습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="378"/>
        <source>Allow resampling</source>
        <translation>리샘플링 허용</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="418"/>
        <location filename="../DeviceSelector.ui" line="431"/>
        <source>Offers a recording device&apos;s channels as this entry&apos;s inputs, so a measurement program such as REW plays through the EQ and records a microphone through one ASIO driver. The recording device may be another device: when its clock runs slightly fast or slow, a single sample is dropped or repeated now and then. Its audio reaches the application without the EQ.</source>
        <translation>녹음 장치의 채널을 이 항목의 입력으로 내줍니다. REW 같은 측정 프로그램이 ASIO 드라이버 하나로 EQ를 거쳐 재생하면서 마이크로 녹음할 수 있습니다. 녹음 장치는 다른 장치여도 됩니다. 그 장치의 시계가 조금 빠르거나 느리면 가끔 샘플 하나를 버리거나 한 번 더 씁니다. 녹음한 소리는 EQ를 거치지 않고 앱에 전달됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="421"/>
        <source>Inputs:</source>
        <translation>입력 장치:</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="441"/>
        <source>Keeps 50 ms more of the recording device&apos;s audio waiting and, inside that reserve, leaves the difference between the two devices&apos; clocks uncorrected, so no sample is dropped or repeated during a measurement. The inputs arrive up to 100 ms later.</source>
        <translation>두 장치의 시계가 조금 달라도 측정하는 동안 녹음이 그대로 전달됩니다. 입력은 최대 100 ms 늦게 앱에 전달됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="444"/>
        <source>Input buffering</source>
        <translation>입력 버퍼링</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="472"/>
        <source>Adds one input per output that carries what the output played, one buffer later, so a measurement program such as REW can use it as a timing reference. The choice beside it sets which signal comes back. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation>출력마다 입력을 하나씩 추가해, 그 출력으로 내보낸 소리를 버퍼 하나 늦게 돌려줍니다. REW 같은 측정 프로그램이 이 입력을 시간 기준으로 쓸 수 있습니다. 어떤 신호를 돌려줄지는 옆의 선택에서 고릅니다. 항목이 샘플 레이트를 변환하는 동안에는 &apos;EQ 적용 후&apos; 입력이 무음입니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="475"/>
        <source>Loop back the outputs</source>
        <translation>루프백 출력</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="498"/>
        <source>Before the EQ: the application&apos;s own output, sample for sample. After the EQ: what the device was given, the configuration&apos;s processing included. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation>EQ 적용 전: 앱이 내보낸 소리를 샘플 그대로 돌려줍니다. EQ 적용 후: 설정의 처리를 거쳐 장치에 넘긴 소리입니다. 항목이 샘플 레이트를 변환하는 동안에는 &apos;EQ 적용 후&apos; 입력이 무음입니다.</translation>
    </message>
    <message>
        <source>Adds one input per output that carries what was played, one buffer later, so a measurement program such as REW can use it as a timing reference. Before the EQ: the application&apos;s own output. After the EQ: what the device was given. While the entry converts the sample rate, the after-the-EQ inputs are silent.</source>
        <translation type="vanished">출력마다 입력을 하나씩 추가해, 그 출력으로 내보낸 소리를 버퍼 하나 늦게 돌려줍니다. REW 같은 측정 프로그램이 이 입력을 시간 기준으로 쓸 수 있습니다. &apos;EQ 적용 전&apos;은 앱이 내보낸 소리 그대로이고, &apos;EQ 적용 후&apos;는 장치에 넘긴 소리입니다. 항목이 샘플 레이트를 변환하는 동안에는 &apos;EQ 적용 후&apos; 입력이 무음입니다.</translation>
    </message>
    <message>
        <source>Loopback inputs:</source>
        <translation type="vanished">루프백 입력:</translation>
    </message>
    <message>
        <source>None</source>
        <translation type="vanished">없음</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="502"/>
        <source>Before the EQ</source>
        <translation>EQ 적용 전</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="507"/>
        <source>After the EQ</source>
        <translation>EQ 적용 후</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="241"/>
        <location filename="../DeviceSelector.ui" line="251"/>
        <source>Sets how long to wait for processing once the buffer is removed. The longer the wait, the less sound without the EQ, but the more latency.</source>
        <translation>버퍼를 제거했을 때, 처리를 얼마나 기다릴지 정합니다. 길게 기다릴수록 EQ 없는 소리가 줄어들지만, 그만큼 지연이 늘어납니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="255"/>
        <source>Up to a quarter of the buffer</source>
        <translation>버퍼의 1/4까지</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="260"/>
        <source>Up to half of the buffer</source>
        <translation>버퍼의 절반까지</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="265"/>
        <source>Up to three quarters of the buffer</source>
        <translation>버퍼의 3/4까지</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="215"/>
        <source>Removing the buffer reduces latency. But when processing occasionally does not finish in time, sound without the EQ applied may come out for a moment. Applies to both input and output.</source>
        <translation>버퍼를 제거하면 지연이 줄어듭니다. 그러나 때때로 처리가 제때 끝나지 못하면, 순간적으로 EQ가 미적용된 소리가 출력될 수 있습니다. 입출력에 모두 적용됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="161"/>
        <source>Allows to change silent input buffers to audible output buffers, so that delayed audio can be played.
On a playback device, the device also keeps running after playback stops, until delayed audio and tails have played out.

CAUTION: Some sound card drivers can produce unwanted sounds when this is enabled.</source>
        <translation>무음으로 들어온 버퍼에도 소리를 내보내도록 허용해, 늦춘 소리가 끝까지 재생되게 합니다.
재생 장치에서는 재생이 멈춘 뒤에도 늦춘 소리와 잔향이 끝날 때까지 장치가 계속 동작합니다.

주의: 일부 사운드 카드 드라이버에서는 이 옵션을 켜면 원치 않는 소리가 날 수 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="296"/>
        <source>Start the engine host automatically at boot</source>
        <translation>부팅 시 자동 시작</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="293"/>
        <source>Unchecked, the first application that opens the driver starts the host, and it leaves a minute after the last one closes it.</source>
        <translation>끄면 드라이버를 처음 여는 애플리케이션이 엔진 호스트를 띄우고, 마지막 애플리케이션이 드라이버를 닫은 뒤 1분이 지나면 호스트가 종료됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="322"/>
        <source>32-bit host support</source>
        <translation>32비트 호스트 지원</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="319"/>
        <source>Also registers the driver entry where 32-bit applications look for it. Unavailable when this build ships no 32-bit wrapper.</source>
        <translation>32비트 애플리케이션이 찾는 자리에도 드라이버 항목을 등록합니다. 32비트 래퍼가 없는 빌드에서는 쓸 수 없습니다.</translation>
    </message>
    <message>
        <source>Connector</source>
        <translation type="vanished">커넥터</translation>
    </message>
    <message>
        <source>Device</source>
        <translation type="vanished">장치</translation>
    </message>
    <message>
        <source>Status</source>
        <translation type="vanished">상태</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="569"/>
        <source>Please select the devices for which Equalizer APO is to be installed:</source>
        <translation>Equalizer APO를 설치할 장치를 선택하십시오:</translation>
    </message>
    <message>
        <location filename="../DeviceSelector.ui" line="576"/>
        <source>Copy Device command to clipboard</source>
        <translation>Device 명령을 클립보드에 복사</translation>
    </message>
</context>
<context>
    <name>DeviceTestDialog</name>
    <message>
        <source>Playback devices</source>
        <translation type="vanished">재생 장치</translation>
    </message>
    <message>
        <source>Capture devices</source>
        <translation type="vanished">녹음 장치</translation>
    </message>
    <message>
        <source>Error while accessing the registry</source>
        <translation type="vanished">레지스트리에 접근하는 중 오류가 발생했습니다</translation>
    </message>
    <message>
        <source>Cannot test APO installation as device is disabled</source>
        <translation type="vanished">장치가 사용 안 함 상태라 APO 설치를 테스트할 수 없습니다</translation>
    </message>
    <message>
        <source>Cannot test APO installation as device is unplugged</source>
        <translation type="vanished">장치가 연결 끊김 상태라 APO 설치를 테스트할 수 없습니다</translation>
    </message>
    <message>
        <source>Error</source>
        <translation type="vanished">오류</translation>
    </message>
    <message>
        <source>Equalizer APO works but original APO could not be initialized. Maybe unset &quot;Use original APO&quot; in troubleshooting options.</source>
        <translation type="vanished">Equalizer APO는 동작하지만 원본 APO를 초기화하지 못했습니다. 문제 해결 옵션에서 &quot;원본 APO 사용&quot;을 해제해 보십시오.</translation>
    </message>
</context>
<context>
    <name>DeviceTestDialogClass</name>
    <message>
        <source>Testing APO installation on devices...</source>
        <translation type="vanished">장치에서 APO 설치를 테스트하는 중...</translation>
    </message>
    <message>
        <source>Connector</source>
        <translation type="vanished">커넥터</translation>
    </message>
    <message>
        <source>Device</source>
        <translation type="vanished">장치</translation>
    </message>
    <message>
        <source>Pre-mix</source>
        <translation type="vanished">믹스 전</translation>
    </message>
    <message>
        <source>Post-mix</source>
        <translation type="vanished">믹스 후</translation>
    </message>
</context>
<context>
    <name>DeviceTestThread</name>
    <message>
        <location filename="../DeviceTestThread.cpp" line="143"/>
        <source>Could not initialize COM for device testing.</source>
        <translation>장치 테스트에 필요한 COM을 초기화하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="144"/>
        <location filename="../DeviceTestThread.cpp" line="146"/>
        <source>COM initialization failed (0x%1).</source>
        <translation>COM을 초기화하지 못했습니다(0x%1).</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="173"/>
        <source>Restarting audio service...</source>
        <translation>오디오 서비스를 다시 시작하는 중...</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="223"/>
        <source>Restart failed.</source>
        <translation>다시 시작하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="176"/>
        <source>Checking APO installation...</source>
        <translation>APO 설치를 확인하는 중...</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="221"/>
        <source>Could not prepare the device test.</source>
        <translation>장치 테스트를 준비하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="215"/>
        <location filename="../DeviceTestThread.cpp" line="219"/>
        <source>Could not remove the device test registration: %1</source>
        <translation>장치 테스트 등록을 제거하지 못했습니다: %1</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="186"/>
        <source>Received unknown device GUID %1.</source>
        <translation>알 수 없는 장치 GUID %1을(를) 받았습니다.</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestThread.cpp" line="189"/>
        <location filename="../DeviceTestView.cpp" line="517"/>
        <source>Check failed for %n device(s).</source>
        <translation>
            <numerusform>장치 %n개에서 확인에 실패했습니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="195"/>
        <source>Setting install mode for %1 %2 to %3.</source>
        <translation>%1 %2의 설치 모드를 %3(으)로 설정합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="203"/>
        <source>Trying other configurations...</source>
        <translation>다른 구성을 시도하는 중...</translation>
    </message>
    <message>
        <location filename="../DeviceTestThread.cpp" line="236"/>
        <source>Checks done. No problems were detected.</source>
        <translation>확인을 마쳤습니다. 문제가 발견되지 않았습니다.</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestThread.cpp" line="238"/>
        <location filename="../DeviceTestView.cpp" line="518"/>
        <source>Checks done. Problems were detected for %n device(s).</source>
        <translation>
            <numerusform>확인을 마쳤습니다. 장치 %n개에서 문제가 발견되었습니다.</numerusform>
        </translation>
    </message>
</context>
<context>
    <name>DeviceTestView</name>
    <message>
        <location filename="../DeviceTestView.cpp" line="88"/>
        <source>APO installation check</source>
        <translation>APO 설치 확인</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="141"/>
        <source>Record</source>
        <translation>기록</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="157"/>
        <source>Stop</source>
        <translation>중지</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="160"/>
        <source>Reinstall</source>
        <translation>재설치</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="162"/>
        <source>Close</source>
        <translation>닫기</translation>
    </message>
    <message>
        <source>The cause could not be determined. Update the device&apos;s driver, then press Reinstall. Some drivers load no APO at all.</source>
        <translation type="vanished">원인은 알 수 없습니다. 장치 드라이버를 최신으로 바꾼 뒤 재설치하십시오. APO를 전혀 불러오지 않는 드라이버도 있습니다.</translation>
    </message>
    <message>
        <source>Close programs that manage audio devices, then press Reinstall.</source>
        <translation type="vanished">오디오 장치를 관리하는 프로그램을 끈 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="266"/>
        <source>Not changed</source>
        <translation>바뀌지 않았습니다</translation>
    </message>
    <message>
        <source>Close programs that manage audio devices, then try again.</source>
        <translation type="vanished">오디오 장치를 관리하는 프로그램을 끈 뒤 다시 시도하십시오.</translation>
    </message>
    <message>
        <source>Restart the computer before trying again.</source>
        <translation type="vanished">컴퓨터를 다시 시작한 뒤 다시 시도하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="242"/>
        <source>All three install modes were tried and the APO was not installed.</source>
        <translation>설치 방식 세 가지를 모두 시도했지만 APO가 설치되지 않았습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="243"/>
        <source>The cause is not known. Update the device&apos;s driver, then reinstall. Some drivers load no APO at all.</source>
        <translation>원인은 알 수 없습니다. 장치 드라이버를 최신으로 바꾼 뒤 재설치하십시오. APO를 전혀 불러오지 않는 드라이버도 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="246"/>
        <source>The APO was not installed in the selected install mode (%1).</source>
        <translation>선택한 설치 방식(%1)으로는 APO가 설치되지 않았습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="247"/>
        <source>Select another install mode. The automatic install mode can be tried as well.</source>
        <translation>다른 설치 방식을 선택하십시오. 자동 설치 방식으로 시도해도 됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="249"/>
        <source>Post-mix does not work. Pre-mix works</source>
        <translation>믹스 후가 작동하지 않습니다. 믹스 전은 작동합니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="250"/>
        <source>The post-mix APO does not work. The pre-mix APO works.</source>
        <translation>믹스 후 APO가 작동하지 않습니다. 믹스 전 APO는 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="253"/>
        <source>Pre-mix does not work. Post-mix works</source>
        <translation>믹스 전이 작동하지 않습니다. 믹스 후는 작동합니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="254"/>
        <source>The pre-mix APO does not work. The post-mix APO works.</source>
        <translation>믹스 전 APO가 작동하지 않습니다. 믹스 후 APO는 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="257"/>
        <source>The original APO did not start. The APO works</source>
        <translation>원본 APO가 시작되지 않았습니다. APO는 작동합니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="258"/>
        <source>The APO of the device&apos;s maker did not start, so the device&apos;s own sound effects are missing. The EQ APO works.</source>
        <translation>제조사의 APO가 시작되지 않으므로, 장치의 음향 효과는 누락됩니다. EQ APO는 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="263"/>
        <source>The install in another mode was refused by Windows. The install was stopped.</source>
        <translation>다른 방식으로 설치하려 했지만 Windows가 변경을 거부했습니다. 설치가 중지되었습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="264"/>
        <location filename="../DeviceTestView.cpp" line="268"/>
        <source>Close programs that manage audio devices, then reinstall.</source>
        <translation>오디오 장치를 관리하는 프로그램을 끈 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="267"/>
        <source>Windows refused the change to this device. The install was stopped.</source>
        <translation>Windows가 이 장치의 변경을 거부했습니다. 설치가 중지되었습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="270"/>
        <source>Undo failed</source>
        <translation>되돌리기 실패</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="271"/>
        <source>Windows refused the change, and undoing it failed as well.</source>
        <translation>Windows가 변경을 거부했고, 되돌리기도 실패했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="272"/>
        <location filename="../DeviceTestView.cpp" line="292"/>
        <source>Restart the computer, then reinstall.</source>
        <translation>컴퓨터를 다시 시작한 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="275"/>
        <source>This device is disabled in Windows, so the APO cannot be installed on it.</source>
        <translation>이 장치는 Windows에서 사용 안함으로 설정되어 있어 APO를 설치할 수 없습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="276"/>
        <source>Enable the device.</source>
        <translation>장치의 사용 안함 상태를 해제하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="279"/>
        <source>Nothing is plugged into this device, so the APO cannot be installed on it.</source>
        <translation>장치가 연결되어 있지 않아 APO를 설치할 수 없습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="280"/>
        <source>Plug the device in.</source>
        <translation>장치를 연결하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="284"/>
        <location filename="../DeviceTestView.cpp" line="300"/>
        <location filename="../DeviceTestView.cpp" line="304"/>
        <source>Reinstall.</source>
        <translation>재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="287"/>
        <source>Windows audio could not be restarted. The EQ APO works only after Windows audio restarts.</source>
        <translation>Windows 오디오를 다시 시작하지 못했습니다. EQ APO는 Windows 오디오를 다시 시작해야 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="291"/>
        <source>A Windows error kept the installation check from starting.</source>
        <translation>Windows 오류로 설치 확인을 시작하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="295"/>
        <source>The EQ APO install was refused.</source>
        <translation>EQ APO 설치가 거부되었습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="296"/>
        <source>Close security programs that block changes to system settings, then reinstall.</source>
        <translation>시스템 설정 변경을 막는 보안 프로그램을 끈 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="299"/>
        <source>The connection to the APO was lost.</source>
        <translation>APO와의 연결이 끊겼습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="303"/>
        <source>The list of audio devices could not be read, so no device was checked.</source>
        <translation>오디오 장치 목록을 읽지 못해 어느 장치도 확인하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="397"/>
        <source>Checking that the APO works on each device (%1 of %2)</source>
        <translation>장치마다 APO가 작동하는지 확인하는 중입니다 (%1/%2)</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="399"/>
        <source>Restarting Windows audio</source>
        <translation>Windows 오디오를 다시 시작하는 중입니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="400"/>
        <source>Windows audio restarts during the check, so sound stops for a few seconds.</source>
        <translation>확인하는 동안 Windows 오디오를 다시 시작하므로 소리가 몇 초 끊깁니다.</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestView.cpp" line="413"/>
        <source>%n device(s) could not be changed.</source>
        <translation>
            <numerusform>장치 %n개를 바꾸지 못했습니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="415"/>
        <source>The APO works on the devices that were checked.</source>
        <translation>확인한 장치에서는 APO가 작동합니다.</translation>
    </message>
    <message numerus="yes">
        <source>The APO works. %n device(s) have something to look at.</source>
        <translation type="vanished">
            <numerusform>장치 %n개에 확인할 것이 있습니다. APO는 작동합니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="425"/>
        <source>The APO is not installed on any device.</source>
        <translation>APO가 설치된 장치가 없습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="430"/>
        <source>The APO works on every device that could be checked.</source>
        <translation>확인할 수 있는 모든 장치에서 APO가 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="431"/>
        <source>No device could be checked.</source>
        <translation>확인할 수 있는 장치가 없습니다.</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestView.cpp" line="432"/>
        <source>%n device(s) could not be checked.</source>
        <translation>
            <numerusform>장치 %n개는 확인하지 못했습니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="437"/>
        <source>The APO works on every device.</source>
        <translation>모든 장치에서 APO가 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="438"/>
        <source>The equalizer is applied from now on.</source>
        <translation>지금부터 이퀄라이저가 적용됩니다.</translation>
    </message>
    <message>
        <source>Open the troubleshooting options in the Device Selector and choose another install mode. The record below has the details.</source>
        <translation type="vanished">Device Selector의 문제 해결 옵션에서 설치 방식을 바꿔 보십시오. 자세한 내용은 아래 기록에 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="338"/>
        <location filename="../DeviceTestDialog.cpp" line="380"/>
        <location filename="../DeviceTestView.cpp" line="470"/>
        <source>The APO works</source>
        <translation>APO가 작동합니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="157"/>
        <location filename="../DeviceTestDialog.cpp" line="361"/>
        <location filename="../DeviceTestView.cpp" line="471"/>
        <source>Checking</source>
        <translation>확인하는 중입니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="77"/>
        <source>Reinstalling %1 %2</source>
        <translation>%1 %2 재설치 중</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="170"/>
        <location filename="../DeviceTestDialog.cpp" line="583"/>
        <source>Details are in %1.</source>
        <translation>자세한 내용은 %1에 있습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="346"/>
        <source>Trying another install mode</source>
        <translation>다른 설치 방식을 시도하는 중입니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="351"/>
        <location filename="../DeviceTestView.cpp" line="482"/>
        <source>Pre-mix works. Checking post-mix</source>
        <translation>믹스 전은 작동합니다. 믹스 후를 확인하는 중입니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="356"/>
        <source>Post-mix works. Checking pre-mix</source>
        <translation>믹스 후는 작동합니다. 믹스 전을 확인하는 중입니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="608"/>
        <source>Install undone</source>
        <translation>설치 되돌림</translation>
    </message>
    <message>
        <source>The APO works, but the original APO could not start</source>
        <translation type="vanished">원본 APO가 시작되지 않았습니다. APO는 작동합니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="241"/>
        <location filename="../DeviceTestView.cpp" line="245"/>
        <source>The APO does not work</source>
        <translation>APO가 작동하지 않습니다</translation>
    </message>
    <message>
        <source>Enable the device, then press Reinstall.</source>
        <translation type="vanished">장치의 사용 안함 상태를 해제하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="278"/>
        <source>Not checked: the device is unplugged</source>
        <translation>연결이 끊겨 확인하지 못했습니다</translation>
    </message>
    <message>
        <source>Plug it in, then press Reinstall.</source>
        <translation type="vanished">장치를 연결하십시오.</translation>
    </message>
    <message>
        <source>Press Reinstall to try again.</source>
        <translation type="vanished">재설치하십시오.</translation>
    </message>
    <message>
        <source>Close security programs that block changes to system settings, then press Reinstall.</source>
        <translation type="vanished">시스템 설정 변경을 막는 보안 프로그램을 끈 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="408"/>
        <source>The other devices are not affected.</source>
        <translation>다른 장치에는 영향이 없습니다.</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestView.cpp" line="420"/>
        <source>%n device(s) have something to look at. The APO works.</source>
        <translation>
            <numerusform>장치 %n개에 확인할 것이 있습니다. APO는 작동합니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="443"/>
        <source>The install was stopped.</source>
        <translation>설치를 중지했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="447"/>
        <source>The check did not finish.</source>
        <translation>확인을 끝내지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="545"/>
        <location filename="../DeviceTestDialog.cpp" line="631"/>
        <location filename="../DeviceTestView.cpp" line="532"/>
        <source>Not checked</source>
        <translation>확인하지 못했습니다</translation>
    </message>
    <message>
        <source>All three install modes were tried and Windows did not load the APO on this device in any of them.</source>
        <translation type="vanished">설치 방식 세 가지를 모두 시도했지만 APO가 설치되지 않았습니다.</translation>
    </message>
    <message>
        <source>The cause could not be determined. Update the device&apos;s driver and check again; some drivers load no APO at all.</source>
        <translation type="vanished">원인은 알 수 없습니다. 장치 드라이버를 최신으로 바꾼 뒤 다시 확인하십시오. APO를 전혀 불러오지 않는 드라이버도 있습니다.</translation>
    </message>
    <message>
        <source>Windows did not load the APO on this device in the selected install mode (%1).</source>
        <translation type="vanished">선택한 설치 방식(%1)으로는 APO가 설치되지 않았습니다.</translation>
    </message>
    <message>
        <source>Turn on Automatic in the troubleshooting options, and the check tries the other modes too.</source>
        <translation type="vanished">다른 설치 방식을 선택하십시오. 자동 설치 방식으로 시도해도 됩니다.</translation>
    </message>
    <message>
        <source>Pre-mix works, post-mix does not</source>
        <translation type="vanished">믹스 후가 작동하지 않습니다. 믹스 전은 작동합니다</translation>
    </message>
    <message>
        <source>The pre-mix APO works. Windows did not load the post-mix APO on this device.</source>
        <translation type="vanished">믹스 후 APO가 작동하지 않습니다. 믹스 전 APO는 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="251"/>
        <source>Filters of the post-mix stage are not applied. Turn off post-mix install for this device, or try another install mode.</source>
        <translation>믹스 후 단계의 필터는 적용되지 않습니다. 이 장치의 믹스 후 설치를 끄거나 다른 설치 방식을 시도하십시오.</translation>
    </message>
    <message>
        <source>Post-mix works, pre-mix does not</source>
        <translation type="vanished">믹스 전이 작동하지 않습니다. 믹스 후는 작동합니다</translation>
    </message>
    <message>
        <source>The post-mix APO works. Windows did not load the pre-mix APO on this device.</source>
        <translation type="vanished">믹스 전 APO가 작동하지 않습니다. 믹스 후 APO는 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="255"/>
        <source>Filters of the pre-mix stage are not applied. Try another install mode.</source>
        <translation>믹스 전 단계의 필터는 적용되지 않습니다. 다른 설치 방식을 시도하십시오.</translation>
    </message>
    <message>
        <source>The equalizer works. The APO of the device&apos;s maker, which runs beside it, did not start, so that maker&apos;s effects are missing.</source>
        <translation type="vanished">제조사의 APO가 시작되지 않으므로, 장치의 음향 효과는 누락됩니다. EQ APO는 작동합니다.</translation>
    </message>
    <message>
        <source>If you do not use those effects, turn off Use original APO in the troubleshooting options.</source>
        <translation type="vanished">그 효과를 쓰지 않는다면 문제 해결 옵션에서 원본 APO 사용을 끄십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="262"/>
        <source>The install mode could not be changed</source>
        <translation>설치 방식을 바꾸지 못했습니다</translation>
    </message>
    <message>
        <source>The check tried to install in another mode and Windows refused the change. The device was left as it was before.</source>
        <translation type="vanished">다른 방식으로 설치하려 했지만 Windows가 변경을 거부했습니다. 설치가 중지되었습니다.</translation>
    </message>
    <message>
        <source>Close programs that manage audio devices, then check again.</source>
        <translation type="vanished">오디오 장치를 관리하는 프로그램을 끈 뒤 다시 확인하십시오.</translation>
    </message>
    <message>
        <source>Not installed</source>
        <translation type="vanished">설치하지 못했습니다</translation>
    </message>
    <message>
        <source>Windows refused the change to this device. The device was left as it was before.</source>
        <translation type="vanished">Windows가 이 장치의 변경을 거부했습니다. 설치가 중지되었습니다.</translation>
    </message>
    <message>
        <source>Close programs that manage audio devices, then install again.</source>
        <translation type="vanished">오디오 장치를 관리하는 프로그램을 끈 뒤 다시 설치하십시오.</translation>
    </message>
    <message>
        <source>Partly changed</source>
        <translation type="vanished">되돌리기 실패</translation>
    </message>
    <message>
        <source>Windows refused the change, and undoing it did not finish either. The device may be left partly changed.</source>
        <translation type="vanished">Windows가 변경을 거부했고, 되돌리기도 실패했습니다.</translation>
    </message>
    <message>
        <source>Restart the computer before installing again.</source>
        <translation type="vanished">컴퓨터를 다시 시작한 뒤 다시 설치하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="274"/>
        <source>Not checked: the device is disabled</source>
        <translation>사용 안 함 상태라 확인하지 못했습니다</translation>
    </message>
    <message>
        <source>The device is disabled in Windows, so nothing could be played through it.</source>
        <translation type="vanished">이 장치는 Windows에서 사용 안함으로 설정되어 있어 APO를 설치할 수 없습니다.</translation>
    </message>
    <message>
        <source>Enable the device, then open the Device Selector and press OK to check again.</source>
        <translation type="vanished">장치를 사용으로 바꾼 뒤 Device Selector를 열고 확인을 누르면 다시 확인합니다.</translation>
    </message>
    <message>
        <source>Nothing is plugged into this device, so nothing could be played through it.</source>
        <translation type="vanished">장치가 연결되어 있지 않아 APO를 설치할 수 없습니다.</translation>
    </message>
    <message>
        <source>Plug it in, then open the Device Selector and press OK to check again.</source>
        <translation type="vanished">연결한 뒤 Device Selector를 열고 확인을 누르면 다시 확인합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="282"/>
        <source>Not checked: the device could not be opened</source>
        <translation>확인하지 못함: 장치를 열 수 없음</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="283"/>
        <source>Nothing could be played through this device, so the APO on it could not answer.</source>
        <translation>이 장치로 소리를 보낼 수 없어 APO의 응답을 받지 못했습니다.</translation>
    </message>
    <message>
        <source>Windows audio could not be restarted, so the check did not run. The APO is installed, but it starts working only after Windows audio restarts.</source>
        <translation type="vanished">Windows 오디오를 다시 시작하지 못했습니다. EQ APO는 Windows 오디오를 다시 시작해야 작동합니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="288"/>
        <source>Restart the computer.</source>
        <translation>컴퓨터를 다시 시작하십시오.</translation>
    </message>
    <message>
        <source>A Windows component the check needs did not start, so the check did not run.</source>
        <translation type="vanished">확인에 필요한 Windows 기능이 시작되지 않아 확인하지 못했습니다.</translation>
    </message>
    <message>
        <source>Restart the computer, then open the Device Selector and press OK.</source>
        <translation type="vanished">컴퓨터를 다시 시작한 뒤 재설치하십시오.</translation>
    </message>
    <message>
        <source>Windows blocked the setting the check uses to hear from the APO, so the check did not run.</source>
        <translation type="vanished">APO의 응답을 받는 데 필요한 설정을 Windows가 막아 확인하지 못했습니다.</translation>
    </message>
    <message>
        <source>Close security programs that block changes to system settings, then open the Device Selector and press OK.</source>
        <translation type="vanished">시스템 설정 변경을 막는 보안 프로그램을 끈 뒤 Device Selector를 열고 확인을 누르십시오.</translation>
    </message>
    <message>
        <source>The check lost its connection to the APO before every device had answered.</source>
        <translation type="vanished">모든 장치의 응답을 받기 전에 APO와의 연결이 끊겼습니다.</translation>
    </message>
    <message>
        <source>Open the Device Selector and press OK to check again.</source>
        <translation type="vanished">Device Selector를 열고 확인을 누르면 다시 확인합니다.</translation>
    </message>
    <message>
        <source>The check was stopped. The APO is installed, but whether it works was not checked.</source>
        <translation type="vanished">확인을 중지했습니다. APO는 설치되었지만 작동하는지는 확인하지 못했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="448"/>
        <source>Whether the APO works is not known.</source>
        <translation>APO가 작동하는지는 알 수 없습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="427"/>
        <location filename="../DeviceTestDialog.cpp" line="592"/>
        <location filename="../DeviceTestView.cpp" line="540"/>
        <source>Windows audio</source>
        <translation>Windows 오디오</translation>
    </message>
    <message numerus="yes">
        <location filename="../DeviceTestView.cpp" line="406"/>
        <source>The APO does not work on %n device(s).</source>
        <translation>
            <numerusform>장치 %n개에서 APO가 작동하지 않습니다.</numerusform>
        </translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="311"/>
        <source>The APO is installed</source>
        <translation>APO가 설치되었습니다</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="313"/>
        <source>Choose &quot;%1&quot; as the ASIO driver in your audio application. The EQ is applied only through this entry.</source>
        <extracomment>%1 is the name the entry has in an application&apos;s list of ASIO drivers, for example &quot;ASIO Fireface USB (EQ APO XT)&quot;.</extracomment>
        <translation>오디오 앱에서 ASIO 드라이버로 &quot;%1&quot; 항목을 선택하십시오. EQ는 이 항목을 거친 소리에만 적용됩니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="314"/>
        <source>If the application is already running, restart it.</source>
        <translation>앱이 이미 실행 중이면 다시 시작하십시오.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="433"/>
        <source>The APO is installed on the ASIO driver.</source>
        <translation>ASIO 드라이버에 APO가 설치되었습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestView.cpp" line="438"/>
        <source>The APO was removed from the ASIO driver.</source>
        <translation>ASIO 드라이버에서 APO를 제거했습니다.</translation>
    </message>
    <message>
        <location filename="../DeviceTestDialog.cpp" line="181"/>
        <source>The APO was removed</source>
        <translation>APO를 제거했습니다</translation>
    </message>
</context>
<context>
    <name>TitleBar</name>
    <message>
        <location filename="../../Editor/widgets/TitleBar.cpp" line="120"/>
        <source>Restore</source>
        <translation>복원</translation>
    </message>
    <message>
        <location filename="../../Editor/widgets/TitleBar.cpp" line="120"/>
        <source>Maximize</source>
        <translation>최대화</translation>
    </message>
</context>
</TS>
