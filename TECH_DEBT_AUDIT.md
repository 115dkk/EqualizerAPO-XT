# EqualizerAPO-XT 기술 부채 감사

| 항목 | 값 |
|---|---|
| 저장소 | EqualizerAPO-XT |
| 날짜 | 2026-12-02 |
| 커밋 | `4e987dc5` (main, `version.h` 2.90.0) |
| 모드 | CI. 질문은 전부 맨 아래 '메인테이너에게 묻는 것'에 모았고 아무것도 커밋하지 않았습니다 |
| 범위 | 저장소 전체. `docs/`, `Wiki/`, 번역, 이미지, 글꼴, 기준 오디오는 코드나 빌드 문제를 드러낼 때만 다뤘고 `.ipynb`는 보지 않았습니다 |
| 기준(baseline) | 2026-11-15의 감사, 커밋 `bf1a77b3`(2.63.2), 발견 80건. 그 발견은 이슈 #467로 올라가 PR #468(`76d5ad24`)과 #473(`0d1cad68`)에서 처리됐습니다. 기준 뒤로 버전 커밋을 뺀 커밋 83건이 main에 들어왔습니다 |
| 진행 방식 | 병렬. 기준 80건의 상태를 하위 감사 넷이, 기준 뒤에 바뀐 네이티브 코드와 문서·설정을 하위 감사 둘이 살폈습니다. 주 감사자가 그 보고와 같은 실행의 아키텍처 검토에서 나온 관찰을 코드와 실행으로 다시 확인해 합쳤습니다 |
| 아키텍처 검토 | 같은 실행의 `ARCHITECTURE_AUDIT.md`를 읽었고, 그 'Fine as is' 항목은 나누거나 합치자고 하지 않았습니다 |

**실행한 것.** avx2 구성으로 MSBuild 솔루션을 빌드했고 경고와 오류는 0건이었습니다. HybridConvTests, EngineOrchestrationTests(5,239,720 checks, 건너뜀 2건, 같은 실행 파일의 ChildApoTests 315 checks 포함), AsioTests(889 checks)가 통과했습니다. EditorLogicTests는 확인 5199개 가운데 3개가 이 러너에서 실패했습니다(TD-86). cppcheck 2.22.0을 `build.yml`의 플래그 그대로 돌려 0건을 확인했습니다. lizard로 함수 8,110개의 길이와 순환 복잡도를 쟀습니다. `Benchmark.exe -v`에 시험용 설정 셋을 넣어 돌렸고(TD-11), EngineOrchestrationTests에 확인용 테스트 두 건을 잠깐 넣어 빌드하고 실행한 뒤 되돌렸습니다(TD-82, TD-83, TD-84). Windows PowerShell 5.1로 `Build-Solution.ps1 -PlanOnly`를 돌렸고(TD-109), 공용 폴더 사이의 include 그래프를 스크립트로 다시 그렸습니다(TD-115).

**쓰지 못한 도구와 확인하지 못한 것.** `clang-tidy`는 `compile_commands.json`이 없어 돌리지 않았습니다. Editor와 DeviceSelector(qmake)는 빌드하지 않았고 offscreen 게이트도 돌리지 않았으므로, 두 앱에 관한 발견은 코드를 읽어 얻었습니다. `gh`를 쓰지 않아 CodeQL 알림, GitHub의 ruleset과 릴리스, 다른 job의 러너 상태는 보지 못했습니다. 실제 오디오 장치가 없어 TD-81은 하드웨어에서 확인하지 못했습니다. 의존성의 알려진 취약점은 조회하지 않았고 커버리지 도구도 돌리지 않았습니다.

**검증 표시.** 표의 설명 끝에 붙은 `[실행]`은 이번 감사에서 실행으로 재현한 것, `[코드]`는 주 감사자가 해당 줄을 읽어 확인한 것, `[보고]`는 하위 감사가 줄 번호와 함께 보고했고 주 감사자가 일부만 대조한 것입니다.

**ID.** 기준의 번호를 잇습니다. 기준에 있던 발견이 남아 있으면 번호를 그대로 두고 상태를 `OPEN`으로 적었고, 새 발견은 `TD-81`부터 `NEW`입니다. 해결된 번호는 다시 쓰지 않습니다. 기준의 수정은 코드 주석에 `audit #467 TD-NN`으로 남아 있는데, 그 주석은 고친 자리를 찾는 단서로만 썼고 해결 여부는 지금 코드로 판단했습니다. 이 파일의 번호를 인용할 때는 `TECH_DEBT_AUDIT TD-NN`으로 적으면 이슈별 번호와 구분됩니다.

---

## 요약

발견은 61건입니다(High 1, Medium 12, Low 48). 상태로는 `OPEN` 23건, `NEW` 38건이고, 기준의 80건 가운데 57건이 해결됐습니다. 영향이 큰 순서로 적습니다.

- **ASIO 래퍼가 24비트 장치에 샘플을 틀린 자리로 보냅니다(TD-81).** WASAPI 독점 형식이 32비트 그릇에 유효 24비트이면 ASIO에는 오른쪽 정렬 형식으로 알리고 바이트는 그대로 복사합니다. WASAPI는 왼쪽 정렬이므로 출력이 약 48 dB 작아지고 입력은 잡음이 됩니다. 코드와 테스트를 읽어 확인했고 실제 장치로는 확인하지 못했습니다.
- **설정 load가 실패했는데 성공으로 보고하는 경우가 둘 있습니다(TD-82, TD-83).** `Include:`된 파일 안의 필터가 준비에 실패하면 포함된 파일의 앞부분만 든 설정이 게시되고, 루트 설정 파일을 열지 못하면 빈 설정이 게시돼 EQ가 꺼집니다. 두 경우 모두 `loadConfig`는 `true`를 돌려줍니다. 실행으로 재현했습니다.
- **살아 있는 엔진의 재초기화가 오디오 스레드를 기한 없이 기다립니다(TD-84).** 다른 로더가 먼저 게시하면 `initialize()`는 `process()`가 불릴 때까지 돌아오지 않습니다. APO는 `LockForProcess` 안에서 `initialize()`를 부릅니다. 실행으로 재현했습니다(5회 중 5회).
- **컨트롤러 없는 VST3 플러그인의 상태 복원이 null을 역참조합니다(TD-85).** #488이 null 검사를 다른 검사로 바꾸면서 생긴 회귀입니다.
- **기준의 수정 넷이 새 문제를 남겼습니다(TD-84, TD-88, TD-89, TD-92).** TD-09, TD-15, TD-55, TD-14를 고치면서 각각 재초기화의 대기, UAC를 끈 PC에서의 보조 프로세스 거절, 설치 확인 메시지의 유실, 닫을 때의 5초 한도가 생겼습니다. 넷 다 수정이 막으려던 조건은 막았습니다.
- **감사 세션이 쓰기 권한 토큰 옆에서 돕니다(TD-87).** 격주 감사 워크플로 전체가 `contents: write`이고 audit job의 checkout이 토큰을 남깁니다. 그 job은 고정하지 않은 CLI와 플러그인을 설치해 셸을 가진 세션을 돌립니다.
- **설치 확인을 돌리는 DeviceSelector 코드에 테스트가 없습니다(TD-91).** 256줄짜리 실행 루프가 서비스 재시작과 재설치를 직접 부르고, 위의 TD-89와 TD-92가 그 안에서 나왔습니다.
- **EditorLogicTests가 프로세스 권한에 따라 실패하고 나머지 스위트를 가립니다(TD-86).** 이 러너의 토큰에는 `SeBackupPrivilege`가 켜져 있어 ACL 거부에 기대는 테스트 하나가 실패했고, 빌드 스크립트는 첫 실패에서 멈춥니다.
- **플러그인 호출 가드와 구동 순서가 호출자마다 따로 있습니다(TD-90, TD-32).** 가드 블록이 일곱 벌이고, 대화상자 길과 카드 길은 상태 쓰기와 준비의 순서가 서로 반대입니다.
- **기준의 Critical 1건과 High 3건은 해결됐거나 Low로 내려갔습니다.** 사용자 파일을 지우던 TD-01과 TD-02, 상수를 내보내던 TD-03은 해결됐고, TD-04는 설치 게이트가 생겨 승격 재실행 갈래만 남았습니다. 남은 `OPEN` 23건 가운데 21건이 Low입니다.

---

## 아키텍처 모델

제품은 Windows 오디오 서비스(audiodg, LOCAL SERVICE) 안에 올라가는 APO DLL 하나와 그 주변 도구들입니다. APO는 `Common.lib`의 `FilterEngine`을 품고, 엔진은 `config.txt`를 줄 단위로 읽어 필터 팩토리에 차례로 제시해 필터 사슬을 만든 뒤 `ConfigSwapChannel`을 거쳐 오디오 스레드에 넘깁니다. 같은 엔진을 Benchmark, VoicemeeterClient, ASIO 래퍼가 띄우는 엔진 호스트(`EqualizerAPOHost`)가 씁니다. Editor는 Qt 앱으로, 엔진 소스를 직접 컴파일하고 문서 모델 위에 카드 편집기와 다섯 스킨을 올립니다. DeviceSelector는 승격된 채 장치별 등록을 고치고 설치 확인을 돌립니다. 빌드는 MSBuild(엔진, DLL, 테스트)와 qmake(Qt 앱 둘)로 나뉘고, 릴리스는 Velopack으로 포장돼 자동 업데이트로 나갑니다. README의 설명은 이 구조와 맞고, 어긋난 곳은 수동 의존성 배치 하나입니다(TD-112).

기준 뒤 17일 동안 들어온 것은 ASIO 래퍼의 샘플레이트 변환(`asio/RateConverter`, `RateBridge`), Send의 비동기 재표본화(`runtime/ipc/SendResampler`), 다섯 스킨의 Modern row, 분석 패널, 게시 전 설치 게이트, 실제 오디오로 도는 heavy VST 점검입니다. 커밋 83건이 닿은 곳을 세면 `Tests/` 45건, `Editor/widgets` 28건, `Editor/Editor.pro` 24건, `Editor/gallery` 23건, `Editor/skins` 20건, `.github/scripts` 19건, `DeviceSelector/` 18건, `filters/` 16건입니다. 가장 큰 파일과 가장 자주 고친 파일에 함께 드는 것은 `Editor/gallery/GallerySkinShots.cpp`(2,773줄), `GallerySelfTests.cpp`, `Tests/HybridConvTests/Vst3HostTests.cpp`, `Editor/widgets/FilterCardRow.cpp`, `Editor/skins/ISkin.h`, `Editor/main.cpp`, `Editor/Editor.pro`, `Common.vcxproj`입니다. 게이트 코드와 프로젝트 목록이 가장 자주 바뀐다는 뜻이고, TD-38, TD-72, TD-104가 그 파일들에 있습니다.

기준의 발견은 값이 검증 없이 넘어가는 자리에 몰려 있었고 그 대부분이 고쳐졌습니다. 이번에 무게가 실린 발견은 세 종류입니다. 실패를 성공으로 보고하는 자리(TD-82, TD-83), 기준의 수정이 한 조건을 막으면서 다른 조건에서 멈추거나 거절하게 된 자리(TD-84, TD-88, TD-89, TD-92), 그리고 새로 들어온 ASIO 독점 출력과 레이트 변환 코드(TD-81, TD-93, TD-94)입니다.

---

## 발견

분류 번호는 감사 차원입니다(1 구조 부식, 2 일관성, 3 타입·계약, 4 테스트, 5 의존성·설정, 6 성능·자원, 7 오류 처리·관측, 8 보안, 9 문서). 심각도 순서로 적었고 같은 심각도 안에서는 번호 순서입니다.

| ID | 상태 | 분류 | 파일:줄 | 심각도 | 공수 | 설명 | 권고 |
|---|---|---|---|---|---|---|---|
| TD-81 | NEW | 3 | `asio/WasapiExclusiveTarget.cpp:33`, `:58`, `:99`, `:153-183`, `asio/SampleCodec.cpp:121-150`, `EqualizerAPOHost/KeepaliveFill.cpp:72-74`, `Tests/AsioTests/AsioTests.cpp:1042-1052` | High | S | WASAPI 독점 장치의 형식이 32비트 그릇에 유효 24비트(또는 20, 16비트)이면 래퍼가 그것을 ASIO의 `ASIOSTInt32LSB24`로 알립니다. 이 ASIO 형식은 값을 아래쪽 24비트에 두는데 WASAPI는 위쪽에 둡니다. 샘플은 자리 옮김 없이 4바이트씩 복사되므로 출력은 약 48 dB 작아지고, 입력은 위쪽 8비트를 잃어 잡음이 됩니다. 같은 저장소의 `KeepaliveFill.cpp`는 "Valid PCM bits are left-aligned"라고 적고 왼쪽으로 밉니다. 24비트 온보드 장치에 흔한 형식입니다. 실제 장치로는 확인하지 못했고 `docs/architecture/wasapi-exclusive-study.md:265`도 실기기 실행이 남았다고 적었습니다. `[코드]` | 32비트 그릇은 유효 비트 수와 상관없이 `ASIOSTInt32LSB`로 알리고, 장치에 여는 형식의 `wValidBitsPerSample`만 장치가 말한 값으로 둡니다. 엔드포인트에 닿는 바이트를 고정하는 테스트를 AsioTests에 더합니다 |
| TD-16 | OPEN | 8 | `asio/AsioRegistration.cpp:24`, `:213-215`, `services/shell/StartMenuShortcuts.cpp:39`, `services/app/QtAppBootstrap.cpp:78-93` | Medium | L | 승격된 DeviceSelector의 Qt 플러그인 검색은 `setLibraryPaths`로 바뀌었습니다. 기기 전체에 걸리는 등록 셋은 그대로입니다. HKLM `Run` 값, 모든 사용자용 시작 메뉴 바로 가기, audiodg가 올리는 COM 서버가 설치한 사용자의 프로필 안 파일을 가리킵니다. 이 선택을 받아들인다는 기록은 이번에도 찾지 못했습니다. `[보고]` | 결정을 문서로 남기거나 `Run` 값을 HKCU로 옮깁니다(질문 1) |
| TD-32 | OPEN | 1 | `Editor/helpers/PanelFeedEngine.cpp:255-345`, `Editor/helpers/PanelPreviewFeeder.cpp:22-39`, `Editor/widgets/cards/VSTPluginSession.cpp:402-417`, `:465-681`, `vst/VST2Instance.cpp:243-266`, `filters/VSTPluginFilter.cpp:477-498`, `Tests/VstPreviewProbe/VstPreviewProbe.cpp:180-221` | Medium | L | 협상, 처리 폭 고르기, 처리 임대는 `VSTPluginInstance` 안으로 들어갔습니다. 순서(초기화, 협상, 준비, 상태 쓰기, 시작)는 여전히 호출자마다 적혀 있고 실제로 서로 다릅니다. 대화상자 길은 상태를 쓴 뒤 준비하고 카드 길은 준비한 뒤 상태를 씁니다. 패널 미리듣기는 WASAPI 여섯 단계가 모두 성공한 뒤에야 `prepareForProcessing`을 부르므로, 미리듣기를 열지 못하는 PC나 `EAPO_DISABLE_PANEL_FEED`가 켜진 실행에서는 VST2 플러그인이 샘플레이트와 블록 크기를 받지 못한 채 시작됩니다. 테스트의 `create` 호출은 23곳에서 41곳으로 늘었습니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 6. 패널을 여는 순서를 한 함수가 갖고, 미리듣기는 그 뒤에 붙습니다 |
| TD-82 | NEW | 7 | `engine/FilterEngine.Configuration.cpp:417-431`, `:478-494`, `filters/IncludeFilterFactory.cpp:65`, `engine/FilterEngine.h:105-108` | Medium | S | `Include:`된 파일 안에서 필터의 준비(`initialize`)가 실패하면 설정이 되돌아가지 않습니다. 준비 실패는 예외로 올라오는데, Include 줄을 처리하던 바깥 루프가 그것을 '팩토리가 던진 예외'로 보고 로그만 남긴 뒤 다음 줄로 갑니다. 확인용 테스트에서 `loadConfig`는 `true`를 돌려줬고, 포함된 파일의 앞부분과 바깥 파일의 나머지만 든 설정이 게시됐으며, trace에는 "so the configuration was not applied"라는 줄이 남았습니다. 루트 파일에서 같은 실패는 계약대로 되돌아갑니다. `[실행]` | 준비 실패를 전용 예외 타입으로 올리고 줄 분배 루프가 그 타입은 다시 던지게 합니다. `IncludeFilterFactory`의 깊이 계수는 scope guard로 내립니다. `testFilterSetupFailureNamesItsLine`의 Include판을 더합니다 |
| TD-83 | NEW | 7 | `engine/ConfigurationFileReader.cpp:100-115`, `engine/FilterEngine.Configuration.cpp:357-358`, `engine/FilterEngine.h:105-108` | Medium | S | 루트 설정 파일을 열지 못하면(재시도가 끝난 공유 위반, 접근 거부, 파일 없음) `loadConfig`가 빈 설정을 게시하고 `true`를 돌려줍니다. 돌고 있던 EQ가 꺼지고 호출자는 성공으로 압니다. 감쇠가 큰 Preamp를 쓰던 사용자에게는 소리가 갑자기 커집니다. 헤더의 계약은 "A failed load keeps the active configuration and returns false"입니다. 확인용 테스트는 없는 파일로 돌렸고, 공유 위반과 접근 거부가 같은 코드를 거친다는 것은 읽어서 확인했습니다. `[실행]` | 열지 못한 까닭을 `loadConfig`까지 올려, 파일이 없을 때와 그 밖의 실패를 따로 다룹니다. 뒤쪽은 돌던 설정을 유지하고 `false`를 돌려줍니다(질문 2) |
| TD-84 | NEW | 6 | `engine/FilterEngine.cpp:117-119`, `:200`, `engine/FilterEngine.Configuration.cpp:212`, `engine/ConfigSwapChannel.h:42`, `:93-103`, `EqualizerAPO/EqualizerAPO.cpp:414`, `Tests/EngineOrchestrationTests/EngineLifecycleTests.cpp:299-356` | Medium | M | 살아 있는 엔진을 다시 초기화할 때 다른 로더(감시 스레드)가 먼저 게시하면, `initialize()`의 load는 오디오 스레드가 그 슬롯을 소비할 때까지 기한 없이 권한을 기다립니다. 확인용 테스트에서 `process()`를 부르지 않은 채 1.5초가 지나도 `initialize()`가 돌아오지 않은 것이 5회 중 5회였습니다. APO는 `LockForProcess` 안에서 `initialize()`를 부르고 `UnlockForProcess`는 감시 스레드를 멈추지 않으므로, 스트림이 쉬는 동안 설정이 두 번 저장된 뒤 다시 잠그면 돌아오지 않습니다. TD-09의 수정(게시 권한의 주인을 하나로 유지)에서 생긴 결과입니다. audiodg가 같은 APO 인스턴스를 다시 잠그는 일이 얼마나 잦은지는 확인하지 못했습니다. `[실행]` | 재초기화의 load가 권한을 기다리는 대신, 소비되지 않은 슬롯을 버리고 권한을 넘겨받게 합니다(질문 3) |
| TD-85 | NEW | 8 | `vst/VST3Instance.State.cpp:192-194`, `:296-298`, `vst/VST3Instance.cpp:88-108`, `filters/VSTPluginFilter.cpp:504-509` | Medium | S | 컨트롤러가 없는 VST3 인스턴스에 매개변수가 든 저장 상태를 되돌리면 null 포인터로 `setParamNormalized`를 부릅니다. #488(`e11d9a4f`)이 `if (vst3Controller != NULL)`을 읽기 전용 검사로 바꾸면서 생겼고, 그 검사는 컨트롤러가 없으면 `false`를 돌려줍니다. 컨트롤러 초기화에 실패한 인스턴스는 지원하는 상태입니다(같은 파일의 다른 자리는 null을 검사합니다). 엔진에서는 SEH 가드가 이를 준비 중 크래시로 처리해 그 플러그인이 통과로 바뀝니다. 실행으로 재현하지는 않았습니다. `[코드]` | null 검사를 되돌리고, 컨트롤러 없는 fixture 모드로 상태 복원 테스트를 더합니다 |
| TD-86 | NEW | 4 | `Tests/EditorLogicTests/ConfigImportTests.cpp:288-332`, `.github/scripts/Build-Solution.ps1:137-142` | Medium | S | `testPluginBundleUnreadableResourcesBlockImportButKeepModuleItem`은 `icacls` 거부 ACE가 폴더 열람을 막는다고 가정합니다. 프로세스 토큰에 `SeBackupPrivilege`가 켜져 있으면 Qt의 디렉터리 열람이 그대로 성공해 확인 3개가 실패합니다(이 러너에서 5199개 중 3개). 권한에 기대는 다른 테스트는 승격을 감지해 `SKIP`을 찍는데 이 테스트는 그러지 않습니다. `Build-Solution.ps1`은 첫 실패 스위트에서 던지므로 나머지 세 스위트는 돌지 않습니다. 빌드 job의 러너에서 이 권한이 꺼져 있는지는 확인하지 못했습니다. `[실행]` | 거부가 실제로 먹는지 먼저 확인하고 아니면 `harness.skip`으로 건너뜁니다. 스크립트는 스위트를 모두 돌린 뒤 실패를 한 번에 보고합니다 |
| TD-87 | NEW | 8 | `.github/workflows/biweekly-audit.yml:36`, `:65-67`, `:276-278`, `:305`, `:358-359`, `:463`, `:737-738` | Medium | S | 감사 세션이 쓰기 권한 토큰 옆에서 돕니다. 워크플로 전체가 `contents: write`, `issues: write`이고 audit job의 checkout은 `persist-credentials`를 끄지 않아 토큰이 `.git/config`에 남습니다. 같은 job이 버전을 고정하지 않은 CLI와 플러그인을 설치하고 셸을 가진 세션을 자동 승인으로 돌립니다. 머리말은 배포 키를 이 job에 주지 않는다고 적었지만(`:36`), 이 토큰만으로도 태그와 브랜치를 밀고 릴리스를 만들거나 고칩니다. Editor의 업데이트는 릴리스를 읽습니다. main은 ruleset이 막는다고 적혀 있습니다(설정은 확인하지 못했습니다). `[코드]` | audit job은 `contents: read`와 `persist-credentials: false`로 돌리고, 태그 push와 이슈 작성은 산출물을 받아 쓰는 뒤 job으로 옮깁니다 |
| TD-88 | NEW | 7 | `services/shell/UnelevatedLaunch.h:70-71`, `devices/VoicemeeterAPOInfo.cpp:389-392`, `DeviceSelector/ResidentHostLauncher.cpp:36-41` | Medium | S | 셸(explorer)의 토큰이 승격돼 있으면 보조 프로세스를 띄우지 않고 `ERROR_ACCESS_DENIED`를 돌려줍니다. UAC를 끈 PC와 내장 Administrator 계정이 여기에 듭니다(Windows의 동작은 이번에 실행으로 확인하지 못했습니다). 그러면 Voicemeeter 항목의 적용은 "Could not start the Voicemeeter client"로 실패하고 ASIO 상주 호스트는 뜨지 않습니다. TD-15의 수정 전에는 둘 다 떴습니다. `[코드]` | 셸 토큰이 승격돼 있으면 그 토큰으로 띄웁니다. 그 사용자가 여는 다른 프로그램과 같은 권한이므로 TD-15가 막으려던 권한 상승에 들지 않습니다(질문 4) |
| TD-89 | NEW | 7 | `DeviceSelector/ReceiveThread.cpp:109-141`, `platform/windows/NamedPipeSecurity.h:60-76`, `EqualizerAPO/EqualizerAPO.cpp:204-235`, `:457-474`, `DeviceSelector/DeviceTestThread.cpp:182-195`, `:229-268` | Medium | S | 설치 확인의 수신 쪽이 메시지를 놓치거나 한 클라이언트의 실패로 확인 전체를 끝냅니다. 서버는 파이프 인스턴스를 하나만 열어 두고 메시지를 읽은 뒤에야 다음 인스턴스를 만듭니다. APO는 TD-55의 수정으로 기다리지 않고 열기 때문에 그 사이에 온 메시지는 버려지고, APO는 파이프 이름을 지워 뒤따르는 ChildAPO 메시지도 보내지 않습니다. 확인은 3초 뒤 'Check failed'로 판정해 그 장치의 설치 모드를 바꾸고 다시 설치합니다. 읽기 한 번의 실패, 0바이트 읽기, 해석할 수 없는 메시지 하나도 모든 장치의 확인을 `ChannelBroken`으로 끝냅니다(모르는 GUID는 넘어갑니다). 실행으로 재현하지는 않았습니다. `[코드]` | 서버가 대기 인스턴스를 둘 이상 유지하거나, 클라이언트가 `ERROR_PIPE_BUSY`에 한해 수십 ms 안에서 다시 엽니다. 한 클라이언트의 읽기 실패와 깨진 메시지는 기록하고 다음 클라이언트로 넘어갑니다 |
| TD-90 | NEW | 1 | `Editor/helpers/VstPanelCall.h:16-41`, `Editor/helpers/PanelFeedEngine.cpp:157-180`, `filters/VSTPluginFilter.cpp:463-510`, `:524-667`, `vst/VSTPluginInstance.h:179-198`, `vst/VST2Instance.cpp:126-143`, `:499-532`, `Tests/VstPreviewProbe/VstPreviewProbe.cpp:143-153`, `Editor/guis/VSTPluginFilterGUIDialog.cpp:55-61` | Medium | M | 플러그인 호출을 SEH로 감싸는 블록이 일곱 벌 있고, 감싸지 않은 호출이 남아 있습니다. `startEditing`이 가드 안에서 죽은 뒤에도 대화상자의 소멸자는 `stopEditing()`을 가드 없이 부릅니다(VST2에서는 `EDITOR_CLOSE`가 나갑니다). 닫을 때 다시 죽는 플러그인은 대화상자 길에서만 Editor를 끕니다. 프로브는 자기 `__try`를 따로 씁니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 1. 작게는 소멸자의 `stopEditing()`을 `vstPanelCallGuarded`로 감쌉니다 |
| TD-91 | NEW | 4 | `DeviceSelector/DeviceTestThread.cpp:75-330`, `DeviceSelector/ReceiveThread.cpp:77-150`, `DeviceSelector/DeviceTestDialog.cpp:79`, `:566`, `DeviceSelector/main.cpp:316` | Medium | M | 설치 확인을 실제로 돌리는 코드가 어느 테스트 프로젝트에도 없습니다. `DeviceTestThread::run`은 256줄(순환 복잡도 38)이고 그 안에서 `reinstall()`과 오디오 서비스 재시작을 직접 부릅니다. 판정 표(`DeviceTestPlan`)에는 테스트가 있지만 그것을 모는 순서, 시간 초과, 수신 실패 처리에는 없습니다. TD-89와 TD-92가 이 코드에서 나왔고, 기준 뒤 `DeviceSelector/`를 고친 커밋은 83건 중 18건입니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 7. 실행 순서를 위젯과 `QThread`를 모르는 함수로 빼고 수신과 서비스 재시작을 주입받게 해 테스트에서 돌립니다 |
| TD-04 | OPEN | 4 | `Editor/main.cpp:159-205`, `:224-227`, `.github/scripts/Invoke-InstallerGate.ps1`, `.github/workflows/build.yml:1206`, `:1373-1422` | Low | M | 게시 전에 포장된 설치 파일을 실행하는 게이트(`installer-gate`)가 생겨 설치, 업데이트 훅, 제거가 돕니다. 러너가 이미 승격돼 있어서 승격 재실행 갈래(`relaunchElevatedAndWait`와 인계)는 여전히 어느 게이트에서도 돌지 않고, 기본 채널만 실행합니다. `[보고]` | 승격되지 않은 토큰으로 훅을 시작하는 단계를 게이트에 더합니다. 러너에서 가능한지는 확인하지 못했습니다 |
| TD-11 | OPEN | 3 | `filters/IIRFilter.cpp:127-146`, `filters/GraphicEQCommand.cpp:72-78`, `engine/FilterConfiguration.cpp:274`, `:548` | Low | S | `Preamp: 99999 dB`는 이제 줄 오류로 거절됩니다. `Filter: ON IIR Order 1 Coefficients 1 0 1 -2`와 `GraphicEQ: 100 6000; 1000 0`은 480프레임 블록에서 여전히 `Max output level: inf`를 냅니다. IIR의 검사는 블록 끝의 double 상태만 보고, GraphicEQ는 dB 범위 없이 선형 값이 유한한지만 봅니다. double로는 유한하지만 float 범위를 넘는 값이 그대로 나갑니다. `[실행]` | GraphicEQ에 Preamp와 같은 ±200 dB 범위를 두고, IIR의 검사를 유한성 대신 크기 한도로 바꿉니다 |
| TD-29 | OPEN | 4 | `.github/scripts/Invoke-AudioRegression.ps1:71`, `.github/workflows/build.yml:350-366`, `Tests/AudioRegressionTests/AudioRegressionTests.cpp:762` | Low | S | 런타임 스위트 넷은 사례 이름을 먼저 찍고 스위트마다 기한을 두고 돕니다. AudioRegressionTests만 기한 없이 실행되고 사례 머리글을 flush하지 않습니다. 여기서 멈추면 job의 기본 한도(360분)까지 갑니다. `[보고]` | `Invoke-TestExecutable`로 돌리고 머리글 뒤에 `fflush`를 둡니다 |
| TD-34 | OPEN | 3 | `Editor/widgets/cards/SendCardEditor.cpp:184-186`, `DeviceSelector/DeviceTestDialog.cpp:79`, `DeviceSelector/DeviceTestThread.cpp:288`, `devices/AbstractAPOInfo.h:53` | Low | S | 기준이 지목한 자리는 `kind()`와 `isBackingProductMissing()`으로 바뀌었고 변경은 `DeviceChange::apply`를 거칩니다. Send 카드는 아직 표시 문자열이 비었는지로 엔드포인트를 골라내고, 설치 확인은 `reinstall()`을 직접 부르며, `stateNote()`는 이제 테스트만 부릅니다. `[코드]` | Send 카드는 `kind()`로 묻고 `stateNote()`는 지웁니다 |
| TD-35 | OPEN | 2 | `.github/scripts/Invoke-CodeQLBuild.ps1:54`, `.github/workflows/heavy-vst-realtime.yml:70`, `:91`, `.github/workflows/audio-live-repro.yml:256` | Low | S | 작업 공간 준비는 `Initialize-Workspace.ps1` 하나가 됐고 기본 variant는 매니페스트에서 읽습니다. 기본 variant의 이름과 arch 플래그는 아직 네 곳에 글자로 적혀 있습니다. `[코드]` | 스크립트는 `Get-PrimaryVariant`를 부르고, 워크플로의 아티팩트 이름은 매니페스트에서 만든 출력을 씁니다 |
| TD-38 | OPEN | 1 | `Editor/gallery/GallerySelfTests.cpp:1003`, `Editor/gallery/GalleryProbes.cpp:827`, `:1200`, `Editor/gallery/GalleryGates.cpp:570`, `Benchmark/Benchmark.cpp:61`, `Editor/main.cpp:372-661`, `DeviceSelector/DeviceTestThread.cpp:75` | Low | M | 기준이 지목한 일곱 함수는 모두 150줄 아래로 나뉘었습니다. 전체로는 150줄을 넘는 함수가 80개, 순환 복잡도 30을 넘는 함수가 71개입니다. 게이트 코드가 가장 깁니다. `runRoutingEditTest`는 630줄에 복잡도 112이고(기준 때 358줄), `armAnalysisDockProbe` 366줄, `armAnalysisLatencyProbe` 309줄, `runCardMoveTest` 224줄입니다. 제품 쪽은 Benchmark의 `main` 412줄(기준 때 323줄), Editor의 `main` 290줄, `DeviceTestThread::run` 256줄입니다. `[실행]` | 게이트는 `ARCHITECTURE_AUDIT.md` 후보 2(scene harness)로 줄이고, 나머지는 고칠 일이 생긴 함수부터 나눕니다 |
| TD-40 | OPEN | 1 | `Editor/widgets/cards/ConvolutionCardEditor.cpp:116-203`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp:300-404`, `filters/ConvolutionFilterFactory.cpp:47-63`, `filters/MultiConvolutionFilterFactory.cpp:49-65`, `Editor/guis/GraphicEQFilterGUI.cpp:364-383`, `Editor/guis/ConvolutionFilterGUI.cpp:129-130` | Low | M | 파일 고르기와 가져오기는 `FileReferenceController`로, GraphicEQ의 CSV 동작은 `GraphicEQCsv.h`로 모였습니다. 두 convolution 카드의 `updateFileInfo`와 `showAudioServiceProblem` 약 70줄, 두 팩토리의 줄 처리 17줄은 여전히 두 벌입니다. Legacy 편집기는 카드에만 들어간 방어 둘(GraphicEQ 정규화의 `maxGain` 검사, 파일 정보의 `sampleRate > 0` 검사)을 따라가지 못했습니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 8. 두 계산은 위젯을 모르는 함수로 옮겨 Legacy와 카드가 함께 씁니다 |
| TD-47 | OPEN | 2 | `devices/AsioEntryWriter.h:19-26`, `services/install/ApoRegistration.cpp:626-627`, `vst/VSTPluginLibrary.cpp:202-215`, `Editor/MainWindow.cpp:626` | Low | S | 엔드포인트 ID 접두와 레지스트리 값 이름은 상수가 됐습니다. 설치 폴더는 아직 네 가지 방법으로 구하고, 찾지 못했을 때의 처리(빈 값, 예외, 실행 파일 폴더)가 서로 다릅니다. `[보고]` | 설치 폴더를 구하는 함수 하나를 두고 실패 처리를 호출자가 고르게 합니다 |
| TD-48 | OPEN | 2 | `filters/IIRCommand.h:38`, `filters/HilbertCommand.h:21`, `filters/BiQuadCommand.h:51-55`, `filters/DelayCommand.h:49`, `filters/VSTPluginCommand.h:78`, `filters/MultiConvolutionFilterFactory.cpp:42-46`, `filters/VSTPluginFilterFactory.cpp:104-105` | Low | M | 고쳐지지 않았습니다. 코덱의 `parse` 모양이 여전히 여럿이고 `false`가 '내 줄이 아님'과 '깨진 줄'을 함께 뜻해, 두 팩토리가 `parse` 실패 뒤 키워드를 다시 검사합니다. '내 줄이 아님'을 `return {};`로 쓰는 팩토리도 하나 남았습니다. `[보고]` | 새 코덱부터 `parse(command, parameters, out, error)` 하나로 맞춥니다. 코덱 패턴 자체는 그대로 둡니다 |
| TD-50 | OPEN | 3 | `Editor/helpers/GUIHelper.cpp:150`, `Editor/import/LegacyMigration.cpp:589`, `:600`, `Editor/widgets/cards/FileReferenceController.Dialogs.cpp:98`, `:109`, `Editor/MainWindowParts/MainWindow.Preferences.cpp:107` | Low | S | 환경 설정 키는 `EditorSettings::Keys`로 옮겨졌고 장치는 GUID로 저장합니다. 날 문자열 키가 세 가지 남았습니다(`recentFiles`, `interface/migrationNoticeShown`, `vst/lastDir`). 설정 저장소를 직접 여는 자리는 30곳인데 시험 실행에서 `editor-test.ini`로 돌리는 처리는 두 곳에만 있습니다. `[보고]` | 세 키를 `Keys`로 옮기고, 저장소를 여는 함수 하나가 시험 실행의 전환을 맡게 합니다 |
| TD-55 | OPEN | 8 | `DeviceSelector/DeviceTestThread.cpp:94-100`, `:138`, `:147`, `EqualizerAPO/EqualizerAPO.cpp:191-205`, `:470-474` | Low | S | 클라이언트는 이제 `SECURITY_IDENTIFICATION`으로 열고 flush하지 않습니다. 파이프 이름을 담은 레지스트리 값은 DeviceSelector가 비정상 종료하면 여전히 남아, 다음 확인이 시작될 때까지 모든 APO 초기화가 그 파이프를 열어 보고 실패를 로그에 적습니다. `[보고]` | 값에 만든 프로세스의 ID나 시각을 함께 적어 APO가 낡은 값을 건너뛰게 합니다 |
| TD-57 | OPEN | 6 | `filters/IrCache.cpp:47`, `:348`, `:368` | Low | M | IR에는 2^28 샘플, 설정 파일에는 16 MiB 상한이 생겼습니다. 상한 아래에서는 여전히 헤더가 말한 크기만큼 한 번에 할당해 0으로 채우고 채널별로 한 번 더 복사합니다. audiodg 안에서 최대 2 GiB씩 두 번입니다. `[보고]` | 조각으로 읽고 채널 버퍼에 바로 씁니다 |
| TD-59 | OPEN | 6 | `Editor/guis/ConvolutionFilterGUI.cpp:103-113`, `Editor/guis/IncludeFilterGUI.cpp:113-122`, `Editor/guis/VSTPluginFilterGUI.cpp:433`, `Editor/widgets/cards/SubwooferRoutingCardEditor.cpp:263-274` | Low | S | 카드의 파일 존재 확인과 chunk 검사는 `BackgroundProbe`로 옮겨졌습니다. Legacy 행 셋과 SubwooferRouting 카드의 프로필 확인은 UI 스레드에 남아 있습니다. `[보고]` | 같은 `BackgroundProbe`를 쓰게 합니다 |
| TD-62 | OPEN | 7 | `filters/VSTPluginFilter.cpp:378-379`, `:240-256` | Low | S | 기준이 지목한 자리는 고쳐졌습니다. 둘째 이후 인스턴스의 `initialize()`는 try 밖에 있고 모든 실패를 "crashed during initialization"으로 적습니다. 첫 인스턴스는 거절, 구조적 예외, C++ 예외, 알 수 없는 예외를 구분합니다. 둘째 인스턴스에서 C++ 예외가 나면 그 플러그인만 통과로 바뀌는 대신 설정 전체가 적용되지 않습니다. `[코드]` | 첫 인스턴스의 try 블록을 함수로 빼서 모든 인스턴스가 씁니다 |
| TD-68 | OPEN | 4 | `Editor/Editor.pro:144`, `:146`, `:380`, `Editor/widgets/cards/VSTPluginSession.cpp`, `Editor/helpers/PluginLoadQueue.cpp`, `Editor/helpers/PanelPreviewFeeder.cpp`, `Editor/guis/VSTPluginFilterGUIDialog.cpp` | Low | M | 테스트가 따로 든 사본들(CLSID, base64 인코더, fixture 모드)은 제품의 것을 쓰게 바뀌었습니다. Editor의 `VSTPluginSession`, `PluginLoadQueue`, `PanelPreviewFeeder`, `VSTPluginFilterGUIDialog`는 여전히 어느 테스트 프로젝트에도 없습니다. TD-32와 TD-90이 이 파일들에 있습니다. `[코드]` | TD-32의 순서 함수를 위젯 없이 테스트할 수 있게 뺀 뒤 EditorLogicTests에 넣습니다 |
| TD-69 | OPEN | 5 | `.github/workflows/build.yml:906-954`, `.github/scripts/Provisioning.psm1:803`, `.github/scripts/New-BuildMatrix.ps1:46` | Low | S | cppcheck, vpk, numpy는 해시나 커밋으로 고정됐고 `ubuntu-latest`는 없어졌습니다. Pester는 CDN에서 받은 파일의 해시가 어긋나도 갤러리 설치로 넘어가 경고만 남깁니다(받기 실패와 해시 불일치를 같은 catch가 받습니다). py7zr은 해시 없이 받고, `windows-11-arm`은 떠 있는 라벨입니다. `[코드]` | 해시 불일치는 다음 설치 방법으로 넘기지 말고 job을 끝냅니다 |
| TD-72 | OPEN | 5 | `Common.vcxproj:261`, `:422`, `Common.vcxproj.filters`, `.github/scripts/Test-SourceSync.ps1:160-184`, `services/install/InstallSources.props`, `Editor/Editor.pro:54-60`, `DeviceSelector/DeviceSelector.pro:54-59` | Low | S | 쓰이지 않던 `*_LIB` 블록과 중복 컴파일, CI가 빌드하지 않던 Win32 구성은 정리됐습니다. `.filters`는 다시 뒤처졌습니다. #494가 더한 `runtime\ipc\SendResampler.h`와 `.cpp`가 빠져 있고, lint는 `.filters`에 남는 항목만 봅니다. 설치 소스 목록은 세 군데에 있고 서로 맞춰 보는 검사가 없습니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 10. lint에 빠진 방향 둘을 더합니다 |
| TD-76 | OPEN | 9 | `docs/ArchitectureRoadmap.md:114`, `docs/RuntimeDispatchEpic.md:35`, `:56`, `docs/ErrorHandlingPolicy.md:76` | Low | S | 기준이 지목한 아홉 곳은 고쳐졌습니다. 다른 문서 셋이 여전히 없는 것을 가리킵니다. `ArchitectureRoadmap.md`는 `ParseReportingFactory`를 지금 있는 것처럼 적고, `RuntimeDispatchEpic.md`는 `UpdateChecker`와 `UpdateChecker.pro`를 고칠 파일로 들며, `ErrorHandlingPolicy.md`는 VST 로드에 실패 분류가 없다고 하지만 `InitializationFailure`가 생겼습니다. `[코드]` | 세 곳을 고치거나 문서 머리에 작성 시점의 기록이라고 적습니다 |
| TD-77 | OPEN | 9 | `.github/workflows/build.yml:168`, `:91-92`, `:1266-1267`, `platform/windows/NamedPipeSecurity.h:38-39`, `:57`, `engine/FilterEngine.Configuration.cpp:308-309`, `.github/simd-variants.psd1:19-21`, `:108-109`, `Directory.Build.props:5`, `:57` | Low | S | 기준이 지목한 주석 열두 곳은 고쳐졌고, 옆의 코드와 어긋나는 주석이 새로 생겼습니다. 채널 문자열이 `Installer/AutoInstaller.cpp`에 있다는 주석(지금은 `AutoInstallerLogic.cpp`), main에 브랜치 보호가 없다는 주석과 ruleset이 있다는 주석이 한 파일에 함께 있는 것, Device Selector가 "stop"을 쓴다는 주석(TD-106), 예외 때 load 위치가 남는다는 주석(TD-98), 지금은 없는 `build.yml` 단계 이름을 드는 매니페스트 머리말입니다. `Directory.Build.props`의 두 주석은 `[보고]`입니다. `[코드]` | 다섯 곳을 지금의 코드에 맞춥니다 |
| TD-78 | OPEN | 9 | `CHANGELOG.md:9-11`, `:1148`, `:1855`, `.github/workflows/build.yml:126-135` | Low | S | 다음 릴리스의 절에 '게시되지 않았다'는 안내가 붙었습니다. `v2.61.5`와 `v2.54.12`의 날짜 붙은 절은 그대로 있고 머리말의 '게시되지 않은 버전' 목록에는 두 버전이 없습니다. 이 체크아웃의 태그 301개에도 둘은 없습니다. 원인(절을 게이트보다 먼저 자름)은 그대로입니다. `[코드]` | 두 버전을 머리말 목록에 더하거나, 절을 릴리스가 성공한 뒤에 자릅니다 |
| TD-80 | OPEN | 2 | `services/logging/Logging.cpp:70`, `Editor/EditorGates.cpp:96`, `Editor/helpers/CrashHandler.cpp:135`, `services/registry/WindowsRegistry.cpp:534`, `Installer/AutoInstaller.cpp:400-406` | Low | M | chunk의 base64는 `vstchunk::decodeBase64` 하나로, 덮어쓰는 복사는 `ImportExecutor`로 모였습니다. 넓은 문자를 파일에 쓰는 방법은 여전히 여섯 가지입니다(`ccs=UTF-8`로 여는 두 가지 호출, UTF-16을 그대로 쓰는 `WriteFile`, 기본 로캘의 `wofstream`, 직접 변환한 뒤 `WriteFile`). 기본 로캘의 `wofstream`은 TD-101의 자리입니다. `[보고]` | UTF-8 텍스트 파일을 쓰는 함수 하나를 `text/`에 두고 새 코드부터 씁니다 |
| TD-92 | NEW | 6 | `DeviceSelector/DeviceTestDialog.cpp:647-671`, `DeviceSelector/DeviceTestThread.cpp:113`, `:288`, `:302`, `DeviceSelector/DeviceSelector.cpp:616` | Low | S | 확인 대화상자를 닫으면 작업 스레드를 5초 기다린 뒤 떼어 내고 프로세스를 끝냅니다. 스레드가 오디오 서비스 재시작이나 `reinstall()` 안에 5초 넘게 있으면 정지와 시작 사이에서 프로세스가 끝나 Windows 오디오가 꺼진 채 남습니다. 같은 함수는 제거 스레드를 기한 없이 기다리고 그 까닭("cutting it off would leave a device between installed and not")도 적었습니다. TD-14의 수정으로 Esc도 이 대기를 거칩니다. 실행으로 재현하지는 않았습니다. `[코드]` | 스레드가 서비스 재시작이나 재설치 안에 있는 동안에는 기한 없이 기다리고, 그 밖의 대기만 5초로 둡니다 |
| TD-93 | NEW | 8 | `asio/AsioWrapper.cpp:283-289`, `:688-696`, `:731-741`, `:797-801`, `:576`, `:1041` | Low | S | `createBuffers`가 장치 샘플레이트를 두 번 읽습니다. 첫 값으로 장치 프레임 수를 정하고(`:740`), `fillFormat`이 다시 읽은 값으로 변환기를 만들지 정합니다(`:800`). 두 읽기 사이에 장치 레이트가 응용 프로그램 레이트와 같아지면 변환기 없이 `deviceFrames_`만큼을 응용 프로그램 크기로 잡은 호스트 버퍼(`:576`)에 씁니다. 장치 프레임 수가 더 크면 DAW 프로세스의 힙을 넘겨 씁니다. 두 읽기 사이의 시간은 짧습니다. `[코드]` | 첫 읽기의 값을 `fillFormat`에 넘겨 한 번만 읽고, 변환기 없이 가는 길에서 `deviceFrames_`가 응용 프로그램 프레임 수와 다르면 실패로 끝냅니다 |
| TD-94 | NEW | 1 | `asio/AsioWrapper.cpp:188`, `:200`, `:216-218`, `:735-738`, `asio/RateBridge.cpp:111`, `Tests/AsioTests/RateBridgeTests.cpp:21-27`, `asio/AsioWrapper.cpp:383-497`, `:1010-1128` | Low | M | ASIO 래퍼의 레이트 규칙과 블록 처리가 여러 벌입니다. '두 방향 모두 변환할 수 있는가'가 네 번, '고른 레이트가 있으면 그것'이 세 번 적혀 있고 그중 한 곳(`:218`)은 고른 레이트가 없을 때 쓰는 값이 다릅니다. 장치 버퍼 크기를 고르는 함수는 private이라 테스트가 2의 거듭제곱 분기를 `nearestPower`로 다시 구현해 씁니다. 블록 하나를 처리하는 순서는 세 번 적혀 있고 레이트가 바뀐 직후의 무음 규칙이 서로 다릅니다(`:1018`, `:1078`과 `:407`). `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 3과 4. 무음 규칙의 차이는 질문 5 |
| TD-95 | NEW | 3 | `devices/DeviceAPOInfo.Change.cpp:115-127`, `asio/WrapperRecord.cpp:96-98`, `:127-135`, `devices/AsioAPOInfo.cpp:145-147`, `:161-173` | Low | S | 엔드포인트의 ASIO 항목을 적용하거나 다시 설치하면 손으로 넣은 `DeadlineUs`, `ReadyTimeoutMs`, `LingerMs`가 기본값으로 돌아갑니다. 엔드포인트 쪽은 새 `WrapperRecord`에서 시작해 세 값을 조건 없이 쓰고, 드라이버 행은 기존 기록을 먼저 읽습니다. 드라이버 쪽의 옵션 병합은 여섯 줄을 손으로 적은 것이라 옵션이 늘 때 한쪽이 빠지기 쉽습니다. 엔드포인트 항목의 값 보존을 확인하는 테스트는 찾지 못했습니다. `[코드]` | 두 쪽이 '기존 기록을 읽고 옵션만 덮는' 함수 하나를 씁니다(`ARCHITECTURE_AUDIT.md` 후보 9) |
| TD-96 | NEW | 3 | `asio/AsioWrapper.cpp:700-701`, `asio/StreamProcessor.h:52-53`, `asio/HostLaunch.cpp:25-41` | Low | S | ring 머리말의 `mode`와 `deadlineUs`는 쓰기만 하고 읽는 곳도 검증하는 곳도 없습니다. `HostLaunch::parseCommandLine`은 `--linger`를 끝 포인터 없이 `wcstoul`로 읽어 `abc`는 0, `-1`은 4294967295가 되고 모르는 인자는 말없이 버립니다. 이 함수를 부르는 테스트는 없습니다. `[코드]` | 쓰지 않는 두 필드는 지우거나 `validFormat`이 검사하게 합니다. `--linger`는 범위를 확인해 벗어나면 기본값을 쓰고 로그 한 줄을 남깁니다 |
| TD-97 | NEW | 3 | `vst/VSTPluginInstance.cpp:168`, `:204-213` | Low | S | `processBlock(float**)`는 플러그인이 double 처리를 지원하면 `workspace->doubleInputs`를 인덱싱하는데, 그 버퍼는 `InputWidth::Float`로 준비했을 때만 생깁니다. 기본값(`Double`)으로 준비한 인스턴스에 float 블록을 넘기면 빈 벡터를 인덱싱합니다. 지금의 호출자는 모두 맞게 부릅니다. `[코드]` | 준비한 폭을 인스턴스에 기억하고 어긋난 호출은 `false`로 거절합니다 |
| TD-98 | NEW | 7 | `filters/IrCache.cpp:308`, `:314`, `:327`, `:336`, `:345`, `:359`, `engine/FilterEngine.Configuration.cpp:417-428`, `:306-311`, `:451-455` | Low | S | 줄에서 난 실패가 Editor의 trace에 닿지 않는 자리가 셋 있습니다. IR을 연 뒤의 실패 여섯 가지(읽기 오류, 샘플레이트 불일치 등)는 `LogFStatic`만 남깁니다. 팩토리의 `createFilter`가 던진 예외는 로그 한 줄뿐이고 그 행에는 오류 표시가 없습니다. 실패한 load의 로그 줄은 위치를 잃었습니다. TD-45의 수정으로 `loadConfigStream`이 예외 때도 위치를 되돌리므로 `loadConfig`의 catch에서 `traceLine`은 항상 0입니다. `[코드]` | IR 실패는 `LineOutcome::malformed`로 돌려주고, 줄 분배 루프의 catch는 `reportParseError`를 부르며, 실패 위치는 예외에 실어 올립니다 |
| TD-99 | NEW | 7 | `filters/SendFilterFactory.cpp:98-102`, `:62-78` | Low | S | Send 수신의 `tryAttach()`는 가드 없이 `startOfConfiguration`에서 불립니다. 바로 위의 `configure()`는 "Receiving is optional, so log and go on"이라는 주석과 함께 try로 감쌌습니다. 붙는 과정에서 예외가 나면 받는 쪽 엔드포인트의 설정 load 전체가 버려집니다. 어떤 입력이 실제로 던지게 하는지는 확인하지 못했습니다. `[보고]` | `configure()`와 같은 방식으로 감싸고 수신만 끕니다 |
| TD-100 | NEW | 7 | `EqualizerAPO/EqualizerAPO.cpp:372-381`, `:414-431`, `EqualizerAPO/ChildApo.cpp:113-117` | Low | S | `LockForProcess`가 자식 APO를 먼저 잠근 뒤 기반 클래스의 잠금이 실패하면 자식을 풀지 않고 돌아갑니다. 엔진 초기화 실패 세 갈래는 `UnlockForProcess()`를 부릅니다. 하위 감사 보고로는 다음 잠금에서 자식이 이미 잠겨 있다고 답하면 `ChildApo`가 자식을 떼어 내, 그 스트림에서 제조사 효과가 빠집니다. 기준 커밋에도 있던 순서입니다. `[코드]` | 기반 클래스가 실패하면 `child.unlockForProcess()`를 부르고 돌아갑니다 |
| TD-101 | NEW | 7 | `services/registry/WindowsRegistry.cpp:534-548`, `devices/DeviceAPOInfo.Change.cpp:216-220` | Low | S | 레지스트리 백업(`.reg`)을 쓸 때 열기만 확인하고 쓰기와 닫기의 결과는 보지 않습니다. 디스크가 차면 잘린 백업이 남고 함수는 정상으로 돌아오며, 호출자는 그것을 복원 파일로 기록한 뒤 `FxProperties`를 고칩니다. `[코드]` | 닫기 전에 스트림 상태를 확인해 실패하면 `RegistryError`를 던집니다 |
| TD-102 | NEW | 2 | `Editor/MainWindowParts/MainWindow.FileIO.cpp:50-62`, `Editor/MainWindowParts/MainWindow.Analysis.cpp:287` | Low | S | 이미 열린 문서인지를 `load()`는 경로 문자열의 정확한 일치로 판단하고, 분석 쪽은 대소문자를 무시하고 비교합니다. 대소문자만 다른 경로로 같은 파일을 두 탭에 열면 두 탭이 서로의 저장을 덮어씁니다. Editor를 빌드하지 않아 실행으로 확인하지는 못했습니다. `[코드]` | 두 곳이 같은 경로 비교 함수를 쓰게 합니다 |
| TD-103 | NEW | 2 | `Editor/main.cpp:110-125`, `Editor/EditorGates.cpp:694`, `:721`, `:746` | Low | S | '이 실행이 게이트 실행인가'를 세 가지 규칙으로 판단합니다(`flag` 또는 `flag=value`, `arguments.contains`의 정확한 일치, `parser.isSet`). 값을 받는 플래그를 `--flag=value`로 주면 한 곳은 게이트로 보고 다른 곳은 그렇게 보지 않습니다. `[코드]` | `EditorGates`에 판정 함수 하나를 두고 네 곳이 그것을 씁니다 |
| TD-104 | NEW | 1 | `Editor/widgets/FilterCardRow.h:157`, `Editor/skins/matrix/MatrixSkinDetail.h:21`, `Editor/widgets/FilterCardRow.cpp:552-568`, `Editor/skins/flat/FlatSkin.CommandRows.cpp:203-211` | Low | M | Modern row와 스킨이 서로의 내부를 압니다. `FilterCardRow::InlineBandHeight = 74`는 private인데 Matrix 스킨이 같은 수를 따로 적어 쓰고, 행은 Matrix가 붙인 번호 접두를 문자열로 다시 풀어냅니다. 스킨 코드에는 `findChild`가 38번 나오고 Flat 스킨은 그 한계를 "Known limit"이라고 주석에 적었습니다. #550으로 다섯 스킨에 들어간 지 얼마 되지 않은 코드입니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 5. 작게는 높이를 공개 상수 하나로 둡니다 |
| TD-105 | NEW | 2 | `Editor/skins/ISkin.h:114`, `Editor/skins/flat/FlatSkin.Analysis.cpp:283`, `Editor/skins/minimal/MinimalSkin.Analysis.cpp:314`, `Editor/skins/rack/RackSkin.Analysis.cpp:399`, `Editor/skins/studio/StudioSkin.Analysis.cpp:364`, `Editor/skins/matrix/MatrixSkin.Analysis.cpp:416-418` | Low | S | '읽을 값이 있는가'(`magnitude \|\| !state.cursorText.isEmpty()`)를 다섯 스킨이 각자 다시 계산합니다. `AnalysisGraphState`는 위젯이 만든 snapshot을 스킨이 그리기만 하게 하려는 구조인데 이 파생 값 하나가 빠져 있습니다. `[코드]` | `AnalysisGraphState`에 `hasReading`을 더하고 위젯이 채웁니다 |
| TD-106 | NEW | 1 | `devices/DeviceTestWire.h:44-46`, `DeviceSelector/ReceiveThread.cpp:127`, `:54-58`, `platform/windows/NamedPipeSecurity.h:60` | Low | S | 수신 스레드는 여전히 "stop"이라는 메시지를 받으면 끝나는데, 그것을 쓰던 코드는 지워졌습니다(멈춤은 `CancelSynchronousIo`로 합니다). 파이프의 ACL이 허락하는 쓰는 쪽(LOCAL SERVICE)이 이 글자를 보내면 수신이 오류 없이 끝나고 확인은 모든 장치를 무응답으로 봅니다. `openDeviceTestClient`의 `nonBlocking = false` 기본값도 쓰는 곳이 없습니다. `[코드]` | `kStopMessage`와 그 분기, 쓰지 않는 기본값을 지웁니다 |
| TD-107 | NEW | 3 | `engine/FilterEngine.h:48-54`, `:83`, `filters/SendFilterFactory.cpp:59`, `:80`, `:152` | Low | S | 엔진을 누가 품었는지 나타내는 `EngineHost`의 기본값이 `Test`이고, 배포되는 Benchmark와 VoicemeeterClient가 그 기본값으로 돕니다. 지금 이 값을 읽는 곳은 Send 팩토리뿐이라 결과는 같습니다. 다음에 `Test`를 조건으로 쓰는 코드는 두 제품에서도 테스트용으로 작동하게 됩니다. `[코드]` | 기본값을 없애 호출자가 반드시 고르게 하고 두 제품의 값을 더합니다 |
| TD-108 | NEW | 2 | `.github/scripts/Invoke-CaptureGate.ps1:82-83`, `:297-308`, `.github/scripts/Invoke-HeavyVstRealtime.ps1:73-74`, `:108-119`, `.github/workflows/vst3-preview-probe.yml:101-106`, `.github/workflows/audio-live-repro.yml:107-112` | Low | M | 실제 오디오를 쓰는 게이트들이 준비 단계를 따로 갖고 있습니다. `Get-EndpointGuid`는 두 스크립트에 같은 본문으로 있고, VB-CABLE의 주소와 해시는 두 스크립트에 따로 적혀 있습니다. 하위 감사 보고로는 Scream의 주소와 해시도 두 워크플로에 따로 있습니다. 한쪽만 올리면 두 게이트가 서로 다른 드라이버로 돕니다. `[코드]` | `ARCHITECTURE_AUDIT.md` 후보 11. 작게는 두 핀을 `simd-variants.psd1`로 옮깁니다 |
| TD-109 | NEW | 9 | `.github/scripts/Build-Solution.ps1:18`, `.github/scripts/Build-QtApps.ps1:22`, `CLAUDE.md:101`, `setup-build.ps1:119` | Low | S | 문서가 안내하는 빌드 명령이 Windows PowerShell 5.1에서 첫 줄에 실패합니다. 두 스크립트가 인자 셋짜리 `Join-Path`(PowerShell 6 이상)를 쓰는데 문서는 'VS Developer PowerShell'이라고만 적었습니다. 5.1.26100에서 `-PlanOnly`로 돌리면 "A positional parameter cannot be found that accepts argument 'simd-variants.psd1'"로 멈춥니다. Developer PowerShell 바로 가기가 어느 버전을 띄우는지는 설치마다 달라 확인하지 못했습니다. `[실행]` | 두 줄을 중첩 `Join-Path`로 바꾸거나, 스크립트 머리에 `#requires -Version 7`을 두고 문서에 PowerShell 7을 적습니다 |
| TD-110 | NEW | 5 | `.github/scripts/Get-PreviousInstallerAsset.ps1:32-40`, `Directory.Build.props:39`, `:49-64`, `.github/scripts/Build-Solution.ps1:32`, `.github/workflows/build.yml:1466-1468` | Low | S | 릴리스는 설치기 소스가 그대로면 이전 릴리스의 설치기 바이트를 다시 올립니다. 그 판단에 쓰는 감시 목록에는 소스 폴더만 있고 빌드 설정(toolset, 컴파일 옵션, 빌드 스크립트의 인자)은 없습니다. 주석은 "Everything the installer binary is built from"이라고 적었습니다. toolset이나 보안 옵션을 바꿔도 게시되는 설치기는 예전 것으로 남고, PR은 새로 빌드한 것으로 시험합니다. `[코드]` | 감시 목록에 `Directory.Build.props`, `BuildModel.psm1`, `Build-Solution.ps1`을 더합니다 |
| TD-111 | NEW | 5 | `VST3/SubwooferRouting/SubwooferRoutingVst3.vcxproj:59`, `common.pri:10-11`, `EqualizerAPO/EqualizerAPO.vcxproj:111`, `:145` | Low | S | 배포되는 SubwooferRouting VST3 플러그인에는 `ControlFlowGuard`만 있고 `SDLCheck`가 없습니다(`Directory.Build.props`에도 없습니다). `common.pri`의 주석은 MSBuild 제품이 CFG, SDL, `/WX`를 받는다고 적었습니다. `CETCompat`은 APO DLL에만 있습니다(질문 7). `[코드]` | 플러그인 프로젝트에 `SDLCheck`를 더하고, `Test-VariantSync.ps1`이 배포 프로젝트의 스위치 내용을 확인하게 합니다 |
| TD-112 | NEW | 9 | `CLAUDE.md:28`, `:35`, `:43`, `:58`, `:123`, `README.md:209-223`, `README.ko.md:190-204`, `.github/scripts/Build-Solution.ps1:32`, `Tests/Tests.props:24-27`, `Tests/FakeAsioDriver/FakeAsioDriver.vcxproj:76-77` | Low | S | 빌드 안내가 지금과 다른 곳이 다섯 군데 있습니다. `CLAUDE.md`는 VS 2022에서는 `v143`으로 덮어쓰면 되고 CI도 그렇게 한다고 적었지만 `Build-Solution.ps1`은 `v145`를 고정해 쓰고 받는 인자가 없습니다. 프로젝트 목록에는 `TestChildApo`가 없습니다(솔루션과 `BuildModel.psm1`에는 있습니다). ASIO 소스 목록을 `asio/*Sources.props`가 한 번만 적는다고 했지만 `FakeAsioDriver.vcxproj`가 두 파일을 다시 적습니다. 테스트 실행 전에 DLL을 `PATH`에 두라고 하지만 `Tests.props`가 DLL을 옆에 복사합니다. 두 README의 수동 의존성 배치에는 `ASIO_SDK`와 Velopack 변수가 없습니다. `[코드]` | 다섯 곳을 고칩니다. `v143` 안내는 스크립트에 toolset 인자를 두거나 문서에서 뺍니다 |
| TD-113 | NEW | 9 | `CONTRIBUTING.md:163`, `CONTRIBUTING.ko.md:150`, `.gitattributes:4`, `EqualizerAPO.licenseheader:2-4`, `CONTRIBUTING.md:123-130` | Low | S | 기여 안내가 저장소와 어긋납니다. C++ 소스를 ASCII와 CRLF로 쓰라고 하지만 추적되는 `.cpp`와 `.h` 1,210개가 모두 LF로 저장돼 있고, `.gitattributes`는 파일 하나만 다룹니다. 안내대로 CRLF로 커밋하면 파일 전체가 바뀐 diff가 됩니다. 하위 감사 보고로는 라이선스 머리말 템플릿도 안내가 정한 머리말과 다른 옛 Equalizer APO 머리말을 찍습니다. `[실행]` | 안내를 LF로 고치고 `.gitattributes`에 `*.cpp`, `*.h`의 `eol`을 정합니다 |
| TD-114 | NEW | 8 | `.github/workflows/heavy-vst-realtime.yml:40-43`, `:104-108`, `.github/scripts/Invoke-HeavyVstRealtime.ps1:353`, `:388`, `.github/workflows/build.yml:1385-1389` | Low | M | 비밀 값을 쥔 단계가 고정되지 않은 실행 파일을 돌립니다. heavy VST 점검은 비밀 주소에서 받은 설치 파일을 해시 확인 없이 실행하고, 같은 워크플로가 PR(같은 저장소의 브랜치)에서 고친 스크립트를 그 비밀과 함께 돌립니다. 릴리스 job은 쓰기 토큰을 포장된 설치 파일을 실행하는 단계에 넘깁니다. 하위 감사 보고로는 같은 스크립트를 돌리는 installer-gate job은 읽기 토큰으로 충분했습니다. `[코드]` | heavy VST 쪽은 받은 파일의 해시를 비밀이나 매니페스트에 두고 대조합니다. 릴리스 쪽은 그 단계의 토큰을 읽기 전용으로 바꿉니다 |
| TD-115 | NEW | 1 | `services/install/ApoRegistration.cpp:37-45`, `services/diagnostics/InstallDiagnostics.cpp:36`, `vst/AbstractLibrary.h:26`, `.github/scripts/Tests/IncludeLayers.Tests.ps1:26` | Low | M | 기준이 지목한 네 쌍의 순환은 풀렸습니다. 폴더 단위로 보면 `services`가 아직 `devices`를 8곳, `asio`를 1곳에서 include하고(두 폴더는 `services`를 include합니다), `vst`는 `filters/ConfigFileReference.h` 하나를 include합니다. `IncludeLayers.Tests.ps1`에는 이 방향을 막는 규칙이 없습니다. `[실행]` | `ApoRegistration`이 장치 목록을 주입받게 하거나 `devices/`로 옮기고, `ConfigFileReference.h`는 두 폴더가 함께 쓰는 자리로 내립니다. 그 뒤 lint에 규칙을 더합니다 |
| TD-116 | NEW | 6 | `Editor/helpers/BackgroundProbe.cpp:83`, `:96-125`, `Editor/widgets/cards/FileReferenceController.Probe.cpp:35`, `Editor/main.cpp:319-325` | Low | M | `BackgroundProbe`는 작업 스레드 하나가 순서대로 처리합니다. 끊긴 네트워크 위치의 파일 존재 확인 하나가 멈춰 있으면 다른 카드의 확인과 엔드포인트 형식 확인이 모두 그 뒤에 밀립니다. 그동안 Editor를 닫으면 5초 한도를 넘겨 강제 종료로 끝나고, 받아 둔 업데이트의 적용을 건너뜁니다. 실행으로 확인하지는 못했습니다. `[보고]` | 파일 확인과 장치 확인의 줄을 나누거나, 종료 때 진행 중인 파일 확인을 기다리지 않고 버립니다 |
| TD-117 | NEW | 6 | `Installer/AutoInstaller.cpp:427-434`, `:449-461` | Low | S | 설치기는 실행할 때마다 `%TEMP%`에 무작위 이름의 폴더를 만들어 Setup.exe를 받고, 실행에 성공하면 지우지 않습니다. 설치기를 돌릴 때마다 Setup.exe 하나가 든 폴더가 남습니다. TD-56의 수정 전에는 고정된 이름 하나를 다시 썼습니다. `[코드]` | 시작할 때 예전 `EqualizerAPO-XT-*` 폴더 가운데 하루 넘은 것을 지웁니다 |
| TD-118 | NEW | 3 | `Editor/skins/matrix/cards/MatrixReferenceCardView.cpp:25-32`, `Editor/skins/rack/cards/RackReferenceCardView.cpp:41-45`, `Editor/widgets/cards/DefaultReferenceCardView.cpp:26-30` | Low | S | 행의 종류는 `FilterCardKind` enum이 됐지만(TD-49) 참조 카드의 `ReferenceCardState::kind`는 아직 문자열이고 세 view가 12곳에서 문자열로 비교합니다. `[보고]` | 같은 enum을 씁니다 |

차원별로 보면 구조 부식 8건, 일관성 8건, 타입·계약 9건, 테스트 5건, 의존성·설정 4건, 성능·자원 6건, 오류 처리·관측 9건, 보안 6건, 문서 6건입니다.

---

## 기준 이후 해결된 것

기준의 80건 가운데 57건이 지금 코드에는 해당하지 않습니다. 줄 번호는 하위 감사가 보고한 것이고, 주 감사자는 TD-06, TD-07, TD-09, TD-14, TD-15, TD-17, TD-20, TD-23, TD-26, TD-27, TD-36, TD-39, TD-45, TD-56, TD-75의 자리를 직접 읽거나 실행 로그에서 확인했습니다. 근거로 든 테스트는 이번에 통과한 스위트에 들어 있습니다(EditorLogicTests의 실패 3건은 TD-86의 테스트 하나뿐입니다).

- **TD-01:** 절대 경로로 풀리는 참조는 경고와 함께 빼고, 복사는 임시 파일을 거쳐 `MoveFileExW`로 옮긴 뒤에야 원본을 지웁니다(`Editor/import/ConfigDependencyScanner.cpp:89`, `Editor/import/ImportExecutor.cpp:51-61`, `:186-241`, `ConfigImportTests.cpp:632`).
- **TD-02:** 원본과 대상이 같은 파일이면 `alreadyInPlace`로 보고하고 지우지 않습니다(`ImportExecutor.cpp:179-184`, `ConfigImportTests.cpp:814`).
- **TD-03:** 없는 채널을 든 항은 빼고 줄 오류로 알립니다(`filters/CopyFilterFactory.cpp:50-66`, `filters/CopyFilter.cpp:69-83`, `EngineRoutingTests.cpp:182`).
- **TD-05:** 형식 확인이 `winutil::endpointId`로 엔드포인트 ID를 만듭니다(`services/audio/AudioFormatProbe.cpp:59`).
- **TD-06:** 없는 IR 파일은 줄 번호와 오류 번호가 든 줄 오류가 됩니다(`filters/ConvolutionFilterFactory.cpp:47-49`, `ConfigLoadTests.cpp:748`).
- **TD-07:** `Include:`가 열지 못한 파일도 같은 줄 오류가 되고, 로그는 잡아 둔 오류 번호를 씁니다(`filters/IncludeFilterFactory.cpp:59-61`, `engine/ConfigurationFileReader.cpp:107-115`).
- **TD-08:** 잘못된 정규식은 `ParserError`가 되고 `If:`는 본문을 실행하지 않습니다(`parser/RegexFunctions.cpp:51-70`, `filters/IfFilterFactory.cpp:77-95`, `ConfigLoadTests.cpp:377`).
- **TD-09:** `reset()`은 게시된 슬롯이 있을 때만 권한을 돌려줍니다(`engine/ConfigSwapChannel.h:93-103`, `EngineLifecycleTests.cpp:226`). 이 수정에서 TD-84가 나왔습니다.
- **TD-10:** `maxFrameCount`를 넘는 블록은 엔진 입구에서 통과시키고 셉니다(`engine/FilterEngine.Process.cpp:231-241`, `EngineLifecycleTests.cpp:93`).
- **TD-12:** 로그 파일을 `ccs=UTF-8`로 엽니다(`services/logging/Logging.cpp:70`, `RuntimeUtilityTests.cpp:98`).
- **TD-13:** 오디오 서비스를 멈추고 하는 작업이 `SCOPE_EXIT`로 서비스를 다시 올립니다(`services/install/ApoRegistration.cpp:424-447`, `ApoRegistrationTests.cpp:105`).
- **TD-14:** `reject()`와 `done()`이 `closeEvent`와 같은 대기를 합니다(`DeviceSelector/DeviceTestDialog.cpp:682-700`). 남은 문제는 TD-92입니다.
- **TD-15:** 보조 프로세스를 셸의 토큰으로 띄우고 호출자의 토큰으로 되돌아가지 않습니다(`services/shell/UnelevatedLaunch.h:29-90`). 이 수정에서 TD-88이 나왔습니다.
- **TD-17:** 설정 폴더의 권한이 이미 충분하면 부여를 건너뛰고(`services/security/AudioEngineAccess.cpp:254-272`), `.reg` 백업은 관리자 전용 `%ProgramData%` 폴더로 옮겨졌습니다(`services/registry/WindowsRegistry.cpp:447-533`). 승격된 훅에 남은 파일 작업과 `icacls /T`의 수동 확인 결과는 `Editor/import/LegacyMigration.h:70-78`에 받아들인 것으로 적혀 있습니다.
- **TD-18:** ACL 실패와 서비스 실패를 따로 돌려주고, Editor가 시작할 때 읽기 권한을 확인해 복구 스크립트를 안내합니다(`ApoRegistration.cpp:231-243`, `Editor/MainWindow.cpp:470-495`).
- **TD-19:** 엔진, 카드, 패널 미리듣기가 `VSTPluginInstance::negotiate` 하나를 씁니다(`vst/VSTPluginInstance.cpp:112-150`).
- **TD-20:** 대화상자 길과 카드 길이 `vstPanelCallGuarded`를 씁니다(`Editor/helpers/VstPanelCall.h:16-40`). 소멸자에 남은 호출은 TD-90입니다.
- **TD-21:** 플러그인이 말한 채널 수와 지연을 `metadataValid()`가 한도 안에서만 받습니다(`vst/VSTPluginInstance.cpp:103-110`, `VstHostTests.cpp:493`).
- **TD-22:** ring 연결이 요청 안에서 끝나고 실패하면 스레드를 띄우기 전에 `BadRing`을 돌려줍니다(`asio/StreamHost.cpp:39-89`, `DaemonTests.cpp:797`).
- **TD-23:** pathspec 파일이 `eol=lf`로 고정됐고 읽을 때도 `\r`을 뗍니다(`.gitattributes:4`, `.github/workflows/biweekly-audit.yml:109`).
- **TD-24:** Qt 앱 둘이 `/guard:cf /sdl /WX`로 빌드됩니다(`common.pri:21-23`).
- **TD-25:** 빌드한 설치기를 `--detect-only`로 실행해 채널과 파일 이름을 매니페스트와 대조합니다(`.github/scripts/Build-Solution.ps1:111-132`, `AutoInstallerLogicTests.cpp:249`).
- **TD-26:** 자식 APO 흐름이 `EqualizerAPO/ChildApo.cpp`로 빠졌고 `ChildApoTests`(315 checks)가 통과했습니다.
- **TD-27:** 감시 스레드의 reload를 처리 중인 엔진에서 확인하는 테스트가 생겼습니다(`EngineLifecycleTests.cpp:614`).
- **TD-28:** 처리, 준비, 상태 복원에서 죽는 fixture 모드와 그 테스트가 생겼습니다(`VstHostTests.cpp:333`, `Vst3HostTests.cpp:465`).
- **TD-30:** Voicemeeter와 ASIO 목록을 각자의 try로 감싸 한쪽의 실패가 엔드포인트 목록을 지우지 않습니다(`devices/DeviceAPOInfo.cpp:102-128`, `DeviceApoInfoTests.cpp:1308`).
- **TD-31:** `CLAUDE.md`의 `LIB` 안내가 앞에 붙이는 방식으로 고쳐졌습니다(`CLAUDE.md:109-112`).
- **TD-33:** 게이트가 표 하나(`kGates`)에 한 번씩만 적혀 있습니다(`Editor/EditorGates.cpp:123`, `:327`).
- **TD-36:** `writeToEffect`가 복원 실패를 돌려주고 엔진이 한 번 로그에 적습니다(`vst/VST3Instance.State.cpp:159-181`, `VstHostTests.cpp:307`).
- **TD-37:** 공유 위반 재시도가 시계와 대기를 주입받아 테스트가 벽시계 없이 횟수를 확인합니다(`platform/windows/FileSharingRetry.h:28-62`).
- **TD-39:** 지목한 네 쌍은 서로 include하지 않습니다(`.github/scripts/Tests/IncludeLayers.Tests.ps1:26`). 폴더 단위로 남은 것은 TD-115입니다.
- **TD-41:** 지목한 죽은 코드 열 가지가 저장소 어디에도 없습니다(`git grep`).
- **TD-42:** 쓰지 않는 include와 도달하지 못하는 분기가 지워졌습니다(`Editor/main.cpp:48-82`, `Editor/MainWindowParts/MainWindow.FileIO.cpp:91-141`).
- **TD-43:** 범위 계산이 `computeChannelFlow` 한 번으로 모였습니다(`Editor/widgets/FilterCardModel.cpp:409-437`, `FilterCardModelTests.cpp:483`).
- **TD-44:** 저장 뒤의 상태 전환을 `DocumentSaveCore::transition` 하나가 정합니다(`Editor/MainWindowParts/OpenDocument.cpp:64-110`, `MainWindowStateTests.cpp:488`).
- **TD-45:** 줄을 건너뛰는 판단이 `LoadSession`과 줄 분배 루프로 모였고 Send는 설정이 확정된 뒤에 게시합니다(`engine/FilterEngine.h:190-199`, `ConfigLoadTests.cpp:247`). 이 수정에서 TD-98의 셋째 항목이 나왔습니다.
- **TD-46:** 호스트 실행 파일 이름과 인자가 `asio/HostLaunch.h:17-21` 한 곳에 있습니다.
- **TD-49:** 행의 종류가 `FilterCardKind` enum입니다(`Editor/widgets/FilterCardKind.h:29-110`). 참조 카드에 남은 문자열은 TD-118입니다.
- **TD-51:** 처리 수준, 초기화 결과, 팩토리 모드가 enum과 타입이 됐습니다(`vst/VSTPluginInstance.h:50-53`, `vst/AbstractLibrary.h:31-43`).
- **TD-52:** 플러그인이 준 이름을 길이가 정해진 버퍼로 받습니다(`vst/VSTBoundedString.h:17-21`, `asio/WaveFormat.h:31-34`, `VstHostTests.cpp:262`).
- **TD-53:** ring 생산자가 검증한 offset의 사본만 씁니다(`asio/StreamRing.cpp:146`, `StreamRingTests.cpp:319`).
- **TD-54:** 미리 만들어진 mapping을 거절합니다(`asio/Win32HostLink.cpp:162-174`, `DaemonTests.cpp:717`).
- **TD-56:** 설치기가 실행마다 새 폴더에 `CREATE_NEW`로 받고, 해시를 계산한 handle을 실행 때까지 쥡니다(`Installer/AutoInstaller.cpp:449-490`, `:509-535`). 남는 폴더는 TD-117입니다.
- **TD-58:** 종료 때의 대기에 기한이 생겼고 넘으면 강제 종료합니다(`Editor/helpers/PluginLoadQueue.cpp:171`, `Editor/AnalysisThread.cpp:44-57`, `DeviceSelector/ReceiveThread.cpp:41-74`).
- **TD-60:** GUI 로그가 시작할 때 4 MiB를 넘으면 `.1`로 넘어갑니다(`services/logging/Logging.cpp:79-95`, `RuntimeUtilityTests.cpp:243`).
- **TD-61:** FFTW wisdom을 넓은 문자 경로로 열고, LoudnessCorrection은 꺼져 있으면 스레드를 만들지 않습니다(`dsp/FftwPlanningPolicy.cpp:54-65`, `filters/loudnessCorrection/LoudnessCorrectionFilter.cpp:79-80`).
- **TD-63:** Voicemeeter 콜백이 예외를 잡아 입력을 그대로 내보내고, DeviceSelector에도 크래시 핸들러가 붙었습니다(`VoicemeeterClient/VoicemeeterClient.cpp:167-209`, `DeviceSelector/main.cpp:364`).
- **TD-64:** 종료 전에 받는 중인 업데이트를 취소로 표시해 적용하지 않습니다(`Editor/main.cpp:302-306`, `services/update/UpdateSession.cpp:179-191`).
- **TD-65:** 등록된 스위트가 돌지 않으면 실행 파일이 실패하고, 건너뛴 사례를 결과 줄에 셉니다(`Tests/TestHarness.h:355-374`, `:233-241`).
- **TD-66:** `require()`가 현재 사례만 끝냅니다(`Tests/TestHarness.h:193-198`).
- **TD-67:** 게이트의 판정이 `GateVerdicts.psm1`로 빠졌고 실패 입력을 넣는 Pester 테스트가 있습니다(`.github/scripts/Tests/GateVerdicts.Tests.ps1:75-296`).
- **TD-70:** 무시 규칙에 걸리는 추적 파일이 없습니다(`git ls-files -ci --exclude-standard`가 빕니다).
- **TD-71:** 게시되는 설치기를 `Get-EapoMsBuildArguments`로 빌드합니다(`.github/workflows/build.yml:1470-1478`).
- **TD-73:** `build.yml`의 기본 권한이 `contents: read`이고 `create-release`만 더 받습니다(`.github/workflows/build.yml:35-36`, `:1285-1287`).
- **TD-74:** `EAPO_XT_JUDGED_IR`이 문서에 들어갔고 lint가 양방향으로 대조합니다(`.github/scripts/Test-SourceSync.ps1:232-312`).
- **TD-75:** 카드가 환경 변수 대신 주입받은 `Policy`를 읽고 프로브 상태는 `MainWindow::Probe::State`로 모였습니다(`Editor/widgets/cards/FileReferenceController.h:150-153`, `Editor/MainWindow.h:108-115`). DeviceSelector의 스크린샷 하네스는 결정으로 적혔습니다(`DeviceSelector/ScreenshotHarness.cpp:75-76`).
- **TD-79:** 창을 띄우는 프로브 셋이 게이트 표에 들어갔고 두 convolution 카드가 장치 샘플레이트를 읽습니다(`Editor/EditorGates.cpp:544-551`, `Editor/widgets/cards/ConvolutionCardEditor.cpp:111-114`).

---

## 고칠 것이 다섯뿐이라면

### 1. TD-81: 32비트 그릇의 정렬

ASIO의 `ASIOSTInt32LSB24`는 값을 아래쪽에 두는 형식이고 WASAPI의 24-in-32는 위쪽에 둡니다. 두 형식을 같은 것으로 본 한 줄이 원인이므로, 32비트 그릇은 모두 왼쪽 정렬 32비트로 알리고 장치에 여는 형식에만 유효 비트 수를 남기면 됩니다.

```cpp
// asio/WasapiExclusiveTarget.cpp
-const Container int24In32Container = {ASIOSTInt32LSB24, 32, 24, false};
 ...
 case 32:
-    out = described.validBits >= 32 ? int32Container : int24In32Container;
+    // WASAPI keeps the valid bits at the top of the container. The application
+    // sees left-justified 32-bit samples; only the format opened on the device
+    // keeps the valid-bit count the device asked for.
+    out = int32Container;
+    out.validBits = described.validBits;
     return true;
```

`sameContainer`는 `asioType`만 비교하므로 그대로 둡니다. 테스트는 가짜 오디오 클라이언트에 24-in-32 형식을 주고, 풀스케일 양수 샘플이 엔드포인트 버퍼에 `00 FF FF 7F`(리틀 엔디언)로 닿는지를 확인합니다. `AsioTests.cpp:1042-1052`의 코덱 테스트는 ASIO 형식 자체의 규칙을 고정한 것이라 그대로 둡니다. 가능하면 실제 24비트 장치에서 `AsioProbe`를 한 번 돌려 확인합니다.

### 2. TD-82, TD-83: 실패한 load는 실패로 보고하기

두 발견은 같은 계약(`engine/FilterEngine.h:105-108`)을 어깁니다. 준비 실패를 다른 예외와 구분되는 타입으로 올리고, 루트 파일을 열지 못한 까닭을 `loadConfig`가 알게 합니다. 아래의 타입과 함수 이름은 예시입니다.

```cpp
// engine/FilterEngine.Configuration.cpp, addFilters
 catch (const exception& e)
 {
     ...
     traceLoadEvent(std::move(traceEntry));
-    throw;
+    throw FilterSetupFailure(e.what(), load.traceFile, load.traceLine);
 }

// the line dispatch loop
 try
 {
     outcome = factory->createFilter(path, key, value);
 }
+catch (const FilterSetupFailure&)
+{
+    throw;   // a setup failure inside an included file fails the whole load
+}
 catch (const exception& e)
 {
     LogF(L"%S (line %d of %s)", e.what(), load.traceLine, load.traceFile.c_str());
+    reportParseError(key, wintext::toWideString(e.what(), CP_UTF8));
 }

// loadConfig, after opening the root file
+if (!root.opened() && root.error() != ERROR_FILE_NOT_FOUND && root.error() != ERROR_PATH_NOT_FOUND)
+{
+    rollback();
+    configChannel.releasePublishPermit();
+    LogF(L"The configuration file could not be opened; keeping the active configuration: %s", ...);
+    return false;
+}
```

예외에 파일과 줄을 실으면 TD-98의 셋째 항목(로그 줄의 위치)도 함께 풀립니다. `IncludeFilterFactory`의 깊이 계수는 scope guard로 내립니다. 테스트는 이번 감사의 확인용 테스트 둘을 그대로 옮기면 됩니다. 포함된 파일의 둘째 필터가 던질 때 `loadConfig`가 `false`이고 출력이 앞 설정 그대로인지, 루트 파일이 공유 위반으로 열리지 않을 때도 그런지를 봅니다. 파일이 없을 때를 어떻게 다룰지는 질문 2의 답에 따릅니다.

### 3. TD-84: 재초기화가 오디오 스레드를 기다리지 않게 하기

재초기화하는 동안에는 오디오 스레드가 돌지 않으므로, 다른 로더가 방금 게시한 슬롯을 소비해 줄 쪽이 없습니다. 그 슬롯은 재초기화가 버리고 권한을 넘겨받아야 합니다.

```cpp
// engine/FilterEngine.cpp, initialize(), in place of the plain loadConfig(customPath)
+// No audio thread runs during initialize(), so a slot another loader has just
+// published would never be consumed. Drop it and take its permit.
+while (!configChannel.acquirePublishPermit(50))
+{
+    lock_guard<mutex> lock(loadMutex);
+    configChannel.reset();
+}
+const bool loaded = loadConfigHoldingPermit(customPath);
```

`loadConfigHoldingPermit`은 지금의 `loadConfig`에서 권한을 얻는 첫 줄만 뺀 본문입니다. 권한을 쥐고 load 중인 다른 로더가 있으면 `reset()`은 아무것도 돌려주지 않으므로(TD-09의 수정), 그 로더가 게시한 뒤의 다음 바퀴에서 슬롯이 버려집니다. 테스트는 확인용 테스트를 옮겨 '`process()` 없이 `initialize()`가 돌아온다'를 고정합니다. 재초기화 중에 오디오 스레드가 돌지 않는다는 전제는 APO와 VoicemeeterClient의 호출 자리를 읽어 얻은 것이니, 고치기 전에 질문 3과 함께 확인해 주십시오.

### 4. TD-85: VST3 컨트롤러의 null 검사 되돌리기

```cpp
// vst/VST3Instance.State.cpp
 for (const VST3HostParameterState& parameter : parameters)
 {
     if (isVST3ParameterReadOnly(parameter.id))
         continue;
-    vst3Controller->setParamNormalized(parameter.id, parameter.value);
+    if (vst3Controller != NULL)
+        vst3Controller->setParamNormalized(parameter.id, parameter.value);
     if (!queueRestoredParameterEdit(parameter.id, parameter.value))
         dropped++;
```

테스트 플러그인(`Tests/TestVst3Plugin`)에 컨트롤러 초기화가 실패하는 모드를 더하고, 매개변수가 든 chunk를 되돌렸을 때 `writeToEffect`가 성공하고 처리기 쪽 큐로 값이 들어가는지를 확인합니다.

### 5. TD-87: 감사 job에서 쓰기 토큰 떼기

```yaml
# .github/workflows/biweekly-audit.yml
-permissions:
-  contents: write
-  issues: write
+permissions:
+  contents: read

 jobs:
   audit:
     steps:
       - uses: actions/checkout@...
         with:
           fetch-depth: 0
+          persist-credentials: false
       ...
+  # The audit job uploads its reports; this job, which runs no session,
+  # is the only one that can write.
+  publish-audit:
+    needs: audit
+    permissions:
+      contents: write   # the audit/* tag
+      issues: write     # the audit issue
+    steps:
+      - download the audit artifact
+      - create the issue (the current "Create GitHub Issue or summary" step)
+      - push the audit/* tag (the current "Tag audit checkpoint" step)
```

`commit-baseline` job이 이미 같은 방식(세션이 없는 job이 배포 키로 push)으로 짜여 있으니 그 모양을 따르면 됩니다.

---

## 빨리 고칠 수 있는 것

공수가 S이고 심각도가 Medium 이상인 것입니다.

- [ ] **TD-81:** 32비트 그릇을 `ASIOSTInt32LSB`로 알리고 엔드포인트에 닿는 바이트를 고정하는 테스트를 더합니다.
- [ ] **TD-82:** 준비 실패를 전용 예외로 올려 Include 안에서도 설정 전체가 되돌아가게 합니다.
- [ ] **TD-83:** 루트 설정 파일을 열지 못하면 돌던 설정을 유지하고 `false`를 돌려줍니다.
- [ ] **TD-85:** `setParamNormalized` 앞의 null 검사를 되돌립니다.
- [ ] **TD-86:** ACL 거부가 먹지 않는 프로세스에서는 그 테스트를 건너뛰고, 빌드 스크립트가 스위트를 모두 돌린 뒤 실패를 보고하게 합니다.
- [ ] **TD-87:** 감사 job을 `contents: read`와 `persist-credentials: false`로 돌립니다.
- [ ] **TD-88:** 셸 토큰이 승격돼 있을 때의 처리를 정합니다(그 토큰으로 띄우거나, 까닭을 적은 오류).
- [ ] **TD-89:** 수신 스레드가 한 클라이언트의 읽기 실패에서 끝나지 않게 하고, 대기 인스턴스를 둘 이상 둡니다.

---

## 나빠 보이지만 괜찮은 것

기준의 15개 항목 가운데 14개는 지금도 성립합니다. 근거가 선 파일이 바뀐 항목은 근거가 남아 있는지 다시 봤습니다(`--selftest-crash`는 `Editor/EditorGates.cpp:218-228`로, 설치기의 무결성 주석은 `Installer/AutoInstallerLogic.cpp:267`로 옮겨졌습니다). `DeviceFilterFactory::endOfFile` 항목은 그 함수가 없어져 더는 해당하지 않습니다. '필터 하나의 `initialize()`가 던지면 설정 전체가 되돌아간다'는 항목은 루트 파일에서는 성립하고 Include된 파일 안에서는 TD-82처럼 어긋납니다.

이번에 새로 적는 항목은 다섯입니다.

- **재초기화 뒤에 다른 로더가 오디오 스레드를 기다립니다**(`engine/ConfigSwapChannel.h:93-103`). TD-84와 같은 문제로 보이지만, 게시 권한의 주인을 하나로 두는 규칙 자체는 맞고 `EngineLifecycleTests.cpp:299-356`(`testLiveReinitializeKeepsOnePublishPermitOwner`)이 고정합니다. TD-84는 기다리는 쪽이 `initialize()` 자신일 때의 이야기입니다.
- **`DeviceChange::apply`가 요청이 없어도 두 보조 프로세스의 시작을 돌려줍니다**(`devices/DeviceChange.h:39-47`). 변경이 없는데 프로세스를 띄우는 것처럼 보이지만, 대화상자를 그냥 닫아도 두 클라이언트를 띄우던 동작을 유지한 것이라고 그 자리에 적혀 있습니다.
- **승격된 훅이 사용자 프로필 안에서 파일을 만들고 옮깁니다**(`Editor/import/LegacyMigration.cpp:233-286`, `services/install/ApoRegistration.cpp:276-288`). TD-17이 남은 것처럼 보이지만, 인계가 없을 때는 자기 프로필에만 쓰고 호출자의 프로필은 믿지 않는다는 것, 그리고 `icacls /T`가 junction 대상의 ACL을 바꾸지 않았다는 수동 확인(Windows 11에서 세 번)이 `Editor/import/LegacyMigration.h:70-78`에 적혀 있습니다. 그 확인은 테스트가 아닌 주석이라는 점은 그대로입니다.
- **승격된 DeviceSelector에 스크린샷 하네스가 들어 있습니다**(`DeviceSelector/ScreenshotHarness.cpp:75-76`). 배포 매니페스트가 승격을 요구하므로 승격된 실행에서 캡처를 거절하면 리뷰 게이트의 `--skin-shots`가 막힌다는 까닭이 그 자리에 적혀 있습니다.
- **쓸 수 있는 IR이 없을 때 Convolution은 원음을 통과시키고 MultiConvolution은 무음을 씁니다**(`filters/ConvolutionFilter.cpp:76-77`, `filters/MultiConvolutionFilter.cpp:196-206`). 두 필터의 동작이 어긋난 것처럼 보이지만, MultiConvolution은 여러 입력을 대상 채널에 새로 쓰는 필터라 대상을 초기화되지 않은 채 두지 않으려고 무음을 쓴다고 그 자리에 적혀 있습니다.

---

## 메인테이너에게 묻는 것

기준의 질문 12개 가운데 여섯은 코드가 답했습니다(Copy의 없는 채널, 승격 상속, `icacls /T`와 junction, 창을 띄우는 프로브 셋, Send의 게시 시점, `Agent.md`). `vcredist143`과 `v145`의 조합, ASIO ring의 64채널 한도 문서, `tools/Repair-EqualizerAPO.ps1`의 포장은 이번에 다시 확인하지 못했습니다. 나머지와 새 질문은 아래와 같습니다.

1. **TD-16:** HKLM `Run` 값, 모든 사용자용 바로 가기, COM 서버가 설치한 사용자의 프로필 안을 가리키는 것은 받아들인 선택입니까? 기준의 질문 1과 같고, 답이 저장소에 적히지 않아 다시 묻습니다.
2. **TD-83:** 루트 설정 파일이 없을 때 빈 설정을 게시하는 것은 의도입니까? 의도라면 '파일 없음'만 그렇게 다루고 공유 위반과 접근 거부는 돌던 설정을 유지하도록 나눠도 됩니까?
3. **TD-84:** audiodg가 같은 APO 인스턴스에 `UnlockForProcess` 뒤 `LockForProcess`를 다시 부르는 일이 실제로 있습니까? 기준의 질문 6과 같습니다. 있다면 TD-84는 스트림 시작이 멈추는 문제이고, 없다면 VoicemeeterClient의 재시작 때만 해당합니다.
4. **TD-88:** 셸 자신이 승격된 PC(UAC 끔, 내장 Administrator)에서 보조 프로세스를 띄우지 않는 것은 의도입니까? `testHelperLaunchDropsTheAdministratorToken`은 고르는 함수만 고정하고 이 경우는 다루지 않습니다.
5. **TD-94:** 레이트가 바뀐 직후의 무음을 `runInput`과 `commitOutput`은 `streamResampling_ && stale`로, bridge 쪽은 `formatStale_`만으로 정합니다(`asio/AsioWrapper.cpp:1018`, `:1078`, `:407`). 이 차이는 의도입니까?
6. **TD-81:** 24-in-32 형식의 장치에서 ASIO 래퍼를 돌려 본 적이 있습니까? 있었고 소리가 정상이었다면 제가 읽은 것 가운데 틀린 곳이 있으니 알려 주십시오.
7. **TD-111:** `CETCompat`이 APO DLL에만 켜져 있습니다. Editor와 엔진 호스트는 제3자 플러그인을 올리므로 끈 것이 맞아 보이는데, 플러그인을 올리지 않는 DeviceSelector(승격)와 설치기에는 켤 수 있습니까?
8. **ASIO가 알리는 지연:** `AsioWrapper::getLatencies`(`asio/AsioWrapper.cpp:159-176`)는 래퍼의 버퍼와 bridge의 지연만 더하고 엔진의 `getRealLatency()`는 더하지 않습니다. `docs/LatencyPolicy.md:120-125`는 APO의 `GetLatency`가 엔진 지연을 빼는 결정을 적었는데, 지연 보상을 하는 DAW에 대해서도 같은 결정입니까?
9. **Send 카드의 routing view:** `Editor/widgets/cards/SendCardEditor.cpp:327-329`는 routing view를 `RoutingViewScroll` 없이 넣습니다(MultiConvolution 카드와 `FilterCardRow`는 감쌉니다). 채널이 많은 장치에서 잘리는지는 화면으로 확인하지 못했습니다. 의도입니까?
10. **즉시 저장과 편집 중인 값:** 파일 메뉴의 저장은 `commitPendingEdits()`를 먼저 부르는데(`Editor/MainWindowParts/MainWindow.FileActions.cpp:84`), 즉시 저장 타이머와 flush(`MainWindow.Device.cpp:160`, `MainWindow.FileIO.cpp:150`)는 부르지 않습니다. 입력 중인 칸을 저장하지 않으려는 의도입니까?
11. **IR의 data 크기:** `filters/IrCache.cpp:204-214`는 data chunk의 크기가 파일보다 큰 WAV를 거절합니다(하위 감사 보고). 스트림으로 쓴 WAV는 크기를 `0xFFFFFFFF`로 적는 경우가 있는데, 이런 파일을 거절하는 것까지 의도입니까?
12. **`ARCHITECTURE_AUDIT.md`의 'Fine as is':** 이의 없습니다.
