# EqualizerAPO-XT 기술 부채 감사

| 항목 | 값 |
|---|---|
| 저장소 | EqualizerAPO-XT |
| 날짜 | 2026-12-17 |
| 커밋 | `71b121c4` (main, `version.h` 2.106.0) |
| 모드 | CI. 질문은 전부 맨 아래 '메인테이너에게 묻는 것'에 모았고 아무것도 커밋하지 않았습니다 |
| 범위 | 저장소 전체. `docs/`, `Wiki/`, 번역, 이미지, 글꼴, 기준 오디오는 코드나 빌드 문제를 드러낼 때만 다뤘고 `.ipynb`는 보지 않았습니다 |
| 기준(baseline) | 2026-12-02의 감사, 커밋 `4e987dc5`(2.90.0), 발견 61건. 그 발견은 이슈 #566으로 올라가 PR #568(`8f30947d`), #569(`db0ac1fc`), #570(`a964f297`), #571(`2c5af89b`), #584(`e7973ccf`)에서 처리됐습니다. 기준 뒤로 버전 커밋을 뺀 커밋 95건이 main에 들어왔습니다(파일 923개, +93,576줄, -4,472줄) |
| 진행 방식 | 병렬. 기준 61건의 상태를 하위 감사 셋이, 기준 뒤에 바뀐 코드를 하위 감사 넷(네이티브 엔진, ASIO·VST·Android, Qt 앱, 문서·CI·테스트)이 살폈습니다. 주 감사자가 그 보고와 같은 실행의 아키텍처 검토에서 나온 관찰을 코드와 실행으로 다시 확인해 합쳤습니다 |
| 아키텍처 검토 | 같은 실행의 `ARCHITECTURE_AUDIT.md`를 읽었고, 그 'Fine as is' 항목은 나누거나 합치거나 간접 계층을 걷어내자고 하지 않았습니다. 후보는 그 문서의 번호(`C1`부터 `C10`)로 인용합니다 |

**실행한 것.** avx2 구성으로 MSBuild 솔루션을 빌드했고 경고와 오류는 0건이었습니다. EditorLogicTests(5,636 checks, 건너뜀 1건), HybridConvTests(16,068 checks), EngineOrchestrationTests(6,502,106 checks, 건너뜀 2건, 같은 실행 파일의 ChildApoTests 329 checks 포함), AsioTests(1,897 checks와 하위 스위트)가 모두 통과했습니다. `Build-QtApps.ps1`로 Editor, DeviceSelector, BenchmarkApp을 빌드했습니다. cppcheck 2.22.0을 `build.yml`의 플래그 그대로 추적되는 소스 827개에 돌렸고, CI처럼 LP64 자료 모델(`--platform=unix64`)에서는 0건이었습니다. lizard로 함수 11,043개의 길이와 순환 복잡도를 쟀습니다. Editor의 `--skin-gallery`를 offscreen으로 돌려 그림 3,001장을 받았고 Dither와 SpatialObjects 카드의 그림을 직접 봤습니다(TD-120). HybridConvTests의 `HostEditServerTests.cpp`에 확인용 테스트 한 건을 잠깐 넣어 빌드하고 실행한 뒤 되돌렸습니다(TD-119). 하위 감사는 `Test-SourceSync.ps1`과 `Test-VariantSync.ps1`을 돌려 통과를 확인했습니다.

**쓰지 못한 도구와 확인하지 못한 것.** `clang-tidy`는 `compile_commands.json`이 없어 돌리지 않았습니다. `gh`를 쓰지 않아 CodeQL 알림, GitHub의 ruleset과 비밀, 릴리스, 다른 job의 러너 상태는 보지 못했습니다. AudioRegressionTests와 Pester 테스트, 커버리지 도구는 돌리지 않았고 의존성의 알려진 취약점도 조회하지 않았습니다. Android와 Linux 쪽(CMake 빌드, Gradle, Wine)은 빌드하지 않았으므로 그쪽 발견은 코드를 읽어 얻었습니다. 실제 오디오 장치, Android 장치, 계정 둘이 필요한 조건(TD-121, TD-122)은 실행하지 못했습니다. gallery 그림 가운데 Rack, Flat, Matrix 스킨의 Dither 카드는 보지 않았습니다.

**검증 표시.** 표의 설명 끝에 붙은 `[실행]`은 이번 감사에서 실행으로 재현한 것, `[코드]`는 주 감사자가 해당 줄을 읽어 확인한 것, `[보고]`는 하위 감사가 줄 번호와 함께 보고했고 주 감사자가 일부만 대조한 것입니다.

**ID.** 기준의 번호를 잇습니다. 기준에 있던 발견이 남아 있으면 번호를 그대로 두고 상태를 `OPEN`으로 적었고, 새 발견은 `TD-119`부터 `NEW`입니다. 해결된 번호는 다시 쓰지 않습니다. 기준의 발견 가운데 지목한 자리가 모두 고쳐졌고 같은 종류의 문제가 다른 자리에 새로 생긴 것은, 기준의 번호를 해결로 닫고 새 번호를 줬습니다. 기준의 수정은 코드 주석에 `audit #566 TD-NN`이나 `TECH_DEBT_AUDIT TD-NN`으로 남아 있는데, 그 주석은 고친 자리를 찾는 단서로만 썼고 해결 여부는 지금 코드로 판단했습니다.

---

## 요약

발견은 76건입니다(High 1, Medium 11, Low 64). 상태로는 `OPEN` 15건, `NEW` 61건이고, 기준의 61건 가운데 46건이 해결됐습니다. 영향이 큰 순서로 적습니다.

- **VST3 플러그인이 초기화 도중에 죽으면 audiodg가 함께 끝납니다(TD-90).** 기준이 '감싸지 않은 호출'이라고 적은 부분이 그대로 남았습니다. 준비, 처리, 상태 복원과 VST2의 초기화는 SEH 가드 안에 있고 VST3의 초기화만 밖에 있습니다. 초기화에서 죽는 fixture가 없어 실행하지는 못했습니다.
- **엔진 호스트의 편집 서버는 플러그인 호출을 하나도 감싸지 않습니다(TD-119).** 상태 복원에서 접근 위반을 내는 fixture를 열었더니 서버를 돌리던 프로세스가 `0xC0000005`로 끝났습니다. 이 서버는 상태를 준비보다 먼저 복원해 다른 호출자와 순서도 반대입니다(TD-32). 지금 영향을 받는 것은 Android 베타입니다.
- **기본 스킨에서 Dither 카드가 고른 값을 보여 주지 못합니다(TD-120).** #655가 SpatialChip을 선택자에 더하면서 Dither chip의 상태 조건을 떨어뜨렸습니다. Studio dark에서는 chip 여섯이 모두 같은 밝기이고 light에서는 고른 chip이 더 옅습니다. gallery는 이것을 잡지 못하고 통과했습니다.
- **CPU 최소 성능 상태의 주인을 정하는 mutex에 기본 DACL이 붙습니다(TD-121).** 그 mutex를 나눠 써야 하는 호스트들은 서로 다른 계정으로 돕니다. 둘째 계정의 호스트는 접근 거부를 받아 이 설정을 다루지 못합니다. Windows의 규칙에서 추론한 것이고 계정 둘로 실행하지는 못했습니다.
- **두 장치 ASIO 항목에서 녹음 장치가 빠져도 스트림이 끝나지 않습니다(TD-122).** `getNextPacketSize`의 실패가 장치 결과에 닿지 않아, 바로 아래의 '사라진 녹음 장치는 스트림을 끝낸다'는 검사가 참이 될 수 없습니다.
- **Editor는 SpatialObjects가 만든 채널을 모릅니다(TD-123).** 엔진은 배치의 스피커를 채널로 더하는데 `ChannelFlow`에는 그 분기가 없어, 그 아래 카드들이 장치의 채널만 내놓습니다.
- **Android 쪽은 검사가 덜 걸려 있습니다(TD-124, TD-126, TD-128, TD-132).** 장치 없이 돌 수 있는 테스트 둘이 CI에서 돌지 않고, phone 배치의 검사와 그 소스는 어느 job도 빌드하지 않으며, Gradle 의존성은 해시 없이 서명 keystore와 같은 환경에서 받습니다. `Common.vcxproj`와 CMake 소스 목록을 견주는 검사도 없습니다.
- **건너뛴 테스트가 어디에도 드러나지 않습니다(TD-127).** 이번 실행에서 센 건너뛰기가 3건이고, `puts`로만 알리고 수에 들지 않는 것이 3건 더 있습니다. CI 스크립트는 그 수를 읽지 않습니다.
- **`CLAUDE.md`에 Android가 없습니다(TD-125).** android, CMake라는 낱말이 한 번도 나오지 않고, Qt 앱의 수와 `vpk pack`의 자리를 비롯한 네 문장이 저장소와 어긋납니다.
- **기준의 High 1건과 Medium 12건 가운데 11건이 해결됐습니다.** 24비트 정렬(TD-81), load 실패의 보고(TD-82, TD-83), 재초기화의 대기(TD-84), 감사 job의 쓰기 토큰(TD-87)이 모두 테스트와 함께 고쳐졌습니다. Medium으로 남은 것은 TD-32와 TD-90이고, 둘 다 `ARCHITECTURE_AUDIT.md`의 C1이 다루는 자리입니다.

---

## 아키텍처 모델

제품은 Windows 오디오 서비스(audiodg, LOCAL SERVICE) 안에 올라가는 APO DLL 하나와 그 주변 도구들입니다. APO는 `Common.lib`의 `FilterEngine`을 품고, 엔진은 `config.txt`를 줄 단위로 읽어 필터 팩토리에 차례로 제시해 필터 사슬을 만든 뒤 `ConfigSwapChannel`을 거쳐 오디오 스레드에 넘깁니다. 같은 엔진을 콘솔 Benchmark, BenchmarkApp(창과 MCP stdio 서버), VoicemeeterClient, ASIO 래퍼가 띄우는 엔진 호스트(`EqualizerAPOHost`)가 씁니다. Editor는 Qt 앱으로, 엔진 소스를 직접 컴파일하고 문서 모델 위에 카드 편집기와 다섯 스킨을 올립니다. DeviceSelector는 승격된 채 장치별 등록을 고치고 설치 확인을 돌립니다. 빌드는 MSBuild(엔진, DLL, 테스트)와 qmake(Qt 앱 셋)로 나뉘고, 릴리스는 Velopack으로 포장돼 자동 업데이트로 나갑니다.

기준 뒤 15일 동안 제품의 범위가 Windows 밖으로 넓어졌습니다. Android 포트가 들어와 셋째 빌드 체계(`android/engine/CMakeLists.txt`)가 엔진 소스를 다시 나열하고, POSIX 쪽 짝 파일(`*Posix.cpp`)이 플랫폼 seam을 채우며, Editor는 phone 배치(`Editor/phone`)로 같은 문서 모델을 씁니다. Windows VST 플러그인은 Android에서 Wine 아래의 엔진 호스트(`H.exe`, 고정한 릴리스 2.96.0)로 돌고, 그 호스트의 둘째 pipe(`asio/HostEditServer`)가 파라미터 편집을 받습니다. Windows 쪽에는 공간 음향 객체 믹서(`spatial/`, `SpatialObjects:`), Dither, CPU 옵션(`services/power`), 두 장치 ASIO 항목(`asio/DriftFollower`), BenchmarkApp, ASTRA 리뷰 워크플로가 들어왔습니다. README는 이 구조를 대체로 맞게 적었고, 어긋난 곳은 테스트 절의 빠진 프로젝트와 기능 절의 빠진 항목입니다(TD-178). `CONTRIBUTING.md`는 프로젝트의 범위를 Windows로 적고 있어 README의 Android 포트와 맞지 않습니다(질문 4).

가장 큰 파일과 가장 자주 고친 파일에 함께 드는 것은 `Tests/AsioTests/AsioTests.cpp`(3,322줄, 6개월간 42번), `Tests/HybridConvTests/Vst3HostTests.cpp`(2,129줄, 41번), `Editor/widgets/FilterCardRow.cpp`(1,191줄, 62번)입니다. 가장 자주 바뀐 파일은 `Editor/Editor.pro`(162번)이고 `EditorLogicTests.cpp`, `Editor/SkinGallery.cpp`, `Editor/main.cpp`, `build.yml`이 뒤를 잇습니다. 소스 목록과 게이트 코드가 가장 자주 바뀐다는 뜻이고, TD-104, TD-132, TD-177이 그 파일들에 있습니다.

기준의 발견은 실패를 성공으로 보고하는 자리와 새로 들어온 ASIO 코드에 몰려 있었고 그 대부분이 고쳐졌습니다. 이번 발견은 세 종류입니다. 첫째는 새 호출자가 기존 규칙을 따라가지 못한 자리입니다(가드 없는 편집 서버 TD-119, 순서가 반대인 복원 TD-32, 선택자를 복사하다 깨진 sheet TD-120, 규칙과 다른 codec 둘 TD-48). 둘째는 Windows에 걸려 있던 검사가 Android 쪽 사본에는 걸려 있지 않은 자리입니다(TD-124, TD-126, TD-132, TD-133, TD-171, TD-172). 셋째는 기준의 수정이 한 조건을 막고 옆 조건을 남긴 자리입니다(TD-129, TD-127, TD-162).

---

## 발견

분류 번호는 감사 차원입니다(1 구조 부식, 2 일관성, 3 타입·계약, 4 테스트, 5 의존성·설정, 6 성능·자원, 7 오류 처리·관측, 8 보안, 9 문서, 10 남는 코드). 차원마다 발견이 있었고 수는 차례로 6, 6, 14, 11, 5, 8, 8, 4, 6, 8건입니다. 심각도 순서로 적었고 같은 심각도 안에서는 번호 순서입니다.

| ID | 상태 | 분류 | 파일:줄 | 심각도 | 공수 | 설명 | 권고 |
|---|---|---|---|---|---|---|---|
| TD-90 | OPEN | 7 | `vst/VST3Instance.cpp:38-113`, `vst/VSTPluginInstance.cpp:48-57`, `filters/VSTPluginFilter.cpp:228-249`, `vst/VSTPluginLibrary.cpp:305-330`, `vst/VST2Instance.cpp:488-530` | High | M | 가드 블록 일곱 벌은 `pluginCallGuarded` 하나가 됐고 대화상자의 소멸자와 프로브도 그것을 씁니다(#568). 남은 것은 기준이 '감싸지 않은 호출'이라고 적은 부분입니다. VST3의 `initializeImpl`(`createInstance`, `IComponent::initialize`, 컨트롤러의 `initialize`)과 모듈 적재(`InitDll`, `GetPluginFactory`), `negotiate`에는 SEH 가드가 없고 C++ `catch`만 있습니다. 프로젝트는 `/EHsc`로 빌드하므로 그 `catch (...)`는 접근 위반을 받지 못합니다. APO 안에서 그런 플러그인을 만나면 audiodg가 끝나 시스템 소리가 모두 끊기고, 다시 뜬 audiodg는 같은 `VSTPlugin:` 줄을 또 읽습니다(뒤쪽은 Windows의 동작에서 추론했습니다). VST2는 같은 단계를 감싸고 `StructuredException`으로 보고합니다. 남은 부분이 audiodg를 끝내는 자리뿐이어서 심각도를 Medium에서 High로 올렸습니다. 초기화에서 죽는 fixture가 없어 이 자리는 실행하지 못했고, 같은 구조인 TD-119는 실행으로 확인했습니다. `[코드]` | `ARCHITECTURE_AUDIT.md` C1. 작게는 `initializeImpl` 안의 플러그인 호출을 하나씩 `pluginCallGuarded`로 감싸고 `initializationFailure()`를 재정의합니다. fixture에 `FaultInitialize.vst3` 모드를 더해 `testEngineFaultContainment`를 넓힙니다 |
| TD-32 | OPEN | 1 | `asio/HostEditServer.cpp:385-391`, `vst/PanelOpening.h:36-43`, `filters/VSTPluginFilter.cpp:464-505`, `Editor/widgets/cards/VSTPluginSession.cpp:247-253`, `:412-421`, `Editor/helpers/PanelFeedEngine.cpp:315-340`, `Tests/VstPreviewProbe/VstPreviewProbe.cpp:176-222` | Medium | M | 대화상자와 카드는 `vst::openPanel`(준비, 복원, 편집기, 임대) 하나를 쓰고, 미리듣기가 없는 패널도 준비됩니다(#570, 테스트 셋이 고정합니다). 순서를 직접 적는 호출자는 아직 넷이고(엔진 필터, Editor 세션의 초기화, `PanelFeedEngine::start`, 프로브) 이들의 순서는 이제 같습니다. #611로 들어온 다섯째 호출자 `HostEditServer`는 상태를 복원한 뒤에 준비합니다. `PanelOpening.h:42`의 주석 "VST2 needs its sample rate and block size before it is resumed"가 정한 순서와 반대입니다. Android의 파라미터 시트는 엔진과 다른 순서로 띄운 인스턴스에서 상태를 읽고 저장합니다. 테스트의 `create` 호출은 41곳에서 55곳이 됐습니다. 순서에 따라 복원 결과가 달라지는 실제 플러그인으로 확인하지는 못했습니다. `[코드]` | C1. 작게는 `HostEditServer`의 :385와 :391을 바꿔 준비한 뒤 복원하게 하고, 그 순서를 고정하는 HostEditServerTests 한 건을 더합니다 |
| TD-119 | NEW | 7 | `asio/HostEditServer.cpp:361-397`, `:422`, `:480`, `:510`, `:535-546`, `EqualizerAPOHost/main.cpp:55-58`, `vst/winehost/Runtime.cpp:482-483` | Medium | M | 엔진 호스트의 편집 서버(#611)는 플러그인을 부르는 모든 자리(`load`, `initialize`, `negotiate`, `writeToEffect`, `prepareForProcessing`, `listParameters`, `setParameter`, `readFromEffect`)를 C++ `catch`로만 감쌉니다. 확인용 테스트로 `FaultState.vst3` fixture를 저장된 상태와 함께 열었더니, 서버를 돌리던 프로세스가 답 없이 `0xC0000005`로 끝났습니다(스택의 맨 위가 `FaultState.vst3`였습니다). 호스트에서는 같은 프로세스가 `StreamHost`, 제어 서버, keepalive를 함께 돌리므로 스트림도 같이 끝납니다. 이 pipe의 제품 쪽 클라이언트는 Android의 relay뿐이어서 지금 영향을 받는 것은 Android 베타에서 Windows 플러그인의 파라미터 시트를 여는 사용자입니다. 하위 감사 보고로는 그때 앱 하나가 `H.exe` 하나를 오디오와 편집에 함께 쓰므로 Windows 플러그인 전체가 원음 통과로 떨어집니다. 다른 호출자는 같은 호출을 모두 `pluginCallGuarded`로 감쌉니다. `[실행]` | C1. 작게는 세션 안의 플러그인 호출마다 `pluginCallGuarded`를 씌워 `PluginFailed`로 답하고, 인스턴스를 버리고 파일 이름과 예외 코드를 로그에 남깁니다. fixture의 결함 모드(`FaultState`, `FaultActive`)를 여는 HostEditServerTests를 더합니다. Android는 고정한 호스트 릴리스를 쓰므로 핀을 올려야 수정이 닿습니다 |
| TD-120 | NEW | 2 | `Editor/skins/studio/qss/studio_dark.qss:1704`, `:1722`, `:1955`, `:1985`, `:2010`, `Editor/skins/studio/qss/studio_light.qss:1306`, `:1323`, `:1608`, `Editor/skins/minimal/qss/precision_light.qss:1128`, `:1244`, `Editor/skins/rack/qss/rack_dark.qss:1412`, `Editor/gallery/GalleryOutlineCheck.cpp:906-1110`, `services/settings/EditorSettings.h:253` | Medium | S | #655(`dec7db0a`)가 `QToolButton#DitherChip<상태>` 선택자에 SpatialChip을 더하면서, `:!`로 시작하는 부정 상태를 SpatialChip 쪽에만 남겼습니다. 여섯 sheet의 선택자 11개에서 Dither chip의 상태 조건이 빠졌고, 열 sheet의 선택자 23개에서는 SpatialChip 쪽이 `QFrame#FilterCardRow` 조상을 잃었습니다. 기본 스킨인 Studio로 Dither 카드를 그려 보면 dark에서는 chip 여섯이 모두 같은 밝기여서 고른 값이 드러나지 않고, light에서는 고른 chip이 고르지 않은 chip보다 옅습니다. gallery는 그림 3,001장을 내고 "SkinGallery: PASS (0 failure(s))"로 끝났습니다. 하위 감사 보고로는 윤곽 검사가 control contract를 선언한 Rack에서만 돌고, 그때도 어느 상태의 색이 칠해졌는지는 보지 않습니다. Minimal dark의 그림 한 장은 정상이었고 Rack, Flat, Matrix의 Dither 그림은 보지 않았습니다. `[실행]` | C2. 작게는 Dither 선택자 11개에 원래의 상태 조건을 되돌리고 23개의 두 쪽에 같은 조상을 붙입니다. EditorLogicTests에 sheet 검사(두 chip을 함께 든 쉼표 묶음은 양쪽의 조상과 상태가 같아야 한다)를 더하고, gallery에 고른 chip과 고르지 않은 chip의 채움이 다른지 보는 확인을 넣습니다 |
| TD-121 | NEW | 8 | `services/power/ProcessorFloor.cpp:223`, `:231-237`, `:311-338`, `:363-366`, `runtime/ipc/TailBeacon.cpp:28-29`, `runtime/ipc/SpatialBeacon.cpp:67` | Medium | S | CPU 최소 성능 상태(processor floor)의 주인을 정하는 mutex를 `CreateMutexW(nullptr, FALSE, L"Global\\EqualizerAPO-XT.ProcessorFloor")`로 만듭니다. 보안 설명자를 주지 않아 만든 계정의 기본 DACL이 붙습니다. 이 설정을 다루는 호스트들은 서로 다른 계정으로 돕니다(audiodg는 LOCAL SERVICE, ASIO 호스트와 VoicemeeterClient는 사용자). 이미 있는 이름에 `CreateMutexW`를 부르면 `MUTEX_ALL_ACCESS`를 요구하므로 둘째 계정의 호스트는 접근 거부를 받고, "the ownership mutex is unavailable"을 고장으로 적은 뒤 설정을 다루지 않습니다. 하위 감사 보고로는 먼저 만든 쪽이 전원 설정을 바꿀 권한이 없다고 판정한 뒤에도 handle을 프로세스가 끝날 때까지 쥡니다. 같은 파일의 주석(:311-312)은 "A process that cannot manage the setting must not keep another process, which could, locked out"이라고 적었습니다. 이 옵션은 기본으로 켜져 있고, beacon 둘은 같은 사정 때문에 SDDL을 명시합니다. 테스트는 `manual` 정책만 쓰고 실제 mutex를 열지 않습니다. 계정 둘로 실행하지는 못했고 Windows의 기본 DACL 규칙에서 추론했습니다. `[코드]` | mutex를 명시한 설명자(SY, LS, BA는 전체, AU는 `SYNCHRONIZE`와 `MUTEX_MODIFY_STATE`)로 만들고, 접근 거부면 `OpenMutexW`에 그 두 권한만 요구합니다. `ERROR_ACCESS_DENIED`는 만들기 실패와 구분해 적습니다 |
| TD-122 | NEW | 7 | `asio/WasapiExclusiveTarget.cpp:1607`, `:1614-1630`, `:1946-1956`, `Tests/AsioTests/FakeEndpointClient.h:123` | Medium | S | `drainCapture`의 loop 조건은 `SUCCEEDED(getNextPacketSize(&packet))`이고 `packet > 0`입니다. `getNextPacketSize`가 실패하면 `noteDeviceResult` 없이 loop만 끝나 `deviceResult_`는 `S_OK`로 남습니다. 호출한 쪽은 바로 뒤에서 `deviceResult_ == AUDCLNT_E_DEVICE_INVALIDATED`를 검사하고 그 위에 "A recorder that went away ends the stream here"라고 적었는데, 이 실패로는 그 검사가 참이 되지 않습니다. 두 장치 항목에서 녹음 장치가 빠지면 재생은 계속되고 입력은 무음이나 멈춘 값이 되며, 호스트에는 `kAsioResetRequest`도 오류 문구도 가지 않습니다. 하위 감사 보고로는 가짜 엔드포인트가 이 호출을 실패시키지 않습니다. 실제 장치가 빠졌을 때 돌려주는 값은 문서로만 확인했습니다. `[코드]` | HRESULT를 받아 실패면 `noteDeviceResult`에 넘깁니다. 가짜 엔드포인트의 `getNextPacketSize`가 `AUDCLNT_E_DEVICE_INVALIDATED`를 돌려주는 테스트를 더합니다. C8이 녹음 쪽을 한 module로 모으면 이 판정도 그 안에 둡니다 |
| TD-123 | NEW | 3 | `Editor/widgets/ChannelFlow.cpp:85`, `:183-222`, `filters/SpatialObjectsFilter.cpp:55-84`, `Editor/widgets/cards/ChannelCardEditor.cpp:83-92`, `:158`, `Tests/EditorLogicTests/ChannelFlowTests.cpp` | Medium | S | Editor의 `ChannelFlow`는 Dither, Channel, Copy, MultiConvolution, NewChannel을 키워드로 나눠 다루고 SpatialObjects 분기가 없습니다. 엔진에서는 `SpatialObjectsFilter::initialize`가 배치의 스피커 이름을 출력 채널로 돌려줍니다. 하위 감사 보고로는 스테레오 장치에서 `SpatialObjects: Layout 7.1.4` 뒤에 온 Channel 카드가 L과 R chip만 내놓고, 직접 적은 SL과 SR은 알 수 없는 사용자 chip으로 그려지며, 그 아래 VST, Send, MultiConvolution 카드의 범위 표시도 비어 나옵니다. ChannelFlowTests에는 SpatialObjects를 다루는 테스트가 없습니다. 화면으로 확인하지는 않았습니다. `[코드]` | `ChannelFlow`에 SpatialObjects 분기를 더해 배치를 풀고 `namesInScope`를 엔진처럼 늘립니다. ChannelFlowTests에 한 건을 더합니다 |
| TD-124 | NEW | 4 | `android/engine/CMakeLists.txt:346-350`, `:375-383`, `.github/workflows/android.yml:606-626`, `:155-171`, `Tests/IsolatedVstTests/PluginFolderTests.cpp:333`, `:458`, `vst/isolated/PluginFolder.cpp:45`, `:211`, `:323` | Medium | S | 장치가 없어도 돌 수 있는 테스트가 CI에서 돌지 않습니다. `QuantumAdapterTests`는 Linux host job이 빌드하는데 'Run the suites' 단계의 목록에 없습니다. `IsolatedVstTests`는 arm64에서만 만들어지고 CI는 그 ELF 머리만 확인합니다. 하위 감사 보고로는 그 파일에만 있는 테스트 가운데 적대적인 ELF 파일을 다루는 것(`inspectHostilePluginFiles`)과 `PluginFolder::safeName`이 `"../../x"`를 다루는 것(`pluginSafeNames`)이 fixture 없이 바이트만으로 돕니다. host에서 도는 `Tests/PluginFolderTests`에는 둘 다 없으므로, 폴더를 벗어나는 이름의 정리나 ELF 범위 검사를 깨는 PR이 초록으로 통과합니다. `[코드]`(실행 단계의 목록), `[보고]`(테스트 본문) | 실행 단계에 `./build-host-engine/QuantumAdapterTests`를 더하고, fixture가 필요 없는 두 테스트를 host에서 도는 `PluginFolderTests`로 옮깁니다 |
| TD-125 | NEW | 9 | `CLAUDE.md:28`, `:38`, `:45`, `:100`, `:154`, `:193`, `:197`, `.github/scripts/Build-QtApps.ps1:47-49`, `.github/scripts/New-VelopackRelease.ps1`, `asio/AsioCoreSources.props:9`, `.github/scripts/Invoke-MemcheckTests.ps1:69` | Medium | S | 에이전트 지시가 저장소와 어긋난 곳이 다섯입니다. (1) `CLAUDE.md`에는 android, CMake, phone, isolated, winehost라는 낱말이 한 번도 나오지 않습니다. `android.yml`은 모든 PR에서 돌고, 하위 감사 보고로는 기준 뒤로 `android/engine/CMakeLists.txt`와 `android.yml`이 14번씩 바뀌었습니다. :193의 필터 점검 목록을 따르는 세션은 `Common.vcxproj`와 `Editor.pro`만 고치고, 셋째 빌드 목록과 lock 파일, Linux·Android 전용 스위트(`Tests/IsolatedVstTests`, `PluginFolderTests`, `WineHostTests`)를 알지 못합니다. (2) :28과 :100은 Qt 앱을 Editor와 DeviceSelector 둘로 적는데 `Build-QtApps.ps1`은 BenchmarkApp까지 셋을 빌드하고, BenchmarkApp은 `Build-Solution.ps1`이 만든 `Common.lib`가 먼저 있어야 합니다. (3) :197은 `create-release` job의 `vpk pack` 호출을 보라고 하는데 `build.yml`에는 그 문자열이 없고 호출은 `New-VelopackRelease.ps1`에 있습니다. (4) :45는 `RateConverter.cpp`를 props 목록의 소스로 적는데 `AsioCoreSources.props:9`는 그 파일이 목록에 없다고 적었습니다. (5) :154가 로컬 재현에 쓰라고 한 `Invoke-MemcheckTests.ps1`은 인자 셋짜리 `Join-Path`를 쓰면서 `#requires -Version 7.0`이 없습니다(TD-109와 같은 증상이고 5.1에서 실행해 보지는 않았습니다). `[코드]` | 지시를 지우지 않고 더하거나 바로잡습니다. 구조 목록에 `android/` 항목을, `Tests/` 항목에 세 폴더를, CI 절에 `android.yml`의 job을, :193의 목록에 CMake 목록을 더합니다. 세 문장을 고치고 스크립트에 `#requires -Version 7.0`을 답니다. 이 문서가 Android를 다뤄야 하는지는 질문 4에 적었습니다 |
| TD-126 | NEW | 4 | `Editor/linuxhost.pri:1-12`, `Editor/Editor.pro:1060-1061`, `Editor/mainUnix.cpp:101-103`, `Editor/preview/PhoneShots.cpp`, `Editor/preview/PhoneTouchCheck.cpp`, `docs/PhoneLayout.md:267-290` | Medium | M | phone 배치의 자동 검사는 `--phone-touch-check` 하나인데 어느 워크플로도 돌리지 않습니다. 이 검사는 Linux host Editor(`linux:!android: include(linuxhost.pri)`)에 들어 있고 그 Editor를 빌드하는 job이 없습니다. 그래서 `Editor/preview/`의 소스는 CI에서 컴파일조차 되지 않습니다(하위 감사 보고로는 `PhoneShots.cpp`가 기준 뒤 6번 바뀌었습니다). `.github` 아래에 `linuxhost`, `build-host-editor`, `phone-touch-check`는 한 번도 나오지 않습니다. 문서는 손으로 돌리라고 안내합니다. `[코드]` | Linux host job에서 host Editor를 빌드해 `--phone-touch-check`를 offscreen으로 돌립니다. 비용이 크다고 판단하면 `docs/PhoneLayout.md`에 이 검사가 수동이고 게이트가 아니라고 적습니다. 러너에 데스크톱 Linux Qt를 준비하는 비용은 확인하지 못했습니다 |
| TD-127 | NEW | 4 | `Tests/EditorLogicTests/LegacyMigrationHookTests.cpp:181`, `:416`, `:438`, `Tests/EditorLogicTests/ConfigImportTests.cpp:315-330`, `Tests/EngineOrchestrationTests/EngineRoutingTests.cpp:254-264`, `Tests/EngineOrchestrationTests/RealtimeFanOutTests.cpp:76-89`, `Tests/TestHarness.h:233-265`, `.github/scripts/TestExecution.psm1`, `Editor/import/ConfigDependencyScanner.cpp:281-285` | Medium | S | 매번 건너뛰는 테스트가 있고 그 사실이 어디에도 드러나지 않습니다. 이번 실행에서 EditorLogicTests는 1건, EngineOrchestrationTests는 2건을 건너뛰었다고 셌습니다(ACL 거부가 먹지 않는 프로세스, `EAPO_XT_BRIR_DIR` 없음, 논리 프로세서 8개 이하). LegacyMigrationHook의 세 테스트는 프로세스가 승격돼 있으면 "SKIP: ... (process elevated)"만 찍고 돌아가 그 수에도 들지 않습니다. 이번 로그에 그 세 줄이 있었습니다. 러너가 승격된 채 돌면 승격되지 않은 쪽의 동작(인수, 소유 폴더와 파일의 ACL 부여)은 CI에서 확인되지 않습니다(TD-04와 TD-86에서 이어지는 문제입니다). `TestHarness.h`는 "N checks, M skipped"를 찍는데 `TestExecution.psm1`에는 skip이라는 낱말이 없어, 어떤 테스트가 새로 건너뛰기 시작해도 job은 표시 없이 초록입니다. ACL 테스트가 건너뛰면 `ConfigDependencyScanner.cpp:281-285`의 목록 실패 분기는 어떤 확인도 거치지 않습니다. `[실행]` | 건너뛰기는 모두 `harness.skip`을 거치게 하고, `Invoke-TestSuites`가 건너뛴 이름과 까닭을 job summary에 옮기게 합니다. 러너 종류별 예상 목록을 저장소에 두고 다르면 실패시킵니다 |
| TD-128 | NEW | 5 | `Editor/android/build.gradle:10`, `:25-28`, `.github/workflows/android.yml:481`, `:503-524`, `.github/dependabot.yml` | Medium | M | Android Gradle plugin(`com.android.tools.build:gradle:9.2.1`)과 라이브러리 넷(`androidx.core`, `dev.rikka.shizuku`의 둘, `junit`)을 `google()`과 `mavenCentral()`에서 버전만으로 받습니다. `gradle/verification-metadata.xml`도 의존성 lock도 없습니다. 하위 감사 보고로는 서명 keystore와 그 암호를 든 'Build and sign the beta APK' 단계가 `androiddeployqt --release --sign`으로 Gradle을 돌리므로, 그 의존성의 빌드 시점 코드가 keystore와 같은 환경에서 실행됩니다. Android 쪽의 다른 입력은 해시로 고정돼 있고(`android/runtime/runtime.lock.json`의 sha256 47개) Dependabot은 `github-actions`만 봅니다. TD-114와 같은 종류의 새 자리입니다. `[코드]`(build.gradle과 dependabot), `[보고]`(서명 단계) | Gradle verification metadata(sha256)를 두고 `dependabot.yml`에 `gradle` 항목을 더합니다. 또는 서명 없이 빌드한 뒤 별도 단계에서 `apksigner`로 서명해 keystore가 Gradle의 환경에 들어가지 않게 합니다 |
| TD-04 | OPEN | 4 | `Editor/main.cpp:159-205`, `:226-227`, `.github/scripts/Invoke-InstallerGate.ps1:94-112`, `.github/workflows/build.yml:1260`, `:1440-1458` | Low | M | 그대로입니다. `relaunchElevatedAndWait`(인자 인계, `ShellExecuteEx` runas, 대기)는 어느 게이트에서도 돌지 않고, 게이트 스크립트는 러너의 UAC 상태를 찍기만 합니다. `parseHandoff`와 `prepareHookStep`에는 단위 테스트가 있습니다(`LegacyMigrationHookTests.cpp:177-223`). `[보고]` | 게이트 로그에서 UAC 상태를 읽어 조용한 승격이 가능하면 승격되지 않은 토큰으로 훅을 시작하는 회차를 더하고, 아니면 인자를 만드는 부분을 가짜 launcher 뒤로 빼 단위 테스트합니다 |
| TD-34 | OPEN | 3 | `DeviceSelector/DeviceTestDialog.cpp:71-93`, `DeviceSelector/DeviceTestThread.cpp:58-64` | Low | S | Send 카드는 `kind()`로 묻고 `stateNote()`는 지워졌습니다. 남은 것은 설치 확인의 사전 재설치가 `device->reinstall()`을 자기 try/catch로 직접 부르는 한 곳입니다. 결함은 아니고, 등록 변경이 지나는 길이 둘이라는 문제입니다. `[보고]` | `DeviceTestDialog.cpp:79`를 `DeviceChange::apply`로 보내거나, 설치 확인이 재설치를 직접 맡는다고 그 자리에 적습니다 |
| TD-35 | OPEN | 2 | `.github/workflows/audio-uninstall-repro.yml:256`, `:418`, `.github/workflows/audio-live-repro.yml:246-249` | Low | S | 기준이 든 네 곳은 `Resolve-BuildVariant`를 부르게 바뀌었습니다. 남은 것은 `audio-uninstall-repro.yml`이 `Install-ReleaseBuild.ps1`에 `-Channel "x64-avx2"`를 글자로 넘기는 두 단계입니다(같은 단계가 `audio-live-repro.yml`에서는 고쳐졌습니다). `[보고]` | 그 두 단계도 매니페스트에서 채널을 풉니다 |
| TD-38 | OPEN | 1 | `Editor/gallery/GalleryProbes.cpp:824`, `:1196`, `Benchmark/Benchmark.cpp:59`, `Editor/main.cpp:392`, `Editor/skins/matrix/MatrixSkin.Analysis.cpp:19`, `Editor/preview/PhoneShots.cpp`, `asio/HostEditServer.cpp`, `devices/DeviceTestRun.cpp:25` | Low | M | 150줄을 넘는 함수가 80개에서 105개로, 순환 복잡도 30을 넘는 함수가 71개에서 105개로 늘었습니다(함수 11,043개). `runRoutingEditTest`는 25줄이 됐고 `DeviceTestThread::run`의 loop는 `devicetest::Run::execute`(273줄, 복잡도 54)로 옮겨졌습니다. 여전히 긴 것은 `armAnalysisDockProbe` 365줄, `armAnalysisLatencyProbe` 309줄, Benchmark의 `main` 380줄, Editor의 `main` 330줄(기준 때 290줄)입니다. 새로 든 것은 스킨별 `paintAnalysisGraph` 다섯(252줄에서 440줄), `PhoneShots::renderPhoneShot` 326줄(복잡도 115), `HostEditServer::serveSession` 289줄(복잡도 79)입니다. `[실행]` | 분석 프로브 둘은 `GateHarness`의 단계로 옮기고, Benchmark의 `main`은 C3으로 줄입니다. `serveSession`은 TD-119를 고치면서 요청별 함수로 나눕니다. 나머지는 고칠 일이 있을 때 나눕니다 |
| TD-40 | OPEN | 1 | `Editor/widgets/cards/ConvolutionCardEditor.cpp:121-207`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp:304-407`, `:326` | Low | S | 두 팩토리는 `prepareImpulseResponseFilter`를 함께 쓰고 Legacy 편집기는 두 방어를 따라갔습니다(#568). 두 카드의 `updateFileInfo`와 `showAudioServiceProblem`은 아직 거의 같은 사본이고(각 약 85줄), `MultiConvolutionCardEditor.cpp:326`은 길이 방어를 공용 함수 대신 직접 적습니다. `[보고]` | 판독 표시, 가져오기 제안, 묻는 순서를 도우미 하나에 두고 카드별 덧붙임은 hook으로 받습니다 |
| TD-48 | OPEN | 2 | `filters/IIRCommand.h:38-41`, `filters/BiQuadCommand.h:51-56`, `filters/DitherCommand.cpp:47-99`, `filters/SpatialObjectsCommand.cpp:73-79`, `filters/SpatialObjectsFilterFactory.cpp:23-24`, `docs/ArchitectureRoadmap.md:206-211` | Low | M | #568은 새 codec의 모양(`parse(command, parameters, out, error)`)을 로드맵에 적고 옛 codec을 예외로 뒀습니다. 그 뒤에 들어온 codec 둘이 그 규칙을 따르지 않습니다. Dither(#606)는 오류 인자 없이 `out.valid`와 `out.error`로 알리고, SpatialObjects(#655)는 '내 줄이 아님'을 스스로 정해 팩토리가 빈 오류 문자열로 그것을 짐작합니다. 나중에 `reject(L"")`가 생기면 깨진 줄이 '내 줄이 아님'이 됩니다. `[보고]` | 두 codec을 적힌 모양으로 맞춥니다. 규칙을 강제하지 않기로 했다면 그렇게 적습니다(질문 6). codec 패턴 자체는 그대로 둡니다 |
| TD-50 | OPEN | 3 | `Editor/FilterTableParts/FilterTable.Clipboard.cpp:223`, `Editor/FilterTableParts/FilterTable.Model.cpp:254`, `Editor/MainWindowParts/MainWindow.ViewActions.cpp:354`, `Editor/import/LegacyMigration.cpp:559`, `services/app/QtAppBootstrap.cpp:97`, `services/settings/EditorSettings.h:83-87`, `Editor/helpers/EditorSettingsStore.h:50` | Low | S | 세 키는 `EditorSettings::Keys`로 옮겨졌습니다. 저장소를 여는 함수는 둘이 됐습니다(`EditorSettings::openStore` 호출 9곳, `EditorSettingsStore::openStore` 호출 21곳). `QSettings`를 직접 만드는 자리는 두 함수의 본문을 빼고 12곳이고, 파일별 저장소(`EDITOR_PER_FILE_REGPATH`)를 여는 다섯 곳에는 시험 실행의 전환이 없습니다. DeviceSelector와 BenchmarkApp의 `applyEditorTheme`도 직접 엽니다. `[코드]` | 여는 함수를 하나로 정하고 `openPerFileStore()`를 같은 전환과 함께 더해, 직접 여는 자리를 그리로 보냅니다 |
| TD-59 | OPEN | 6 | `Editor/guis/ConvolutionFilterGUI.cpp:105-116`, `Editor/guis/IncludeFilterGUI.cpp:113-123`, `Editor/guis/VSTPluginFilterGUI.cpp:436`, `Editor/widgets/cards/VSTPluginSession.cpp:563-566`, `Editor/widgets/cards/SubwooferRoutingCardEditor.cpp:263-275` | Low | S | 그대로입니다. Legacy 행 셋의 파일 확인과 SubwooferRouting 카드의 프로필 읽기가 UI 스레드에서 돕니다. `[보고]` | 카드처럼 `BackgroundProbe::Kind::File`을 거치게 합니다 |
| TD-68 | OPEN | 4 | `Editor/Editor.pro:175`, `:177`, `:328`, `:441` | Low | M | 여는 순서는 `vst::openPanel`로, 가드는 `vst/PluginCallGuard.h`로 옮겨져 HybridConvTests가 다룹니다(#570). `VSTPluginSession.cpp`(769줄), `PluginLoadQueue.cpp`(386줄), `PanelPreviewFeeder.cpp`, `VSTPluginFilterGUIDialog.cpp`는 여전히 `Editor.pro`에서만 컴파일되고 panel-input-gate만 이들을 실행합니다. `[보고]` | include가 위젯과 무관한 `PluginLoadQueue`부터 EditorLogicTests에 넣습니다. Editor 코드 없이 링크되는지는 확인하지 못했습니다 |
| TD-78 | OPEN | 9 | `CHANGELOG.md:9-11`, `CHANGELOG.ko.md:7`, `.github/workflows/build.yml:126-143` | Low | S | 머리말의 '게시되지 않은 버전' 목록은 바로잡혔습니다(태그가 없는 `v2.61.5`, `v2.55.0`, `v2.54.12`가 모두 들어 있습니다). 원인은 그대로입니다. version-bump가 빌드와 게이트보다 먼저 `Update-Changelog.ps1`을 돌려 push하므로, 다음에 릴리스가 실패하면 또 손으로 적어야 합니다. `[보고]` | 절과 태그를 견주는 Pester 검사를 더하거나, 이 상태를 받아들인다고 적고 닫습니다(질문 7) |
| TD-80 | OPEN | 2 | `services/diagnostics/InstallDiagnostics.cpp:346`, `Installer/AutoInstaller.cpp:394-408`, `Editor/helpers/CrashHandler.cpp:135`, `text/TextFile.h:25-26` | Low | S | `text::writeTextFile`이 생겨 레지스트리 내보내기가 그것을 씁니다(호출자는 그 하나입니다). 파일 전체를 쓰면서 변환을 따로 하는 자리가 둘 남았습니다(`InstallDiagnostics.cpp:346`의 `ccs=UTF-8`, `AutoInstaller.cpp:394-408`의 직접 변환과 결과를 확인하지 않는 `WriteFile`). `[보고]` | 그 둘을 `text::writeTextFile`로 옮깁니다. 크래시 처리기와 스트림 둘은 그대로 둡니다 |
| TD-104 | OPEN | 1 | `Editor/widgets/FilterCardRow.cpp:742-752`, `Editor/skins/flat/FlatSkin.CommandRows.cpp:209`, `Editor/widgets/CommandRowInfo.h:84` | Low | M | 높이는 공개 상수 `CommandRowInfo::inlineBandHeight` 하나가 됐습니다. 행은 스킨이 고쳐 쓴 label에서 끝 숫자를 여전히 떼어 내고, 스킨 코드의 `findChild`는 38번 그대로이며(26번이 다섯 `*CommandRows.cpp`에 있습니다) Flat의 "Known limit" 주석도 남아 있습니다. `FilterCardRow.cpp`는 크기와 변경 빈도가 함께 높은 파일입니다. `[보고]` | 번호 접두를 `CommandRowInfo`에 실어 보내고 스킨에는 이름 붙은 위젯 포인터를 넘깁니다 |
| TD-108 | OPEN | 2 | `.github/scripts/Invoke-CaptureGate.ps1:372`, `:1062-1145`, `.github/scripts/Invoke-HeavyVstRealtime.ps1:127`, `:173-222` | Low | S | `Get-EndpointGuid`는 `ApoEndpointHarness.psm1` 하나가 됐고 VB-CABLE과 Scream의 핀은 `simd-variants.psd1`에 있습니다. 준비 단계는 아직 두 벌입니다(`Wait-CableEndpoints`, 마이크 동의 블록, 약 40줄짜리 VB-CABLE 내려받기·확인·신뢰·설치). `[코드]` | C10. 작게는 그 셋을 `ApoEndpointHarness.psm1`의 함수 하나로 옮깁니다 |
| TD-129 | NEW | 7 | `engine/ConfigurationFileReader.cpp:73-94`, `:135-137`, `engine/ConfigurationFileReaderPosix.cpp:39-71`, `engine/FilterEngine.Configuration.cpp:317-324`, `:412-413`, `:439-440`, `:504-522`, `engine/ConfigurationFileReader.h:26-33` | Low | S | TD-83의 수정은 여는 데 실패했을 때만 다룹니다. 루트 `config.txt`가 열렸는데 16 MiB를 넘거나 읽다가 실패하면 `readHandle`이 실패한 스트림을 돌려주고 `openError`는 `ERROR_SUCCESS`로 남습니다. `loadConfigStream`은 말없이 돌아오고 루트 검사는 통과하므로, 빈 설정이 게시되고 흔적은 로그 한 줄입니다. 하위 감사 보고로는 Include된 파일 안에서 `FilterSetupFailure`가 아닌 예외(예를 들어 `bad_alloc`)가 나면 Include 줄의 오류가 되고 앞부분만 든 설정으로 load가 이어지며(루트에서는 되돌립니다), POSIX 쪽의 크기 거절은 낡은 `errno`를 적습니다. 헤더(:30)는 이것을 호출자를 위한 "failed-stream behavior"로 적어 뒀습니다. 두 조건 모두 드물고 실행하지는 않았습니다. `[코드]` | `ReadResult`에 `readError`를 더해 크기 거절과 읽기 실패에 채우고, 루트 검사가 그것도 던지게 해 돌던 설정을 유지합니다. 의도인지는 질문 8에 적었습니다 |
| TD-130 | NEW | 8 | `EqualizerAPOHost/main.cpp:55-58`, `asio/HostEditServer.cpp:566-580`, `:354-361`, `platform/windows/NamedPipeSecurity.h:80-85`, `asio/Win32HostLink.cpp:72-88` | Low | S | Windows의 엔진 호스트는 모두 `\\.\pipe\<endpoint>.edit`를 듣는데, 이 pipe의 클라이언트는 Android의 relay와 테스트뿐입니다. Open 요청은 `Library` 경로를 받고 호스트가 그 DLL을 올립니다. DACL은 같은 사용자와 SYSTEM만 허용하고 클라이언트가 누구인지는 확인하지 않습니다. 하위 감사는 DAW를 관리자로 띄우면 호스트도 승격돼 뜨므로, 같은 사용자의 승격되지 않은 프로세스가 승격된 호스트에 DLL을 올릴 수 있다고 보고했습니다. 높은 무결성 프로세스가 만든 pipe에 중간 무결성 프로세스가 붙는지는 실행으로 확인하지 못했고, 그래서 Low로 뒀습니다. `[코드]` | `HostEditServer`는 Wine runtime이 넘기는 명령줄 스위치가 있을 때만 시작합니다. 두 pipe 모두 호스트보다 무결성이 낮은 클라이언트를 거절합니다(질문 1) |
| TD-131 | NEW | 7 | `asio/HostControlServer.cpp:153-157`, `:165-170`, `:192-199`, `asio/HostEditServer.cpp:575-580`, `:626-647` | Low | S | overlapped 수락 loop가 두 벌이고 실패를 다루는 규칙이 다릅니다. 제어 서버는 `ConnectNamedPipe`나 `GetOverlappedResult`가 한 번 실패하면 2를 돌려주며 끝나고, 그러면 호스트와 그 호스트가 맡은 스트림이 모두 끝납니다. 편집 서버는 같은 오류를 로그에 적고 계속 듣습니다. 다음 인스턴스를 만드는 시점도 다릅니다. 제어 서버는 연결을 끊기 전에 만들고("Keep the name continuously owned"), 편집 서버는 worker에 넘긴 뒤에 만들어 그 사이에 듣는 인스턴스가 없습니다. 클라이언트가 연결 도중에 떠날 때 실제로 어떤 오류가 오는지는 확인하지 못했습니다. `[코드]` | C6. 작게는 제어 서버도 실패한 수락을 로그에 적고 다음 수락으로 넘어가게 하고, 편집 서버는 다음 인스턴스를 먼저 만듭니다 |
| TD-132 | NEW | 5 | `android/engine/CMakeLists.txt:26-156`, `.github/scripts/Test-SourceSync.ps1:200-205`, `filters/FilterFactoryRegistry.h:101-104`, `Tests/HybridConvTests/FilterFactoryRegistryTests.cpp:153-169` | Low | S | `Common.vcxproj`와 Android 엔진의 소스 목록을 견주는 검사가 없습니다. `Test-SourceSync.ps1`은 Common을 `Editor.pro`와 Windows 스위트 넷에 대고, 스크립트에 CMake라는 낱말이 없습니다. Common의 소스 70개가 CMake 목록에 없고 대부분은 Windows 전용입니다. 하위 감사 보고로는 새 소스가 자기 등록하는 필터 팩토리이면 빌드는 통과하고 그 명령만 Android에서 조용히 빠집니다(레지스트리 테스트는 등록된 것을 훑을 뿐 기대 목록이 없습니다). `[보고]` | `Test-SourceSync.ps1`에 CMake 갈래를 더합니다(Common의 소스는 `EAPO_ENGINE_SOURCES`에 있거나, 까닭을 적은 Windows 전용 목록에 있어야 합니다). `FilterFactoryRegistryTests`에 기대하는 명령 목록을 고정합니다 |
| TD-133 | NEW | 4 | `android/winehost/relay.c:21-55`, `:75-78`, `:211`, `:233-234`, `android/runtime/build.py:52`, `:422-425`, `android/runtime/runtime.lock.json:1154-1165`, `.github/workflows/android.yml:615-616` | Low | M | `relay2.exe`는 체크아웃에서 컴파일되고 고정한 v2.96.0 패키지의 `H.exe`와 이야기합니다. ring 머리, `Open` 요청, 상수를 손으로 옮겨 적은 것은 맞는 선택입니다(`ARCHITECTURE_AUDIT.md`의 Fine as is). 빠진 것은 검사입니다. `_Static_assert`는 자기 사본만 보고, CI는 Wine 없이 대역으로 스위트를 돌립니다. 하위 감사 보고로는 지금 어긋난 곳이 없습니다(v2.96.0과 HEAD 사이에 해당 헤더가 바뀌지 않았습니다). 기준 뒤에 `RingHeader`와 `StreamFormat`에 필드가 더해지면서도 `ringLayoutVersion`은 2로 남았으므로, 다음 변경이나 새 핀이 어긋나면 장치에서야 드러납니다. `[보고]` | 헤더는 공유하지 않고 검사만 더합니다. `build.py`가 고정한 태그의 `asio/StreamRing.h`, `asio/HostProtocol.h`, `vst/winehost/EditWire.h`에서 offset과 상수를 뽑아 relay의 값과 견주고, 다르면 빌드를 멈춥니다 |
| TD-134 | NEW | 3 | `vst/isolated/StateCodec.cpp:13-47`, `vst/VSTChunkBase64.h:22-68`, `Tests/EditorLogicTests/VstChunkStateTests.cpp:157-166`, `filters/IsolatedVstFilter.cpp:134` | Low | S | `ChunkData` 해독기가 둘이고 받는 글이 다릅니다. Windows 쪽은 공백, 줄 끝, 채움 없는 글, 남는 채움, 뒤따르는 글을 받는다고 테스트가 고정했습니다. isolated 쪽은 길이가 4의 배수가 아니거나 알파벳 밖의 글자가 있으면 던집니다. 그런 줄을 Windows 엔진은 복원하고, isolated 필터는 인스턴스를 모두 올린 뒤에 던져 필터 전체를 잃습니다. Editor는 정규 형태로만 쓰므로 해당하는 것은 손으로 고쳤거나 다른 도구가 쓴 설정입니다. `[코드]` | Windows 쪽 문법을 따르는 이식 가능한 해독기 하나를 두 호스트가 쓰고(둘째가 생긴 까닭은 `VSTChunkBase64.h`가 wincrypt를 쓰기 때문입니다), 테스트의 표를 그 해독기에 돌립니다 |
| TD-135 | NEW | 3 | `filters/VSTPluginFilterFactoryPosix.cpp:49-58`, `Editor/widgets/cards/VstCardBackendIsolated.cpp:643-648`, `vst/isolated/PluginFile.cpp:529` | Low | S | POSIX 엔진은 환경 변수 둘과 두 바이트 `MZ` 검사로 Wine 호스트를 고르고, 편집기는 `inspectPluginFile`(x64 DLL이고 export가 있는지)로 고릅니다. 올바른 파일에서는 결과가 같습니다. 32비트나 ARM64 DLL, EXE, 잘린 PE에서는 엔진이 Windows 호스트를 띄우고 편집기는 Windows 파일이 아니라고 보며, 변수가 없을 때는 반대가 됩니다. 그때 카드의 오류 문구는 실패한 호스트와 다른 호스트를 가리킵니다. `[보고]` | C5. 작게는 팩토리가 `inspectPluginFile`을 불러 `WrongMachine`과 `NotAPlugin`을 그 까닭으로 거절합니다 |
| TD-136 | NEW | 3 | `asio/HostEditServer.cpp:304-307`, `vst/winehost/HostEditClient.cpp:396` | Low | S | pipe의 양쪽이 상대가 8바이트 머리에 적은 크기만큼(최대 64 MiB) 할당합니다. 서버는 Hello가 끝나기 전에도, 세션 넷 각각에 그렇게 합니다. 클라이언트에서 :396의 `bad_alloc`은 `TransportFailure`가 아니어서 `abortSession()` 없이 빠져나가고, 읽지 않은 payload가 pipe에 남아 다음 요청이 그것을 frame 머리로 읽습니다. `[보고]` | Hello 전의 frame은 Hello 크기로 제한하고, 머리를 읽은 뒤의 예외는 종류와 무관하게 세션을 끊습니다 |
| TD-137 | NEW | 7 | `vst/isolated/PluginFolder.cpp:304`, `:325`, `:341-382`, `Editor/widgets/cards/VstCardBackendIsolated.cpp:559`, `:627`, `BenchmarkApp/BenchWindow.cpp:640`, `BenchmarkApp/BenchTarget.cpp:69`, `Editor/ConfigFileCodecUnix.cpp` | Low | S | 새 코드가 실패의 원인을 버리는 자리가 여럿입니다. `PluginFolder::install()`은 12곳에서 `FolderNotWritable`을 돌려줍니다(이름 충돌, 일반 파일이 아닌 원본, `chmod`, `mkdtemp`, `rename` 다섯, `catch (...)`). 사용자는 어느 때나 폴더에 쓸 수 없다는 말을 듣고 `errno`는 사라집니다. isolated VST backend는 예외를 고정된 문장으로 바꾸면서 `what()`을 적지 않습니다. `saveRecordTo`는 `QFile`의 flush와 close를 확인하지 않고, BenchTarget은 `WideError`를 삼키며, Unix codec은 저장 실패를 호출자에게 알리되 Windows codec과 달리 로그를 남기지 않습니다. `[보고]` | `InstallProblem`에 `NameTaken`과 `BadSource`를 더하고 실패한 호출에서 `errno`를 적습니다. 나머지 자리는 잡은 글을 로그에 남기고 `saveRecordTo`는 `QSaveFile`을 씁니다 |
| TD-138 | NEW | 6 | `android/session/VstEditCore.cpp:188-216`, `vst/isolated/EditSession.cpp:129-158` | Low | M | Android 파라미터 시트의 두 자리입니다. `VstEditCore`의 mutex 하나가 `open`부터 `sweep`까지를 덮고, `open`은 Wine을 띄우고 시작 제한 시간을 기다리는 동안 그것을 쥡니다. 한 플러그인의 시트가 열리는 동안 다른 시트의 값 변경과 idle sweep이 기다립니다. `EditSession::setParameter`는 값 하나를 바꿀 때마다 파라미터 전체 목록, `saveState()`, 플러그인 정보를 든 snapshot을 돌려주므로, 조작부를 끄는 동안 걸음마다 상태 전체를 직렬화합니다. 장치에서 재지는 못했습니다. `[보고]` | 느린 open은 lock 밖에서 하고 끝난 세션만 lock 안에서 넣습니다. `setParameter`는 바뀐 값과 표시 글만 돌려주고 상태는 시트를 저장하거나 닫을 때 읽습니다 |
| TD-139 | NEW | 10 | `vst/winehost/HostEditClient.cpp:201-237`, `android/session/VstEditCore.cpp:57-93`, `:465-547`, `android/session/VstEditJni.cpp:54-78`, `asio/HostEditServer.cpp:146-165` | Low | S | wstring을 UTF-16 wire 글로 바꾸는 코드가 네 벌이고(POSIX loop 셋은 바이트까지 같고 Windows 쪽은 cast 판입니다) 반대 방향이 두 벌입니다. `VstEditCore`의 `listLocked`, `setLocked`, `readLocked`는 찾기, try, touch, 답, `catch (HostEditError)`, `catch (std::exception)`을 세 번 되풀이하고, 다른 것은 클라이언트 호출과 인코더뿐입니다. `[보고]` | 두 방향의 변환을 `vst/winehost/EditWire.h`의 Writer와 Reader 옆에 두고 사본을 지웁니다. 세 함수는 호출을 lambda로 받는 도우미 하나로 합칩니다 |
| TD-140 | NEW | 3 | `asio/DriftFollower.h:47`, `asio/DriftFollower.cpp:165`, `:175`, `asio/WasapiExclusiveTarget.cpp:1986` | Low | S | 멈춤 판정의 1.75 주기가 세 가지로 적혀 있습니다. 상수 `driftStallPeriods`, 그 열 줄 아래의 글자 `1.75`, 스트림 loop의 `devicePeriodNanos + devicePeriodNanos * 3 / 4`입니다. 상수를 바꾸면 세 비교 가운데 하나만 움직입니다. `[코드]` | :175는 상수를 쓰고 나노초 식은 상수에서 끌어냅니다. C8이 녹음 쪽을 모으면 한 곳이 됩니다 |
| TD-141 | NEW | 2 | `asio/WasapiExclusiveTarget.cpp:1223-1224`, `:1247-1248`, `asio/AsioWrapper.cpp:1162-1165`, `asio/StreamRing.h:75` | Low | S | 레이트가 0 이하이거나 1 MHz를 넘는 같은 조건에 `canSampleRate`는 `ASE_NoClock`을, `setSampleRate`는 `ASE_InvalidParameter`를 돌려줍니다. 1 MHz 한도는 `maxRingSampleRate`라는 이름이 있는데도 글자로 적혀 있습니다. `AsioWrapper::openBuffers`는 변환할 수 없는 레이트 쌍을 `setError` 없이 `ASE_NoClock`으로 거절해 DAW가 보여 줄 문구가 없습니다. `[보고]` | 레이트 검사 하나가 코드 하나와 이름 붙은 상수를 쓰게 하고, :1165에 문구를 답니다 |
| TD-142 | NEW | 3 | `asio/WrapperRecord.cpp:97`, `:114`, `:163-165`, `asio/StreamProcessor.h:149`, `:169-177`, `asio/HostControlServer.cpp:49` | Low | S | `DeadlinePercent`와 `DeadlineUs`는 레지스트리에서 `syncDeadlineUs`까지 범위 검사 없이 갑니다. 주석은 Device Selector가 25, 50, 75를 내놓는다고 적었습니다. 손으로 400을 넣으면 동기 buffer switch가 네 주기까지 기다린 뒤에 통과시킵니다. 이 키는 관리자만 쓸 수 있고, `lingerMs`는 읽는 자리에서 자릅니다. `[보고]` | 기한을 계산하는 자리에서 백분율은 100 아래로, 마이크로초는 한 주기 아래로 자릅니다 |
| TD-143 | NEW | 10 | `devices/AsioAPOInfo.h:72-98`, `asio/ChosenRates.h`, `asio/ChosenRates.cpp`, `asio/WasapiExclusiveTarget.cpp:1783-1785`, `:2016-2018`, `:2047-2049`, `asio/HostCallbacks.h:18-31` | Low | S | ASIO 쪽에 쓰는 곳 없이 남은 구조가 셋입니다. `AsioAPOInfo`의 옵션별 접근자 14개는 제품 코드가 부르지 않습니다(8개는 `DeviceRecordTests.cpp`만 부르고 6개는 아무도 부르지 않으며, 제품은 `getEntryOptions`와 `setEntryOptions`를 씁니다). `IChosenRateStore`는 구현이 `RegistryChosenRates` 하나이고 테스트는 가짜 `IRegistry` 위에 그 클래스를 직접 세우므로, 실제 seam은 `IRegistry`입니다. 대상은 `host_.set()`이 이미 받아 둔 `supportsResetRequest`와 `supportsLatenciesChanged`를 두고 스트림 스레드에서 `kAsioSelectorSupported`를 세 번 다시 묻습니다. `[보고]` | 접근자 14개를 지우고 테스트는 `EntryOptions`를 씁니다. interface를 빼고 구체 클래스를 넘깁니다. 세 자리는 받아 둔 flag를 씁니다 |
| TD-144 | NEW | 3 | `android/session/SessionJni.cpp:192`, `:207`, `:219`, `android/session/VstEditJni.cpp:26-52`, `Editor/phone/AndroidAppUpdates.cpp:52` | Low | S | JNI를 건너는 문자열 두 가지입니다. `SessionJni`는 통계, 자가 검사, 마지막 오류 글을 표준 UTF-8인 채 `NewStringUTF`로 돌려줍니다. BMP 밖의 글자(오류에 든 파일 이름)가 있으면 Modified UTF-8로는 틀린 글이고 CheckJNI는 거기서 중단합니다(`VstEditJni`는 UTF-16 `NewString`으로 돌려줍니다). `AndroidAppUpdates`는 업데이트 상태를 `UpdateBridge.kt`의 이름과 손으로 맞춘 문자열로 받아, 모르는 이름을 로그 없이 Idle로 바꾸고 상태를 JNI 호출 아홉 번쯤으로 나눠 읽습니다. Kotlin 쪽은 읽지 않았습니다. `[보고]` | 세 반환에 `VstEditJni`의 도우미를 씁니다. 모르는 이름은 로그에 적고 snapshot은 한 번에 가져옵니다 |
| TD-145 | NEW | 3 | `spatial/ObjectMixer.cpp:50-58`, `:89-117`, `Editor/widgets/SpatialFieldView.cpp:41-50`, `:185-192`, `runtime/ipc/SpatialBeacon.cpp:29-31`, `:213-220` | Low | S | AudioObjectType의 bit를 스피커에 잇는 표가 세 벌이고 다루는 범위가 다릅니다. mixer는 bit 1부터 17까지를 보내고 Editor의 표는 12까지만 알아, 엔진이 bit 13부터 17로 재생하는 bed에는 카드가 스피커를 밝히지 않습니다. 방 좌표를 청자 방향으로 바꾸는 식도 두 벌입니다. 하위 감사 보고로는 mixer가 [0,1]로 자르고 방위각을 배치의 앞뒤 기준에 맞춰 옮기는데, beacon은 자르지도 옮기지도 않은 값을 보내고 Editor도 옮기지 않습니다. 그래서 방 모서리의 객체가 화면에는 45도로 그려지고 소리는 배치의 스피커(예를 들어 30도)에서 납니다. 지원하는 audiodg 판에서 Windows가 bit 13부터 17을 실제로 보내는지는 확인하지 못했습니다. `[코드]`(표 셋), `[보고]`(변환) | `spatial/`의 헤더에 `constexpr` 표 하나(bit, 이름, 접힐 대상)를 두고 셋이 읽습니다. 변환 함수 하나를 `ObjectMixer::roomDirection`과 beacon이 함께 부릅니다. 두 쪽의 라이선스가 달라 표를 둘 자리는 질문 5에 적었습니다 |
| TD-146 | NEW | 6 | `EqualizerAPO/EqualizerAPO.cpp:510`, `:523`, `:547-550`, `EqualizerAPO/SpatialObjectTap.cpp:197`, `:201`, `:222`, `services/power/ProcessorFloor.cpp:97-100` | Low | S | `SpatialObjects:` 줄이 있으면 스트림을 열고 닫을 때와 설정을 다시 읽을 때마다 정상 동작을 알리는 `LogF` 줄 네댓 개가 `%TEMP%\EqualizerAPO.log`에 쌓입니다("Published spatial beacon", "LockForProcess: ...", "UnlockForProcess: ... mixed=..."). 하위 감사 보고로는 audiodg가 이 파일을 돌려 쓰지 않고, 같은 저장소의 `ProcessorFloor.cpp:97-100`은 정상 동작을 trace로 낸다는 규칙을 적었으며 tail beacon은 `TraceF`를 씁니다. 파일이 늘어나는 속도는 재지 않았습니다. `[코드]` | 정상 상태는 `TraceF`로 바꾸고, `PatchFailed`, beacon 게시 실패, :552의 이상 줄은 `LogF`로 둡니다 |
| TD-147 | NEW | 3 | `filters/DitherFilter.cpp:17-20`, `:77`, `runtime/ipc/TailBeacon.h:57-68` | Low | S | -120 dBFS 무음 기준이 손으로 맞추는 사본입니다("Keep this equal to eapo::ipc::tail::kAudibleLevel"). `TailBeacon.h`가 Win32 헤더를 끌어오기 때문에 그렇게 됐습니다. 하위 감사 보고로는 두 사용처가 이미 등호에서 다릅니다. Dither는 절댓값이 1e-6 이상이면, tail beacon은 1e-6을 넘어야 신호로 봅니다. `[보고]` | 상수와 `audible()`을 플랫폼과 무관한 헤더(예를 들어 `audio/SilenceLevel.h`)로 옮겨 둘이 include합니다 |
| TD-148 | NEW | 7 | `engine/FilterEngine.Configuration.cpp:255-257`, `:268-305`, `:372-393` | Low | S | CPU 옵션 블록은 load 안에서 돌지만 되돌리기가 복구하는 범위 밖에 있습니다. 팩토리가 돌기 전에 프로세스 전역인 `CorePlacement::setEfficiencyOnly`, `processorFloorLease`, `processorFloorTiming`을 바꾸고, 되돌리기는 `LoadSession`만 돌려놓습니다. load가 실패해 "keeping the active configuration"을 적은 뒤에도 배치와 floor는 새 레지스트리 값을 따릅니다. 옵션이 설정 글이 아닌 레지스트리에서 오므로 영향은 작습니다. `[보고]` | 두 값을 먼저 계산해 두고 `configChannel.publish` 옆에서 적용하거나, 되돌리기에서 저장해 둔 값을 복구합니다 |
| TD-149 | NEW | 10 | `services/registry/RegistrySettings.cpp:14-60`, `services/windows/EngineOptionChange.cpp:19-64`, `engine/FilterEngine.Configuration.cpp:274-275`, `BenchmarkApp/BenchTarget.cpp:197-199` | Low | S | 엔진 옵션 넷이 reader 함수 넷과 나란한 switch 셋(`valueName`, `optionNamed`, `read`)에 따로 적혀 있습니다. reader끼리도 다릅니다. `noexcept`인 둘은 `RegistryError`만 잡아 다른 예외면 프로세스가 끝나고, 나머지 둘은 `(...)`를 잡습니다. `EAPO_XT_TEST_NO_CPU_OPTIONS`도 뜻이 둘입니다. 엔진은 값이 빈 채 설정된 변수를 '끔'으로 보고 BenchmarkApp은 '켬'으로 봅니다(테스트는 모두 "1"을 넣으므로 빈 값일 때만 다릅니다). `[보고]` | `constexpr` 표 하나(옵션, 값 이름, 기본값)와 `(...)`를 잡는 `readOption` 하나로 바꾸면 세 switch는 표 조회가 됩니다. 환경 변수는 `services/`의 도우미 하나가 판정합니다 |
| TD-150 | NEW | 10 | `engine/FilterEngine.Configuration.cpp:517-521`, `:584-589`, `filters/IfFilterFactory.cpp:87-91`, `filters/SendFilterFactory.cpp:77-82`, `parser/RegexFunctions.cpp:72-76` | Low | S | `e.what()`을 넓은 문자열로 바꾸는 `#ifdef _WIN32`와 `#else` 한 쌍(`wintext::toWideString(e.what(), CP_UTF8)`과 `text::fromUtf8(e.what())`)이 여덟 벌이고 모두 기준 뒤에 생겼습니다. `text::fromUtf8`은 이식 가능하고 Windows에서 조건 없이 쓰는 자리도 있습니다(`filters/SpatialObjectsCommand.cpp:130`). `[보고]`(여덟 곳 가운데 :584-589는 직접 읽었습니다) | 여덟 곳 모두 `text::fromUtf8(e.what())`을 부르고 `#ifdef`를 지웁니다 |
| TD-151 | NEW | 10 | `runtime/memory/AlignedMemoryPosix.cpp:15-79`, `runtime/memory/AlignedMemory.cpp:33-110`, `engine/ConfigurationFileReaderPosix.cpp:20`, `:126-131`, `Editor/ConfigFileCodecUnix.cpp`, `Editor/ConfigFileCodec.cpp` | Low | S | POSIX 쪽 짝 파일이 플랫폼과 무관한 로직까지 베꼈습니다. `AlignedMemoryPosix.cpp`는 할당 실패 countdown과 memcheck 카나리아가 기대는 alloc/free 수를 다시 적었고, 다른 것은 `platform/AlignedAllocation.h`가 이미 감싼 할당 호출 하나입니다. 16 MiB 설정 한도와 거절 문구는 플랫폼마다 한 번씩 정의돼 있고, `decodeLines`와 `encodeLines`는 두 codec 파일에 같은 본문으로 있습니다. `[보고]` | `AlignedMemory.cpp` 하나를 `platform::allocateAligned` 위에 두고(`_DEBUG`의 `_aligned_malloc_dbg`는 유지합니다), 한도와 문구는 `ConfigurationFileReader.h`로 옮깁니다. 설정 파일 쪽은 C4가 다룹니다 |
| TD-152 | NEW | 3 | `filters/SpatialObjectsCommand.cpp:160-174` | Low | S | `Gain`, `Bed`, `Objects`는 합친 선형 gain이 double로 유한하기만 하면 어떤 dB 값이든 받습니다. `Gain 300 dB`가 읽혀 객체 bus에 1e15를 곱합니다. TD-11의 수정은 GraphicEQ를 ±200 dB로 묶었고, 하위 감사 보고로는 Preamp도 같은 범위입니다. 실행하지는 않았습니다. `[코드]` | 세 값 각각에 같은 범위를 줍니다 |
| TD-153 | NEW | 3 | `android/session/SessionCore.cpp:143`, `engine/FilterEngine.h:53-61`, `engine/FilterEngine.Configuration.cpp:276-277` | Low | S | Android 세션은 자기 엔진을 주석 없이 `EngineHost::AsioHost`로 적습니다. `EngineHost::Editor`와 `EngineHost::Test`는 테스트 밖 어디서도 비교되지 않습니다. AsioHost 분기가 지금은 `#ifdef _WIN32` 안에만 있어 동작에는 영향이 없고, 나중에 AsioHost 전용 동작이 생기면 Android에 말없이 적용됩니다. `[보고]` | `Android` 값을 더합니다. `Editor`와 `Test`는 하나로 합치거나 둘을 둔 까닭을 적습니다 |
| TD-154 | NEW | 1 | `services/shell/UnelevatedLaunch.h:28-35`, `:83-87`, `platform/windows/GuardedRead.h:37-42`, `DeviceSelector/ReceiveThread.cpp:19-21`, `DeviceSelector/ReceiveThread.h:22`, `platform/windows/NamedPipeSecurity.h:66-67`, `services/registry/WindowsRegistry.cpp:44` | Low | S | 기준의 수정 뒤에 남은 죽은 코드입니다. `helperLaunch`는 셋째 인자(`shellElevated`)를 쓰지 않아 :86-87의 `Refuse` 분기에 닿을 수 없고, 그 앞의 `GetTokenInformation` 호출은 실패할 자리로만 남았습니다. `guardedWrite`는 `return guardedRead(call);`뿐인데 주석은 자기만의 복구 경계를 약속합니다(호출자는 하나입니다). `ReceiveThread.cpp`는 include 하나뿐인 빈 번역 단위이고 헤더는 `devices/DeviceTestReceiver.h`로 넘기기만 합니다. `NamedPipeSecurity.h`의 blocking 분기는 모든 호출자가 `true`를 넘겨 불리지 않고, `WindowsRegistry.cpp:44`의 `using std::wofstream;`은 쓰는 곳이 없습니다. `[보고]` | 인자와 죽은 분기, 토큰 조회를 지웁니다(`AsioTests.cpp:571-581`을 맞춥니다). `guardedWrite`는 지우거나 둘을 `guardedAccess` 하나로 부릅니다. `ReceiveThread` 두 파일과 `.pro`의 두 줄을 지우고 `devices/DeviceTestReceiver.h`를 직접 include합니다 |
| TD-155 | NEW | 10 | `diagnostics/benchmark/MeasurementRun.cpp:91-97`, `:150-153`, `services/power/ProcessorFloor.cpp:141-150`, `runtime/ipc/SpatialBeacon.cpp:115`, `runtime/ipc/TailBeacon.cpp:84` | Low | S | 새 코드가 저장소의 wrapper를 두고 handle을 손으로 닫습니다. `paceTimer`와 MMCSS task는 함수 끝에서 직접 닫으므로 그 사이에 예외가 나면 샙니다. 보안 설명자는 `LocalFree`로 직접 풀고, beacon 둘은 같은 일에 `winutil::UniqueLocalPtr`를 씁니다. `[보고]` | timer는 `winutil::UniqueHandle`, `AvRevertMmThreadCharacteristics`는 작은 scope guard, 설명자는 `UniqueLocalPtr`로 바꿉니다 |
| TD-156 | NEW | 7 | `devices/DeviceTestReceiver.cpp:229`, `:59-66` | Low | S | 수신 스레드의 본문은 `ReceiveException`만 잡습니다. `make_unique`, `events` vector, `answers.emplace_back`이 `bad_alloc`을 던지면 `std::thread` 함수 밖으로 나가 DeviceSelector가 끝납니다. `stop()`은 "entering ReadFile"이라는 주석과 함께 `CancelSynchronousIo`를 되풀이하는데, pipe I/O가 모두 overlapped가 된 뒤로 그 loop가 취소하는 것은 없습니다. `[보고]` | `catch (const std::exception&)`를 더해 기존 처리처럼 실패를 저장하고, 취소 loop는 기한 있는 대기로 바꿉니다 |
| TD-157 | NEW | 6 | `filters/IrCache.cpp:385-386`, `:405` | Low | S | 병렬 de-interleave의 조건 `gotFrames * channels >= kIrReadChunkSamples`는 채널 수가 2^18을 나눌 때만 참이 됩니다. 3, 5, 6, 7채널 IR은 가득 찬 chunk가 `floor(2^18/channels)*channels`여서 2^18보다 작고, 그래서 늘 직렬로 풀립니다. load 시간에만 해당합니다. `[보고]` | `gotFrames == chunkFrameCapacity`로 비교합니다 |
| TD-158 | NEW | 8 | `BenchmarkApp/BenchMcp.cpp:124`, `:210`, `:251` | Low | M | MCP 도구는 모양과 범위를 잘 검사하지만(줄 1 MiB, 닫힌 객체, 정수 범위) `config`는 어떤 경로든 받고 엔진이 그 설정을 실행합니다. `Include:`는 다른 파일을 읽고 `VSTPlugin: Library <dll>`은 사용자 세션에서 DLL을 올립니다. `save_impulse_response`는 절대 경로의 기존 `.wav`를 덮어쓰고 옆에 `.txt`를 씁니다. schema는 `config`를 "Configuration file path. Defaults to the installed config.txt."라고만 적고 도구에는 MCP annotation이 없어, 클라이언트는 이 호출이 코드를 올리거나 파일을 덮어쓴다는 것을 알 수 없습니다. 실행하지 않았습니다. `[보고]` | 도구 설명에 설정이 지목한 플러그인이 올라간다고 적고 annotation(`readOnlyHint`, `destructiveHint`)을 답니다. `config`는 서버를 명시적인 추가 root와 함께 띄우지 않는 한 설치된 설정 폴더로 제한하고, 기존 `.wav`는 `overwrite` flag 없이는 덮어쓰지 않습니다 |
| TD-159 | NEW | 6 | `BenchmarkApp/BenchRunner.cpp:43`, `:167`, `BenchmarkApp/BenchMcp.cpp:672`, `Editor/main.cpp:320-372` | Low | S | `BenchRunner::shutdown`과 worker 인계가 `QDeadlineTimer::Forever`로 기다리고, `stop()`은 진행 callback에서만 읽혀 설정을 load하는 동안에는 듣지 않습니다. load 중에 멈춘 플러그인이나 convolution이 있으면 클라이언트가 stdin을 닫은 뒤에도 `BenchmarkApp --mcp`가 남고, 창을 닫으면 GUI 스레드가 그만큼 멈춥니다. 재현하지는 않았습니다. `[보고]` | 종료 대기에 한도를 두고 넘으면 프로세스를 끝냅니다(Editor는 5초 뒤 `ProcessShutdown`으로 끝냅니다) |
| TD-160 | NEW | 4 | `BenchmarkApp/BenchMcp.cpp:104-115`, `:49-57`, `:78-82`, `diagnostics/benchmark/MeasurementRecord.cpp:106`, `.github/scripts/Invoke-BenchmarkAppGate.ps1` | Low | S | 측정 기록의 필드 이름이 네 곳에 손으로 적혀 있습니다(`outputSchema`, 안내 문구, `MeasurementRecord.cpp`가 만드는 JSON, 게이트 스크립트). schema는 `additionalProperties:false`이고 모든 키가 필수여서, 기록에 필드가 하나 늘면 `structuredContent`가 선언한 schema와 어긋나고 엄격한 MCP 클라이언트는 결과를 거절합니다. 게이트는 필드 셋만 견줍니다. BenchMcp, BenchTarget, BenchRunner는 어느 테스트 프로젝트에도 없습니다. `[보고]` | 만든 기록을 `outputSchema`에 대 보는 테스트(또는 게이트 단계)를 더하고, schema의 키와 기록의 키를 표 하나에서 만듭니다 |
| TD-161 | NEW | 6 | `Editor/widgets/cards/SendCardEditor.cpp:288`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp:152`, `Editor/widgets/cards/ChannelCardEditor.cpp:83`, `Editor/widgets/cards/NewChannelCardEditor.cpp:88`, `Editor/FilterTableParts/FilterTable.Model.cpp:113`, `Editor/guis/CopyFilterGUI.cpp:67` | Low | S | `applyChannelFlow`는 행을 넣고 빼고 옮기고 다시 만들 때마다 흐름을 모든 행에 밀어 넣는데, 카드 넷은 견주지 않고 다시 만듭니다. Send는 엔드포인트를 다시 읽고 routing board를 새로 만들며, MultiConvolution은 board를, Channel과 NewChannel은 chip 전부를 다시 만듭니다. Legacy의 `CopyFilterGUI.cpp:67`은 이름 목록이 달라졌을 때만 다시 만듭니다. 비용은 재지 않았습니다. `[보고]` | 네 `setChannelFlow` 본문에 같은 비교를 넣습니다 |
| TD-162 | NEW | 6 | `Editor/MainWindow.cpp:400`, `:552`, `Editor/helpers/BackgroundProbe.cpp`, `Editor/MainWindowParts/MainWindow.Device.cpp:248`, `Editor/widgets/cards/SendCardEditor.cpp:454` | Low | S | TD-116과 같은 종류의 새 자리입니다. `audioengine::requestRestart`와 `engineoptions::requestSet`(UAC 창과 승격된 자식을 최대 60초 기다립니다)이 Device probe 대기열에서 돕니다. 돌아올 때까지 장치 목록과 Send 엔드포인트 확인이 그 뒤에서 기다리고, 그 사이에 Editor를 닫으면 5초 종료 한도와 강제 종료에 걸려 받아 둔 업데이트를 적용하지 못합니다. `[보고]` | 승격 요청에 자기 대기열이나 스레드를 줍니다 |
| TD-163 | NEW | 3 | `Editor/skins/matrix/MatrixSkin.CommandRows.cpp:33-65`, `Editor/skins/minimal/MinimalSkin.CommandRows.cpp:31-55`, `Editor/widgets/FilterCardKind.h:64`, `:108`, `Editor/widgets/cards/SendCardEditor.cpp:264`, `Tests/EditorLogicTests/FilterCommandCatalogTests.cpp:51` | Low | S | `matrixBusLetter`와 `minimalTypeGlyph`는 `FilterCardKind`를 default가 있는 if 사다리로 풉니다. 그래서 Dither, SpatialObjects, SubwooferRouting, Hilbert, Velvet은 Matrix에서 `"R"`(알 수 없는 remark 줄의 글자)로, Minimal에서 가운뎃점으로 나오고, 다음에 들어올 종류도 경고 없이 그렇게 됩니다. 종류 문자열을 손으로 적는 자리가 여덟 곳인데 `filterCardKindType(kind)`가 있고 그 호출자는 하나입니다. 종류 표는 크기를 글자 24로 적은 `std::array`이고, catalogue의 모든 type이 Unknown이 아닌 종류로 이어지는지 보는 테스트가 없습니다. `[보고]` | 두 함수를 default 없는 `switch`로 바꾸거나 모든 종류를 도는 테스트를 둡니다. 여덟 곳은 `filterCardKindType`을 쓰고 배열 크기는 추론하게 합니다 |
| TD-164 | NEW | 1 | `BenchmarkApp/main.cpp:101-115`, `:253-262`, `DeviceSelector/main.cpp:67-85`, `:425-451`, `Editor/mainUnix.cpp:106-121`, `BenchmarkApp/skins/BenchSkinPainter.cpp:20-32`, `Editor/skins/Skins.cpp:19-32`, `DeviceSelector/skins/DeviceSkinPainter.cpp:29-49`, `services/app/QtAppBootstrap.h:44` | Low | M | Qt 앱의 시작 골격이 복사돼 있습니다. `applyEditorTheme`이 두 벌(BenchmarkApp, DeviceSelector), 시작 순서가 네 벌(Editor, 로캘과 번역기 load를 손으로 다시 적은 `mainUnix.cpp`, DeviceSelector, BenchmarkApp), 스킨 id 사다리가 세 벌입니다. 사다리 가운데 BenchmarkApp 것만 모르는 id를 로그 없이 Studio로 바꿉니다. 헤더의 계약("Reapply after QApplication construction")은 DeviceSelector와 BenchmarkApp이 따르고 Editor는 따르지 않습니다(호출 하나가 프로세스 안 재시작 loop 앞에 있습니다). 그것이 둘째 `QApplication`에서 문제를 일으키는지는 확인하지 못했습니다. `[코드]`(사다리 셋), `[보고]`(나머지) | plugin 경로, 설정, 테마, 스킨 찾기를 세 앱에 해 주는 `QtAppBootstrap` 진입 함수 하나를 둡니다. BenchmarkApp이 스킨을 바꿔 쓸 때는 로그에 적습니다 |
| TD-165 | NEW | 10 | `Editor/Editor.pro:341-346`, `.github/scripts/Test-SourceSync.ps1`, `Editor/skins/matrix/MatrixSkin.FileDialog.cpp:11`, `Editor/skins/minimal/MinimalSkin.FileDialog.cpp:11`, `Editor/skins/flat/FlatFileIcons.cpp:107`, `BenchmarkApp/BenchWindow.cpp:34-36` | Low | S | `Editor.pro`는 Editor의 어느 소스도 include하지 않는 `diagnostics/benchmark` 단위 여섯을 컴파일합니다. `Test-SourceSync.ps1`이 `$knownEditorOmissions`(지금은 `stdafx.cpp`뿐)에 없는 Common 소스를 모두 요구하기 때문입니다. Matrix와 Minimal의 `styleFileDialog` 재정의는 `ISkin::styleFileDialog`를 부르기만 하고, `fileIconProvider`는 Flat, Matrix, Minimal, Rack에 같은 세 줄 본문으로 있습니다. `BenchWindow.cpp:34-36`은 빈 namespace입니다. `[보고]` | 여섯 단위를 까닭과 함께 `$knownEditorOmissions`에 넣고 `Editor.pro`에서 뺍니다. 기반만 부르는 재정의 둘을 지우고(hook 자체는 그대로 둡니다), icon provider는 template 도우미 하나로 합칩니다 |
| TD-166 | NEW | 6 | `Editor/widgets/SpatialFieldView.cpp:26`, `:115`, `:125`, `runtime/ipc/SpatialBeacon.cpp:247` | Low | S | field view는 33 ms마다 poll하고 `adopt()`가 조건 없이 `update()`를 부릅니다. SpatialObjects 카드가 보이는 동안에는 beacon이 쉬거나 없어도 초당 30번 다시 그리고, poll마다 section을 열어 map합니다(매번 다시 여는 까닭은 `SpatialBeacon.cpp:247`에 적혀 있습니다). CPU 비용은 재지 않았습니다. `[보고]` | snapshot이 앞의 것과 다를 때만 다시 그리고, 게시가 없는 동안에는 느리게(예를 들어 500 ms) poll합니다 |
| TD-167 | NEW | 10 | `Editor/widgets/cards/DitherCardEditor.cpp:29-69`, `Editor/widgets/cards/SpatialObjectsCardEditor.cpp:52-93`, `:313-316`, `Editor/widgets/cards/StageCardEditor.cpp:37-88`, `Editor/widgets/SpatialFieldView.cpp:129-134` | Low | S | Dither 카드의 `makeChip`, `makeRow`, `addRow` lambda가 SpatialObjects 카드에 복사됐고 Stage 카드에 셋째 `makeChip`이 있습니다. TD-120의 선택자 손상은 같은 복사를 sheet에서 하다가 생겼습니다. 하위 감사 보고로는 '움직이는 객체'의 수도 카드와 field view가 각각 셉니다. `[코드]`(세 카드) | C2. 작게는 chip 줄 도우미 하나를 세 카드가 씁니다 |
| TD-168 | NEW | 9 | `DeviceSelector/main.cpp:87`, `services/app/QtAppBootstrap.h:29`, `BenchmarkApp/BenchRunner.h:67`, `Editor/skins/matrix/MatrixSkin.FileDialog.cpp:13`, `Editor/widgets/cards/ReferenceCardView.h:64` | Low | S | Qt 앱에서 옆의 코드와 어긋난 주석이 여섯입니다. DeviceSelector는 `--diagnose`가 승격 없이 돈다고 적었는데 `DeviceSelector.pro:140`은 `requireAdministrator`입니다. `QtAppBootstrap.h`는 Qt 앱이 둘이라고 적었고(셋이 씁니다), `BenchRunner.h`는 짝 파일의 이름이 같다고 적었습니다(이미 있으면 번호를 붙입니다). 두 FileDialog 주석(Matrix, Minimal)은 자기가 붙은 전달 함수가 아닌 `fileIconProvider`의 일을 적었고, `ReferenceCardView.h:64`는 enum으로 바뀌기 전의 문자열을 나열합니다. `[보고]` | 고치거나 지웁니다 |
| TD-169 | NEW | 9 | `.github/scripts/Test-SourceSync.ps1:164`, `.github/workflows/build.yml:280`, `:386`, `.github/scripts/ReleaseAssets.psm1:56`, `Tests/EngineOrchestrationTests/DeviceTestReceiverTests.cpp:75-76` | Low | S | CI 스크립트와 테스트에서 어긋난 주석이 다섯입니다. 검사 스크립트는 `.filters`에 없는 항목이 "seventy"라고 적었는데 하위 감사가 세어 보니 67개입니다. `build.yml`의 두 주석은 Qt 앱을 둘로 적었고 그 단계는 셋을 빌드합니다. `ReleaseAssets.psm1:56`은 `SHA256SUMS.txt`를 `AutoInstaller.cpp`가 푼다고 적었는데 푸는 함수는 `AutoInstallerLogic.cpp:124`에 있습니다. `DeviceTestReceiverTests.cpp:75-76`은 없어진 "stop" 메시지를 Device Selector가 보낸다고 적었습니다. `[보고]`('seventy'는 직접 읽었습니다) | 수는 주석에서 빼거나 스크립트가 찍게 하고, 나머지는 고칩니다 |
| TD-170 | NEW | 9 | `Editor/widgets/ChannelFlow.h:10`, `Editor/widgets/FilterCommandCatalog.h:126`, `Editor/skins/ISkin.cpp:435`, `Editor/skins/Skins.cpp:17-18`, `DeviceSelector/main.cpp:428-429` | Low | S | Qt 앱의 주석 열두 개쯤이 코드가 아닌 편집의 내력을 적습니다("moved here from HeritageSkin", "until now it wrote no log at all" 같은 글입니다). 다른 예는 `Editor/main.cpp:398-407`, `Editor/FilterTable.cpp:692`, `Editor/widgets/CommandRowInfo.h:131`, `Editor/skins/SkinThemeData.h:99`, `Editor/helpers/PanelPreviewFeeder.cpp:29`입니다. 하위 감사가 정규식으로 찾은 약 43곳 가운데 읽어서 고른 수이고, 나머지는 동작의 까닭을 적은 주석이라 남겨 둘 것입니다. `[보고]` | 까닭은 남기고 내력은 지웁니다. 내력은 커밋 메시지에 있습니다 |
| TD-171 | NEW | 4 | `android/engine/CMakeLists.txt:289-340`, `:90-100`, `:139-141`, `docs/adr/0002-android-port.md:103-105`, `Tests/EngineOrchestrationTests/SpatialObjectTests.cpp`, `runtime/ipc/SendRingPosix.cpp` | Low | M | Android 쪽 테스트 목록은 EngineOrchestrationTests의 49개 파일 가운데 11개, HybridConvTests의 41개 가운데 33개를 담고, 나머지가 빠진 까닭은 목록에도 문서에도 없습니다. include로 보면 `SpatialObjectTests.cpp`(23건)와 `SpatialBeaconTests.cpp`(9건)는 Windows의 것을 쓰지 않는데, `spatial/*.cpp`와 `filters/SpatialObjects*`는 Android 엔진에 컴파일됩니다. 그 코드는 clang에서도 Linux에서도 테스트 없이 나갑니다. `runtime/ipc/SendRingPosix.cpp`는 어느 플랫폼에도 테스트가 없습니다. `SpatialCaptureFixture.h`가 Windows 밖에서 컴파일되는지는 확인하지 못했습니다. `[보고]` | 두 spatial 파일을 `ENGINE_ORCHESTRATION_TEST_SOURCES`에 더하고, 두 목록 위에 넣는 기준을 주석으로 적고, POSIX SendRing 왕복 테스트를 하나 더합니다 |
| TD-172 | NEW | 5 | `android/deps.lock:16-23`, `.github/simd-variants.psd1:236`, `:243`, `:307`, `android/qt.lock:11`, `android/scripts/stage-beta.sh:42`, `Editor/android.pri:73` | Low | S | 매니페스트의 핀을 베낀 값이 있고 견주는 검사가 없습니다. `android/deps.lock`의 `MUPARSERX_SHA256`과 `HIGHWAY_COMMIT`, `android/qt.lock`의 `QT_VERSION='6.12.0'`은 `simd-variants.psd1`의 값과 같아야 하는데, lock의 머리말은 둘을 함께 올리라고만 적었습니다. `.github/scripts` 아래 어느 스크립트도 `android/*.lock`을 읽지 않으므로 Windows 쪽만 올려도 양쪽 CI가 초록입니다. `stage-beta.sh:42`는 게시되는 `android-update.json`에 `"minSdk": 33`을 글자로 쓰는데, 이 값은 업데이트를 거르는 데 쓰이고 APK의 값과 이어져 있지 않습니다. `[보고]` | `Test-VariantSync.ps1`에 세 비교를 더하고(`prepare-matrix`에서 이미 돕니다), `stage-beta.sh`는 `check-apk.sh`가 이미 들여다보는 APK에서 minSdk를 가져옵니다 |
| TD-173 | NEW | 4 | `.github/scripts/Invoke-HeavyVstRealtime.ps1:84`, `.github/workflows/heavy-vst-realtime.yml:44-47`, `.github/scripts/Install-ScreamDriver.ps1`, `android/scripts/publish-beta.sh`, `android/scripts/release-version.sh` | Low | M | 어떤 테스트도 없는 스크립트가 있습니다. Pester 파일이 한 번도 가리키지 않는 `.ps1`이 열 개이고(`Invoke-HeavyVstRealtime.ps1` 865줄, `Diagnose-*`, `Save-*Snapshot`, `Hold-WasapiStream.ps1`, `tools/Diagnose-EqualizerAPO.ps1` 등) 모든 스크립트가 parse되는지 보는 테스트도 없습니다. 대부분 수동 dispatch 워크플로에서만 돌기 때문에, `ApoEndpointHarness.psm1`의 이름을 바꾸면 그 진단이 필요해진 날에야 드러납니다. heavy VST 워크플로의 PR 필터에는 자기 자신과 자기 스크립트만 있습니다. `android/scripts/*.sh` 열 개에는 테스트도 `bash -n`도 없고, prerelease를 만들고 지난 베타를 지우는 `publish-beta.sh`는 수동 베타 dispatch에서만 돕니다. `[보고]` | 추적되는 `.ps1`과 `.psm1`을 모두 parse하고 import한 module의 명령을 푸는 Pester 테스트 하나를 더합니다. heavy VST의 필터에 `ApoEndpointHarness.psm1`과 `simd-variants.psd1`을 넣고, `publish-beta.sh`에 dry-run을 두어 PR job에서 돌립니다 |
| TD-174 | NEW | 5 | `docs/EnvironmentVariables.md:3-5`, `:11-16`, `android/scripts/build-vst-audio.sh:23-27`, `android/runtime/build.py:623-624`, `android/scripts/build-host-deps.sh:23`, `.github/workflows/android.yml:270` | Low | S | `docs/EnvironmentVariables.md`는 스스로를 `EAPO_*`의 하나뿐인 목록이라고 하는데 그 검사는 C++과 PowerShell만 읽습니다. Android 스크립트의 스위치 열한 개(`EAPO_DEPS_FORCE`, `EAPO_BUILD_JOBS`, `EAPO_VST_AUDIO_SOURCE` 등)가 빠져 있습니다. `EAPO_BUILD_JOBS`는 규칙이 셋입니다. `build-vst-audio.sh`는 1부터 3만 받고 아니면 멈추고, `build.py`는 1부터 8을 받고, `build-host-deps.sh`는 `nproc`이 기본이며, CI는 runtime 단계에 4를 줍니다. CI의 값을 export한 개발자는 다음 스크립트에서 오류를 만납니다. `[보고]` | 문서에 Android 빌드 스크립트 절을 더하고 검사가 `android/scripts/*.sh`와 `android/runtime/*.py`도 읽게 합니다. 세 reader의 범위를 하나로 맞춥니다 |
| TD-175 | NEW | 5 | `.github/workflows/astra-review.yml:48`, `:84`, `:188`, `.github/workflows/astra-review-request.yml:28`, `.github/workflows/astra-review-tests.yml:26`, `.github/workflows/android.yml:259`, `:225-228` | Low | S | TD-69가 사라졌다고 적은 `ubuntu-latest`가 2026-12-12에 들어온 astra-review 워크플로 셋의 job 다섯에 다시 있습니다(다른 워크플로는 모두 `ubuntu-24.04`입니다). `android.yml`의 runtime job은 `gcc-mingw-w64-x86-64`, `bison`, `flex`를 버전 없이 `apt-get`으로 깝니다. mingw는 APK의 runtime에 실리는 Windows 실행 파일을 컴파일하고, :225-228의 주석은 컴파일러가 cache key에 없다고 적었습니다. cache에서 온 runtime과 새로 빌드한 runtime이 다른 컴파일러에서 나와도 기록이 남지 않습니다. `[보고]` | 다섯 job에 `ubuntu-24.04`를 적고, mingw의 버전을 runtime manifest나 cache key에 넣습니다 |
| TD-176 | NEW | 8 | `.github/workflows/publish-gallery.yml:21-23`, `:41-56` | Low | S | 이 워크플로는 workflow 단위로 `contents: write`이고 `${{ inputs.pattern }}`, `${{ inputs.prefix }}`, `${{ inputs.run_id }}`를 `run:` 스크립트에 그대로 끼워 넣습니다. 기본 branch 입력은 한 번 쓰고 만 `gallery-bm-review2`이고 이 워크플로를 언급하는 문서가 없습니다. 쓰기 권한이 있는 사람만 dispatch할 수 있어 권한 상승은 아니고, 따옴표나 `$(...)`가 든 입력이 쓰기 토큰 아래에서 실행되는 견고성 결함입니다. `[보고]` | 입력을 `env:`로 넘기고 권한을 job으로 내리고, 기본 branch를 빼거나 문서에 적습니다 |
| TD-177 | NEW | 4 | `Tests/AsioTests/AsioTests.cpp:178-224`, `Tests/AsioTests/ResamplingTests.cpp:35-67`, `Tests/IsolatedVstTests/PluginFolderTests.cpp:31`, `Tests/PluginFolderTests/PluginFolderTests.cpp:31` | Low | S | 한 스위트에 서로 다른 `struct Rig`가 둘입니다. 하나는 raw 포인터와 `unique_ptr<HostStub>`을 들고 초기화도 정리도 하지 않고, 다른 하나는 `HostStub`을 값으로 들고 `init`과 `openChannels`를 부르며 소멸자에서 멈추고 정리합니다. `new AsioWrapper(`는 네 파일에 13번 손으로 조립돼 있습니다. 파일 사이로 옮긴 테스트는 정리 방식이 다른 rig에 대고 컴파일됩니다. 두 `PluginFolderTests.cpp`는 같은 제품 소스 둘을 겹치지 않는 테스트로 다루면서 `TemporaryFolder`, `put`, `writeBytes`, `stage`를 각각 다시 선언합니다. `AsioTests.cpp`는 크기와 변경 빈도가 함께 높은 파일입니다. `[보고]` | `Tests/AsioSupport/`에 옵션을 명시하는 rig 헤더 하나를 두고, 두 plug-in folder 파일은 도우미 헤더 하나를 함께 씁니다(그러면 TD-124의 이동이 두 줄이 됩니다) |
| TD-178 | NEW | 9 | `README.md:225-272`, `:341-350`, `CONTRIBUTING.md:52-56`, `:174`, `CHANGELOG.md:15-17`, `Editor/Licenseheader.txt:1-3`, `docs/adr/0002-android-port.md:1`, `docs/adr/0002-machine-wide-registrations-into-per-user-install.md:1` | Low | S | 문서에서 저장소와 어긋난 자리입니다. README의 기능 절에는 CHANGELOG에 기록된 CPU 관리 옵션(#638), ASIO loopback 채널(#664), ASIO buffer 크기(#666), 입력 buffering(#667)이 없습니다. 테스트 절은 `TestChildApo`, `SpatialProbe`, Android와 Linux 스위트를 빼놓았습니다. 두 CHANGELOG에는 Android라는 말이 없고 #611(호스트의 편집 pipe)의 항목도 없습니다. `CONTRIBUTING.md:174`는 소스를 ASCII로 쓰라고 하는데 추적되는 `.cpp`와 `.h` 54개에 ASCII 밖의 글자가 있고 45개는 UTF-8 BOM으로 시작합니다(빌드는 `/utf-8`입니다). `Editor/Licenseheader.txt`는 고쳐진 `EqualizerAPO.licenseheader`와 달리 옛 머리말을 찍습니다. ADR 둘이 0002 번호를 함께 써서 'ADR 0002'라는 인용이 둘을 가리킵니다. `[보고]` | 네 기능과 빠진 테스트 프로젝트를 두 README에 더합니다. ASCII 규칙은 실제(UTF-8)에 맞추고 header template을 고칩니다. Android를 CHANGELOG에 적을지와 ADR의 번호는 질문 4와 9에 적었습니다 |
| TD-179 | NEW | 4 | `devices/DeviceTestRun.cpp:107-111`, `:120-125`, `:155-161`, `:170-177`, `:210-214`, `Tests/EngineOrchestrationTests/DeviceTestRunTests.cpp` | Low | S | TD-91로 테스트 안에 들어온 `devicetest::Run::execute`(한 함수 273줄)의 분기 넷에 테스트가 없습니다(`ChannelBroken`, `ClientFailures`, `Unreachable`, `CleanupFailed`). 넷 다 설치 확인이 사용자에게 실패를 알리는 자리입니다. `[보고]` | 주입된 가짜들로 네 분기를 각각 지나는 테스트를 DeviceTestRunTests에 더합니다 |

---

## 기준 이후 해결된 것

기준의 61건 가운데 46건이 지금 코드에는 해당하지 않습니다. 줄 번호는 하위 감사가 보고한 것이고, 주 감사자는 TD-16, TD-69, TD-72, TD-83, TD-96, TD-116의 자리를 직접 읽었습니다. 근거로 든 C++ 테스트는 이번에 통과한 스위트에 들어 있고, Pester 테스트는 돌리지 않았습니다.

- **TD-11:** GraphicEQ는 ±200 dB 밖의 gain을 줄 오류로 거절하고, IIR은 상태가 1e30을 넘으면 블록과 상태를 버립니다(`filters/GraphicEQCommand.cpp:74-88`, `filters/IIRFilter.cpp:136-158`, `ConfigLoadTests.cpp:615`, `:667`). IIR은 블록 끝의 상태만 봅니다. 기준의 두 재현은 다시 돌리지 않았습니다.
- **TD-16:** 코드는 그대로이고 `docs/adr/0002-machine-wide-registrations-into-per-user-install.md`(채택, 2026-12-02)가 '그대로 둔다'를 골라 세 등록과 ASIO 항목, 그 결과, 다시 열 조건을 적었습니다.
- **TD-29:** AudioRegressionTests가 `Invoke-TestExecutable`의 15분 기한 아래에서 돌고 테스트 머리 뒤에 stdout을 flush합니다(`.github/scripts/Invoke-AudioRegression.ps1:24-27`, `:72-76`, `AudioRegressionTests.cpp:764-767`).
- **TD-47:** 설치 폴더는 `installedDirectory(registry)` 하나가 읽고, 호출자마다 실패 처리가 다른 까닭이 주석에 있습니다(`services/registry/RegistryPaths.h:49-62`).
- **TD-55:** 회차마다 `DeviceTestPipePublishedAt`을 이름보다 먼저 쓰고, APO는 10분 넘게 어긋난 stamp의 이름을 무시합니다(`devices/DeviceTestWire.h:32-39`, `EqualizerAPO/EqualizerAPO.cpp:199-213`).
- **TD-57:** 채널 buffer를 한 번 할당해 2^18 샘플 chunk로 제자리에서 풉니다(`filters/IrCache.cpp:378-412`).
- **TD-62:** `initializeInstance`가 첫 인스턴스와 뒤 인스턴스를 같은 결과로 다룹니다(`filters/VSTPluginFilter.cpp:228-249`, `Vst3HostTests.cpp:466`).
- **TD-69:** Pester 해시가 다르면 던지고 arm 갈래는 `windows-11-vs2026-arm`을 씁니다(`.github/workflows/build.yml:971-973`, `New-BuildMatrix.ps1:49`). py7zr을 버전으로만 고정한 까닭은 그 자리에 적혔습니다(`.github/scripts/Provisioning.psm1:806-811`). 다시 나타난 `ubuntu-latest`는 새 워크플로의 것이라 TD-175로 적었습니다.
- **TD-72:** `Common.vcxproj`와 그 `.filters`가 같은 소스 405개를 담고, 설치 소스 목록 셋도 검사에 들어갔습니다. 프로젝트에서 `.filters`로 가는 방향을 보지 않는 것은 스크립트에 결정으로 적혔습니다(`.github/scripts/Test-SourceSync.ps1:160-165`). 그 주석의 수는 TD-169에 적었습니다.
- **TD-76:** 세 문서가 고쳐졌습니다(`docs/ArchitectureRoadmap.md:114`, `docs/RuntimeDispatchEpic.md:35`, `docs/ErrorHandlingPolicy.md:76-80`).
- **TD-77:** 지목한 주석 일곱이 모두 코드와 맞습니다(`.github/workflows/build.yml:168`, `platform/windows/NamedPipeSecurity.h:38-40`, `engine/FilterEngine.Configuration.cpp:374-376`, `Directory.Build.props:5`).
- **TD-81:** `containerOf`가 32비트 그릇을 모두 `ASIOSTInt32LSB`로 알리고 유효 비트 수는 장치 형식에만 남깁니다(`asio/WasapiExclusiveTarget.cpp:58-65`, `:95-109`, `AsioTests.cpp:1234-1279`). 실제 장치로는 확인하지 못했습니다.
- **TD-82:** `addFilters`가 `FilterSetupFailure`를 던지고 줄 loop가 다시 던져 load가 되돌아갑니다(`engine/FilterEngine.Configuration.cpp:508-511`, `:572-593`, `ConfigLoadTests.cpp:756`). 다른 종류의 예외는 TD-129에 적었습니다.
- **TD-83:** 파일 없음과 경로 없음이 아닌 열기 오류는 던져서 돌던 설정을 유지합니다(`engine/FilterEngine.Configuration.cpp:315-324`, `EngineLifecycleTests.cpp:744`, `:767`). 열린 뒤의 읽기 실패는 TD-129에 적었습니다.
- **TD-84:** `initialize()`가 게시 권한을 50 ms 단위로 시도하고, 시간이 지나면 `loadMutex`를 잡아 채널을 seed 설정으로 초기화합니다(`engine/FilterEngine.cpp:220-246`, `EngineLifecycleTests.cpp:327`, `:403`).
- **TD-85:** `setParamNormalized`가 다시 null 검사 아래에 있습니다(`vst/VST3Instance.State.cpp:204-205`, `Vst3HostTests.cpp:2416`).
- **TD-86:** 테스트가 거부 뒤에도 폴더를 나열할 수 있으면 `harness.skip`을 부르고, `Invoke-TestSuites`는 스위트를 모두 돌린 뒤 한 번 던집니다(`ConfigImportTests.cpp:315-330`, `.github/scripts/TestExecution.psm1:86-119`). 이번 실행에서 실제로 건너뛰었고, 그 비용은 TD-127에 적었습니다.
- **TD-87:** 워크플로 토큰이 `contents: read`이고 audit job의 checkout은 `persist-credentials: false`입니다. 이슈와 태그는 세션이 없는 job이 씁니다(`.github/workflows/biweekly-audit.yml:82-84`, `:304-309`, `:677-695`). CLI와 플러그인을 고정하지 않는 것은 메인테이너의 결정으로 적혔습니다(`:336-340`).
- **TD-88:** `helperLaunch`가 셸이 있으면 승격 여부와 무관하게 셸 토큰을 고릅니다(`services/shell/UnelevatedLaunch.h:28-35`, `AsioTests.cpp:568-583`). 남은 죽은 분기는 TD-154에 적었습니다.
- **TD-89:** 수신 서버가 대기 인스턴스 둘을 두고 연결마다 하나를 더합니다. 실패한 읽기와 빈 읽기는 세고 넘어갑니다(`devices/DeviceTestReceiver.cpp:148-171`, `:203-225`). audiodg 아래에서는 돌리지 못했습니다.
- **TD-91:** 실행 순서가 Common의 `devicetest::Run::execute`가 됐고 테스트 22건이 다룹니다(`devices/DeviceTestRun.cpp:25-297`, `DeviceTestRunTests.cpp:145-379`). 테스트가 없는 분기는 TD-179에 적었습니다.
- **TD-92:** `requestStop()`이 새 보호 구간을 막고, 구간이 도는 동안에는 한도 없이 기다립니다(`DeviceSelector/DeviceTestDialog.cpp:658-678`, `devices/DeviceTestRun.h:114-130`).
- **TD-93:** 장치 레이트를 한 번 읽어 frame 수와 `fillFormat`에 함께 씁니다(`asio/AsioWrapper.cpp:1156-1167`, `:1218-1224`, `ResamplingTests.cpp:967`).
- **TD-94:** 레이트 규칙이 `rateplan::`에 모였고 `processBlock` 하나와 `silenceWhileStale` 하나가 두 길을 맡습니다(#569, `asio/RatePlan.cpp:17-81`, `asio/AsioWrapper.cpp:648-677`).
- **TD-95:** 두 행이 `readAndOverlayOptions`로 기존 기록을 먼저 읽습니다(`devices/AsioEntryWriter.h:27-48`, `DeviceRecordTests.cpp:283`, `:862`).
- **TD-96:** `--linger`는 숫자만 받고 범위로 자르며 거절한 인자를 로그에 적습니다(`asio/HostLaunch.cpp:26-71`, `DaemonTests.cpp:865`). ring 머리의 `mode`와 `deadlineUs`를 읽지 않는 것은 진단용이라는 까닭과 함께 그 자리에 적혔습니다(`asio/StreamProcessor.h:53-55`).
- **TD-97:** float 진입점이 double plane이 없으면 출력을 건드리지 않고 블록을 거절합니다(`vst/VSTPluginInstance.cpp:206-216`, `VstHostTests.cpp:516`).
- **TD-98:** IR 실패, 팩토리 예외, 실패한 load의 위치가 모두 trace에 닿습니다(`filters/IrCache.cpp:161-168`, `engine/FilterEngine.Configuration.cpp:512-522`, `ConfigLoadTests.cpp:548`, `:572`, `:790`).
- **TD-99:** `tryAttach()`가 try/catch 안에 있어 실패하면 받기만 끕니다(`filters/SendFilterFactory.cpp:102-124`, `EngineLifecycleTests.cpp:785`).
- **TD-100:** `lockWithBase`가 기반 잠금이 실패하면 자식을 풉니다(`EqualizerAPO/ChildApo.h:44-54`, `ChildApoTests.cpp:631`).
- **TD-101:** 내보내기가 `text::writeTextFile`로 쓰고 짧은 쓰기와 닫기 실패에서 던집니다(`services/registry/WindowsRegistry.cpp:583-601`, `text/TextFile.cpp:81-94`).
- **TD-102:** `load()`와 분석이 `DocumentPaths::sameFile`을 함께 씁니다(`Editor/MainWindowParts/OpenDocument.cpp:129-141`, `MainWindowStateTests.cpp:572-592`).
- **TD-103:** `EditorGateArguments::isCheckRun` 하나가 네 자리의 규칙입니다(`Editor/EditorGateArguments.cpp:9-22`, `InfrastructureTests.cpp:44-59`).
- **TD-105:** `AnalysisGraphState::hasReading`을 위젯이 채우고 다섯 스킨이 읽습니다(`Editor/skins/ISkin.h:189`, `Editor/widgets/EqGraphView.cpp:344`).
- **TD-106:** `kStopMessage`와 그 분기가 없어졌고 인자의 기본값도 없습니다(`devices/DeviceTestReceiver.cpp:216-221`, `DeviceTestReceiverTests.cpp:77-90`).
- **TD-107:** `initialize`가 기본값 없는 `RequiredEngineHost`를 받고 Benchmark와 VoicemeeterClient가 자기 값을 넘깁니다(`engine/FilterEngine.h:52-78`, `Benchmark/Benchmark.cpp:224`, `VoicemeeterClient/VoicemeeterClient.cpp:374`). Android 세션의 값은 TD-153에 적었습니다.
- **TD-109:** 세 스크립트에 `#requires -Version 7.0`이 붙었고 `CLAUDE.md`가 PowerShell 7을 적었습니다(`.github/scripts/Build-Solution.ps1:5`, `setup-build.ps1:35`). 같은 증상의 다른 스크립트는 TD-125에 적었습니다.
- **TD-110:** 재사용 판정의 감시 목록에 `Directory.Build.props`, `BuildModel.psm1`, `Build-Solution.ps1`이 들어갔습니다(`.github/scripts/Get-PreviousInstallerAsset.ps1:33-48`).
- **TD-111:** VST3 플러그인에 SDLCheck가 붙었고 `Test-VariantSync.ps1`이 CFG나 SDL이 없는 Release 프로젝트를 실패시킵니다. CET는 메인테이너의 답대로 DeviceSelector에 켜졌습니다(#584, `.github/scripts/Test-VariantSync.ps1:162-190`, `DeviceSelector/DeviceSelector.pro:141-149`).
- **TD-112:** 기준이 든 다섯 곳이 모두 고쳐졌습니다(`CLAUDE.md:28`, `:45`, `:60`, `README.md:325-326`). 그 뒤에 생긴 어긋남은 TD-125에 적었습니다.
- **TD-113:** 두 안내서가 LF를 적고 `.gitattributes`가 소스 확장자 넷을 `text`로 둡니다. header template도 고쳐졌습니다(`CONTRIBUTING.md:174-178`, `.gitattributes:6-13`, `EqualizerAPO.licenseheader:2-7`).
- **TD-114:** reverb 내려받기를 `HEAVY_REVERB_SHA256`과 견주고, 제3자 프로그램을 띄우기 전에 비밀을 환경에서 뺍니다(`.github/scripts/Invoke-HeavyVstRealtime.ps1:370-383`, `.github/scripts/ApoEndpointHarness.psm1:136-164`). 그 비밀이 비어 있으면 알림만 찍고 계속 갑니다(질문 10).
- **TD-115:** `services/`가 devices, asio, engine, filters, vst를, `vst/`가 filters, engine, devices를 include하지 않고 Pester 규칙이 막습니다(`.github/scripts/Tests/IncludeLayers.Tests.ps1:18-25`).
- **TD-116:** 대기열이 Device와 File 둘이 됐고 종료는 장치 쪽만 기다립니다. File 쪽 worker가 하나인 것은 헤더에 적혔습니다(`Editor/helpers/BackgroundProbe.h:15-17`, `InfrastructureTests.cpp:62-104`). 같은 종류의 새 자리는 TD-162에 적었습니다.
- **TD-117:** `removeOldDownloads`가 시작할 때 24시간 넘은 자기 폴더를 지웁니다(`Installer/AutoInstallerLogic.cpp:349-420`, `AutoInstallerLogicTests.cpp:378-445`).
- **TD-118:** `ReferenceCardState::kind`가 `enum class ReferenceCardKind`입니다(`Editor/widgets/cards/ReferenceCardView.h:46-54`). 옛 문자열을 적은 주석은 TD-168에 적었습니다.

---

## 고칠 것이 다섯뿐이라면

### 1. TD-90, TD-119, TD-32: 플러그인을 띄우는 호출을 가드 안으로

세 발견은 원인이 같습니다. 인스턴스를 띄우는 순서(초기화, 협상, 준비, 복원)를 호출자가 각자 적고, 그 가운데 어느 호출을 SEH로 감쌀지도 호출자가 정합니다. `ARCHITECTURE_AUDIT.md`의 C1은 그 순서와 가드를 한 module로 옮기자는 제안이고, 아래는 그 전에 따로 넣을 수 있는 크기의 수정입니다.

VST3의 초기화는 플러그인을 부르는 줄마다 가드를 씌웁니다. lambda 안에 소멸자가 있는 지역 변수를 두지 않으면, 결함이 났을 때 플러그인의 frame만 걷힙니다.

```cpp
// vst/VST3Instance.cpp
 bool VST3Instance::initializeImpl()
 {
     ...
     IComponent* rawComponent = NULL;
-    const tresult componentResult = library->getFactory()->createInstance(
-        componentId, componentIid, (void**)&rawComponent);
+    tresult componentResult = kResultFalse;
+    // TECH_DEBT_AUDIT TD-90: the lambda holds no destructible locals, so a
+    // fault unwinds only the plug-in's own frames.
+    if (!pluginCallGuarded([&] {
+            componentResult = library->getFactory()->createInstance(
+                componentId, componentIid, (void**)&rawComponent);
+        }))
+        return failedByFault(L"createInstance");
     vst3Component = IPtr<IComponent>::adopt(rawComponent);
     ...
-    if (vst3Component->initialize(static_cast<IHostApplication*>(vst3HostContext.get())) != kResultOk)
+    tresult initialized = kResultFalse;
+    if (!pluginCallGuarded([&] {
+            initialized = vst3Component->initialize(static_cast<IHostApplication*>(vst3HostContext.get()));
+        }))
+        return failedByFault(L"IComponent::initialize");
+    if (initialized != kResultOk)
```

`failedByFault`는 `InitializationFailure::StructuredException`을 기록하고 로그를 남긴 뒤, 결함을 낸 플러그인의 포인터를 `release` 없이 떼어 냅니다. 소멸자가 그 플러그인을 다시 부르지 않게 하려는 것입니다. 같은 처리를 컨트롤러의 `initialize`, `VSTPluginLibrary`의 `InitDll`과 `GetPluginFactory`, `negotiate`에 넣습니다. 그러면 `filters/VSTPluginFilter.cpp:234-235`의 통과 분기가 VST3에서도 닿습니다.

편집 서버는 순서를 바로잡고 세션의 플러그인 호출을 모두 같은 가드에 넣습니다.

```cpp
// asio/HostEditServer.cpp (serveSession)
+    // TECH_DEBT_AUDIT TD-119: a fault in the plug-in answers PluginFailed and
+    // drops the instance; it must not end the host that also carries audio.
+    const auto guarded = [&](const wchar_t* step, const auto& call) {
+        const PluginCallResult result = pluginCallGuarded(call);
+        if (!result)
+            LogFStatic(L"VST edit host: %s raised 0x%08lX in %s",
+                libraryName.c_str(), result.exceptionCode, step);
+        return static_cast<bool>(result);
+    };
     ...
-    const auto restored = candidate->writeToEffect(candidateCommand.chunkData, candidateCommand.paramMap);
-    if (!restored) { ...PluginFailed... }
-    if (!candidate->prepareForProcessing(static_cast<float>(request->sampleRate), editBlockFrames,
-        VSTPluginInstance::InputWidth::Float)) { ...PluginFailed... }
+    // Prepare, then restore: the order vst::openPanel and the engine filter use (TD-32).
+    bool prepared = false;
+    if (!guarded(L"prepare", [&] {
+            prepared = candidate->prepareForProcessing(static_cast<float>(request->sampleRate),
+                editBlockFrames, VSTPluginInstance::InputWidth::Float);
+        }) || !prepared) { ...PluginFailed... }
+    bool restored = false;
+    if (!guarded(L"restore", [&] {
+            restored = static_cast<bool>(candidate->writeToEffect(
+                candidateCommand.chunkData, candidateCommand.paramMap));
+        }) || !restored) { ...PluginFailed... }
```

테스트는 이번 감사가 잠깐 넣었던 확인과 같은 모양입니다. 정상 fixture를 열어 상태를 읽고, 그 상태로 `FaultState.vst3`를 엽니다. 지금은 프로세스가 `0xC0000005`로 끝나고, 고친 뒤에는 `PluginFailed` 답이 오며 같은 서버에 대한 다음 Open도 답을 받아야 합니다. 엔진 쪽은 fixture에 `FaultInitialize.vst3` 모드를 더해 `testEngineFaultContainment`가 초기화 결함도 다루게 합니다.

### 2. TD-120: chip 선택자의 상태 조건 되돌리기

#655의 치환이 `:!`로 시작하는 상태를 Dither 쪽에서 떼어 냈습니다. 원래 선택자는 그 커밋의 diff에 그대로 있으므로, Dither 쪽을 되돌리고 SpatialChip 쪽에 같은 조상과 상태를 붙이면 됩니다.

```css
/* Editor/skins/studio/qss/studio_dark.qss */
-QToolButton#DitherChip, QToolButton#SpatialChip:!checked:hover:enabled,
+QToolButton#DitherChip:!checked:hover:enabled, QToolButton#SpatialChip:!checked:hover:enabled,
-QToolButton#DitherChip, QToolButton#SpatialChip:!checked:pressed:hover:enabled,
+QToolButton#DitherChip:!checked:pressed:hover:enabled, QToolButton#SpatialChip:!checked:pressed:hover:enabled,
-QFrame#FilterCardRow QToolButton#DitherChip, QToolButton#SpatialChip,
+QFrame#FilterCardRow QToolButton#DitherChip, QFrame#FilterCardRow QToolButton#SpatialChip,
-QFrame#FilterCardRow QToolButton#DitherChip:focus, QToolButton#SpatialChip:focus,
+QFrame#FilterCardRow QToolButton#DitherChip:focus, QFrame#FilterCardRow QToolButton#SpatialChip:focus,
-QFrame#FilterCardRow QToolButton#DitherChip:enabled, QToolButton#SpatialChip:enabled:!hover:!pressed:!checked:!focus,
+QFrame#FilterCardRow QToolButton#DitherChip:enabled:!hover:!pressed:!checked:!focus, QFrame#FilterCardRow QToolButton#SpatialChip:enabled:!hover:!pressed:!checked:!focus,
```

같은 수정을 나머지 아홉 sheet에 합니다(상태 조건이 빠진 선택자 11개, 조상이 빠진 선택자 23개). 다시 생기지 않게 하는 검사는 둘입니다. EditorLogicTests가 열 sheet를 읽어, 두 chip을 함께 든 쉼표 묶음에서 양쪽의 조상과 상태 조건이 같은지 봅니다. gallery는 Dither 장면에서 고른 chip과 고르지 않은 chip의 가운데 픽셀을 견줘 채움이 다른지 봅니다. 지금 gallery는 이 결함이 있는 채로 통과하므로, 뒤의 검사는 수정 전에 실패하는지부터 확인해야 합니다. C2처럼 chip 줄과 선택자 손잡이를 한 module로 모으면 넷째 카드가 들어올 때 sheet를 다시 복사하지 않아도 됩니다.

### 3. TD-121: processor floor mutex에 설명자 주기

```cpp
// services/power/ProcessorFloor.cpp
-ownership.reset(CreateMutexW(nullptr, FALSE, L"Global\\EqualizerAPO-XT.ProcessorFloor"));
+// TECH_DEBT_AUDIT TD-121: the hosts run under different accounts (audiodg as
+// LOCAL SERVICE, the ASIO host and the Voicemeeter client as the user). The
+// default DACL would admit only the account that created the mutex.
+// 0x00100001 = SYNCHRONIZE | MUTEX_MODIFY_STATE.
+static const wchar_t kOwnershipSddl[] =
+    L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;0x00100001;;;AU)";
+PSECURITY_DESCRIPTOR raw = nullptr;
+ConvertStringSecurityDescriptorToSecurityDescriptorW(kOwnershipSddl, SDDL_REVISION_1, &raw, nullptr);
+winutil::UniqueLocalPtr<void> descriptor(raw);
+SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor.get(), FALSE};
+ownership.reset(CreateMutexW(descriptor ? &attributes : nullptr, FALSE, kOwnershipName));
+if (!ownership && GetLastError() == ERROR_ACCESS_DENIED)
+    ownership.reset(OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, kOwnershipName));
```

접근 거부로 열지 못했을 때는 "the ownership mutex is unavailable"과 구분되는 문구를 적습니다. 옛 판의 프로세스가 기본 DACL로 먼저 만든 mutex는 그 프로세스가 끝날 때까지 남으므로, `OpenMutexW`도 거부되는 동안은 고장이 아닌 '다른 계정이 쥐고 있음'으로 다룹니다. 테스트는 beacon의 테스트(`EngineBeaconTests.cpp:84`)처럼 만든 객체의 DACL을 읽어 AU에게 두 권한이 있는지 봅니다. 계정 둘로 도는 확인은 CI에서 하기 어렵고, audiodg와 ASIO 호스트를 함께 띄운 PC에서 로그 한 번으로 볼 수 있습니다. 어느 계정이 이 설정의 주인이어야 하는지는 질문 2에 적었습니다.

### 4. TD-122: 녹음 장치가 사라진 것을 장치 결과로 알리기

```cpp
// asio/WasapiExclusiveTarget.cpp (drainCapture)
-while (SUCCEEDED(port.endpoint->getNextPacketSize(&packet)) && packet > 0)
+for (;;)
 {
+    const HRESULT sized = port.endpoint->getNextPacketSize(&packet);
+    if (FAILED(sized))
+    {
+        // TECH_DEBT_AUDIT TD-122: a recorder that went away fails here first.
+        noteDeviceResult(sized);
+        break;
+    }
+    if (packet == 0)
+        break;
     BYTE* data = nullptr;
```

이렇게 하면 :1952의 `deviceResult_ == AUDCLNT_E_DEVICE_INVALIDATED` 검사가 주석이 말한 대로 작동합니다. 테스트는 `FakeEndpointClient`에 `getNextPacketSize`의 실패를 넣을 수 있게 하고, 두 장치 스트림에서 그 실패 뒤에 오류 문구가 서고 스트림 loop가 끝나는지 봅니다.

### 5. TD-123: SpatialObjects가 만든 채널을 Editor가 알게 하기

```cpp
// Editor/widgets/ChannelFlow.cpp
     else if (keyword == L"NewChannel")
     {
         ...
     }
+    else if (keyword == L"SpatialObjects")
+    {
+        // The engine adds every speaker of the layout as a channel
+        // (SpatialObjectsFilter::initialize returns the layout's names).
+        SpatialObjectsCommand cmd;
+        std::wstring error;
+        if (SpatialObjectsCommand::parse(keyword, line.parameters, cmd, &error))
+            for (const auto& speaker : cmd.speakers)
+                ChannelLayout::declare(state.names, speaker.name);
+    }
```

선택을 함께 늘릴지는 엔진의 `SpatialObjectsFilter::getSelectChannels()`에 맞춥니다(이번에 그 값을 확인하지 못했습니다). ChannelFlowTests에는 스테레오 장치에 `SpatialObjects: Layout 7.1.4`를 둔 뒤 `namesInScope`에 SL과 SR이 있는지 보는 테스트를 더합니다. TD-163의 skin 사다리와 종류 문자열도 같은 카드가 들어오면서 빠뜨린 자리이므로 함께 보면 좋습니다.

---

## 빨리 고칠 수 있는 것

공수가 S이고 심각도가 Medium 이상인 것입니다.

- [ ] **TD-120:** Dither 선택자 11개의 상태 조건을 되돌리고 선택자 23개의 SpatialChip 쪽에 `QFrame#FilterCardRow`를 붙입니다.
- [ ] **TD-121:** processor floor mutex를 명시한 보안 설명자로 만들고 접근 거부를 따로 적습니다.
- [ ] **TD-122:** `drainCapture`가 `getNextPacketSize`의 실패를 `noteDeviceResult`에 넘기게 합니다.
- [ ] **TD-123:** `ChannelFlow`에 SpatialObjects 분기와 테스트 한 건을 더합니다.
- [ ] **TD-124:** `android.yml`의 실행 단계에 `QuantumAdapterTests`를 더하고, fixture가 필요 없는 테스트 둘을 host의 `PluginFolderTests`로 옮깁니다.
- [ ] **TD-125:** `CLAUDE.md`에 Android 항목을 더하고 어긋난 세 문장을 고치며, `Invoke-MemcheckTests.ps1`에 `#requires -Version 7.0`을 답니다.
- [ ] **TD-127:** 건너뛰기를 모두 `harness.skip`으로 보내고 `Invoke-TestSuites`가 그 목록을 job summary에 적게 합니다.

---

## 나빠 보이지만 괜찮은 것

기준의 19개 항목 가운데 기준이 새로 적은 다섯은 근거 자리를 다시 확인했고 모두 성립합니다(`devices/DeviceChange.h:39-41`의 주석, `Editor/import/LegacyMigration.h:77`의 수동 확인 기록, `DeviceSelector/ScreenshotHarness.cpp:76`, `filters/MultiConvolutionFilter.cpp:196`, `EngineLifecycleTests.cpp:403`의 테스트). 그보다 앞선 14개는 이번에 다시 보지 못했습니다.

이번에 새로 적는 항목은 아홉입니다. 첫 항목은 주 감사자가 실행으로 확인했고, 나머지는 하위 감사가 근거 자리와 함께 보고한 것입니다.

- **Windows에서 돌린 cppcheck가 `android/winehost/launcher.c:31-40`에 `shiftTooManyBits` 열 건을 냅니다.** `unsigned long` 값을 56비트까지 미는 코드라 32비트 값의 넘침으로 보이지만, 바로 그 매크로(:25)가 aarch64 inline asm(`.inst`, `x0`)이어서 이 파일은 `unsigned long`이 64비트인 곳에서만 컴파일됩니다. CI의 cppcheck는 Linux에서 돌고, 같은 자료 모델(`--platform=unix64`)로 돌리면 0건입니다.
- **플러그인이 `process`에서 죽은 것을 한참 뒤 `cleanup()`에서야 로그에 적습니다**(`filters/VSTPluginFilter.cpp:571-582`). 그 자리의 주석은 로그가 오디오 스레드에서 파일을 열고 플러그인이 방금 결함을 낸 CRT 상태에 다시 들어가기 때문이라고 적었고, `testEngineFaultContainment`가 늦춘 보고를 확인합니다.
- **캡처 ring 여덟 개(각 1 MiB)를 풀지 않고 module을 고정해 둡니다**(`EqualizerAPO/SpatialObjectTap.cpp:136-138`, `:151`). 복구한 뒤에도 스레드가 detour 주소를 쥐고 있을 수 있고 loader lock 아래에서는 파괴하면 안 된다는 까닭이 그 자리에 적혀 있습니다.
- **beacon의 reader가 poll마다 file mapping을 다시 엽니다**(`runtime/ipc/SpatialBeacon.cpp:245-275`). 오디오 프로세스가 끝난 뒤에 옛 section이 살아남지 않게 하려는 것이라고 :247에 적혀 있습니다. 그 결과로 생기는 Editor 쪽 비용은 TD-166에 따로 적었습니다.
- **`rebridge`가 스트림 스레드에서 다시 할당하고 엔드포인트를 다시 엽니다**(`asio/WasapiExclusiveTarget.cpp:1760-1787`). :1756-1759의 주석이 스트림을 멈춘 채 주기 사이에 한 번 하는 보정 단계라고 적었습니다.
- **`rateplan::needsBridge`를 `openBuffers`에서 서로 다른 둘째 인자로 두 번 부릅니다**(`asio/AsioWrapper.cpp:1162`, `:1230`). :1218의 주석(TD-93)대로 `fillFormat`이 같은 장치 레이트를 `format_.sampleRate`에 넣으므로 두 답은 다를 수 없습니다.
- **phone 미리보기가 gallery harness의 도우미를 따로 갖고 있습니다**(`Editor/preview/PhoneShots.cpp:256-281`, `Editor/preview/PhoneTouchCheck.cpp:59-72`). `Editor/posix.pri:5-6`이 POSIX 빌드에서 `gallery/`를 빼고 `Editor/linuxhost.pri:8-9`가 preview를 거기에만 넣으므로, gallery의 harness를 그대로 링크할 수 없습니다.
- **`writable()`이 전원 설정을 실제로 써 보고 scheme을 다시 활성화합니다**(`services/power/ProcessorPowerPolicy.cpp:134-139`). 이미 든 값을 그대로 쓰는 것이고, 다시 활성화해야 하는 까닭은 `ProcessorPowerPolicy.h:26-29`에 적혀 있습니다.
- **astra-review의 publish job이 PR 이벤트에서 `contents: write`와 `pull-requests: write`를 갖습니다**(`.github/workflows/astra-review.yml:190-197`). 워크플로의 기본 권한은 `permissions: {}`이고, 이 job은 main의 코드만 돌리며 PR의 head는 `persist-credentials: false`로 자료로만 checkout합니다. `pull_request_target`을 쓰는 워크플로는 없습니다.

무음 기준이 `EqualizerAPO/ApoFormat.h:70`(1e-10)과 `runtime/ipc/TailBeacon.h:57`(1e-6)에 따로 있는 것은 같은 값의 사본이 아닙니다. 앞의 것은 드라이버에 `BUFFER_SILENT`를 알릴지를, 뒤의 것은 tail이 다 꺼졌는지를 정합니다. 실제 사본은 Dither 쪽 하나이고 TD-147에 적었습니다.

---

## 메인테이너에게 묻는 것

기준의 질문 12개는 모두 답이 났습니다. 질문 1(TD-16)은 `docs/adr/0002-machine-wide-registrations-into-per-user-install.md`가, 질문 2부터 6은 #568과 #569의 코드가, 질문 7, 8, 10, 11은 #584가 답했습니다. 질문 9는 Send 카드가 `RoutingViewScroll`을 쓰게 되어(`Editor/widgets/cards/SendCardEditor.cpp:614`) 더는 해당하지 않습니다. 새 질문은 아래와 같습니다.

1. **TD-130:** Windows의 엔진 호스트가 `.edit` pipe를 들어야 합니까? 지금 클라이언트는 Android의 relay와 테스트뿐입니다. Wine 아래에서만 켜도 되는지, 그리고 호스트보다 무결성이 낮은 클라이언트를 거절해도 되는지 묻습니다.
2. **TD-121:** processor floor는 어느 계정의 호스트가 맡아야 합니까? audiodg(LOCAL SERVICE)가 전원 설정을 바꿀 수 있는 환경이 있는지, 없다면 audiodg가 mutex를 만들지 않게 하는 쪽이 맞는지 판단이 필요합니다.
3. **`EngineBeacon`의 SDDL:** `runtime/ipc/EngineBeacon.cpp:26`의 설명자에는 owner(`OW`) 항목이 없고 `TailBeacon.cpp:29`와 `SpatialBeacon.cpp:67`에는 있습니다. 의도한 차이입니까? `ARCHITECTURE_AUDIT.md`의 C7이 셋을 한 module로 모을 때 어느 쪽을 따를지가 여기에 달려 있습니다.
4. **Android의 범위(TD-125, TD-178):** `CONTRIBUTING.md:52-56`은 프로젝트의 범위를 Windows의 시스템 전체 오디오 처리로 적고, `README.md:176-223`은 베타 APK를 내는 Android 포트를 적습니다. 외부 기여자와 에이전트는 어느 쪽을 따라야 합니까? `CLAUDE.md`가 Android를 다뤄야 하는지, Android 베타의 변경을 네 파일 규칙대로 CHANGELOG에 적는지도 함께 묻습니다.
5. **TD-145의 공용 표:** `spatial/`의 파일은 GPL-3.0-or-later이고 `runtime/ipc/SpatialBeacon.*`과 `Editor/widgets/SpatialFieldView.cpp`는 GPL-2.0-or-later입니다. 세 곳이 함께 읽을 bit 표와 좌표 변환을 어느 폴더에, 어느 라이선스로 둘 수 있습니까?
6. **TD-48:** `docs/ArchitectureRoadmap.md:206-211`의 codec 모양은 새 codec에 강제하는 규칙입니까? 그 뒤에 들어온 Dither와 SpatialObjects가 따르지 않았습니다.
7. **TD-78:** 릴리스가 실패했을 때 CHANGELOG의 절을 손으로 바로잡는 지금 방식을 받아들이고 닫습니까, 절과 태그를 견주는 검사를 더합니까?
8. **설정 파일의 읽기 실패(TD-129):** `engine/ConfigurationFileReader.h:30`은 읽기 실패를 "failed-stream behavior"로 남겨 둔다고 적었습니다. 루트 파일이 열린 뒤 읽기에 실패하거나 16 MiB를 넘을 때 빈 설정을 게시하는 것까지 의도입니까? 같은 module에서 `decodeLines`는 Windows에서 CP_ACP로 물러나고 POSIX에서는 UTF-16LE BOM을 읽는데(C4), 이 차이도 의도인지 묻습니다.
9. **ADR 번호:** `docs/adr/0002-android-port.md`와 `docs/adr/0002-machine-wide-registrations-into-per-user-install.md`가 같은 번호를 씁니다. 어느 쪽 번호를 바꿉니까? 이 감사는 `docs/adr/`를 건드리지 않았습니다.
10. **TD-114의 나머지:** `HEAVY_REVERB_SHA256`이 비어 있으면 `Invoke-HeavyVstRealtime.ps1:375-376`은 알림만 찍고 내려받은 설치기를 돌립니다. 비밀이 없을 때 멈추지 않는 것은 의도입니까? 그 비밀이 지금 설정돼 있는지는 확인하지 못했습니다.
11. **`sameContainer`:** 하위 감사 보고로는 이 함수가 `asioType`만 비교하므로, TD-81의 수정 뒤에는 32비트 그릇에 유효 24비트인 장치 형식이 32/32 후보를 가립니다(`asio/WasapiExclusiveTarget.cpp:40-43`, `:84-91`, 후보 넷을 고정한 `AsioTests.cpp:807`). 의도입니까? 실제 장치로는 확인하지 못했습니다.
12. **`ARCHITECTURE_AUDIT.md`의 'Fine as is':** 이의 없습니다. TD-133은 `relay.c`의 사본을 합치자는 것이 아니고 고정한 릴리스와 견주는 검사를 더하자는 것이며, TD-165는 `ISkin`의 hook을 그대로 두고 기반만 부르는 재정의 둘만 지우자는 것입니다.
