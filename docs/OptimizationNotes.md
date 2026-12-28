# Optimization Notes

이 문서는 `codex/optimization-pass` 작업에서 확인한 최적화 후보와 처리 결과를 정리합니다.

## 확인 범위

- C/C++ 소스와 헤더 285개, 약 3만 줄을 확인했습니다.
- 주요 대상은 오디오 처리 경로, 필터 구현, VST 처리, 설정 파싱, Qt 도구, 빌드 파일입니다.
- 빌드 파일은 `EqualizerAPO.sln`, 각 `.vcxproj`, Qt `.pro`, GitHub Actions 파일을 기준으로 확인했습니다.

## 완료한 작업

### 오디오 처리 경로

- `FilterEngine::process(float** ...)`에서 매 블록마다 만들던 `std::vector<double*>` 임시 배열을 멤버 버퍼로 옮겼습니다.
- `FilterConfiguration`의 채널별 샘플 버퍼를 채널마다 따로 할당하지 않고 한 번에 할당하도록 바꿨습니다. 설정 로딩 때 할당 횟수가 줄고, 샘플 버퍼가 더 연속적으로 배치됩니다.
- `FilterEngine::addFilters`는 필터 포인터 벡터를 값으로 받지 않고 참조로 받도록 바꿨습니다.

### VST 처리

- `VSTPluginFilter`의 지연 보정에서 매 오디오 블록마다 임시 버퍼를 할당하던 코드를 초기화 시점의 재사용 버퍼로 바꿨습니다.
- VST 지연 보정에서 겹치는 메모리를 `memcpy`로 옮기던 부분을 안전한 순서와 `memmove`로 바꿨습니다.
- VST 플러그인이 입출력 채널 수를 0으로 보고할 때 0으로 나누는 상황을 막았습니다.

### 메모리 해제

- `new[]`로 만든 배열을 `delete`로 해제하던 부분을 `delete[]`로 고쳤습니다.
- 대상 파일은 `AnalysisThread`, `ConvolutionFilter`, `GraphicEQFilter`, `WindowsRegistry`, `WideString`, `VoicemeeterAPOInfo`입니다.

### 설정과 보조 코드

- `ChannelLayout::getChannelNames`에서 결과 벡터 크기를 미리 예약하고, 맵 조회를 한 번만 하도록 바꿨습니다.
- `text::join`은 `wstringstream` 대신 크기를 미리 예약한 `std::wstring`에 붙이도록 바꿨습니다.
- `RegexSearchFunction`은 정규식 매치 결과 벡터 크기를 미리 예약하도록 바꿨습니다.
- `Benchmark`의 임시 경로 버퍼 크기 계산을 문자 배열 기준으로 고쳤습니다.

## 검토했지만 이번 작업에서 바꾸지 않은 항목

- `PreampFilter`와 `BiQuadFilter`에는 이미 SIMD 경로가 있습니다. 더 큰 변경은 수치 결과와 CPU별 분기 확인이 필요해서 이번 작업에서는 건드리지 않았습니다.
- `IIRFilter`는 샘플마다 이전 상태를 참조하므로 큰 폭의 SIMD 변경이 어렵습니다. 상태 이동 방식을 바꾸려면 별도 테스트가 필요합니다.
- `ConvolutionFilter`와 `GraphicEQFilter`는 초기화 비용이 크지만, 실제 블록 처리는 `libHybridConv`에 맡기고 있습니다. 이번 작업에서는 배열 해제 오류만 고쳤습니다.
- Qt GUI 쪽은 사용자 조작 비용이 중심입니다. 오디오 실시간 처리보다 우선순위가 낮아서 안전한 범위의 작은 할당 개선만 반영했습니다.
- CI와 설치 스크립트는 빌드 순서와 산출물 배치가 맞습니다. 동작과 직접 관련 없는 정리는 이번 PR에 넣지 않았습니다.

## 검증 기준

- C++ 프로젝트는 `EqualizerAPO.sln`의 Release 빌드를 우선 확인합니다.
- Qt 도구는 가능한 경우 `Editor`, `DeviceSelector`의 qmake 빌드를 확인합니다.
- 전체 로컬 빌드가 환경 문제로 막히면, 실패 원인과 실행한 명령을 PR에 남깁니다.

## 로컬 검증 결과

2026-05-22에 아래 명령을 실행했습니다.

- TheFireKahuna 쪽 GitHub Actions artifact는 확인 시점에 모두 만료되어 있었습니다.
- 대신 각 저장소의 GitHub Release 자산을 `deps/`에 설치했습니다.
- Visual Studio Build Tools 2026에는 ATL 구성 요소가 없어 `atls.lib` 링크 오류가 났고, `Microsoft.VisualStudio.Component.VC.14.51.ATL`을 추가 설치했습니다.
- Qt 6.10.1 `win64_msvc2022_64`는 공식 Qt 저장소에서 `qtbase`, `qttools`, `qtsvg`, `qttranslations` 패키지를 받아 `Qt/`에 설치했습니다.
- `Common`, `EqualizerAPO`, `Benchmark`, `VoicemeeterClient`는 Release x64 MSBuild 재빌드가 통과했습니다.
- `Editor`, `DeviceSelector`, `UpdateChecker`는 qmake/nmake Release x64 빌드가 통과했습니다.
- 세 Qt 실행 파일은 `windeployqt --release --no-opengl-sw` 배포가 통과했고, `platforms/qwindows.dll`과 SVG 플러그인이 배치됐습니다.
- `Benchmark.exe --help` 실행이 통과해 콘솔 실행 파일의 DLL 로딩을 확인했습니다.
- `EqualizerAPO.sln` 전체 MSBuild는 Qt VS Tools의 `QtMsBuild` 파일이 없어 `DeviceSelector.vcxproj`, `UpdateChecker.vcxproj`에서 실패합니다. CI와 로컬 검증은 이 두 프로젝트를 qmake로 빌드합니다.

## 2026-07-16 멀티코어 및 Qt 재구성 패스

### 적용한 최적화

- `ParallelExecutor`를 설정 준비 전용 Module로 추가했습니다. 호출 스레드도 작업자로 참여하고, 동시성은 하드웨어 스레드 수와 16개 상한 중 작은 값으로 제한합니다. 첫 예외가 발생하면 새 작업을 중단하고 생성한 스레드를 모두 합류한 뒤 원래 예외를 다시 던집니다.
- `ConvolutionFilter`, `GraphicEQFilter`, `MultiConvolutionFilter`의 서로 독립적인 `HConvSingle` 초기화를 병렬화했습니다. FFTW plan 생성은 기존 planner 잠금 아래에 있고, plan 실행과 인스턴스별 버퍼 준비는 병렬로 진행됩니다.
- 큰 다채널 IR의 planar 변환을 채널 단위로 병렬화했습니다. 작은 IR은 스레드 생성 비용이 더 크므로 기존 순차 루프를 유지합니다.
- `HConvSingleArray`는 완료된 prefix만 추적하던 소유권 모델을 없앴습니다. 모든 C 슬롯을 먼저 영 상태로 만들고 전체 capacity를 닫으므로 병렬 작업이 어떤 순서로 끝나거나 중간 실패해도 정리가 안전합니다.
- Qt modern-card 재구성은 `FilterCardBuildPlan` Seam에서 descriptor와 scope를 한 번만 준비합니다. 행 GUI 선택, 카드 생성, 스킨 정보가 같은 결과를 공유하므로 한 줄당 반복되던 정규식/inline-expression 해석이 사라집니다.
- 고정 `QRegularExpression`은 재사용하고, 타입 배지 SVG tint 결과는 resource/color/size/DPR 키로 `QPixmapCache`에 보관합니다. 동일한 채널 배지 목록도 다시 만들지 않습니다.

### 의도적으로 제외한 항목

- (2026-11-19에 Convolution과 MultiConvolution에 한해 뒤집었습니다. 아래 '2026-11-19 실시간 컨볼루션 병렬 처리' 절을 보십시오.) 오디오 callback 안에 영구 worker pool을 두지 않았습니다. endpoint마다 별도 callback이 실행되는 환경에서 일반 작업자 스레드를 기다리면 MMCSS 우선순위 역전과 다중 endpoint 경합이 생길 수 있습니다. 현재 AVRT 경로에는 새 할당, mutex, 예외, 로그가 없습니다.
- 필터 체인 전체 병렬화는 적용하지 않았습니다. 필터가 앞 단계의 채널/버퍼 출력을 다음 단계 입력으로 소비하므로 일반적인 병렬 실행은 DSP 순서와 결과를 바꿉니다.
- `MultiConvolution` 합산 루프의 SIMD 변경은 이번 패스에서 제외했습니다. 곱셈-덧셈 결합 여부가 마지막 비트를 바꿀 수 있어, 별도 수치 계약과 기준 데이터 갱신 없이 적용하지 않습니다.
- Qt 카드 widget virtualization은 장기 후보로 남겼습니다. 현재 스킨 Interface가 각 행의 실제 QWidget과 body editor를 구성하므로, viewport 재활용은 별도 상태 모델과 포커스/접근성 설계가 필요한 독립 프로젝트입니다.

### CI 회귀 경계

- `EngineOrchestrationTests`가 병렬 작업의 exactly-once 실행과 예외 합류/전파를 검사합니다.
- `HybridConvTests`가 뒤쪽 슬롯을 먼저 초기화한 배열도 반복 정리 가능한지 검사합니다.
- `EditorLogicTests`가 build plan의 descriptor/scope/dynamic-line 결과를 기존 계산과 대조합니다.
- offscreen skin-switch test의 재구성 상한은 문서의 행 수에 비례합니다. 코드 기본값은 행당 60 ms이고, CI는 `EAPO_SWITCH_ROW_LIMIT_MS=20`/`EAPO_SWITCH_ROW_WARN_MS=10`으로 조입니다(`.github/scripts/Invoke-EditorOffscreenTest.ps1`). 시험 문서는 명령이 늘 때마다 여섯 행씩 길어지므로, 5초로 고정한 상한은 372행에서 느린 러너의 정상 속도(행당 13.7 ms)와 겹쳤습니다. 공유 러너의 속도 편차 때문에 한계는 환경 변수로 조정 가능하게 두었고, 로컬 장시간 검증을 반복하지 않고 PR의 AVX2 CI를 성능·수명 회귀 판정 기준으로 사용합니다. (감사 #250 F051: 이전 서술의 "4초"는 실제 CI 값과 어긋난 낡은 기록이었습니다.)

## 2026-11-19 실시간 컨볼루션 병렬 처리

메인테이너의 결정으로, 7월에 제외했던 '오디오 callback 안의 worker'를 Convolution과 MultiConvolution의 컨볼버 유닛에 한해 들였습니다. 메인테이너의 실제 설정(업믹서 VST 뒤에 2초 BRIR 22유닛)에서 블록 시간의 절반이 서로 독립인 유닛을 차례로 도는 데 쓰였기 때문입니다.

### 적용한 것

- `runtime/concurrency/RealtimeFanOut`(`eapo::rt::FanOut`)이 프로세스에 하나뿐인 작업자 팀을 관리합니다. 작업자는 최대 7개이고 MMCSS 'Pro Audio'에 들어가며, 일이 없을 때는 이벤트에서 잡니다. 팀은 필터가 쥔 Lease가 처음 생길 때 시작하고 마지막 Lease가 풀릴 때 멈춥니다. 정적 소멸이나 DllMain에서는 건드리지 않습니다.
- `FanOut::run`은 할당, 대기 잠금, 예외, 로그 없이 작업을 정확히 한 번씩 실행합니다. 호출한 오디오 스레드도 작업을 가져갑니다. 작업자가 제때 깨지 않으면 호출자가 전부 처리합니다. 다른 엔드포인트가 팀을 쓰고 있으면 기다리지 않고 혼자 처리합니다.
- 늦게 깬 작업자는 끝난 작업의 context에 닿지 못합니다. epoch, 열림 비트, 참여 수를 원자 값 하나에 담아, 호출자가 닫은 뒤에는 참여 CAS가 실패합니다.
- 작업자는 작업마다 호출자의 FP 제어 상태(FTZ/DAZ)를 그대로 받습니다. MultiConvolution은 유닛마다 따로 계산하고 합산은 전과 같은 순서로 오디오 스레드가 합니다. 그래서 출력은 순차 실행과 비트 단위로 같고, 테스트가 `memcmp`로 확인합니다.
- 작은 작업은 나누지 않습니다. `유닛 수 x 블록 x 파티션 수`가 24576 미만이면 순차로 돕니다. 근거가 된 측정은 `filters/ConvolverProcess.h`의 주석에 있습니다.
- 끄는 방법은 Editor의 설정 메뉴에 있는 '멀티코어 컨볼루션 처리'(레지스트리 `ParallelConvolution`, 기본값 켜짐)입니다. 바꿀 때마다 Windows가 관리자 승인을 요청합니다.

### 7월의 우려에 대한 답

- 우선순위 역전: 작업자를 MMCSS로 올리고, 호출자의 스핀은 PAUSE 64회로 제한한 뒤 이벤트로 기다립니다(`asio/EngineHostCore.cpp`가 기록한 MMCSS 스핀 문제를 따랐습니다).
- 다중 endpoint 경합: 작업 슬롯이 하나이고, 못 잡은 쪽은 순차로 돕니다.
- 남은 한계: 이미 작업을 가져간 작업자를 Windows가 늦게 돌리면 호출자는 그 작업이 끝나기를 기다립니다. 최악 시간이 순차 실행보다 나빠지지 않는다고 보장하지는 못합니다.

### 측정 (이 PC, 실제 설정, 48 kHz 스테레오 30초, 변경 후는 세 번 중 중앙값)

| 블록 | 블록 시간 중앙값 전 → 후 (us) | p99 전 → 후 (us) | MultiConvolution 평균 전 → 후 (us) |
| --: | --: | --: | --: |
| 480 | 1433 → 1033 | 2996 → 2103 | 814 → 393 |
| 128 | 481 → 290 | 1583 → 1150 | 333 → 137 |
| 64 | 214 → 105 | 1170 → 906 | 203 → 81 |

최대값은 실행마다 크게 달라(480에서 2582~4173 us, 변경 전 3916 us) 개선을 확인하지 못했습니다. 실제 audiodg 안에서의 동작과 여러 endpoint가 동시에 도는 경우는 측정하지 않았습니다.

## 2026-07-16 공유 convolution 필터뱅크

- `HConvSingle`을 불변 필터뱅크와 채널별 런타임 상태로 분리했습니다. 필터뱅크는 주파수 영역 IR 파티션만 소유하며 `shared_ptr<const ...>`로 수명이 관리됩니다. history, mix slab, DFT 작업 버퍼와 FFTW plan은 계속 각 채널이 따로 소유합니다.
- GraphicEQ는 합성 IR을 한 번만 변환합니다. Convolution은 서로 다른 IR 채널마다 한 번, MultiConvolution은 실제로 참조한 IR 채널마다 한 번만 변환하며, 같은 IR을 쓰는 나머지 출력은 완성된 뱅크를 공유합니다.
- 공개 `HConvSingle` Interface의 필터 파티션 포인터를 `const`로 바꿔 오디오 처리 경로가 공유 뱅크를 수정할 수 없게 했습니다. AVRT 경로의 연산 순서와 채널별 상태는 바뀌지 않았습니다.
- `HybridConvTests`는 형제 인스턴스가 동일한 필터뱅크와 서로 다른 가변 버퍼를 갖는지, 원본 인스턴스를 먼저 닫아도 공유 소유권으로 convolution 출력이 유지되는지 검사합니다.

## 2026-12-11 쉬다 깬 코어와 CPU 관리 옵션

### 무엇을 쟀는가

메인테이너의 체인(업믹서 VST 뒤에 2초 BRIR 22유닛, 48 kHz, 480프레임)에서 서비스 로그의 가장 긴 블록이 8.9 ms까지 나왔습니다. 평균 CPU 사용은 낮았으므로 컨볼루션의 캐시 적중부터 확인했습니다.

- 22유닛은 약 68 MB를 쓰고 블록마다 약 16 MB를 읽습니다. 측정한 PC(i5-12600KF)의 L3는 20 MB라서 매번 메모리에서 읽습니다. 한 스레드로 블록을 연달아 돌리면 중앙값 613 us이고, 클럭을 유지한 채 캐시만 비우면 845 us입니다.
- MAC 루프에 256~4096바이트 앞 소프트웨어 프리페치를 넣어도 차이가 없었습니다(831~855 us). 하드웨어 프리페처가 이미 순차 읽기를 처리합니다.
- 가장 긴 블록은 컨볼루션에서 나오지 않습니다. 블록을 10 ms 간격으로 돌리면 업믹서만 걸어도 p99.9가 8.7~9.1 ms이고, 전체 체인에서 컨볼루션이 쓴 시간은 평균 0.55 ms, 최대 1.5~2.1 ms입니다.

원인은 쉬다 깬 코어의 낮은 클럭입니다. 오디오 스레드는 10 ms 주기의 약 80%를 자고, Windows는 그런 코어의 클럭을 내립니다. 그래서 깬 직후의 블록이 연달아 돌릴 때의 약 2배 걸립니다. 캐시를 전부 비워도 코어를 재우지 않으면 p99.9가 3.0~3.5 ms였습니다.

### 전원 구성의 어느 값이 듣는가

'균형' 구성에서 값을 하나씩 바꿔 전체 체인을 60초씩 쟀습니다.

| 바꾼 값 | p99.9 (ms) | 최대 (ms) |
| --- | --: | --: |
| 원래 설정 | 9.2~9.4 | 10.9~14.2 |
| 유휴 상태 끄기(IDLEDISABLE) | 3.3~3.4 | 3.5 |
| 유휴 승격·강등 임계값 100%(C1까지만) | 9.1~9.5 | 12.1~12.3 |
| 에너지 성능 기본 설정 0(PERFEPP, PERFEPP1) | 10.0 | 20.0 |
| 자율 모드 끄기(PERFAUTONOMOUS) | 6.9 | 14.8 |
| 최소 프로세서 상태 100%, PROCTHROTTLEMIN만 | 8.0~8.9 | 8.8~10.7 |
| 최소 프로세서 상태 100%, PROCTHROTTLEMIN1만 | 3.3~3.4 | 3.6~4.1 |

P코어와 E코어가 섞인 CPU에서 `PROCTHROTTLEMIN`은 E코어(효율 등급 0)에, `PROCTHROTTLEMIN1`은 P코어(효율 등급 1)에 적용됩니다. Windows의 전원 옵션 화면에 보이는 '최소 프로세서 상태'는 앞의 것입니다.

중간 값도 값만큼 듣습니다.

| P코어 최소 상태 | 5% | 20% | 40% | 50% | 60% | 70% | 80% | 90% | 100% |
| --- | --: | --: | --: | --: | --: | --: | --: | --: | --: |
| p99.9 (ms) | 9.5 | 8.4 | 6.4 | 5.5 | 4.7 | 4.5 | 3.8 | 3.6 | 3.4 |
| 패키지 전력 (W) | 25.8 | 25.3 | 26.9 | 28.1 | 26.8 | 27.3 | 28.9 | 30.2 | 28.7 |

재생이 없을 때의 패키지 전력은 19.2~19.9 W였고(다른 프로그램이 도는 상태), P코어 최소 상태를 100%로 둔 채 재생하지 않으면 27.7 W였습니다. 값을 재생 중에만 올리는 이유입니다. 전력은 `\Energy Meter(RAPL_Package0_PKG)\Power` 카운터로 읽었습니다.

### 적용한 것

Editor의 설정 메뉴에 'CPU 관리 옵션'을 두고 옵션 둘을 넣었습니다. 레지스트리 `HKLM\SOFTWARE\EqualizerAPO`의 `ManageProcessorMinimum`(기본값 켜짐)과 `EfficiencyCoreProcessing`(기본값 꺼짐)에 저장됩니다. 두 옵션은 실시간으로 재생하는 호스트(APO, ASIO 엔진 호스트, Voicemeeter 클라이언트)에만 적용되고, Editor의 분석 엔진과 Benchmark, 테스트에는 적용되지 않습니다(Benchmark는 `--cpu-minimum`, `--efficiency-cores`로 켭니다).

- **재생 중 CPU 최소 속도 조절(`ManageProcessorMinimum`):** 엔진은 2초마다 가장 긴 블록이 주기의 몇 %였는지를 기준으로 전원 구성의 최소 프로세서 상태를 정합니다(`services/power/ProcessorFloorGovernor.h`). 가장 긴 블록이 주기의 50%를 넘으면 한 칸(40, 60, 80, 100%) 올리고, 80%를 넘으면 바로 100%로 올립니다. 40% 아래가 30초 이어지면 한 칸 내려 보고, 내린 뒤 다시 올려야 했다면 다음 시도까지의 시간을 두 배로 늘립니다(최대 8분). 사용자가 정한 값보다 아래로는 내리지 않습니다. 가벼운 체인은 50%를 넘지 않으므로 값을 건드리지 않습니다.
- 올리기 전에 원래 값을 표식 파일(`%ProgramData%\EqualizerAPO-XT Power\processor-floor.txt`, 오디오 서비스와 사용자 계정의 호스트가 함께 쓰는 폴더)에 저장해 두고, 재생이 멈추면 원래 값으로 되돌린 뒤 파일을 지웁니다. 프로세스가 비정상 종료했으면 다음 시작 때 표식 파일의 값으로 되돌립니다. 배터리로 동작 중에는 올리지 않고, AC 값만 다룹니다. 사용자가 그 사이에 값을 직접 바꾸면 그 값을 새 기준으로 삼습니다.
- **효율 코어에서만 처리(`EfficiencyCoreProcessing`):** 오디오 스레드와 컨볼루션 작업자를 E코어의 CPU 집합에 둡니다(`runtime/concurrency/CorePlacement`). 다른 프로그램이 P코어를 쓰도록 비켜 주려는 사람을 위한 옵션이고, 처리 성능은 내려갑니다. 작업자 팀은 E코어 수에서 하나를 뺀 크기로 만들어지고(호출한 스레드가 하나를 씁니다), 최소 상태 조절은 P코어 대신 E코어 값을 다룹니다. 효율 등급이 하나뿐인 CPU에서는 Editor에 이 옵션이 나오지 않습니다.

### E코어에서 처리했을 때 (E코어 4개, 전체 체인)

| E코어 최소 상태 | 5% | 40% | 60% | 80% | 100% |
| --- | --: | --: | --: | --: | --: |
| 블록 중앙값 (ms) | 3.1 | 3.1 | 3.1 | 3.1 | 3.0 |
| p99.9 (ms) | 8.1 | 7.9 | 6.9 | 6.2 | 5.6 |
| 최대 (ms) | 10.3 | 8.4 | 7.6 | 6.5 | 6.0 |

같은 체인을 P코어에서 최소 상태 100%로 돌리면 중앙값 1.8 ms, p99.9 3.4 ms입니다. E코어에서는 컨볼루션 작업자를 늘려도 빨라지지 않았습니다(평균이 기본 팬아웃 1.06 ms, 작업자 3개 고정 1.04 ms, 한 스레드 1.14 ms). 원인은 재지 않았습니다.

### 재는 방법

`Benchmark --realtime`은 배치를 오디오 장치가 요청할 시각에 맞춰 시작하고 그 사이에는 잡니다. 스레드는 MMCSS 'Pro Audio'로 등록합니다. 블록을 연달아 돌린 값은 실제 재생의 절반 이하로 나오므로, 실제 재생과 비교하려면 이 옵션으로 측정하십시오.

```
Benchmark.exe --nopause -r 48000 -l 60 -c 2 --batchsize 480 --realtime --profile --config-path <설정 폴더>
```

### 확인하지 못한 것

- 오디오 서비스는 LOCAL SERVICE 계정으로 돕니다. Windows 11에서는 이 계정이 Users 그룹에 속하고 전원 설정의 쓰기 권한이 Users에 있어, LOCAL SERVICE로 띄운 예약 작업이 최소 프로세서 상태를 쓸 수 있었습니다. 서버용 Windows(CI 러너)는 Users에 읽기 권한만 있어 서비스가 쓰지 못했고, 이때 엔진은 서비스 로그에 'this account may not change the power plan'을 남기고 값을 바꾸지 않습니다. CI의 캡처 검사는 러너에서 LOCAL SERVICE에 쓰기 권한을 준 뒤 서비스가 'ready'를 남기는지 확인합니다. 메인테이너 PC의 audiodg 안에서 실제로 값이 오르내리는지는 설치본을 올린 뒤 서비스 로그로 확인해야 합니다.
- 위 측정은 모두 Benchmark의 `--realtime`으로 했습니다. 오디오 서비스(audiodg)는 'Audio' 작업으로 장치 이벤트에 맞춰 깹니다. 서비스 안에서 블록 시간이 같은 만큼 줄어드는지는 재지 않았습니다.
- 입력은 음악이 아닌 사인 스윕입니다.
- PC 한 대(P코어 6개, E코어 4개)의 결과입니다. E코어가 더 많은 CPU와 AMD에서는 재지 않았습니다.
- 측정하는 동안 다른 프로그램이 CPU의 9~20%를 쓰고 있었고, 실행마다 중앙값이 25%까지 달랐습니다.
