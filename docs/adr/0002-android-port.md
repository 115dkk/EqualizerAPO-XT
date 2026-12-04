# ADR 0002: 안드로이드판은 셸 UID 도우미의 재라우팅 믹스로 소리를 받고, Windows판과 같은 엔진과 Editor를 쓴다

- 상태: 제안. 실제 기기(SM-S948N, Android 17)에서 캡처 스파이크로 확인한 뒤 채택한다.
- 날짜: 2026-12-02
- 결정한 사람: 메인테이너 요청(2026-12-02), 설계는 에이전트
- 관련: [115dkk/vst-audio](https://github.com/115dkk/vst-audio), [RootlessJamesDSP](https://github.com/timschneeb/RootlessJamesDSP)

## 배경

Windows판은 APO로 오디오 엔진 안에서 돈다. 안드로이드에는 루트 없이 시스템 오디오 처리에
사용자 코드를 끼울 자리가 없다. 오디오 효과 라이브러리는 시스템 이미지에만 넣을 수 있고, 전역
세션(0)에 효과를 붙이는 방식은 사용 중단되었으며 그마저 내장 효과만 붙는다. 그래서 다른 앱의
소리를 받아 처리한 뒤 다시 내보내야 한다.

메인테이너의 요구는 네 가지다.

- EQ APO XT를 안드로이드에서 쓸 수 있게 한다.
- RootlessJamesDSP의 두 문제, 곧 처리하는 동안 알림이 가려지는 것과 여러 앱에 적용되지 않는
  것을 해결한다.
- 모든 스킨을 쓸 수 있게 한다.
- VST를 지원한다. 핵심 기능이므로 미지원은 받아들이지 않는다.

RootlessJamesDSP는 공개 API인 AudioPlaybackCapture로 소리를 받는다. 이 API는 MediaProjection을
요구하고, 내부에서는 `ROUTE_FLAG_LOOP_BACK | ROUTE_FLAG_RENDER` 믹스를 만든다. 원래 소리는 앱
세션마다 음소거 효과(DynamicsProcessing 입력 이득 -200 dB)를 붙여 지운다. 두 문제는 여기서
생긴다.

- **알림 가림:** Android 15부터 `SensitiveContentProtectionManagerService`와 SystemUI의
  `SensitiveNotificationProtectionControllerImpl`이 MediaProjection이 시작되면 알림 내용을 가린다.
  오디오만 받는 프로젝션을 구분하지 않는다. RootlessJamesDSP 이슈 #243과 #293(Galaxy S25,
  One UI 7 포함)에 보고되어 있고, 개발자 옵션의 화면 공유 보호 끄기 말고는 해결책이 없다.
- **처리되지 않는 앱:** RENDER가 붙은 루프백 믹스에는 `AudioPolicyMix.cpp`의 `mixMatch`가 거부
  검사(usage 허용 목록, `AUDIO_FLAG_NO_SYSTEM_CAPTURE`, `AUDIO_FLAG_NO_MEDIA_PROJECTION`)를 건다.
  매니페스트에서 캡처를 거부한 앱(Spotify, Chrome)의 소리는 받지 못한다.

## 결정

### 1. 소리 받기

Shizuku로 셸 UID(2000)에서 도는 도우미 프로세스가 동적 AudioPolicy를 등록한다. 믹스는
`MIX_TYPE_PLAYERS`에 `ROUTE_FLAG_LOOP_BACK`만 둔 재라우팅 믹스이고, usage MEDIA, GAME,
UNKNOWN을 받으며, 처리한 소리를 내는 UID는 `RULE_EXCLUDE_UID`로 뺀다. 녹음은 그 믹스의
AudioRecord(`createAudioRecordSink`)로 하고, 처리한 소리는 AudioTrack으로 실제 출력 장치에 낸다.

근거는 AOSP 13~17 소스에서 확인했다.

- `mixMatch`의 거부 검사는 모두 `if (is_mix_loopback_render(mix->mRouteFlags))` 블록 안에 있다.
  RENDER가 없는 재라우팅 믹스는 `ALLOW_CAPTURE_BY_NONE`을 지정한 앱의 소리도 받는다. 이 블록은
  android14-release부터 android17-qpr2-release, main까지 같다.
- `com.android.shell`의 매니페스트에는 Android 13부터 `MODIFY_AUDIO_ROUTING`이 있다. Android 12에는
  없으므로 최소 판은 Android 13(API 33)이다.
- 이 믹스에서 녹음하면 `EXT_POLICY_REROUTE`로 분류되고, 녹음하는 UID가
  `MODIFY_AUDIO_ROUTING`을 가져야 한다. 그래서 AudioRecord는 도우미 프로세스가 만든다.
- MediaProjection을 만들지 않으므로 알림을 가리는 두 구성 요소가 돌지 않는다. 화면이 잠기면
  프로젝션을 끊는 `MediaProjectionStopController`도 해당하지 않는다.
- REMOTE_SUBMIX 녹음에 쓰는 앱 작업은 `OP_RECORD_AUDIO_OUTPUT`이고, AOSP SystemUI의 마이크
  표시 대상(`OPS_MIC`)에 들어 있지 않다. One UI도 같은지는 확인하지 못했다.

엔진은 앱 프로세스에서 돌린다. 도우미는 녹음만 해서 공유 메모리 링에 쓰고, 앱 프로세스의 세션
라이브러리(`android/session/`, `libeapoxt_session.so`)가 링을 읽어 처리한 뒤 AAudio로 낸다.
도우미가 처리와 재생까지 하는 방식은 택하지 않는다. 셸 UID는 앱 전용 폴더의 설정과 IR 파일을
읽지 못하고, VST 워커를 앱 권한으로 띄울 수도 없기 때문이다. 앱 프로세스 방식은 소리를 한 번 더
건네므로 그만큼 지연이 붙는다. 두 방식의 실제 지연은 스파이크(`android/capture-spike/`)가 마이크로
잰다.

그 앱 프로세스는 화면의 프로세스와 다르다(2026-12-03). 처리 서비스, 빠른 설정 타일, Shizuku 제공자는
`:processing` 프로세스에 두고, Editor가 도는 기본 프로세스는 `ProcessingProvider`(내보내지 않는
ContentProvider)의 `call()`로 상태를 묻고 명령을 보낸다. 상태가 바뀌면 처리 쪽이 `notifyChange`로
알린다. Qt는 액티비티가 파괴되면 `System.exit(0)`으로 프로세스를 끝내므로(`QtActivityBase.onDestroy`),
같은 프로세스에 둔 서비스는 Editor를 최근 앱에서 밀어 끌 때 함께 죽었다. 그 프로세스에서 Qt 화면을
다시 띄울 수도 없어, 프로세스를 살려 두는 방법으로는 풀리지 않는다. Shizuku의 바인더는 제공자가 있는
프로세스로 오므로 Shizuku를 쓰는 코드는 모두 처리 쪽에 있다. Editor는 처리 쪽 프로세스가 죽어도 같이
죽지 않도록 제공자를 불안정 참조(`acquireUnstableContentProviderClient`)로 부른다.

처리 중 알림은 지워지면 다시 올린다. Android 14부터는 진행 중(ongoing) 알림도 사용자가 밀어 지울 수
있고 서비스는 계속 돈다. 알림에 삭제 인텐트를 걸어 두고, 서비스가 그 방송을 받으면 포그라운드인 동안
같은 알림을 다시 게시한다. `stopForeground`와 `cancel`은 이 방송을 보내지 않으므로 끌 때는 돌아오지
않는다.

받는 쪽과 내는 쪽은 시계가 다르다. r_submix HAL은 시스템 시계(`uptimeNanos`)에 맞춰 읽기를
재우고(AOSP android16-release `StreamRemoteSubmix.cpp`의 `transfer`. 삼성의 구현도 같은지는 확인하지
못했다), 출력은 오디오 장치의 시계를 따른다. 그대로 두면 링이 조금씩 차거나 비어 몇 분마다 소리가 끊긴다. 그래서 세션은
Send 필터가 쓰는 `SendResampler`로 링의 채움을 목표값에 맞춘다(최대 1000 ppm 보정). 출력 장치가
48 kHz가 아닐 때의 변환도 같은 리샘플러가 맡는다.

### 2. 엔진

Windows판과 같은 FilterEngine(`engine`, `filters`, `parser`, `libHybridConv-0.1.1`, `audio`,
`dsp`, `runtime`, `text`)을 NDK로 빌드해 `libeapoxt_engine.so`를 만든다. Windows 전용 기능은
`platform/posix`에 대응물을 두고 빌드 파일에서 고른다. 빌드 파일은 `android/engine/CMakeLists.txt`
하나다. 의존성(FFTW, libsndfile, muparserx, Highway)은 저장소에 넣지 않고 `android/deps.lock`의
SHA-256으로 고정해 내려받는다. 엔진 시험(HybridConvTests, EngineOrchestrationTests 가운데
Windows 전용이 아닌 것, AudioRegressionTests)은 안드로이드 기기에서 네이티브로 돌려 Windows판의
참조 출력과 대조한다.

### 3. 화면

Editor를 Qt for Android 6.12로 빌드한다. 스킨 여섯 가지(Flat, Matrix, Minimal, Rack, Studio,
Heritage)는 Qt 페인터로 그리므로 그대로 쓴다. 휴대폰에 맞추는 일(터치 크기, 좁은 폭의 배치)과
안드로이드에만 있는 화면(Shizuku 상태, 처리 켜기와 끄기, 출력 장치)은 ISkin 훅을 거쳐 그리고,
스킨마다 따로 그리지 않는다. DeviceSelector는 옮기지 않는다. 안드로이드에는 장치마다 APO를
설치하는 단계가 없다.

### 4. VST

115dkk/vst-audio의 프로세스 분리 호스트를 C ABI(`bindings/ffi`, `vsta_*`)로 엔진에 잇는다.
플러그인은 워커 프로세스에서 돌고 엔진 프로세스에는 들어오지 않는다. targetSdk 29부터 앱 데이터
폴더의 파일은 실행할 수 없으므로, 워커 실행 파일은 APK의 네이티브 라이브러리 폴더에
`libvst_audio_worker.so`로 넣는다. 플러그인은 단계를 나눠 지원한다.

- **1단계:** 안드로이드(bionic)용으로 빌드한 VST2 `.so`와 VST3 번들. vst-audio의 시험 플러그인으로
  확인한다. VST3 SDK는 안드로이드에서도 번들 폴더를 `uname -m`에 `-linux`를 붙여 고르므로
  (`module_linux.cpp`), 안드로이드용 번들도 `Contents/aarch64-linux/`에 들어 있을 수 있다. 그래서
  폴더 이름이 아니라 ELF로 구분한다. 해석기가 `/system/bin/linker64`이거나 `libc.so`만 필요하면
  bionic이고, `libc.so.6`을 필요로 하면 glibc다. `Contents/aarch64-android/`가 있으면 먼저 본다.
- **2단계:** 리눅스 aarch64용 glibc 플러그인. LSP Plugins, Dragonfly Reverb, Airwindows
  Consolidated, DPF-Plugins, ZL Equalizer 등이 공식 aarch64 빌드를 낸다. 워커는 vst-audio의 리눅스
  워커를 그대로 쓰고, 네이티브 라이브러리 폴더에 넣은 glibc 동적 로더를 실행해 그 로더가 워커와
  `libc.so.6`과 플러그인을 올리게 한다. 실행 권한이 필요한 파일은 로더 하나뿐이다. 앱의 seccomp
  필터가 막는 시스템 호출(`rseq`, `set_robust_list`, `faccessat2`, SysV IPC 등)은 Termux의 glibc처럼
  고친 glibc로 피해야 한다. 이 방식은 2026-12-04에 설치된 시험 앱 안에서 남이 만든 플러그인
  둘로 확인했다(아래 '다른 시스템용 플러그인을 실제로 돌린 실험').
- **3단계:** Windows x64 플러그인. 선례로 GuitarRackCraft가 bionic용 Wine(arm64ec)과 FEX로
  안드로이드에서 Windows 플러그인을 돌린다. 하지만 PE 재배치에 execmod가 필요해 targetSdk 28에
  머물고, 크기가 약 1 GB다. 2026-12-04의 실험에서 이 기기도 같은 자리에서 막혔고, Wine이
  이미지를 익명 메모리로 읽어 올리게 고치면 targetSdk 36에서도 플러그인이 올라왔다(아래 실험 절).

2단계와 3단계에는 정석이 없다. 시험 플러그인이 숫자 오디오 시험을 통과하는지와 블록 처리
시간이 실시간의 몇 배인지를 재는 시험 명령을 먼저 만들고, 그 숫자를 목표로 ASTRA2에게 맡긴다.
3단계에서 풀 문제는 targetSdk 34 이상에서 execmod 없이 PE 이미지를 올리는 방법이다(익명 메모리의
execmem은 앱에 허용되어 있다).

플러그인 편집기 창은 1단계에서 지원하지 않고 일반 매개변수 화면으로 대신한다. 이 화면은 모든
단계에 필요하다. X11 편집기는 앱 안에 X 서버를 두면 띄울 수 있다(Termux:X11, Winlator,
GuitarRackCraft가 그렇게 한다). 하지만 glibc판 X11·GL 라이브러리를 함께 넣어야 하므로 나중으로
미룬다. Windows에서 저장한 상태(chunk)를 같은 플러그인의 안드로이드판이 읽을 수 있는지는
플러그인마다 다르다.

배포와 프로세스에도 제약이 있다. Google Play는 Play 밖에서 받은 실행 코드(.so 포함)를 올리는
앱을 금지한다. 그래서 사용자가 플러그인을 가져오는 판은 지금처럼 GitHub 릴리스로 배포한다.
Android 12부터는 시스템 전체에서 앱의 자식 프로세스가 32개를 넘으면 오래된 것부터 죽는다
(phantom process 제한). 플러그인마다 워커 하나를 띄우는 vst-audio의 계약은 여기에 걸릴 수 있다.
그래서 안드로이드에서는 워커 하나가 플러그인 여럿을 맡는 방식을 따로 검토한다. 모든 네이티브
결과물은 16 KB 페이지 기기를 위해 `-Wl,-z,max-page-size=16384`로 링크한다.

#### 1단계에서 만든 것 (2026-12-03)

엔진 쪽 호스트는 `vst/isolated/`와 `filters/IsolatedVstFilter`다. vst-audio는 번역하지 않고 Rust
그대로 빌드해 C ABI로 부른다. `android/vst-audio.lock`이 커밋과 소스 묶음의 SHA-256으로 고정하고,
`android/scripts/build-vst-audio.sh`가 워커와 `libvst_audio_ffi.so`를 의존성 prefix에 설치한다.
prefix에 vst-audio가 있으면 `VSTPlugin` 명령은 이 필터를 만들고, 없으면 전처럼 통과시킨다.

- **지연:** 엔진의 콜백 크기는 일정하지 않으므로, 필터가 `max(콜백 최대 크기, 5 ms)` 프레임의
  양자로 블록을 다시 묶어 워커에 넘긴다. 그래서 `양자 + depth × 양자 + 플러그인 지연`만큼 늦고,
  이 값을 `reportLatency`로 보고한다. 48 kHz에서 콜백이 240프레임 이하이면 480프레임(10 ms)에
  플러그인 지연이 더해진다.
- **워커가 죽거나 블록을 놓치면:** 보고한 지연만큼 늦춘 원음을 낸다. 워커는 스스로 다시 뜨지
  않고, 설정을 다시 읽어 필터를 새로 만들 때 다시 띄운다.
- **아직 없는 것:** 채널 계약(`StereoInput`, 버스 지정, 채널 채우기)을 쓴 `VSTPlugin` 줄은 통과시키고
  로그에 한 줄을 남긴다. 2단계의 glibc 로더와 매개변수 화면도 아직 없다.
- **vst-audio에서 고친 것:** 상태를 복원해 플러그인 지연이 바뀌어도 첫 블록을 처리하기 전에는 옛
  지연이 보고되던 것(115dkk/vst-audio#33), 워커가 죽은 뒤 호스트가 제어 파이프에 쓰다가 SIGPIPE로
  종료되던 것(115dkk/vst-audio#34). 둘째는 Rust 런타임이 없는 호스트에서만 드러난다.
- **확인한 것:** SM-S948N의 Termux에서 `IsolatedVstTests` 512건이 통과했다. VST2와 VST3 시험
  플러그인의 신호와 지연, 상태와 매개변수로 지연이 바뀌는 경우, 워커를 죽였을 때의 원음 위치와
  값, 처리 중 무할당이 들어 있다. 설치된 APK 안에서는 아직 돌려 보지 않았다.

#### 앱에 넣은 것 (2026-12-03)

워커와 `libvst_audio_ffi.so`가 APK에 들어간다. 워커는 실행 파일이지만 네이티브 라이브러리 폴더에서만
실행할 수 있으므로 `libvst_audio_worker.so`라는 이름으로 넣고, 설치할 때 그 폴더에 실제 파일로
풀리도록 매니페스트에 `android:extractNativeLibs="true"`를 두고 Gradle의 `useLegacyPackaging`을
켰다. Qt가 시작할 때 `dlopen`하는 목록(`ANDROID_EXTRA_LIBS`)에는 FFI 라이브러리만 넣고, 워커는
빌드 폴더의 `vst-jni`를 Gradle의 `jniLibs`로 읽혀 따로 넣는다. 실행 파일을 `dlopen`하면 안 되기
때문이다. 앱은 Qt와 엔진이 뜨기 전에 `EAPO_XT_VST_WORKER`에 워커의 위치를 적고, 엔진은 그 값을
`runtimeLocations()`로 읽는다. 사용자가 가져올 플러그인이 놓일 자리는 `filesDir/plugins`다.

설치된 앱에서 이것이 실제로 되는지는 adb 동작 하나로 확인한다.

```
adb shell am start -W -n dev.eqapoxt.app/dev.eqapoxt.app.ProcessingActivity --es eqapoxt_action vsttest
```

앱이 시험 플러그인(vst-audio의 VST2 픽스처, APK에 함께 들어 있다)을 `VSTPlugin` 줄 하나짜리 설정으로
엔진에 걸어 임펄스를 흘리고, 결과를 `Download/eqapoxt-vsttest.json`과 logcat의 `VSTTEST` 줄에 남긴다.
같은 플러그인을 두 자리에서 올린다. `nativeDir`은 네이티브 라이브러리 폴더, `privateDir`은
`filesDir/plugins/selftest`에 복사한 것이다. 각 결과에는 `loaded`, `latencyFrames`(픽스처의 기댓값은
양자 480 둘에 플러그인 지연 64를 더한 1024), `impulseAtLatency`, `deliveredBlocks`, `missedBlocks`,
`processed`, `error`가 들어 있다. 픽스처는 소리를 그대로 통과시키고, 워커가 답하지 못한 블록은 필터가
같은 지연의 원음으로 메우므로, 임펄스의 위치만으로는 워커가 살아 있는지 알 수 없다. 그래서 필터가
워커가 답한 블록과 원음으로 메운 블록을 세고, `processed`는 답한 블록이 있고 메운 블록이 열에 하나
이하일 때만 참이다. `privateDir`의 `processed`가 사용자가 가져온 플러그인을 올릴 수 있는지에 대한
답이다. 처리가 켜져 있는 동안에는 시험을 거절한다.

문헌으로는 된다. Android 16의 SELinux 정책은 일반 앱 도메인에 자기 데이터 파일의 `execute`(실행
가능한 매핑, 곧 `dlopen`)를 허용하고, targetSdk 29부터 막는 것은 그 파일을 `execve`로 직접 실행하는
`execute_no_trans`뿐이다
([untrusted_app_all.te](https://android.googlesource.com/platform/system/sepolicy/+/android16-release/private/untrusted_app_all.te),
[app_neverallows.te](https://android.googlesource.com/platform/system/sepolicy/+/android16-release/private/app_neverallows.te)).
Android 17은 targetSdk 37부터 `System.load()`로 올리는 네이티브 라이브러리 파일이 읽기 전용이기를
요구한다([Android 17 동작 변경](https://developer.android.com/about/versions/17/behavior-changes-17)).
워커는 `dlopen`을 쓰고 앱은 targetSdk 36이라 지금 걸리는 조건은 아니지만, 가져온 플러그인은 처음부터
읽기 전용(0400)으로 설치하고 자가 시험의 복사본도 그렇게 둔다.

기기에서도 된다. 2026-12-03에 SM-S948N(Android 17)에 설치한 시험 APK에서 이 동작을 돌렸더니
`nativeDir`과 `privateDir`이 같은 결과를 냈다. 플러그인이 지연 1024로 올라왔고, 임펄스는 1024번째
프레임에 나왔으며, 블록 103개 가운데 102개를 워커가 답해 `processed`가 참이었다. 워커는 설치된
앱의 네이티브 라이브러리 폴더에서 실행됐고, 앱 전용 폴더에 복사한 플러그인도 올라왔다. 그 APK는
이 저장소의 여러 작업 브랜치를 합쳐 로컬에서 빌드한 것이고, CI가 만든 APK로는 돌려 보지 않았다.
같은 시험 함수(`android/session/VstSelfTest`)는 `session_core_tests`에서도 돌고, 거기서는 없는 파일이
`loaded: false`로 나오는 것까지 확인한다.

#### 워커 없이 엔진 안에서 돌리는 방식의 실험

Windows판처럼 플러그인을 엔진 프로세스에 직접 싣는 방식도 실험했다(브랜치
`exp/android-vst-inprocess`, 머지하지 않음). Windows의 엔진 내 호스트(`vst/`)를 bionic으로 빌드하고
SEH 가드 자리에 신호 처리기와 `sigsetjmp`를 쓰는 가드를 두었다. Windows 호스트 시험 100건 가운데
91건이 통과했고(나머지는 플러그인 창이 필요한 7건과 Win32 전용 2건), 플러그인이 일으키는 결함
18종(널 접근, 스택 넘침, 잘못된 명령, 예외, 부동소수점 상태 변경 등)을 모두 견뎠으며, 가드의
비용은 호출당 24~44 ns였다. 한계는 둘이다. glibc로 빌드된 리눅스 플러그인은 bionic 로더가 그
`libc.so.6`을 읽지 못해 실을 수 없다(시험 0/100). 그리고 신호로 빠져나오는 방식은 플러그인이
쥐고 있던 잠금이나 망가뜨린 힙을 되돌리지 못한다. 이것은 Windows의 SEH 가드도 같다. ART의 신호
처리(sigchain)와 함께 도는지는 시험하지 않았다. 그래서 기본 방식은 프로세스를 나누는 쪽으로
두고, 이 방식은 bionic용으로 직접 빌드한 플러그인의 지연을 줄이는 선택지로 남긴다.

#### 다른 시스템용 플러그인을 실제로 돌린 실험 (2026-12-03~04)

2단계와 3단계를 남이 만든 플러그인으로 이 기기에서 돌려 봤다. 이 절의 런타임(GNU 로더, glibc와
리눅스 라이브러리, Wine, FEX)과 Wine 수정은 이 저장소, CI, 릴리스 어디에도 들어 있지 않다. 실험은
vst-audio의 실험 브랜치와 로컬에서만 만든 시험 APK로 했다. 아래 숫자는 모두 1초 길이의 48 kHz
스윕을 480프레임 블록 100개로 처리한 값이다. 실시간 배수는 그 처리에 걸린 시간을 1초로 나눈
값이고, 1.0보다 작아야 실시간으로 돌 수 있다.

쓴 플러그인은 다섯이다. Dragonfly Early Reflections 3.2.10의 리눅스 aarch64판과 윈도우 x64판
(VST2), LSP Plugins 1.2.37의 Parametric Equalizer x8 Stereo 리눅스 aarch64판(VST3), zDolbi-Surround
Upmixer 0.2.3-r2와 그 MultiOut판의 윈도우 x64판(VST3)이다. 리눅스 쪽 런타임은 Termux의 glibc
2.44(로더와 libc), 우분투 24.04 패키지에서 꺼낸 라이브러리, vst-audio의 리눅스 워커이고 약
23 MB다. 윈도우 쪽은 Hangover 11.16의 arm64 Wine과 그 FEX 에뮬레이터 DLL로 약 390 MB다. Wine과
wineserver는 네이티브 라이브러리 폴더의 고정 런처가 GNU 로더를 거쳐 띄운다. 실행 권한이 있는
파일은 네이티브 폴더의 프로그램뿐이고 나머지는 앱 데이터 폴더에서 읽고 매핑한다.

**설치된 앱 안.** 시험 APK(targetSdk 36)의 처리 프로세스가 자식으로 띄운 측정 프로그램의
결과다. 화면이 꺼진 상태의 백그라운드 프로세스에서 돌렸다.

| 플러그인 | 처음 | Wine을 고친 뒤 | 실시간 배수 |
| --- | --- | --- | --- |
| Dragonfly (리눅스 aarch64) | 통과 | 통과 | 0.03 |
| LSP Parametric Equalizer (리눅스 aarch64) | 통과 | 통과 | 0.02 |
| Dragonfly (윈도우 x64) | 실패 | 통과 | 0.016 |
| zDolbi-Surround Upmixer (윈도우 x64, 출력 12채널) | 실패 | 통과 | 0.26 |
| zDolbi-Surround Upmixer MultiOut (윈도우 x64, 출력 35채널) | 실패 | 통과 | 0.59 |

화면이 켜진 상태에서 다시 돌리면 윈도우 쪽 값이 0.013, 0.18, 0.49로 더 낮게 나왔다.

처음에 윈도우 플러그인 셋은 같은 자리에서 멈췄다. wineserver와 Wine 로더는 떴지만 Wine이 자기
내장 DLL의 코드 구역을 실행 가능으로 바꾸지 못했다(`map_image_into_view failed to set 60000020
protection on ... ntdll.dll section .text`). Wine은 이미지를 파일에서 쓰기 가능한 사적 매핑으로
올려 고쳐 쓴 뒤 실행 권한을 준다. targetSdk 29 이상인 앱에는 그렇게 고쳐 쓴 파일 매핑을 실행
가능으로 바꾸는 권한(execmod)이 없다. 같은 파일과 같은 배치가 targetSdk 28인 Termux에서는
통과한다. 기기의 거부 기록은 셸에서 보이지 않아 직접 읽지는 못했다.

Wine의 `map_image_into_view`가 이미지를 매핑하지 않고 읽어서 익명 메모리에 올리게 고치자 셋 다
통과했다. Wine이 이동식 매체와 실행 금지 파일 시스템에서 이미 쓰는 방식이고, 익명 메모리를 실행
가능으로 바꾸는 권한(execmem)은 앱에 있다. 다만 이 수정은 정책이 막은 일을 허용된 다른 방식으로
하는 것이므로, 제품에 넣을지는 따로 정해야 한다.

**엔진이 플러그인을 직접 싣는 방식.** 위의 측정은 플러그인마다 워커를 두는 방식이다. Windows판처럼
엔진이 플러그인을 자기 프로세스에 싣는 방식도 돌렸다.

- **윈도우:** 릴리스 2.94.0의 `EqualizerAPOHost.exe`와 `Benchmark.exe`(x64 SSE2)를 고치지 않고
  Wine에서 띄웠다. 엔진이 설정의 `VSTPlugin:` 줄로 플러그인을 자기 프로세스에 싣고, 안드로이드용으로
  빌드한 프로그램이 ASIO 호스트의 링 프로토콜로 블록을 주고받는다. Termux에서 실시간 배수는
  Dragonfly 0.02, zDolbi 0.14였다. zDolbi MultiOut은 출력 프로필과 품질을 낮춘 설정에서 0.19, 기본
  설정에서 0.81~1.09였고, 기본 설정에서는 블록 주기(10 ms)를 넘는 블록이 나온다. 같은 구성을
  설치된 시험 앱 안에서도 돌렸고 셋 다 통과했다(Dragonfly 0.013, zDolbi 0.066, 낮춘 설정의 MultiOut
  0.107, 블록 왕복의 중앙값 0.1~1.1 ms, 가장 느린 블록 7.1 ms). 이 구성의 엔진은 출력이 2채널이라,
  12채널과 35채널을 내는 위 표의 값과 바로 견줄 수는 없다.
- **리눅스:** 엔진과 그 VST 호스트를 glibc용으로 빌드해 GNU 로더로 띄우고, 안드로이드 프로그램과
  메모리를 함께 매핑해 블록을 주고받았다. Termux에서만 돌렸고 실시간 배수는 0.002~0.007이다. GNU 로더를 안드로이드 실행
  파일에 빌드 때 넣어 같은 프로세스 안에서 glibc 엔진과 플러그인을 돌리는 것도 한 번의 세션으로는
  됐다.

이 절의 측정은 모두 합성 신호의 블록 왕복이다. 실제 오디오 세션(캡처 링, AAudio 콜백)에 이은
결과는 다음 절에 있다. 확인하지 못한 것은 다음과 같다. Wine이 Windows 프로세스를 더 띄우는
경우(`CreateProcess`), 플러그인 창, 플러그인이 스스로 만드는 스레드는 시험하지 않았다. CPU 기능
레지스트리 값은 이 기기에서 만든 것이라 다른 기기에서는 다시 만들어야 한다. glibc와 GNU 로더에는
Termux의 설치 위치가 기본값으로 들어 있어, 그 위치를 읽으려는 동작은 앱에서 실패한다. 런타임을
배포물에 넣는 방법과 라이선스 고지는 정하지 않았다.

#### 실제 재생에 이은 실험 (2026-12-04)

앞 절의 플러그인을 처리 세션에 이어, 폰에서 재생 중인 음악을 그 플러그인으로 처리했다. 화면은
꺼져 잠긴 상태였다. 이 실험을 할 때 이 절에 나오는 런타임, Wine 수정, 윈도우 쪽 필터
(`WineHostVstFilter`), 셸 전용 시험 통로는 이 저장소에 없었고, 로컬 실험 브랜치와 로컬에서만 만든
시험 APK에 있었다. 필터는 그 뒤에 들어왔다(아래 '윈도우 플러그인 필터를 저장소에 넣은 것').

**처리를 켠 상태의 측정.** 앞 절의 측정 프로그램(8항목)을 처리가 켜져 음악이 엔진을 지나는 동안
돌렸다. 8항목이 모두 통과했고(5.4초), 그동안 세션의 언더런과 출력 끊김은 0이었다.

**리눅스 플러그인.** 엔진 코드를 바꾸지 않고 됐다. 엔진의 격리 호스트는 glibc 워커를 등록하는
자리(`EAPO_XT_VST_GLIBC_LOADER`, `EAPO_XT_VST_GLIBC_LIBRARY_DIR`, `EAPO_XT_VST_GLIBC_WORKER`)를 이미
갖고 있다. 시험 앱이 그 셋에 네이티브 폴더의 GNU 로더와 앱 폴더의 라이브러리·워커를 적으면,
`VSTPlugin:` 줄이 가리키는 glibc 플러그인을 그 워커가 싣는다. Dragonfly Early Reflections(리눅스
aarch64)로 54분 동안 재생을 처리했다. 엔진이 보고한 지연은 480프레임이고, 30초마다 기록한 20분
동안 출력 끊김은 없었다. 워커는 vst-audio 0.13.1에서 빌드한 것이고 고정한 0.14.0 호스트와 통했다.
LSP는 실리지 않았다. 한 파일에 플러그인(클래스)이 여럿 든 VST3인데, `VSTPlugin:` 문법에는 그중
하나를 고르는 자리가 없다.

**윈도우 플러그인.** `VSTPlugin:` 줄이 가리키는 파일이 PE이면, 안드로이드 엔진이 그 줄만 든
설정으로 Windows 엔진 호스트(릴리스의 `EqualizerAPOHost.exe`, 고치지 않음)를 Wine 아래에 띄우고
블록을 보내 처리된 블록을 받는다. 나머지 설정은 안드로이드 엔진이 그대로 처리한다.

- **프로세스:** 처리 프로세스 하나에 wineserver 하나와 엔진 호스트 하나를 둔다. 필터 인스턴스마다
  작은 Windows 프로그램(릴레이)이 하나씩 떠서, 호스트와는 ASIO 래퍼가 쓰는 링 프로토콜로, 안드로이드
  쪽과는 파이프 둘로 블록을 주고받는다.
- **지연:** 양자는 `max(콜백 최대 크기, 10 ms)` 프레임이다. 오디오 스레드는 블록 n을 보내고 블록
  n-1의 답을 받으므로 호스트를 기다리지 않는다. 지연은 양자 둘에 호스트가 알린 플러그인 지연을
  더한 값이고 `reportLatency`로 보고한다. 48 kHz에서 Dragonfly는 960프레임, zDolbi는 1984프레임이다.
- **무거운 플러그인:** 릴레이는 시작할 때 버릴 인스턴스 하나에 블록을 실제 간격으로 넣어 처리 시간을
  잰다. 90번째 백분위가 블록 주기의 45%를 넘으면 오디오 스레드는 답을 세 블록 뒤에 받고, 지연은
  양자 둘만큼 는다(zDolbi MultiOut은 2944프레임).
- **답이 늦거나 연결이 죽으면:** 답이 1 ms 안에 없으면 그 블록은 놓친 것으로 세고 같은 지연의
  원음을 낸다. 늦게 온 답은 버린다. 파이프가 차면 그 블록은 보내지 않는다. 릴레이나 호스트가
  죽으면 그 인스턴스는 원음을 내고, 설정을 다시 읽어 만든 인스턴스가 호스트를 다시 띄운다.

Termux에서 엔진에 192프레임 콜백을 실시간 간격으로 10초 동안 넣어 쟀다. 1000블록 가운데 Dragonfly는
999블록, zDolbi는 998블록이 제때 돌아왔고(놓친 것은 시작할 때의 블록이다) 오디오 스레드의 처리
호출은 1.3 ms를 넘지 않았다. 릴레이를 죽이면 그 뒤의 출력은 지연된 원음과 샘플까지 같았다.
지연이 0프레임과 37프레임인 시험 플러그인에 임펄스를 넣으면, 정상으로 처리될 때와 원음으로 대신할
때 모두 보고한 지연과 같은 샘플 위치에 나왔다.

기기의 실제 세션에서는 다음을 확인했다.

| 설정 | 결과 |
| --- | --- |
| Dragonfly (윈도우 x64) | 20분에 약 124000블록을 전달하고 1블록을 놓쳤다. 출력 끊김 0. |
| zDolbi-Surround Upmixer (윈도우 x64) | 지연 1984프레임. 처리를 켠 채 설정을 바꿔 넘어간다. |
| zDolbi MultiOut, 출력 프로필과 품질을 낮춘 설정 | 처리된다. |
| zDolbi MultiOut, 기본 설정 | 답을 한 블록 뒤에 받으면 블록의 13%를 놓친다. 세 블록 뒤에 받으면(지연 2944프레임) 60초 동안 6001블록을 모두 전달했다. |

처리를 끄면 Wine 쪽 프로세스는 남지 않는다. 앱을 강제 종료하면 wineserver의 소켓 파일이 남는데,
다시 켜면 서버의 잠금 파일로 살아 있는 서버가 없음을 확인하고 새로 시작한다.

만들면서 드러난 것은 다음과 같다.

- **zDolbi는 프로세스 둘에 나뉘어 뜨지 못한다.** 다른 프로세스에 zDolbi가 살아 있으면 두 번째
  인스턴스가 초기화에서 멈춘다. 한 프로세스 안에서는 둘이 함께 돈다. 설정을 다시 읽으면 옛
  인스턴스와 새 인스턴스가 겹치므로, 인스턴스마다 호스트를 따로 두면 이 플러그인은 설정을 고칠
  때마다 실리지 않는다. 그래서 호스트 하나가 모든 인스턴스를 맡는다. 두 번째 인스턴스는 0.1초에
  뜬다.
- **앞 설정의 플러그인은 다음 설정 변경 때까지 남는다.** 엔진은 설정을 바꾼 뒤 앞 설정을 쥐고
  있다가 그다음 설정을 내보낼 때 놓는다. 그동안 앞 설정의 릴레이(와 격리 호스트의 워커)가 떠 있다.
- **자식 프로세스는 오래 사는 스레드가 띄워야 한다.** 부모가 죽으면 자식도 죽게 하는
  `PR_SET_PDEATHSIG`는 fork한 스레드가 끝날 때 신호를 보낸다. 설정을 읽는 스레드는 일을 마치면
  끝나므로, 그 스레드가 띄운 호스트는 곧 죽었다.
- **무거운지는 실제 간격으로 재야 한다.** 블록을 연달아 넣어 재면 폰의 빠른 코어에서는 MultiOut도
  가볍게 나왔고, 그 판정대로 답을 한 블록 뒤에 받자 실제 세션에서 13%를 놓쳤다.
- **Termux의 숫자는 기기와 다르다.** Termux 프로세스는 백그라운드 CPU 그룹에 있어 코어 넷만 쓴다.
  거기서는 릴레이가 호스트의 완료를 계속 확인해야 MultiOut이 1000블록 중 997블록을 전달했고(코어
  하나를 거의 다 쓴다), 이벤트만 기다리면 28블록이었다. 기기의 포그라운드 서비스에서는 이벤트만
  기다려도 놓친 블록이 없었고 릴레이는 CPU를 쓰지 않았다. 그래서 이벤트 대기가 기본이다.
- **메모리:** 플러그인 하나를 실은 호스트 프로세스는 150~270 MB, 릴레이는 33 MB를 쓴다(RSS). Wine이
  이미지를 익명 메모리로 읽어 올리므로 프로세스 사이에 공유되지 않는다.

세션의 캡처 쪽 언더런은 플러그인이 놓친 블록과 관계없이 생겼다. 폰에서 빌드와 Wine 측정이 함께
돌던 20분 동안에는 언더런을 7번 셌는데 그동안 플러그인이 놓친 블록은 1개였다. 다른 작업이 없던
12분 동안에는 곡이 세 번 바뀌는 사이에도 언더런이 0이었다. 폰에 부하가 있을 때 캡처가 밀리는
까닭은 확인하지 못했다.

확인하지 못한 것은 다음과 같다. 소리를 귀로 듣고 판단한 사람이 없다. 답을 세 블록 뒤에 받을 때의
임펄스 위치는 재지 않았다(한 블록 뒤에 받을 때만 쟀다). 편집기 화면에서는 이 플러그인을
고를 수 없어(플러그인 시트는 glibc 플러그인을 거절하고, 윈도우 플러그인은 Wine 드라이브 안에 있어야
한다) 설정을 손으로 썼다. 세션은 2채널이라 업믹서의 나머지 출력은 버려진다. 한 시간을 넘는 재생과
배터리 소모는 재지 않았고, 다른 기기에서는 돌리지 않았다.

#### 윈도우 플러그인 필터를 저장소에 넣은 것 (2026-12-04)

위 실험의 필터를 실험 전용 부분을 빼고 저장소에 넣었다. 런타임(Wine, FEX, glibc와 리눅스
라이브러리)과 그것을 띄우는 런처, 앱 쪽 연결은 아직 저장소에 없다. 그래서 이 코드는 저장소의
코드로 빌드한 앱에서는 아직 켜지지 않는다.

- **들어온 것:** `filters/WineHostVstFilter`(필터), `vst/winehost/`(호스트·서버·릴레이를 띄우고 거두는
  런타임과 필터·릴레이가 함께 쓰는 형식 `Wire.h`), `android/winehost/relay.c`(Wine 아래에서 도는
  Windows 프로그램의 소스)다. POSIX 빌드에만 들어가고(`EAPO_VST_WINE_HOST`, 기본 켬) Windows 프로젝트는
  건드리지 않는다.
- **켜지는 조건:** 환경 변수 `EAPO_XT_WINE_HOST_NATIVE`(런처가 있는 폴더)와
  `EAPO_XT_WINE_HOST_PAYLOAD`(런타임이 풀린 폴더)가 둘 다 있고, `VSTPlugin:` 줄의 파일이 `MZ`로
  시작할 때다. 아니면 전과 같이 격리 호스트로 간다. 나머지 변수는 `docs/EnvironmentVariables.md`에 있다.
- **실험과 달라진 것:** 답을 몇 블록 뒤에 받을지(1 또는 3)를 릴레이가 첫 인사(Hello, 형식 버전 2)에
  실어 보낸다. 릴레이는 무거운 플러그인에서도 완료 이벤트만 기다린다(Termux에서 쓰던 계속 확인하는
  방식과 코어 고정은 뺐다). 서버를 새로 띄울 때 강제 종료로 남은 인스턴스 폴더를 지운다.
- **테스트:** `Tests/WineHostTests`는 Wine 없이 돈다. wineserver, Windows 호스트, 릴레이를 흉내 내는
  작은 프로그램 둘을 런타임이 실행하는 이름으로 두고, 필터를 실제와 같은 프로세스 구성으로 돌린다.
  신호와 지연, 임펄스 위치(지연 0·37프레임 × 답을 1·3블록 뒤에 받는 경우, 정상 처리와 릴레이가 죽은
  뒤 모두), 릴레이와 호스트가 죽을 때, 호스트를 다시 띄우는 것, 두 인스턴스가 한 호스트를 쓰는 것,
  느린 릴레이와 멈춤 뒤의 회복, 거절하는 경우들, 죽은 소켓과 남의 서버, 남은 폴더 정리, 처리 중
  무할당을 본다. CI의 리눅스 호스트 job(x86_64, aarch64)이 이 스위트를 돌린다. 앞 절에서 확인하지
  못했다고 적은 '답을 세 블록 뒤에 받을 때의 임펄스 위치'는 이 테스트로 확인했다.
- **실제 런타임으로 확인한 것:** 같은 실행 파일의 수동 모드(`WineHostTests --real`)로 Termux의 런타임
  사본에서 Dragonfly 999/1000, zDolbi 994/1000 블록을 전달했다. 설치된 앱에서는 이 판을 아직 돌리지
  않았다(실험 판으로만 돌렸다).

런타임은 사용자가 따로 받게 하지 않고 APK에 넣기로 정했다(2026-12-04). 런타임을 받으려고 인터넷
권한을 넣지 않기 위해서다. 넣는 방법과 빌드는 다음 절에 있다.

#### 런타임을 CI가 만들어 APK에 넣은 것 (2026-12-04)

실험에서 손으로 모아 쓰던 런타임을 고정한 입력에서 다시 만들어 내는 빌드로 바꾸고, CI가 그것을
APK에 넣는다. 앱이 이 런타임을 풀어 쓰는 부분은 아직 없다. 그래서 이 판의 APK는 런타임을 담고만
있고, 리눅스·윈도우 플러그인은 여전히 앱에서 돌지 않는다.

- **만드는 법:** `android/scripts/build-vst-runtime.sh all`(본체는 `android/runtime/build.py`)이 Ubuntu
  24.04 ARM64에서 `runtime.zip`, 그 SHA-256을 적은 `runtime.sha256`, 풀었을 때의 크기를 적은
  `runtime.size`, GNU 로더 `native/libvst_rtld.so`를 만든다. 내려받는 압축 파일은 모두 `android/runtime/runtime.lock.json`에 SHA-256으로 고정했고,
  그 안에서 꺼내 싣는 파일도 그 파일에 한 줄씩 적혀 있다. 워커의 크레이트는 고정한 vst-audio 소스의
  `Cargo.lock`이 이름과 체크섬을 정한다. 네트워크는 `fetch` 단계만 쓴다.
- **들어 있는 것(파일 516개, 풀면 409 MB, zip은 111 MB):**
  - GNU 로더와 libc는 Termux의 glibc 2.44 바이너리 패키지에서 꺼낸다. 로더와 libc에서 명령 하나씩
    (각 4바이트)을 바꿔, Termux가 넣은 '익명 실행 메모리로 다시 시도'하는 동작 대신 커널의 오류를
    그대로 돌려주게 했다. 앱 안에서는 그 재시도가 정책에 걸려 프로세스가 죽기 때문이다.
  - 리눅스 라이브러리 39개와 libgcc_s는 우분투 24.04 패키지 36개에서 고치지 않고 꺼낸다.
  - glibc용 워커는 고정한 vst-audio(v0.14.0)를 `aarch64-unknown-linux-gnu` release로 빌드한다.
  - Wine과 FEX는 Hangover 11.16 릴리스의 패키지에서 고치지 않고 꺼낸다(오디오·Wayland 드라이버 셋은
    쓰지 않아 뺐다). Wine의 유닉스 쪽 셋(로더, `ntdll.so`, `wineserver`)만 같은 판의 소스에
    `android/runtime/wine-app-layout.patch`(파일 8개)를 대어 다시 빌드한다. 패치가 바꾸는 것은 앱의
    파일 배치에 맞춘 경로(서버 폴더, NLS 폴더, 로더 이름)와 앱 안에서 금지된 동작(ptrace, 루트로 가는
    드라이브 링크, 앱 데이터 파일의 실행 권한, wineboot 실행)을 하지 않게 하는 것이다.
  - Windows 쪽은 릴리스 2.94.0(x64 SSE2)의 엔진 호스트와 그 DLL, 그리고 이 저장소의 소스로 MinGW가
    빌드하는 릴레이다.
  - 구성 요소마다의 라이선스 고지(파일 209개)와, 출처·판·고친 내용을 적은 `licenses/README.md`가 함께
    들어간다. 이것은 고지 목록이고 법률 검토는 아니다.
- **APK에 들어가는 자리:** 실행해야 하는 셋(GNU 로더 `libvst_rtld.so`, 런처 `libvst_wine.so`와
  `libvst_wineserver.so`)은 워커와 같은 까닭으로 네이티브 라이브러리 폴더에 들어간다. 런처는
  `android/winehost/launcher.c`를 엔진 빌드(`android/engine/CMakeLists.txt`)가 NDK로 만든다. 나머지는
  `assets/vst-runtime.zip`과 그 옆의 `vst-runtime.sha256`, `vst-runtime.size`로 들어가고, 앱이 자기 파일
  폴더에 풀어 쓴다.
  `Editor/android.pri`는 런타임이 빌드되어 있을 때만 이것들을 넣는다.
- **푸는 규칙:** zip에는 링크와 실행 권한이 없다. 받는 쪽이 `links.tsv`의 링크 99개(C: 드라이브 하나와
  system32의 DLL들, 모두 풀린 폴더 안을 가리킨다)를 만들고, `home`과 `tmp` 폴더를 만들고, 런처가
  `--cpu-registry`로 알려 주는 그 기기의 CPU 값만 담은 레지스트리 파일을 쓴다. 폰에서 만들어 쓰던
  레지스트리와 사용자 폴더는 필요 없어 싣지 않는다. `build.py materialize`가 같은 일을 Termux에서 한다.
- **확인한 것:** 이 빌드로 만든 런타임을 Termux에 풀어 `WineHostTests --real`로 Dragonfly 999/1000,
  zDolbi 999/1000 블록을 전달했고, 새 워커로 리눅스 Dragonfly를 999/1000 블록 전달했다. 같은 기계에서
  두 번 만든 zip은 바이트까지 같았다(고정 파일을 줄이기 전 판으로 확인했고, 줄인 뒤에는 파일 516개 중
  내용이 달라진 것이 문서 둘뿐인 것을 확인했다).
  CI의 arm64 러너에서는 입력을 모두 새로 받아 만드는 데 2분 반쯤 걸렸고(받기 39초, Wine 35초, 워커 20초,
  조립 40초), 런타임을 넣은 APK는 141.9 MB였다.
- **확인하지 못한 것:** 이 런타임을 설치된 앱 안에서 돌리지 않았다(앱 쪽 연결이 없다). 다른 컴파일러
  판에서도 같은 바이트가 나오는지는 보지 않았다. Termux의 패키지 주소는 새 판이 나오면 없어질 수 있어,
  그때는 CI가 보관한 내려받은 파일로만 다시 만들 수 있다.

### 5. 빌드와 CI

CI(`.github/workflows/android.yml`)는 job 넷으로 이 판을 확인한다(2026-12-04 기준).

- **엔진 job:** 고정한 NDK로 엔진, 시험 실행 파일, 세션 라이브러리를 arm64용으로 빌드해 아티팩트로
  올린다. 러너가 x86_64라 만든 것을 실행하지는 못한다.
- **호스트 job:** 같은 POSIX 소스를 러너 자신을 위해 빌드해 엔진과 세션의 스위트를 돌리고,
  Windows의 오디오 회귀 기준과 대조하고, 캡처 링을 Java 생산자와 C++ 소비자로 왕복시킨다.
  x86_64 러너와 arm64 러너에서 한 번씩 돈다.
- **런타임 job:** arm64 러너에서 리눅스·윈도우 플러그인용 런타임을 만든다. 빌드에 영향을 주는
  파일이 바뀌지 않았으면 앞선 실행이 만든 것을 캐시에서 꺼내 쓴다. 만든 것이든 꺼낸 것이든 zip이
  이름 파일의 해시와 맞는지, 링크나 실행 권한이 든 항목이 없는지 검사한다.
- **Editor job:** 고정한 Qt로 APK를 만들어 패키지가 선언하는 것과 담은 것을 검사한다. 담긴
  라이브러리가 필요로 하는 라이브러리가 패키지나 플랫폼에 있는지도 여기서 본다. 런타임의 로더와
  zip이 런타임 job이 만든 것과 바이트까지 같은지도 본다. 그 뒤 앱의 JVM 단위 시험과 lint를 돌린다.
  APK는 올리지 않는다.

안드로이드(bionic)용으로 빌드한 시험 실행 파일은 CI에서 돌지 않는다. 격리형 VST 스위트
(`IsolatedVstTests`)가 여기에 들고, 지금은 기기의 Termux에서 돌린다.

## 검토한 방안

1. **RootlessJamesDSP 방식(MediaProjection과 세션 음소거):** 두 문제가 그대로 남는다.
2. **세션마다 DynamicsProcessing을 붙이는 방식(Wavelet):** 프로젝션도 재라우팅도 없이 모든 앱에
   붙는다. 하지만 내장 효과의 EQ와 압축기만 쓸 수 있어 컨볼루션, VST, 식 필터를 처리할 수 없다.
3. **REMOTE_SUBMIX를 바로 녹음하는 방식(scrcpy의 output):** `CAPTURE_AUDIO_OUTPUT`만 있으면
   되지만 UID를 뺄 수 없어 우리가 낸 소리가 다시 들어온다.
4. **루트(효과 라이브러리를 Magisk 모듈로 설치):** 원래 JamesDSP의 방식이다. 루트가 있어야 하므로
   기본 방식으로 삼지 않는다. 나중에 선택지로 더할 수는 있다.

## 결과

- **지연:** r_submix 파이프만 약 4096프레임(48 kHz에서 약 85 ms)이고, 출력 지연이 더해진다.
  영상은 소리보다 그만큼 앞선다. 이 지연은 필터가 아니라 소리를 받고 내보내는 구조에서 생기므로,
  기본 처리에 지연을 붙이지 않는다는 [지연 정책](../LatencyPolicy.ko.md)과 따로 다룬다. 실제
  수치는 스파이크에서 잰다.
- **16비트 입력:** AOSP의 r_submix는 16비트 PCM만 낸다. 처리 자체는 지금처럼 64비트로 한다.
- **처리되지 않는 소리:** 출력 장치를 직접 고른 앱(`setPreferredDevice`, USB DAC 전용 플레이어
  등), 먼저 등록된 다른 정책이 가져간 소리, 셸 UID로 도는 프로세스(Shizuku 자신과 adb로 띄운
  프로세스), MMAP만 허용하는 앱.
- **도우미가 죽으면:** AudioService가 BECOMING_NOISY를 보내 재생이 멈춘다. 정책도 함께 사라지므로
  다시 재생하면 처리되지 않은 원래 소리가 난다.
- **재부팅:** Shizuku를 다시 켜야 한다(무선 디버깅으로 자동 시작 가능). RootlessJamesDSP는 권한을
  한 번 받으면 재부팅 뒤에도 돌지만 이 방식은 그렇지 않다.
- **권한의 근거:** 셸의 `MODIFY_AUDIO_ROUTING`에는 CTS 시험용이라는 주석이 달려 있다. 구글이
  빼면 이 방식은 막힌다.
- **Shizuku 자체의 상태:** 공식 Shizuku 13.6.0은 Android 17에서 설치된 앱 목록을 읽지 못한다
  (`IPackageManager.getInstalledPackages`의 반환 형식이 바뀌었다, RikkaApps/Shizuku#1988). 인증된 앱
  목록이 비고, SM-S948N에서는 새 앱의 권한 창이 뜨지 않는 일도 있었다. 고쳐진 포크가 여럿 있다.
  앱은 Shizuku가 연결됐는데 권한을 받지 못하는 경우를 따로 안내해야 한다.

## 기기에서 확인한 것 (2026-12-02, SM-S948N, Android 17, One UI 9)

adb 셸(UID 2000)에서 `app_process`로 도우미를 직접 띄워 확인했다(`android/capture-spike`의
`HelperMain`). 소리는 Termux UID에서 AAudio로 낸 -12 dBFS 사인파다(`tools/tone.cpp`). 재생은 하지
않고 받기만 했고, 미디어 음량은 0이었다.

- `registerAudioPolicy`가 0(성공)을 돌려주었다. `dumpsys media.audio_policy`에는 `MIX_TYPE_PLAYERS`,
  `MIX_ROUTE_FLAG_LOOP_BACK`, `AUDIO_DEVICE_OUT_REMOTE_SUBMIX`, `RULE_EXCLUDE_UID 2000`과 usage
  세 가지가 그대로 나온다. 녹음은 48 kHz 스테레오 16비트로 열렸다(버퍼 3024프레임).
- 캡처를 허용한 소리(`ALLOW_CAPTURE_BY_ALL`)는 최댓값 -12.0 dBFS, RMS -15.0 dBFS로 들어왔다.
  보낸 값과 같다. 미디어 음량이 0이어도 그대로였다.
- **캡처를 거부한 소리(`ALLOW_CAPTURE_BY_NONE`)도 같은 값으로 들어왔다.** usage MEDIA, GAME,
  UNKNOWN 모두 그랬다. Spotify와 Chrome이 쓰는 것이 이 설정이다.
- 받는 동안 `dumpsys media_projection`은 `null`이었다. 프로젝션이 없으므로 알림 가림이 걸릴 조건이
  없다.
- 셸에 기록된 앱 작업은 `RECORD_AUDIO_OUTPUT`이었고 `RECORD_AUDIO`는 아니었다.
- 끝낼 때 정책은 정상으로 풀렸다.

Shizuku를 거치는 길도 같은 날 확인했다. 스파이크 앱이 Shizuku 사용자 서비스로 도우미를 띄우고,
도우미가 받은 소리를 공유 메모리 링으로 넘겨 앱이 재생했다. 캡처를 거부한 시험음이 -12.0 dBFS로
들어왔고 AudioTrack의 언더런은 0이었으며, 멈추면 정책이 풀렸다. 여기서 알게 된 제약이 둘 있다.

- **백그라운드에서는 처리를 시작할 수 없다.** 화면이 꺼진 상태에서 앱이 포그라운드 서비스를
  시작하려 하자 `ForegroundServiceStartNotAllowedException`이 났다. 처리는 사용자가 앱 화면에서
  켜야 하고, 재부팅 뒤 자동으로 켜려면 따로 길이 필요하다(빠른 설정 타일 등).
- **AudioTrack의 최소 버퍼가 크다.** 48 kHz 스테레오에서 5760프레임(120 ms)이었다. 출력은
  AAudio의 저지연 스트림으로 낸다.

지연도 쟀다. 재는 대상은 소리를 내는 쪽이 쓴 순간부터 도우미가 그 샘플을 읽는 순간까지다
(둘 다 `CLOCK_MONOTONIC`, 읽기는 240프레임 단위).

| 상황 | 값 |
|---|---|
| 무음 뒤 첫 소리(8회) | 중앙값 89.7 ms (35.9~93.7) |
| 이어지는 소리 안의 음량 변화(6회, 깊은 버퍼 스트림) | 중앙값 158.6 ms (105.0~161.6) |
| 같은 스트림이 스스로 보고한 지연, 재라우팅 없음 | 288.7 ms (버퍼 5760프레임) |
| 같은 스트림이 스스로 보고한 지연, 재라우팅 중 | 88.7~130.7 ms (버퍼 2016~4032프레임) |

깊은 버퍼로 재생하는 음악 앱은 원래도 쓴 뒤 약 0.29초 뒤에 소리가 난다. 재라우팅하면 우리가
읽는 데까지 약 0.16초이고, 여기에 세션의 대기열(약 16~24 ms)과 우리 출력의 지연이 더해진다.
그래서 음악만 들을 때는 체감 지연이 늘지 않을 수 있다. 하지만 영상 앱은 자기 스트림이 보고하는
지연(재라우팅 중 약 0.09~0.13초)에 그림을 맞추므로, 그림이 소리보다 약 0.1초 앞설 것으로
계산된다. 이 값은 위 숫자에서 계산한 추정이고 실제 화면으로 재지는 않았다.

아직 확인하지 못한 것은 실제 앱(Spotify, Chrome)의 소리, 처리한 소리의 음질, 스피커까지의 전체
지연, 화면에서 알림이 실제로 보이는지, 정책을 풀 때 재생이 멈추는지, 블루투스 출력이다.

## 앱으로 확인한 것 (2026-12-03, 같은 기기)

Editor APK에 처리 서비스를 넣은 판(PR #576)을 설치해 확인했다. 앱 바의 토글로 처리를 켜면 Shizuku
사용자 서비스로 도우미가 뜨고, 포그라운드 서비스와 알림이 생기며, 받은 소리가 엔진을 거쳐 AAudio로
나간다.

- 음악이 재생되는 110.6초(5,308,608프레임) 동안 언더런, 재동기화, 출력 스트림의 xrun이 모두 0이었다.
  시작할 때 31프레임을 늦었다고 버린 것이 전부다. 렌더 콜백 한 번에 걸린 가장 긴 시간은 1.1 ms였다
  (콜백 한 번이 다루는 양은 192프레임, 4 ms까지다).
- 세션이 대기열에 두는 양은 1312프레임(27.3 ms)이고, 출력 스트림이 보고한 지연은 31~33 ms였다.
  캡처에서 우리가 읽는 데까지의 지연(위 표)에 이 둘이 더해진다. 스피커까지의 전체 지연은 재지 않았다.
- Spotify를 재생하는 동안 `dumpsys audio`의 재생기 기록에서 Spotify의 소리가 캡처 장치로 가고 우리
  출력이 따로 나가는 것을 확인했다.
- 필터가 걸리는지는 숫자로 쟀다. -40 dBFS 5 kHz 시험음을 틀어 둔 채 편집기에서 피킹 카드(5 kHz,
  -20 dB, Q 2)의 전원을 누르면, 세션 통계의 출력/입력 최대 레벨이 켬 -19.9 dB, 끔 0.0 dB,
  켬 -19.8 dB였다. 저장 한 번에 다시 읽기도 한 번이었다.

기기에서 처음 드러나 고친 것이 넷 있다. 그때까지의 시험은 이것들을 잡지 못했다.

- **공유 메모리의 크기:** 도우미가 넘기는 `SharedMemory`의 디스크립터는 이 기기에서 ashmem이라
  `fstat`의 크기가 0이다. 세션은 `ASharedMemory_getSize`로 크기를 읽는다.
- **캡처가 오는 묶음:** 재라우팅된 소리를 읽는 `AudioRecord`는 240프레임씩 읽어도 약 1000프레임
  (20 ms) 묶음으로 준다. 대기열을 5 ms 주기에 맞춰 잡았더니 프레임의 절반이 늦었다고 버려지고
  1초에 48번쯤 언더런이 났다. 도우미가 주기를 960프레임으로 알리고 링은 8192프레임으로 잡는다.
  고친 뒤 가장 큰 묶음은 1008프레임이었다.
- **액션 바:** QtActivity는 액션 바를 요청하고, 안드로이드가 그리는 액션 바가 Qt 화면을 덮어 폰의
  앱 바를 가린다. 액티비티에 제목 없는 테마를 준다(PR #580에 있다).
- **설정 감시:** 편집기는 임시 파일을 쓴 뒤 이름을 바꿔 `config.txt`를 저장하는데, POSIX용 감시가
  그 이름 바꾸기를 놓쳐 엔진이 한 번 전의 저장으로 재생했다(PR #581). 위의 필터 측정은 고친 뒤의
  값이다.

아직 확인하지 못한 것은 처리한 소리를 사람이 귀로 들은 음질, 화면에서 알림이 실제로 보이는지,
마이크 표시가 뜨는지, 빠른 설정 타일, 정책을 풀 때 재생이 멈추는지, 블루투스 출력, 스피커까지의
전체 지연이다.
