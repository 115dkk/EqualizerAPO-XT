# EqualizerAPO-XT 기술 부채 감사

| 항목 | 값 |
|---|---|
| 저장소 | EqualizerAPO-XT |
| 날짜 | 2027-01-01 |
| 커밋 | `960e5fe4` (main, `version.h` 2.121.0) |
| 모드 | CI. 질문은 전부 맨 아래 '메인테이너에게 묻는 것'에 모았고 아무것도 커밋하지 않았습니다 |
| 범위 | 저장소 전체. `docs/`, `Wiki/`, 번역, 이미지, 글꼴, 기준 오디오는 코드나 빌드 문제를 드러낼 때만 다뤘고 `.ipynb`는 보지 않았습니다 |
| 기준(baseline) | 2026-12-17의 감사, 커밋 `71b121c4`(2.106.0), 발견 76건. 그 발견은 이슈 #669로 올라가 PR #670(`797ad3bf`)과 #671(`338dc2f4`)에서 처리됐습니다. 기준 뒤로 버전 커밋을 뺀 커밋 34건이 main에 들어왔습니다(파일 669개, +43,851줄, -6,903줄) |
| 진행 방식 | 병렬. 하위 감사 다섯(엔진·필터·ConfigCheck, VST·Android, ASIO·장치·설치기, Qt 앱, CI·테스트·문서)이 각자 범위에서 기준의 발견과 열 차원을 살폈습니다. 주 감사자가 그 보고를 합쳐 번호를 매겼고, Medium 발견 여섯과 `[코드]`로 표시한 자리를 직접 읽었습니다 |
| 아키텍처 검토 | 같은 실행의 `ARCHITECTURE_AUDIT.md`를 읽었고, 그 'Fine as is' 항목은 나누거나 합치거나 간접 계층을 걷어내자고 하지 않았습니다. 후보는 그 문서의 번호(`C1`부터 `C7`)로 인용합니다 |

**실행한 것.** avx2 구성으로 MSBuild 솔루션을 빌드했고 경고와 오류는 0건이었습니다. EditorLogicTests(15,247 checks, 건너뜀 4건), HybridConvTests(16,120 checks), EngineOrchestrationTests(6,503,298 checks, 건너뜀 2건), AsioTests(2,088 checks와 하위 스위트 열하나)가 모두 통과했고 정렬 메모리 카나리아도 맞았습니다. 그런데 `Build-Solution.ps1`은 exit 1로 끝났습니다. 건너뛰기 게이트가 목록에 없는 건너뛰기 1건을 실패로 센 것이고, TD-184에 적었습니다. AsioTests를 따로 돌리면 65초가 걸립니다. `Invoke-AudioRegression.ps1 -Primary`로 AudioRegressionTests를 돌려 32건(case 21, 동등성 11)이 모두 통과했습니다. `Build-QtApps.ps1`로 Editor, DeviceSelector, BenchmarkApp을 경고 없이 빌드했습니다. cppcheck 2.22.0을 `build.yml`의 플래그와 `--platform=unix64`로 추적되는 소스 896개에 돌려 0건을 받았습니다. lizard 1.26.3으로 함수 12,366개의 길이와 순환 복잡도를 쟀습니다. 하위 감사는 `Test-SourceSync.ps1`과 `Test-VariantSync.ps1`을 돌렸고(둘 다 exit 0), 저장소 안의 상대 Markdown 링크 154개를 확인했으며(끊긴 것 없음), 헤더를 고친 WAV를 `Benchmark.exe`에 걸어 TD-180을 쟀습니다.

**쓰지 못한 도구와 확인하지 못한 것.** `clang-tidy`는 `compile_commands.json`이 없어 돌리지 않았습니다. `gh`를 쓰지 않아 CodeQL 알림, 지난 CI 실행의 로그, 릴리스의 실제 상태는 보지 못했습니다. `vpk`도 이 환경에 없습니다. Pester 테스트, memcheck(ASan) 빌드, gallery와 offscreen 게이트, 커버리지 도구는 돌리지 않았고 의존성의 알려진 취약점도 조회하지 않았습니다. Android와 Linux 쪽(CMake, Gradle, Wine)은 빌드하지 않았으므로 그쪽 발견은 코드를 읽어 얻었습니다. 실제 오디오 장치, Android 장치, 결함을 내는 플러그인의 해제 단계(TD-181)는 실행하지 못했습니다.

**검증 표시.** 설명 끝의 `[실행]`은 이번 감사에서 실행으로 재현한 것이고(하위 감사가 돌린 것은 설명에 그렇게 적었습니다), `[코드]`는 주 감사자가 해당 줄을 읽어 확인한 것, `[보고]`는 하위 감사가 줄 번호와 함께 보고했고 주 감사자가 일부만 대조한 것입니다.

**ID.** 기준의 번호를 잇습니다. 기준에 있던 발견이 남아 있으면 번호를 그대로 두고 상태를 `OPEN`으로 적었고, 새 발견은 `TD-180`부터 `NEW`입니다. 해결된 번호는 다시 쓰지 않습니다. 기준의 발견 가운데 지목한 자리가 모두 고쳐졌고 같은 종류의 문제가 다른 자리에 남은 것은, 기준의 번호를 해결로 닫고 새 번호를 줬습니다(TD-90과 TD-181, TD-127과 TD-203). 코드 주석의 `audit #669 TD-NN`은 고친 자리를 찾는 단서로만 썼고 해결 여부는 지금 코드로 판단했습니다.

---

## 요약

발견은 71건입니다(High 0, Medium 6, Low 65). 상태로는 `OPEN` 18건, `NEW` 53건이고, 기준의 76건 가운데 58건이 해결됐습니다. 영향이 큰 순서로 적습니다.

- **IR 파일의 헤더 한 줄로 설정 적재가 몇 초씩 멈추고 메모리가 수백 MiB 늘어납니다(TD-180).** 새로 들어온 샘플레이트 변환이 약분한 비율의 한쪽만 제한합니다. 샘플레이트를 4,800,012 Hz로 적은 172바이트 WAV는 적재에 5초 넘게 걸리고 메모리를 658 MiB까지 씁니다. 이 적재는 audiodg 안에서 일어납니다.
- **VST3 플러그인이 해제 도중에 죽으면 가드가 그것을 받아도 정상 해제로 돌아가지 못합니다(TD-181).** 기준의 TD-90이 지목한 초기화 쪽은 모두 가드 안으로 들어갔고, 같은 문제가 해제 쪽에 남았습니다. mutex를 쥔 채 플러그인을 부르는 함수 셋, 버려지는 가드 결과, 가드 없는 `terminate`가 한 줄로 이어져 있습니다. 해제에서 죽는 fixture가 없어 실행하지는 못했습니다.
- **릴리스는 첫 채널이 올라가는 순간 공개되고, 자동 감지 설치기와 체크섬은 그 뒤에 붙습니다(TD-182).** 그 사이에 최신 릴리스를 가리키는 설치는 체크섬을 찾지 못해 거절됩니다. 구간의 실제 길이와 vpk의 동작은 확인하지 못했습니다.
- **플러그인 폴더에 커밋된 실행 파일이 그 소스에서 나왔는지 아무도 확인하지 않습니다(TD-183).** 검사는 소스의 해시를 적은 글자 파일만 봅니다. exe만 바꾼 커밋은 모든 검사를 통과합니다.
- **격주 감사 세션에서 `Build-Solution.ps1`이 항상 exit 1로 끝납니다(TD-184).** 테스트는 모두 통과하는데, 기준의 수정으로 들어온 건너뛰기 게이트가 이 세션의 토큰에서만 나오는 건너뛰기를 실패로 셉니다. 감사에 주는 프롬프트도 저장소와 세 군데가 어긋납니다(TD-226).
- **`CLAUDE.md` 안의 두 문장이 테스트 실행을 두고 서로 다르게 말합니다(TD-185).** 한 문장은 단일 테스트 명령이 없다고 하고 다른 문장은 `Build-Solution.ps1`이 스위트를 돌린다고 합니다.
- **Editor의 카드가 사용자가 쓴 글이나 엔진의 규칙과 어긋나는 자리가 셋 있습니다(TD-195, TD-196, TD-197).** IIR 카드는 `Filter 99:`를 `Filter:`로 고쳐 쓰고, BassShape 카드는 엔진이 자르는 값을 그대로 저장하며, Editor는 엔진이 거절하는 크기의 설정 파일을 한도 없이 읽습니다.
- **새 기능이 기존 검사 밖에 있습니다(TD-204, TD-171, TD-205, TD-209).** 10월 뒤에 들어온 명령과 기능 열하나는 golden 회귀 세트에 없고, 새 테스트 파일 하나는 Android 쪽 목록에서 빠졌으며, 장면 목록 둘에는 카드 넷이 없습니다.
- **조용히 끝나거나 조용히 어긋나는 자리가 여럿입니다(TD-216에서 TD-223).** 플러그인이 저장된 상태를 거절해도 패널은 말없이 기본 상태로 열리고, 스트림과 accept loop는 이유를 적지 않고 끝나며, Include된 파일이 한도를 넘으면 통째로 빠집니다(TD-129).
- **기준의 High 1건과 Medium 11건은 TD-32 하나를 빼고 모두 해결됐습니다.** TD-32는 제품의 호출자가 모두 옮겨져 Low로 내렸습니다. 함수 길이(TD-38)는 다시 늘었습니다(150줄 초과 105개에서 114개).

---

## 아키텍처 모델

제품은 Windows 오디오 서비스(audiodg, LOCAL SERVICE) 안에 올라가는 APO DLL 하나와 그 주변 도구들입니다. APO는 `Common.lib`의 `FilterEngine`을 품고, 엔진은 `config.txt`를 줄 단위로 읽어 필터 팩토리에 차례로 제시해 필터 사슬을 만든 뒤 `ConfigSwapChannel`을 거쳐 오디오 스레드에 넘깁니다. 같은 엔진을 콘솔 Benchmark, BenchmarkApp(창과 MCP stdio 서버), VoicemeeterClient, ASIO 래퍼가 띄우는 엔진 호스트(`EqualizerAPOHost`), Android 세션이 씁니다. Editor는 Qt 앱으로, 엔진 소스를 직접 컴파일하고 문서 모델 위에 카드 편집기와 다섯 스킨(QSS sheet 열 장, 15,920줄)을 올립니다. 빌드 목록은 셋입니다(MSBuild, qmake, Android와 Linux host용 CMake). 릴리스는 Velopack으로 포장돼 자동 업데이트로 나가고, 버전은 커밋 메시지에서 자동으로 오릅니다. 크기는 추적되는 C와 C++ 파일 1,662개(329,257줄), PowerShell 스크립트 81개(17,417줄), 워크플로 13개(5,674줄)입니다.

기준 뒤 15일 동안 엔진에 들어온 것은 대부분 소리를 바꾸는 명령입니다. effect 다섯(Contour, BassShape, TrebleLift, Harmonics, StereoWidth), Compressor와 Limiter, 분수 Delay, 레이트가 다른 IR의 변환, 무음 채널 건너뛰기가 들어왔고 BassShape에는 압축이 붙었습니다. 엔진 밖에서는 ConfigCheck가 들어왔습니다. 엔진의 검사 전용 적재로 설정을 읽어 적힌 대로 동작하지 않을 줄을 찾고, Claude 플러그인으로 포장돼 AI가 쓴 설정을 검토합니다. Android 쪽은 Windows 플러그인의 편집기 화면을 Wine 아래의 호스트에서 찍어 보여 주게 됐습니다. README는 이 구조를 맞게 적었고, 어긋난 곳은 '지금 진행 중인 작업' 목록 하나입니다(TD-227).

크기와 변경 빈도가 함께 높은 파일은 `Editor/widgets/FilterCardRow.cpp` 하나입니다(1,807줄, 6개월간 63번). 가장 큰 파일은 `Tests/AsioTests/AsioTests.cpp`(4,223줄), `Editor/gallery/GallerySkinShots.cpp`(3,073줄), `Tests/HybridConvTests/Vst3HostTests.cpp`(2,810줄)이고, 가장 자주 바뀐 것은 CHANGELOG와 `version.h`, 번역을 빼면 `Editor/Editor.pro`(166번), `EditorLogicTests.cpp`(90번), `Common.vcxproj`(88번), `SkinGallery.cpp`(82번, 지금은 `Editor/gallery/`의 여러 파일로 나뉘었습니다), `Editor/main.cpp`(74번), `build.yml`(72번)입니다. 소스 목록과 게이트 코드가 가장 자주 바뀝니다.

이번 발견은 네 종류입니다. 첫째는 한쪽에만 걸린 한도와 가드입니다. 변환 비율은 올림 쪽만(TD-180), 플러그인 가드는 초기화 쪽만(TD-181), 값의 한도는 엔진 쪽만(TD-196), 파일 크기 한도도 엔진 쪽만(TD-197) 있습니다. 둘째는 기준의 수정으로 들어온 검사의 빈자리입니다(TD-184, TD-203, TD-129, TD-171). 셋째는 릴리스와 배포물을 묶는 순서와 확인입니다(TD-182, TD-183, TD-223). 넷째는 이유를 남기지 않고 끝나는 자리입니다(TD-216에서 TD-222). 구조의 반복은 `ARCHITECTURE_AUDIT.md`의 후보와 겹치는 것이 많아, 그쪽 번호를 인용하고 여기서는 한 커밋으로 고칠 크기만 적었습니다.

---

## 발견

분류 번호는 감사 차원입니다(1 구조 부식, 2 일관성, 3 타입·계약, 4 테스트, 5 의존성·설정, 6 성능·자원, 7 오류 처리·관측, 8 보안, 9 문서, 10 남는 코드). 차원마다 발견이 있었고 수는 차례로 12, 3, 11, 13, 3, 4, 10, 5, 5, 5건입니다. 심각도 순서로 적었고 같은 심각도 안에서는 번호 순서입니다.

| ID | 상태 | 분류 | 파일:줄 | 심각도 | 공수 | 설명 | 권고 |
|---|---|---|---|---|---|---|---|
| TD-180 | NEW | 8 | `dsp/IrRateConversion.cpp:35-47`, `:53-68`, `:273-280`, `filters/IrCache.cpp:341-348`, `Editor/widgets/cards/IrRateVerdict.cpp:63`, `Tests/HybridConvTests/IrRateConversionTests.cpp:56` | Medium | S | IR의 샘플레이트 변환(#675)은 약분한 비율의 올림 쪽(`out / divisor`)만 4096 이하인지 보고 내림 쪽(`in / divisor`)은 보지 않습니다. `Kernel`은 둘 중 큰 쪽으로 차단 주파수와 길이를 정하고, `convertIrRate`는 결과 길이 검사(:280)보다 먼저 `Kernel`을 만듭니다(:273). 헤더의 샘플레이트를 4,800,012 Hz로 적은 172바이트 WAV를 44,100 Hz 장치의 `Convolution:` 줄에 걸면 비율이 525/57,143이 되어 검사를 지나가고, 적재에 5.3초에서 5.5초가 걸리며 메모리가 658 MiB까지 올라갑니다(같은 파일의 헤더가 44,100 Hz이면 12에서 15 ms, 18 MiB). 이 적재는 설정을 읽을 때마다 audiodg 안에서 일어나고 Editor의 Convolution 카드도 같은 판정을 부릅니다. 설정 폴더는 사용자가 쓰는 곳이라 권한을 넘는 문제는 아닙니다. 받아 온 IR 파일 하나가 시스템 소리의 적재를 몇 초씩 세우는 문제입니다. 수치는 하위 감사가 `Benchmark.exe`로 쟀고 주 감사자는 코드를 읽었습니다. `[실행]` | `rateRatio`가 `in / divisor > 4096`도 거절하게 하고 `IrRateConversionTests.cpp:56`의 지원 범위 검사에 내림 비율이 큰 쌍을 더합니다. '다섯' 절 1번 |
| TD-181 | NEW | 7 | `vst/VST3Lifecycle.cpp:22-34`, `:70-72`, `:203-250`, `vst/VSTPluginInstance.h:207-212`, `vst/VST3Instance.cpp:229-272`, `filters/VSTPluginFilter.cpp:787-789`, `vst/VSTPluginLibrary.cpp:413-424`, `Tests/TestVst3Plugin/TestVst3Plugin.cpp:746-748` | Medium | M | 기준의 TD-90이 지목한 자리(VST3 초기화, 모듈 적재, 협상)는 모두 가드 안으로 들어갔고, 같은 문제가 해제 쪽에 남았습니다. 세 가지가 이어져 있습니다. 첫째, `VST3Lifecycle`의 `underSetupLock`과 `startProcessing`은 mutex를 `__try/__finally`로 풀고 그 까닭(`/EHsc`에서는 SEH가 `lock_guard`를 풀지 않는다)을 주석에 적었는데, `stopProcessing`, `beginEditorSession`, `endEditorSession`은 같은 mutex를 `lock_guard`로 쥔 채 플러그인의 `setProcessing(false)`와 `setActive(false)`를 부릅니다. 거기서 접근 위반이 나면 `pluginCallGuarded`가 받아도 mutex는 잠긴 채 남습니다. 둘째, `stopProcessingSafely()`는 가드의 결과를 버립니다. 셋째, 바로 이어지는 `releaseVST3()`는 같은 스레드에서 `clearInterfaces()`로 그 mutex를 다시 잠그고(표준으로는 정의되지 않은 동작입니다), `setComponentHandler(NULL)`, `disconnect`, `terminate`, `release`를 가드 없이 부릅니다. 이 해제는 설정을 다시 읽을 때마다 audiodg 안에서 `VSTPluginFilter::cleanup()`을 거쳐 돕니다. VST2의 해제는 가드 안에 있습니다(`vst/VST2Instance.cpp:118-132`). 적재가 거절된 뒤의 `releasePluginFactory`(`ExitDll`, factory의 `release`)도 가드 밖입니다. fixture의 `FaultActive`는 켤 때만 죽으므로 해제에서 죽는 경우는 실행하지 못했고, 결과(audiodg가 끝나거나 멈춤)는 코드에서 추론했습니다. `[코드]` | 세 함수를 `underSetupLock`으로 옮기고, `stopProcessingSafely()`가 결과를 돌려주게 해 결함이면 초기화 쪽처럼 `detachAfterSetupFault()`로 인스턴스를 버립니다. `releaseVST3()`의 플러그인 호출은 줄마다 가드로 감쌉니다. fixture에 끌 때와 `terminate`에서 죽는 모드를 더해 `testEngineFaultContainment`를 넓힙니다. '다섯' 절 2번. 해제 순서를 한곳에 두는 일은 `ARCHITECTURE_AUDIT.md` C3입니다 |
| TD-182 | NEW | 5 | `.github/scripts/New-VelopackRelease.ps1:253-262`, `.github/workflows/build.yml:1499-1517`, `:1519-1585`, `:1595-1604`, `:1606-1633`, `Installer/AutoInstallerLogic.cpp:106`, `:259-279`, `services/update/VelopackBootstrap.cpp:105` | Medium | S | 릴리스 job은 채널마다 `vpk upload github --publish --merge`를 부르므로 첫 채널이 올라가는 순간 릴리스가 공개됩니다. 나머지 채널, 자동 감지 설치기(`EqualizerAPO-XT-Setup.exe`), `SHA256SUMS.txt`, 릴리스 노트는 그 뒤의 단계에서 붙습니다. 자동 감지 설치기는 `/releases/latest/download/<asset>`로 채널 설치 파일과 체크섬 파일을 받고, 체크섬 파일을 읽지 못하거나 거기에 설치 파일이 없으면 설치를 거절합니다. 그래서 공개부터 체크섬이 올라갈 때까지는 최신 릴리스를 가리키는 설치가 실패하고, 중간 단계가 실패하면 다시 돌릴 때까지 그 상태로 남습니다. 6개월 동안 `version.h`가 302번 바뀌었으니 이 구간은 자주 열립니다. vpk가 만든 릴리스가 곧바로 'latest'가 되는지와 구간이 실제로 몇 분인지는 확인하지 못했습니다(`build.yml:1624-1625`의 주석도 vpk가 prerelease로 올릴지 모른다고 적었습니다). `[코드]` | 올리는 동안에는 릴리스를 prerelease로 두고, 이미 있는 마지막 단계(`gh release edit --prerelease=false --latest`)가 공개하게 합니다. Velopack 업데이터는 `GithubSource(repoUrl, "", false)`로 prerelease를 보지 않으므로 기존 사용자도 완성된 릴리스만 받습니다. '다섯' 절 3번 |
| TD-183 | NEW | 8 | `ConfigCheck/claude-plugin/programs/eqapo-xt.exe`, `ConfigCheck/PluginLauncher/built-from.txt`, `.github/scripts/Build-PluginLauncher.ps1:27-37`, `:52-59`, `.github/scripts/Tests/ClaudePlugin.Tests.ps1:73-77` | Medium | S | 플러그인 폴더에 커밋된 `eqapo-xt.exe`는 사용자의 PC에서 Claude가 실행하는 프로그램입니다. 저장소가 그것을 소스와 잇는 것은 `built-from.txt`에 적힌 소스의 해시뿐입니다. Pester 테스트는 소스를 고치고 그 글자 파일을 갱신하지 않은 경우만 잡고, 커밋된 exe의 바이트가 그 소스에서 나왔는지는 아무도 확인하지 않습니다. exe만 바꾼 커밋은 모든 검사를 통과합니다. 커밋해 두는 것 자체는 ADR 0006의 결정이고 이 발견은 그것을 다시 묻지 않습니다. 빌드는 이미 `/Brepro`로 돕니다. `[코드]` | CI의 Windows job 하나가 `Build-PluginLauncher.ps1`로 다시 빌드해 커밋된 exe와 SHA-256을 견줍니다. 컴파일러 판이 달라 바이트가 달라지면 `built-from.txt`에 exe의 SHA-256과 컴파일러 판을 함께 적어, 적어도 exe와 기록이 묶이게 합니다. '다섯' 절 4번 |
| TD-184 | NEW | 4 | `.github/scripts/Build-Solution.ps1:150-156`, `.github/expected-test-skips.psd1:13-19`, `Tests/EditorLogicTests/ConfigImportTests.cpp:296-330`, `.github/workflows/biweekly-audit.yml:431`, `:532`, `.github/scripts/Invoke-MemcheckTests.ps1:163-165` | Medium | S | 격주 감사 세션에서 `Build-Solution.ps1`은 빌드와 모든 스위트가 통과해도 exit 1로 끝납니다. 이번 실행에서 재현했습니다. 원인은 TD-127의 수정으로 들어온 건너뛰기 게이트입니다. `ConfigImportTests`의 deny ACE 검사는 deny 항목이 폴더 읽기를 막지 못하면 스스로 건너뛰는데, 이 세션의 토큰에는 `SeBackupPrivilege`가 켜져 있어(`whoami /priv`로 확인했습니다) 그렇게 됩니다. 그 이유 글은 `expected-test-skips.psd1`에 없고, `GITHUB_ACTIONS=true`이므로 목록에 없는 건너뛰기는 실패입니다. 일반 `build` job에서는 릴리스가 계속 나오고 있으니 그쪽 토큰에서는 이 검사가 돕니다. 차이가 감사 단계의 `shell: bash`에서 온다는 것은 하위 감사의 추론이고 확인하지 못했습니다. 감사 세션은 매번 실패한 스크립트를 보고 원인을 찾아야 하고, 덜 꼼꼼한 세션은 테스트 실패를 발견으로 적거나 검증을 건너뜁니다. `[실행]` | 그 건너뛰기를 없앱니다. 검사를 시작할 때 토큰에서 `SeBackupPrivilege`를 끄면 어느 셸에서 띄워도 deny ACE가 통합니다. 그때까지는 이유 글을 `expected-test-skips.psd1`에 더하고 어느 세션에서 나오는지 적습니다. '다섯' 절 5번 |
| TD-185 | NEW | 9 | `CLAUDE.md:147`, `CLAUDE.md:112`, `CLAUDE.md:126-139`, `CLAUDE.md:42`, `CLAUDE.md:15-24`, `Editor/helpers/` | Medium | S | `CLAUDE.md` 안에서 서로 어긋나는 문장입니다. :147은 "단일 테스트 명령이 따로 정리되어 있지 않습니다"라고 적고 작은 변경은 관련 프로젝트 빌드로 확인하라고 합니다. :112와 :126-139는 `Build-Solution.ps1`이 빌드한 뒤 런타임 스위트 넷을 돌린다고 적고 실행 파일의 자리까지 댑니다. :147을 따르는 세션은 테스트를 돌리지 않고 빌드만으로 확인을 끝냅니다. :42는 "범용 `helpers/` 폴더는 사용하지 않습니다"라고 적는데 `Editor/helpers/`에는 파일 43개가 있습니다. 그 규칙이 저장소 루트의 공용 모듈에만 해당하는지는 문장에서 알 수 없습니다. :15-24의 TODO 목록은 여덟 항목이 모두 끝난 것으로 표시돼 있어 지금의 지시인지 기록인지 알 수 없습니다. 에이전트 지침끼리의 충돌이어서 Medium으로 적었습니다. `[코드]` | 어느 문장이 맞는지는 메인테이너가 정합니다(질문 1에서 3). 정해지면 :147을 :112에 맞추고, :42에 범위를 적고, 끝난 TODO 목록은 기록임을 밝힙니다. 이 감사는 지침을 지우자고 권하지 않습니다 |
| TD-32 | OPEN | 1 | `Editor/helpers/PanelFeedEngine.cpp:315-340`, `Tests/VstPreviewProbe/VstPreviewProbe.cpp:178-215`, `:836-848`, `:1362-1372`, `vst/InstanceBringUp.cpp:82-95`, `asio/HostEditServer.cpp:479-486` | Low | S | 기준이 지목한 다섯째 호출자 `HostEditServer`는 `vst::bringUpInstance`로 준비한 뒤에 복원하고 테스트가 그 순서를 고정합니다(`HostEditServerTests.cpp:179`). 엔진 필터, `PluginLoadQueue`, `openPanel`도 같은 함수를 씁니다. 순서를 직접 적는 자리는 `PanelFeedEngine::start`와 그것을 부르는 하나뿐인 호출자 VstPreviewProbe만 남았고, 프로브의 한 자리는 준비보다 먼저 복원합니다. 제품의 호출자가 모두 옮겨져 심각도를 Medium에서 Low로 내렸습니다. `[보고]` | 프로브가 `bringUpInstance`를 쓰게 하고, 호출자가 프로브뿐인 `PanelFeedEngine::start`는 프로브 쪽으로 옮깁니다. `ARCHITECTURE_AUDIT.md` C3 |
| TD-38 | OPEN | 1 | `Editor/skins/matrix/MatrixSkin.Analysis.cpp:19`, `Editor/skins/studio/StudioSkin.Analysis.cpp:17`, `Editor/skins/rack/RackSkin.Analysis.cpp:21`, `Benchmark/Benchmark.cpp:59`, `Editor/gallery/GalleryProbes.cpp:824`, `SubwooferRoutingCore/src/Processor.cpp:127`, `Editor/preview/PhoneShots.cpp:1256`, `Editor/main.cpp:366`, `asio/DriftFollower.cpp:364`, `Editor/skins/studio/routing/LightTraceRoutingRenderer.cpp:313` | Low | L | 150줄을 넘는 함수가 105개에서 114개로, 순환 복잡도 30을 넘는 함수가 105개에서 113개로 늘었습니다(함수 12,366개). 제품 코드만 세면 68개와 77개입니다. 가장 긴 것은 Matrix의 `paintAnalysisGraph` 440줄(복잡도 65), Studio와 Rack의 같은 함수 417줄, 콘솔 Benchmark의 `main` 380줄(48), `armAnalysisDockProbe` 365줄, `subroute::Processor::Impl::process` 332줄, `renderPhoneShot` 331줄(119), Editor의 `main` 326줄, `DriftFollower::beforeTake` 292줄, `StudioRoutingView::paintEvent` 284줄(89)입니다. 네 스킨의 `paintAnalysisGraph`는 서로의 사본이 아닙니다. 둘씩 견주면 600줄에서 760줄이 다르고, 각자 쓴 그림 코드입니다. `[실행]` | 오디오 스레드에서 도는 `Processor::Impl::process`와 `DriftFollower::beforeTake`부터 단계별 함수로 나눕니다. `DriftFollower`에는 스위트가 있습니다. gallery와 프로브의 긴 함수는 뒤로 미룹니다 |
| TD-40 | OPEN | 1 | `Editor/widgets/cards/ConvolutionCardEditor.cpp:37-76`, `:99-120`, `:125-127`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp:57-99`, `:284-306`, `:321-323`, `Editor/widgets/cards/ConvolutionReadout.h:40-182` | Low | S | 판독 표시는 두 카드가 함께 쓰는 `ConvolutionReadout.h`로 옮겨졌습니다(#670, #675). 두 카드에 아직 같이 적힌 것은 생성자의 겉틀, 두 줄짜리 slot 넷, 아홉 문자열의 `tr` 목록입니다. `[보고]` | 겉틀을 만드는 함수와 slot을 잇는 함수를 `ConvolutionReadout` 옆에 둡니다. 두 카드는 합치지 않습니다 |
| TD-50 | OPEN | 3 | `Editor/helpers/EditorSettingsStore.h:15-22`, `services/settings/EditorSettings.h:112-124`, `Editor/FilterTableParts/FilterTable.Clipboard.cpp:225-227`, `Editor/FilterTableParts/FilterTable.Model.cpp:256`, `:291` | Low | S | 저장소를 여는 함수는 시험 전환을 가진 하나가 됐습니다. 그 함수가 두 이름으로 불립니다. `EditorSettingsStore.h`가 같은 함수를 다시 내보내, 25곳은 `EditorSettings::open*`으로 21곳은 `EditorSettingsStore::open*`으로 부릅니다. 파일별 키는 세 곳에 글자 그대로 적혀 있습니다. `[보고]` | 다시 내보내는 이름을 지우고 21곳을 바꿉니다. 세 키를 `EditorSettings::Keys`에 더합니다 |
| TD-59 | OPEN | 6 | `Editor/guis/ConvolutionFilterGUI.cpp:106-116`, `Editor/guis/IncludeFilterGUI.cpp:113-123`, `Editor/guis/VSTPluginFilterGUI.cpp:436-438`, `Editor/widgets/cards/SubwooferRoutingCardEditor.cpp:264-283` | Low | S | 그대로입니다. Legacy 행 셋의 파일 확인이 UI 스레드에서 돕니다. SubwooferRouting 카드의 프로필 읽기에는 의도한 동기 읽기라는 주석(:264-265)이 붙었는데, `readAll()`(:283)에는 크기 한도가 없습니다. `[보고]` | Legacy 행은 카드처럼 `BackgroundProbe::Kind::File`을 거치게 하고, 프로필 읽기에는 한도를 둡니다 |
| TD-68 | OPEN | 4 | `Editor/Editor.pro:178`, `:349`, `:464`, `Tests/EditorLogicTests/EditorLogicTests.vcxproj:124-126` | Low | M | `PluginLoadQueue.cpp`는 EditorLogicTests에 들어가 시험됩니다(`PluginLoadQueueTests.cpp:20-226`). `VSTPluginSession.cpp`, `PanelPreviewFeeder.cpp`, `VSTPluginFilterGUIDialog.cpp`는 여전히 `Editor.pro`에서만 컴파일되고 panel-input-gate만 이들을 실행합니다. `[보고]` | 세션에서 위젯과 무관한 부분부터 EditorLogicTests에 넣습니다. TD-216의 수정이 그 테스트의 첫 대상입니다 |
| TD-104 | OPEN | 1 | `Editor/skins/flat/FlatSkin.CommandRows.cpp:234`, `:249-250`, `Editor/skins/studio/StudioSkin.CommandRows.cpp:55`, `Editor/widgets/FilterCardRow.cpp:756-762`, `:1075`, `:1083`, `Editor/widgets/CommandRowInfo.h:29-52` | Low | M | 스킨과 행 사이의 계약(`CommandRowInfo`)이 생겼고 스킨 코드의 `findChild`는 38번에서 14번으로 줄었습니다(#670). 그 뒤 카드 본문을 이름으로 찾는 자리가 둘 새로 생겼고(Flat, Studio), Flat의 "Known limit" 주석과 `FilterCardRow.cpp:756-761`의 옛 설명이 남아 있습니다. 같은 파일은 카드의 종류를 `inherits("IIRCardEditor")` 같은 문자열로 묻습니다(:1075, :1083). `FilterCardRow.cpp`는 크기와 변경 빈도가 함께 높은 하나뿐인 파일입니다. `[보고]` | 남은 14번을 `CommandRowInfo`가 넘기는 포인터로 바꾸고, `inherits` 둘은 `FilterCardKind`로 묻습니다 |
| TD-108 | OPEN | 2 | `.github/scripts/Invoke-CaptureGate.ps1:372`, `:1066-1067`, `:1081-1168`, `:842`, `:1330`, `:1599`, `:1951`, `.github/scripts/Invoke-HeavyVstRealtime.ps1:101`, `:127`, `:175-176`, `:185-221` | Low | S | 그대로입니다. 오디오 rig의 준비(`Wait-CableEndpoints`, 마이크 동의, VB-CABLE의 내려받기·확인·신뢰·설치)가 두 스크립트에 있고, APO 로그의 위치도 다섯 곳에 글자 그대로 적혀 있습니다. `[보고]` | `ARCHITECTURE_AUDIT.md` C6. 작게는 준비 셋과 로그 위치를 `ApoEndpointHarness.psm1`의 함수로 옮깁니다 |
| TD-129 | OPEN | 7 | `engine/FilterEngine.Configuration.cpp:480-503`, `:430-434`, `filters/IncludeFilterFactory.cpp:87-91`, `engine/ConfigurationFileReader.h:56-63`, `engine/ConfigurationFileReaderCommon.cpp:23-47` | Low | S | 루트 파일은 고쳐졌습니다. 한도를 넘거나 읽다가 실패하면 `readError`가 채워지고 적재가 실패로 끝납니다. Include된 파일은 그대로입니다. `loadConfigFile`은 `ConfigurationFileReader::read`가 돌려준 스트림을 그대로 넘기고, `loadConfigStream`은 스트림이 실패 상태이면 말없이 돌아오며, `Include:` 줄은 성공으로 처리됩니다. 16 MiB를 넘는 Include 파일은 통째로 빠지고 그 줄의 결과에는 아무것도 남지 않습니다. 하위 감사 보고로는 `readError`나 `tooLarge`를 이름으로 확인하는 테스트도 없습니다. `[코드]` | `loadConfigFile`이 읽기 결과를 보고, 실패이면 `Include:` 줄이 `LineOutcome::malformed`로 이유를 돌려주게 합니다. 한도를 넘는 Include와 읽기 실패를 `ConfigLoadTests`에 더합니다 |
| TD-138 | OPEN | 6 | `Editor/android/src/dev/eqapoxt/app/VstEditSessions.kt:17-29`, `android/session/VstEditCore.cpp:456-473`, `vst/isolated/EditSession.cpp:129-141`, `vst/winehost/HostEditClient.h:42-43` | Low | M | `VstEditCore`는 이제 Open 동안 map의 mutex를 놓습니다. 그런데 제품의 호출자는 모든 카드의 편집 호출을 executor 스레드 하나로 돌리므로, 한 카드의 Open(기한 30초와 60초)이 끝날 때까지 다른 카드의 값 변경이 기다립니다. core의 잠금 해제는 지금 일어나지 않는 동시성을 위한 코드가 됐습니다(질문 14). `EditSession::setParameter`는 여전히 값 하나마다 전체 snapshot을 돌려줍니다. 장치에서 재지 못했습니다. `[보고]` | Open만 다른 executor로 보내거나, 한 스레드로 둘 것이면 core의 잠금을 단순하게 합니다. `setParameter`는 바뀐 값만 돌려주게 합니다 |
| TD-139 | OPEN | 10 | `asio/HostEditServer.cpp:163-182`, `vst/winehost/EditWire.h:172-208`, `vst/winehost/HostEditClient.cpp:245-342` | Low | S | POSIX 쪽 변환은 `EditWire.h`의 한 쌍이 됐고 `listLocked`, `setLocked`, `readLocked`는 `callLocked`를 함께 씁니다. Windows 쪽 cast 판(`toWireText`, `fromWireText`)은 남아 있습니다. `HostEditClient`의 일곱 메서드는 같은 틀(활성 확인, 인코드, 너무 크면 throw, 요청, 디코드, 잘못된 답이면 throw)을 되풀이하고, 다른 것은 요청 종류와 codec뿐입니다. `[코드]`(`open`), `[보고]`(나머지) | Windows 판을 `EditWire.h`의 쌍으로 바꾸고, 일곱 메서드의 틀은 요청 종류와 인코더, 디코더를 받는 함수 하나로 모읍니다 |
| TD-142 | OPEN | 3 | `asio/WrapperRecord.cpp:171-176`, `asio/StreamProcessor.h:169-177`, `asio/Win32HostLink.cpp:213` | Low | S | 백분율은 100으로 잘리고 `DeadlineUs`는 까닭을 적은 채 1초로 잘립니다. `ReadyTimeoutMs`는 여전히 한도 없이 읽혀 호스트를 기다리는 기한이 되고, `syncDeadlineUs`에는 주기에 견준 한도가 없습니다. 이 키는 관리자만 씁니다. `[보고]` | `ReadyTimeoutMs`를 읽는 자리에서 자릅니다(질문 13) |
| TD-145 | OPEN | 3 | `spatial/ObjectMixer.cpp:86-114`, `runtime/ipc/SpatialBeacon.cpp:215-222`, `Editor/widgets/SpatialFieldView.cpp:168-173`, `audio/AudioObjectBeds.h:34-40` | Low | S | bit 표는 `audio/AudioObjectBeds.h` 하나가 됐습니다. 좌표 규칙은 아직 둘입니다. mixer는 좌표를 자르고 배치에 맞춰 옮기는데, beacon은 옮기지 않은 값을 보내고 Editor는 그대로 그립니다. 카드의 그림이 렌더 위치와 어긋나는 경우가 생깁니다. 화면으로 확인하지는 못했습니다. `[보고]` | mixer의 변환을 함수로 떼어 beacon이 같은 함수를 거친 값을 보내게 합니다 |
| TD-151 | OPEN | 10 | `Editor/ConfigFileCodec.cpp:49-72`, `Editor/ConfigFileCodecUnix.cpp:12-32` | Low | S | 엔진 쪽은 해결됐습니다(`AlignedMemoryPosix.cpp` 삭제, 한도와 문구 한 번, 공용 `readOpened`). Editor의 두 codec 파일에는 `decodeLines`와 `encodeLines`가 아직 같은 본문으로 있습니다. `[보고]` | 두 함수를 플랫폼과 무관한 파일 하나로 옮깁니다. TD-197의 한도도 거기에 둡니다 |
| TD-158 | OPEN | 8 | `BenchmarkApp/BenchMcp.cpp:124`, `:138-158`, `:258-266` | Low | M | annotation, 플러그인과 Include를 알리는 문장, 덮어쓰지 않는 저장은 들어갔고 게이트가 확인합니다. `config`는 여전히 어떤 위치의 파일이든 받습니다. `[보고]` | 설정 폴더 밖의 파일을 받을지는 메인테이너의 결정입니다(질문 15) |
| TD-160 | OPEN | 4 | `BenchmarkApp/BenchMcp.cpp:49-57`, `:104-115`, `diagnostics/benchmark/MeasurementRecord.cpp:109`, `:124`, `Tests/EngineOrchestrationTests/BenchmarkResultTests.cpp:115`, `BenchmarkApp/BenchmarkApp.pro:48-51` | Low | S | 게이트가 `structuredContent`를 `outputSchema`에 견주게 됐습니다(`Invoke-BenchmarkAppGate.ps1:333-339`). 필드 이름은 여전히 네 곳에 손으로 적혀 있고, BenchMcp, BenchTarget, BenchRunner는 어느 테스트 프로젝트에도 없습니다. `[보고]` | 필드 이름의 표를 `MeasurementRecord`에 두고 schema와 안내 문구가 그 표에서 나오게 합니다 |
| TD-164 | OPEN | 1 | `BenchmarkApp/skins/BenchSkinPainter.cpp:20-32`, `DeviceSelector/skins/DeviceSkinPainter.cpp:29-49`, `Editor/skins/Skins.cpp:19-32`, `Editor/mainUnix.cpp:117-123`, `Editor/main.cpp:377-379`, `:586-596` | Low | M | `applyEditorTheme`은 하나가 됐습니다(`services/app/QtAppBootstrap.cpp:106-125`). 스킨 id 사다리는 아직 세 벌이고 BenchmarkApp 것은 모르는 id를 로그 없이 Studio로 바꿉니다. `mainUnix.cpp`는 로캘과 번역기 load를 손으로 적고, Editor의 `main`에는 bootstrap에 있는 단계의 지역 사본이 있습니다. `[보고]` | id와 스킨의 표를 `services/app`에 두고 세 앱이 읽게 하며, 모르는 id는 한 줄 적습니다 |
| TD-171 | OPEN | 4 | `android/engine/CMakeLists.txt:316-362`, `:364-367`, `Tests/HybridConvTests/IrRateConversionTests.cpp:16-17`, `Tests/HybridConvTests/HybridConvTests.vcxproj:88` | Low | M | 목록에 기준을 적은 주석이 붙었습니다. 두 테스트 목록은 여전히 손으로 맞추고 견주는 검사가 없습니다. 그 결과가 이미 하나 있습니다. #675의 `IrRateConversionTests.cpp`는 `dsp/IrRateConversion.h`와 harness만 include하는데 `HYBRID_CONV_TEST_SOURCES`에 없어, Android와 Linux에 컴파일되는 `dsp/IrRateConversion.cpp`가 그쪽에서 테스트 없이 나갑니다. `[보고]` | 그 파일을 목록에 더하고, `Test-SourceSync.ps1`이 테스트 목록도 견주게 하되 Windows 전용 파일은 이름으로 적게 합니다 |
| TD-186 | NEW | 1 | `runtime/ipc/EngineBeacon.cpp:26`, `:68-78`, `runtime/ipc/TailBeacon.cpp:29`, `:83-94`, `runtime/ipc/SpatialBeacon.cpp:69`, `:116-125`, `services/power/ProcessorFloor.cpp:145-149`, `:212-217` | Low | S | SDDL을 설명자로 바꾸고 section을 만들어 view를 잡는 블록이 beacon 셋에 같은 모양으로 있고, ProcessorFloor에도 SDDL 변환이 두 번 적혀 있습니다. 세 SDDL은 ACE 하나가 다릅니다. EngineBeacon에만 owner 항목(`(A;;GA;;;OW)`)이 없습니다(질문 4). `ARCHITECTURE_AUDIT.md`는 beacon 셋을 그대로 두고 이 블록만 이 감사로 넘겼습니다. `[보고]` | `runtime/ipc`에 이름, SDDL, 크기를 받아 section을 만드는 함수 하나를 두고 세 beacon이 부릅니다. beacon은 합치지 않습니다 |
| TD-187 | NEW | 1 | `Editor/skins/studio/qss/studio_dark.qss:1018`, `:1037`, `:1231`, `:1432`, `:1861`, `Editor/skins/matrix/qss/matrix_dark.qss:1131`, `:1145`, `:1312-1313`, `:1565`, `Editor/skins/flat/qss/flat_dark.qss:637`, `Editor/widgets/cards/ChannelCardEditor.cpp:41`, `Editor/widgets/cards/DeviceCardEditor.cpp:100` | Low | M | sheet마다 공유 규칙 다섯쯤이 카드의 뿌리, 블록, caption을 객체 이름으로 나열합니다(뿌리 17, 블록 6, caption 11, `#...Card...` 이름 60개). 카드를 하나 더하면 열 sheet의 목록 다섯쯤에 이름을 넣어야 합니다. 지금 어느 sheet에서 빠진 카드는 없습니다(하위 감사가 열 sheet를 스크립트로 견줬습니다). 이름을 고정하는 테스트는 effect 카드 것뿐입니다(`EffectSheetTests.cpp`). chip도 두 가지로 만들어집니다. 세 카드는 `ChipRow`를 쓰고 네 카드는 버튼을 직접 만들어 이름으로 맞추며, TD-120의 병합 뒤 Flat sheet의 한 목록에는 같은 선택자가 두 번씩 들어 있습니다(13개). `[보고]` | TD-120이 chip에 한 것처럼 뿌리, 블록, caption에 역할 속성을 주고 목록을 속성 선택자로 바꿉니다. 한 역할씩, gallery 그림이 같은지 보며 옮깁니다. dark와 light의 짝은 그대로 둡니다 |
| TD-188 | NEW | 1 | `Editor/tests/PortableStateTests.pro`, `Editor/tests/AndroidResourceTests.pro`, `Editor/tests/AndroidCodecTests.cpp`, `Editor/tests/VerifyResourceArrays.py` | Low | S | `Editor/tests/`의 파일 여섯은 어느 워크플로, 스크립트, 프로젝트 파일에서도 불리지 않습니다(`.github`, `android`, `Editor/*.pro`, `Editor/*.pri`, `Tests`에서 찾았습니다). 빌드되지 않는 테스트가 통과하는지는 알 수 없습니다. `[코드]` | `android.yml`의 host 단계에 넣어 돌리거나 지웁니다(질문 9) |
| TD-189 | NEW | 1 | `Editor/helpers/GUIHelper.cpp:74`, `vst/VST3Lifecycle.cpp:104`, `Tests/HybridConvTests/VST3LifecycleTests.cpp:168-169`, `Installer/InstallerWindow.cpp:747-895`, `Editor/skins/ISkin.h:636`, `:752`, `Editor/MainWindow.cpp:64` | Low | S | 호출자가 없거나 테스트만 부르는 코드입니다. `GUIHelper::fadedPixmap`은 호출자가 없습니다. `VST3Lifecycle::prepareOnce`는 테스트만 부릅니다(하위 감사 보고로는 `activate`와 `deactivate`도 같습니다). 설치기의 `--ui-shot` 렌더러(약 150줄)는 배포되는 설치기에 들어가는데 어느 CI 단계도 그것을 부르지 않습니다. `ISkin`의 `knobInkHeight`와 `phoneControlMetrics`는 어느 스킨도 재정의하지 않는 virtual이고, `GUIChannelHelper.h`는 쓰지 않는 파일 아홉이 include합니다. `[코드]`(앞의 셋), `[보고]`(뒤의 둘) | `fadedPixmap`과 include 아홉을 지우고, `prepareOnce`는 제품 호출자가 없으면 테스트와 함께 지웁니다. `--ui-shot`은 설치기 화면을 찍는 CI 단계를 두거나 테스트용 빌드로 옮깁니다. 두 hook은 재정의가 생길 때까지 일반 함수로 둡니다 |
| TD-190 | NEW | 1 | `.github/workflows/build.yml:108-163`, `:975-1052`, `:1524-1588`, `android/scripts/build-deps.sh:51-66`, `android/scripts/build-host-deps.sh:47-62`, `android/scripts/build-vst-audio.sh:59-67`, `android/scripts/install-qt.sh:56-70`, `android/scripts/build-qt-patched.sh:83-95` | Low | M | CI의 반복 두 가지입니다. `build.yml`에는 50줄이 넘는 inline 스크립트가 셋 있어 Pester가 닿지 않습니다(다른 단계는 `.github/scripts`의 스크립트를 부릅니다). Android 스크립트에는 내려받아 SHA-256을 견주는 블록이 다섯 벌이고 그중 둘은 같은 `fetch()`입니다. 하위 감사 보고로는 `android.yml`의 NDK 설치와 의존성 단계도 두 job에 같이 적혀 있고 `version.h`를 읽는 코드가 둘입니다. `[보고]` | inline 셋을 스크립트 파일로 옮겨 Pester 테스트를 붙이고, `fetch()`를 `android/scripts/fetch.sh` 하나로 모읍니다 |
| TD-191 | NEW | 1 | `services/update/UpdateLeftovers.cpp:86-129`, `services/install/ApoRegistration.cpp:43`, `:45` | Low | S | `UpdateLeftovers.cpp`는 `joinPath`, `leafName`, 구분자 판정을 파일 안에 다시 적었습니다. 같은 일을 하는 `pathutil`이 있고 `Logging.cpp`가 그것을 씁니다. `ApoRegistration.cpp`는 `AudioServiceNames.h`를 두 번 include합니다. `[코드]` | `pathutil`의 함수를 쓰고 사본을 지웁니다. 링크 의존성 때문에 따로 둔 것이면 그 까닭을 파일 머리에 적습니다 |
| TD-192 | NEW | 1 | `filters/EffectCommands.cpp:29`, `filters/VelvetCommand.cpp:21`, `ConfigCheck/ReadBack.cpp:40` | Low | S | 실수를 설정 글로 쓰는 `number(double)`이 세 파일에 따로 있습니다. 하위 감사 보고로는 codec마다 쓰는 방법도 둘입니다(`swprintf`와 classic 로캘 스트림). 자릿수나 지수 표기의 규칙을 바꾸면 세 곳을 함께 바꿔야 하고, ReadBack이 엔진과 다르게 쓰면 되읽기 비교가 어긋납니다. `[코드]`(세 정의), `[보고]`(나머지) | `text/`에 함수 하나를 두고 셋이 부릅니다. codec의 parse 모양은 그대로 둡니다 |
| TD-193 | NEW | 2 | `engine/ConfigurationFileReader.cpp:68-80`, `engine/ConfigurationFileReaderPosix.cpp:71-102`, `engine/ConfigurationFileReader.h:88-158`, `ConfigCheck/ConfigChecker.cpp:300-317`, `:1062-1069` | Low | S | 설정 파일 읽기의 플랫폼 짝에 세 가지가 남았습니다. `readWithRetry`의 overload 둘은 두 파일에 같은 본문으로 있습니다. POSIX의 `readWithRetryResult`는 취소, 기한, 재시도 정책을 받아 놓고 쓰지 않습니다. `decodeLines`는 플랫폼마다 읽는 글자가 다릅니다(Windows는 UTF-8 다음에 CP_ACP이고 UTF-16은 읽지 않으며, POSIX는 UTF-16LE BOM을 읽고 ANSI로 물러나지 않습니다). ConfigCheck에는 셋째 UTF-16 판독이 있고 그 문구("the engine ignores every line of a UTF-16 file")는 Windows에서만 맞습니다. `[보고]` | 두 overload를 `ConfigurationFileReaderCommon.cpp`로 옮기고, 플랫폼별로 의도한 디코딩을 헤더에 적습니다(질문 5). ConfigCheck의 문구는 엔진이 실제로 읽는 것에 맞춥니다 |
| TD-194 | NEW | 2 | `services/logging/Logging.cpp:276-289` | Low | S | `Logging::useUserFile`은 회전할 로그를 파일 이름으로 고릅니다(`Editor.log`와 `DeviceSelector.log`만). 주석은 오디오 프로세스의 로그를 돌리지 않으려는 것이라고 적었지만, 조건은 누가 부르는가가 아니고 이름 둘입니다. 다른 GUI 앱이 이 함수를 쓰면 그 로그는 회전하지 않습니다. 엔진 호스트와 ASIO의 로그를 누가 언제 줄이는지는 이 함수에서 알 수 없었습니다. `[코드]` | 회전 여부를 호출자가 넘기는 인자로 바꿉니다 |
| TD-195 | NEW | 3 | `Editor/widgets/cards/IIRCardEditor.cpp:103-114`, `Editor/widgets/cards/FilterCardEditorRouter.cpp:48-63` | Low | S | IIR 계수 카드는 저장할 때 명령 이름을 `Filter`로 고쳐 씁니다. 사용자가 `Filter 99: ON IIR ...`으로 적은 줄을 카드에서 한 번 만지면 `Filter: ON IIR ...`이 됩니다. 같은 router의 AllPass 분기는 이름을 그대로 넘기고 그 까닭을 주석에 적었습니다(`Filter 99:`를 고치면 `Filter 99:`로 저장돼야 한다는 것입니다). 소리는 달라지지 않고, 달라지는 것은 사용자가 쓴 글입니다. `[코드]` | router가 IIR 카드에도 `command`를 넘기고 `store()`가 그것을 돌려주게 합니다. `Filter 7:` 줄을 열어 저장하는 테스트를 EditorLogicTests에 더합니다(질문 11) |
| TD-196 | NEW | 3 | `Editor/widgets/cards/EffectCardModel.cpp:196-206`, `filters/CompressedBassFilter.cpp:20`, `filters/effects/BassCompressor.cpp:37` | Low | S | BassShape 카드는 Compression 값에 아래쪽 한도(0)만 두고, 엔진은 0에서 1 사이로 자릅니다. 카드에 150%를 넣으면 그 값이 설정에 저장되고 소리는 100%와 같습니다. 카드에 보이는 값과 들리는 소리가 어긋납니다. `[코드]` | `acceptable()`에 Compression의 위쪽 한도 100을 더합니다. 엔진이 말없이 자르는 값을 `BassShapeCommand::parse`가 줄 오류로 알릴지는 질문 12입니다 |
| TD-197 | NEW | 3 | `Editor/ConfigFileCodec.cpp:74-107`, `Editor/ConfigFileCodecUnix.cpp:35-52`, `engine/ConfigurationFileReader.h:27-34` | Low | S | 엔진은 16 MiB를 넘는 설정 파일을 거절하는데 Editor의 `readConfig`는 한도 없이 끝까지 읽어 메모리에 올리고 줄로 나눕니다. 엔진이 읽지 않을 파일을 Editor는 열어 보여 주고, 아주 큰 파일이면 그동안 UI가 멈춥니다. `[코드]`(Windows 쪽), `[보고]`(Unix 쪽) | 읽는 loop에서 엔진의 한도 상수를 확인하고 같은 문구로 거절합니다 |
| TD-198 | NEW | 3 | `ConfigCheck/ConfigChecker.cpp:56`, `:216`, `:394`, `:551`, `audio/ChannelLayout.cpp:42-60` | Low | S | `allPositions = 0x3ffff`와 글자 그대로의 `18`이 엔진의 이름 붙은 위치를 다시 적습니다. 엔진의 표는 파일 안에만 있고 mask나 개수에 이름이 없습니다. 엔진에 위치가 하나 늘어도 ConfigCheck의 Channel 검사는 그것을 모르고 어느 테스트도 실패하지 않습니다. `[보고]` | `ChannelLayout`이 mask와 개수를 내보내고 네 곳이 그것을 씁니다 |
| TD-199 | NEW | 3 | `vst/winehost/EditWire.h:62-65`, `:412`, `asio/HostPanel.cpp:216`, `:304-305`, `Editor/widgets/cards/VstEditorExchange.cpp:28`, `Editor/android/src/dev/eqapoxt/app/VstEditTransfer.kt:15-16`, `android/runtime/wine-app-layout.patch:230` | Low | S | 패널 그림의 크기가 세 언어에 손으로 맞춰져 있습니다(C++의 `pictureWidth = 2560`, Kotlin의 `2560 * 1600 * 4`, Wine 패치의 `dmPelsWidth = 2560`). 그리고 wire의 한도 둘이 서로 다릅니다. `PanelOpen`은 한 변 8192까지 받는데 캡처는 4096×4000으로 자르므로, 그 사이 크기의 패널은 요청이 받아들여지고 그림은 잘립니다. `[코드]` | `PanelOpen`의 검사를 캡처 한도에 맞추고, 세 곳의 크기에는 서로를 가리키는 주석을 달거나 `EditWireTests`가 견주게 합니다 |
| TD-200 | NEW | 3 | `Installer/AutoInstaller.cpp:442-447`, `Installer/AutoInstallerLogic.cpp:335-344`, `Tests/EditorLogicTests/AutoInstallerLogicTests.cpp:418` | Low | S | 내려받기 폴더의 이름(`EqualizerAPO-XT-`와 16진수 32자)이 만드는 자리, 치우는 자리, 테스트 fixture에 따로 적혀 있습니다. 만드는 쪽과 치우는 쪽을 잇는 테스트가 없어, 둘이 어긋나면 옛 내려받기가 지워지지 않습니다. `[보고]` | 이름을 만드는 함수를 `AutoInstallerLogic`의 `downloadFolderName` 옆에 두고, 만든 이름을 sweeper가 받아들이는지 테스트가 확인합니다 |
| TD-201 | NEW | 3 | `asio/WasapiExclusiveTarget.cpp:1061`, `asio/AsioWrapper.cpp:710`, `:799`, `:984`, `:1563`, `:1639-1661` | Low | S | `openPort`는 `GetDevicePeriod`의 결과를 보지 않습니다. 실패하면 두 주기가 0으로 남고 로그도 없습니다. 감싼 드라이버의 버퍼 검사도 자리마다 다릅니다. 직접 전달과 무음 쪽은 null 버퍼를 견디고, rate bridge와 loopback 캡처 쪽은 그대로 역참조합니다. `[코드]`(`GetDevicePeriod`), `[보고]`(버퍼) | `:1061`의 HRESULT를 확인해 적고, 버퍼는 `createBuffers` 뒤에 한 번 검사해 거절합니다 |
| TD-202 | NEW | 3 | `filters/DitherCommand.h:44-56`, `filters/DitherCommand.cpp:47-90` | Low | S | Dither 줄의 실패가 세 가지로 보고됩니다. `parse`의 반환값과 `error` 인자가 있고, 구조체에도 `valid`, `error`, `problem` 필드가 있습니다. TD-48의 수정이 다른 codec과 같은 parse 모양을 들여오면서 옛 필드가 남았습니다. 헤더에는 이제 없는 세 인자 `parse`를 설명하는 주석도 있습니다(:50-52). `[코드]` | `valid`와 구조체의 `error`를 쓰는 곳이 없으면 지우고, 호출자가 반환값과 `problem`만 보게 합니다 |
| TD-203 | NEW | 4 | `Tests/AsioTests/AsioTests.cpp:2174`, `Tests/AsioTests/DeviceRecordTests.cpp:496`, `.github/workflows/android.yml:715-737`, `.github/scripts/Invoke-AudioRegression.ps1:75`, `.github/scripts/Tests/ChangelogSections.Tests.ps1:37`, `:47` | Low | S | TD-127의 게이트가 세지 못하는 건너뛰기입니다. AsioTests의 두 자리는 `printf`로만 알리고 `harness.skip`을 부르지 않습니다(코드 페이지가 949가 아닐 때, ICU가 없을 때). Linux host의 스위트 아홉은 `set -e` 아래의 맨 명령으로 돌아, 먼저 실패한 스위트가 나머지를 가리고 건너뛰기는 세지 않습니다(그쪽에 스스로 건너뛰는 case 셋이 컴파일됩니다). `ChangelogSections`의 두 case는 `git ls-remote`가 실패하면 스스로 건너뜁니다. `[코드]`(AsioTests), `[보고]`(나머지) | 두 `printf`를 `harness.skip`으로 바꾸고 `expected-test-skips.psd1`에 적습니다. Linux 쪽은 loop로 돌려 종료 코드를 모으고 건너뛴 줄을 짧은 목록과 견줍니다 |
| TD-204 | NEW | 4 | `Tests/AudioRegressionTests/configs`, `Tests/HybridConvTests/EffectFilterTests.cpp`, `Tests/HybridConvTests/DynamicsTests.cpp`, `Tests/HybridConvTests/IrRateConversionTests.cpp` | Low | M | golden 회귀 세트의 설정 21개는 2026-10-03(`c59ac625`) 뒤로 바뀌지 않았고, 쓰는 명령은 Filter, Copy, Velvet, Preamp, Delay, Channel, NewChannel, MultiConvolution, LoudnessCorrection, Hilbert, GraphicEQ, Convolution뿐입니다. 그 뒤에 들어온 Dither, SpatialObjects, Contour, BassShape, TrebleLift, Harmonics, StereoWidth, Compressor, Limiter, 분수 Delay, IR 레이트 변환은 변형마다 엔진의 출력을 참조와 견주는 검사 밖에 있습니다. 이들에는 단위 테스트가 있고 새 effect는 scalar 코드여서 SIMD 변형끼리 어긋날 자리는 적습니다. 남는 빈자리는 이 명령들이 엔진 전체를 지나간 출력입니다. `[코드]` | 출력이 결정적인 명령부터(Contour, BassShape, 분수 Delay, 레이트가 다른 IR) 설정 한둘을 더하고 참조를 다시 만듭니다 |
| TD-205 | NEW | 4 | `filters/effects/BassCompressor.cpp:68`, `Tests/EngineOrchestrationTests/SilentChannelEngineTests.cpp:110`, `docs/features/silent-channels.md:24-34`, `:45-52` | Low | S | 압축을 켠 BassShape(#707)는 무음 채널을 건너뛰는데, 켜고 끈 결과가 같은지 보는 테스트에는 압축 없는 BassShape 줄만 있습니다. 문서는 건너뛰는 필터를 더할 때마다 그 테스트에 줄을 넣으라고 적었습니다. 문서의 표와 '일부러 다루지 않는 것' 목록에는 압축 BassShape도, 건너뛰지 않는 StereoWidth, Compressor, Limiter도 없습니다(질문 20). `[보고]` | `testSilentChannelsChangeNoSample`에 `BassShape: ... Compression=50%` 줄을 더하고 네 필터를 표나 목록에 적습니다 |
| TD-206 | NEW | 4 | `EqualizerAPOHost/WinePanelEnvironment.cpp:1-126`, `android/engine/CMakeLists.txt:166`, `android/session/SessionCore.cpp:12`, `Tests/EngineOrchestrationTests/RegistryConformanceTests.cpp:6-7`, `Editor/widgets/cards/VstCardBackendIsolated.cpp:264-777`, `Editor/android.pri:31` | Low | M | Android에서만 도는 제품 코드 가운데 테스트가 닿지 않는 자리 셋입니다. Wine 아래의 입력 전달(`SendInput`, `SetCursorPos`, dxgi preload)은 `EqualizerAPOHost`에만 컴파일되고 어느 스위트나 프로브도 돌리지 않습니다. `InMemoryRegistry`는 Android의 제품 코드인데 레지스트리 적합성 검사는 `FakeRegistry`와 실제 레지스트리에만, Windows에서만 돕니다. isolated backend의 편집 세션 복구 규칙은 APK 빌드에만 들어갑니다(`ARCHITECTURE_AUDIT.md` C7). `[보고]` | 적합성 검사의 플랫폼과 무관한 규칙을 host의 EngineOrchestrationTests에서 `InMemoryRegistry`에 돌립니다. 복구 규칙은 C7을 따릅니다. Wine 입력을 CI에서 돌릴 수 있는지는 확인하지 못했습니다 |
| TD-207 | NEW | 4 | `VoicemeeterClient/VoicemeeterClient.cpp:167-209`, `:235-276`, `:439-457`, `VoicemeeterClient/VoicemeeterClient.h:65` | Low | M | Voicemeeter의 오디오 callback에 닿는 테스트가 없습니다. 실패 뒤의 bypass 복사, idle 판정, 8채널 strip 계산이 거기 있고, 이 프로젝트는 빌드와 CodeQL 컴파일만 됩니다. 이 자리의 결함은 Voicemeeter의 모든 출력에서 들립니다. `vmr`은 이미 함수 표입니다. `[보고]` | `T_VBVMR_INTERFACE`를 받는 생성자를 더하거나 `BUFFER_OUT`의 본문을 함수로 떼어, bypass와 idle을 EngineOrchestrationTests에서 확인합니다 |
| TD-208 | NEW | 4 | `Tests/AsioTests/AsioTests.cpp:1365`, `:1386`, `:1461-1466`, `:1668-1669`, `:1816-1818`, `Tests/AsioTests/FakeEndpointClient.h:338-373` | Low | M | AsioTests의 몇 검사는 fake의 실제 타이머 스레드가 돌린 결과에 정확한 값을 요구합니다(배운 값 768과 3096 프레임, peak age의 오차 1프레임 이하, 보정 50프레임 미만, 정해진 횟수 뒤의 settled). 스트림 스레드가 밀리면 follower가 배우는 값이 달라집니다(`asio/DriftFollower.cpp:85-86`, `:416-417`). 이번 실행에서는 통과했고, CI에서 실패한 기록이 있는지는 확인하지 못했습니다. `[보고]` | 정확한 값을 보는 검사는 시계를 주입하는 `DriftFollower` 스위트로 옮기고, 타이머로 도는 검사는 범위만 봅니다 |
| TD-209 | NEW | 4 | `Editor/gallery/GallerySupport.cpp:131-288`, `Editor/preview/PhoneShots.cpp:189-231`, `Editor/gallery/GalleryProbes.cpp:2025-2042`, `Editor/widgets/FilterCommandCatalog.cpp:24-135` | Low | S | 손으로 맞추는 장면 목록 셋이 catalogue와 이어져 있지 않습니다. `galleryRows()`에는 LoudnessCorrection과 Eval 행이 없고 phone 목록에는 Dither와 SpatialObjects 줄이 없습니다. 그 카드들은 스킨 그림 심사와 phone 검사에서 빠집니다. `[보고]` | `ARCHITECTURE_AUDIT.md` C4. 작게는 catalogue의 명령마다 gallery 행이나 이름 붙은 예외가 있는지 보는 검사 하나를 더합니다 |
| TD-210 | NEW | 4 | `Editor/widgets/cards/SubwooferRoutingCardState.cpp`, `Editor/Editor.pro` | Low | M | `SubwooferRoutingCardState.cpp`는 `Editor.pro`에서만 컴파일되고 어느 테스트 프로젝트에도 없습니다. 하위 감사 보고로는 위젯과 무관한 상태 코드입니다. `[코드]`(테스트 프로젝트에 없음), `[보고]`(위젯과 무관함) | EditorLogicTests에 넣고, 프로필에서 상태를 만드는 부분부터 테스트합니다 |
| TD-211 | NEW | 4 | `ConfigCheck/claude-plugin/skills/config/reference.md:100-106`, `:120-123`, `Tests/EngineOrchestrationTests/ClaudePluginTests.cpp:73-123`, `filters/EffectCommands.h:27-28`, `filters/DynamicsCommand.h:21-24` | Low | S | AI가 읽는 reference는 effect와 dynamics의 기본값을 적는데, 테스트는 예시 줄이 유효한지와 절이 있는지만 봅니다. codec의 기본값과 picker의 template은 서로 고정돼 있고(`EffectCardModelTests.cpp:70-87`, `:250-270`) reference는 거기에 묶여 있지 않습니다. 기본값이 바뀌면 AI는 옛 값을 근거로 설정을 씁니다. `[보고]` | `ClaudePluginTests`에서 reference의 기본값 예시를 기본 생성한 명령의 `serialize()`와 견줍니다 |
| TD-212 | NEW | 5 | `.github/scripts/Build-DpfTestPlugins.ps1:29-41`, `.github/workflows/vst3-preview-probe.yml:103-109`, `.github/workflows/build.yml:41-56`, `.github/astra-review/reference-sources.json`, `android/qt.lock` | Low | S | 버전과 해시의 핀이 매니페스트와 Android lock 파일 밖의 네 곳에 더 있습니다(DPF와 Mesa, 프로브의 플러그인, `build.yml`의 env, ASTRA의 참조 소스). `Test-VariantSync.ps1`은 이들을 보지 않습니다. 같은 qtbase 아카이브를 가리키는 `android/qt.lock`과 `reference-sources.json`은 버전과 URL만 견주고 해시는 견주지 않습니다. `[보고]` | DPF와 Mesa의 핀을 `simd-variants.psd1`의 `Shared`로 옮기거나, 매니페스트 머리에 핀을 가진 파일로 이 넷을 적습니다 |
| TD-213 | NEW | 5 | `android/scripts/build-deps.sh:20`, `android/scripts/build-vst-audio.sh:17` | Low | S | `ANDROID_NDK_ROOT`가 없을 때의 기본값이 한 개발자의 Termux 홈(`/data/data/com.termux/files/home/qt-android/sdk/ndk/27.2.12479018`)입니다. 다른 환경에서는 변수가 빠졌다는 말 대신 toolchain 파일이 없다는 오류가 납니다. `[코드]` | 기본값을 빼고, 변수가 없으면 그 이름을 대며 멈춥니다 |
| TD-214 | NEW | 6 | `Editor/widgets/cards/HilbertCardEditor.cpp:325-333`, `:132-215`, `Editor/widgets/cards/ConvolutionReadout.h:46-55`, `:66-70`, `:99`, `Editor/helpers/BackgroundProbe.cpp:186-203` | Low | S | 카드의 UI 스레드 작업 둘입니다. Hilbert 카드는 `setChannelFlow`가 올 때마다 이전 흐름과 견주지 않고 chip 선택자 둘을 다시 만듭니다. TD-161이 다른 네 카드에서 없앤 것과 같은 모양입니다. Convolution 판독은 판정 cache가 찰 때까지 갱신마다 stat과 `openSndfile`을 하고, 50만 샘플 이하의 파일이면 전체 `classifyFile`까지 UI 스레드에서 합니다. 그보다 큰 파일의 분류는 하나뿐인 File probe 줄에서 돌아 다른 카드의 probe가 그 뒤에 섭니다. 걸리는 시간은 재지 않았습니다. `[보고]` | Hilbert 카드는 마지막 `namesInScope`를 두고 같으면 돌아옵니다(`ChannelCardEditor.cpp:93`처럼). 판독은 foreground 분기의 시간을 먼저 재고, 한 프레임을 넘으면 한도를 낮춥니다 |
| TD-215 | NEW | 6 | `asio/HostUiThread.cpp:98-113` | Low | S | `HostUiThread::call`은 UI 스레드의 작업이 끝나기를 기한 없이 기다립니다. 그 작업은 플러그인의 편집기 코드를 부르므로, 플러그인이 UI 스레드에서 멈추면 편집 서버의 요청 스레드가 함께 멈추고 클라이언트는 자기 쪽 제한 시간으로만 빠져나옵니다. `[코드]` | `wait_for`에 기한을 주고, 넘으면 그 인스턴스를 결함으로 다뤄 버립니다. 결함 난 인스턴스를 버리는 처리는 서버에 이미 있습니다(`asio/HostEditServer.cpp:234-247`) |
| TD-216 | NEW | 7 | `vst/PanelOpening.cpp:15-22`, `vst/PanelOpening.h:21-24`, `Editor/widgets/cards/VSTPluginSession.cpp:449-454`, `:518-524`, `vst/VSTPluginInstance.h:164-170` | Low | S | `writeToEffect`는 플러그인이 저장된 상태를 거절하면 이유를 돌려주는데(`StateRestoreResult`), 패널을 여는 쪽은 그것을 버립니다. 세션의 lambda 둘은 반환값을 받지 않고, `openPanel`은 언제나 빈 결과를 돌려줍니다. 패널은 플러그인의 기본 상태로 열리고 사용자에게는 아무 말이 없습니다. 거기서 OK를 누르면 기본 상태가 저장된 설정을 덮게 됩니다(저장 흐름에서 추론했습니다). `[코드]` | `PanelOpenSteps::restoreState`가 `StateRestoreResult`를 돌려주게 하고 `PanelOpenResult`에 실어, 패널이 저장된 상태를 불러오지 못했다고 알리게 합니다. 엔진 쪽과 같은 정책으로 맞추는 일은 C3입니다 |
| TD-217 | NEW | 7 | `ConfigCheck/ConfigChecker.cpp:1105-1117`, `filters/IrCache.cpp:445-449`, `Editor/widgets/cards/VstCardBackendIsolated.cpp:1258-1261`, `:1315-1319`, `:1333-1336` | Low | S | 예외의 내용을 버리는 자리 다섯입니다. `checkConfiguration`은 잡은 예외의 `what()`을 결과에 싣지 않고, IR 변환은 `std::exception`을 잡아 고정된 문장으로만 거절하며, isolated backend의 세 `catch (...)`는 아무것도 적지 않습니다. `[코드]`(IrCache), `[보고]`(나머지) | 잡은 글을 로그나 결과에 남깁니다. `catch (...)` 셋은 `std::exception`을 먼저 잡아 `what()`을 적습니다 |
| TD-218 | NEW | 7 | `EqualizerAPOHost/main.cpp:33-36`, `VoicemeeterClient/VoicemeeterClient.cpp:46-78`, `Editor/helpers/CrashHandler.cpp:172-182` | Low | S | 엔진 호스트(서드파티 플러그인을 올리고 로그온 때부터 상주합니다)와 VoicemeeterClient에는 crash handler가 없습니다. `docs/features/asio.md:742-744`는 호스트의 crash를 일어나는 일로 다루는데, 일어나도 dump나 보고가 남지 않습니다. `CrashHandler`는 Qt에 기대지 않는데 `Editor/helpers/`에 있고 세 앱이 그것을 컴파일합니다. `[보고]` | `CrashHandler`를 `services/diagnostics/`로 옮기고 두 프로세스의 시작에서 설치합니다(질문 16) |
| TD-219 | NEW | 7 | `asio/WasapiExclusiveTarget.cpp:489-501`, `:1739-1745`, `:1782-1786`, `:1808-1819`, `:2122-2206` | Low | M | 스트림을 끝내는 HRESULT는 `AUDCLNT_E_DEVICE_INVALIDATED` 하나입니다. `getRenderBuffer`, `releaseRenderBuffer`, `getNextPacketSize`의 다른 실패는 `noteDeviceResult`에 적혔다가 버려집니다. 장치가 신호를 계속 주면 스트림은 소리 없이 돌고 `outputMisses`만 올라갑니다. 로그도 reset 요청도 없습니다. 스트림이 스스로 끝날 때에도 로그가 남지 않습니다. 실제 장치로는 확인하지 못했습니다(질문 17). `[보고]` | `StreamHealthJudge::judgeWait`가 실패한 주기를 timeout처럼 세어 N번이면 `DeviceLost`를 돌려주게 하고, 스트림이 끝나는 자리에서 이유를 한 줄 적습니다. `FakeEndpointClient` case를 하나 더합니다 |
| TD-220 | NEW | 7 | `asio/HostControlServer.cpp:145-146`, `:167-171`, `asio/HostEditServer.cpp:1023-1027`, `:1048-1052` | Low | S | 두 서버의 accept loop는 `CreateEventW`가 실패하거나 `WAIT_FAILED`가 오면 2를 돌려주고 끝나는데 로그를 남기지 않습니다. 호스트는 떠 있고 pipe는 더 받지 않는 상태가 흔적 없이 생깁니다. `[보고]` | 두 자리에서 `GetLastError`를 적습니다. loop를 하나로 합치는 일은 `ARCHITECTURE_AUDIT.md` C5입니다 |
| TD-221 | NEW | 7 | `asio/HostEditServer.cpp:392-397`, `:776-783`, `asio/HostPanel.cpp:127` | Low | S | 편집 서버는 요청 loop에서 잡은 모든 `std::exception`을 "plug-in ... threw a C++ exception"으로 적고 `PluginFailed`로 답합니다. 호스트 자신의 실패(할당, pipe 쓰기, codec)도 플러그인 탓으로 기록됩니다. `[코드]` | 플러그인 호출은 이미 `EditPlugin::guarded`를 거치므로, 그 밖에서 잡힌 예외는 호스트의 실패로 적고 다른 상태로 답합니다. 거부 이유를 값으로 넘기는 일은 C2입니다 |
| TD-222 | NEW | 7 | `ConfigCheck/PluginLauncher/PluginLauncher.cpp:63-75`, `ConfigCheck/FolderSnapshot.cpp:98-123`, `ConfigCheck/EditReview.cpp:294-297` | Low | S | ConfigCheck 쪽에서 읽기 실패가 성공처럼 지나가는 자리 둘입니다. launcher의 `printFile`은 `ReadFile`이 실패하면 loop를 끝내고 성공을 돌려줘, 잘린 reference가 온전한 것처럼 AI에게 갑니다. `FolderSnapshot::take`는 한도를 넘거나 읽지 못한 파일을 `allRead`를 내리지 않은 채 건너뜁니다. 그 파일은 앞뒤 snapshot 어느 쪽에도 없으므로, 셸 명령이 그 파일을 바꿔도 검토에서 빠집니다. `[코드]` | `printFile`은 `ReadFile`의 실패를 `failed`로 돌려주고(launcher를 고치면 `Build-PluginLauncher.ps1`로 다시 빌드해 함께 커밋합니다), `take`는 읽지 못한 파일이 있으면 `allRead = false`로 둡니다 |
| TD-223 | NEW | 7 | `.github/scripts/Publish-Release.ps1:15-29` | Low | S | `gh release view`가 어떤 이유로든 실패하면 릴리스가 없다고 읽고 `$LASTEXITCODE`를 0으로 되돌립니다. 인증 실패나 API 오류 때 계획은 모든 채널이 빠졌다고 답하고, job은 이미 올라간 채널을 다시 묶어 올리려 합니다. 마지막의 완성 검사는 같은 경우에 실패로 끝나므로 조용히 지나가지는 않습니다. `[코드]` | stderr를 받아 릴리스가 없다는 답일 때만 없는 것으로 읽고, 다른 실패는 throw합니다 |
| TD-224 | NEW | 8 | `asio/Win32HostLink.cpp:185-189`, `:199-208` | Low | S | 래퍼는 stream ring의 mapping이 이미 있으면 거절하는데(`ERROR_ALREADY_EXISTS`), 같은 이름에서 나온 event들은 이미 있어도 그대로 받아 씁니다. 같은 세션의 다른 프로세스가 event를 먼저 만들어 두면 래퍼는 그 객체로 호스트와 신호를 주고받습니다. 영향은 그 스트림이 멈추거나 깨지는 데 그칩니다. ring 이름을 미리 알 수 있는지는 확인하지 못했습니다. `[코드]` | `CreateEventW` 뒤에 `ERROR_ALREADY_EXISTS`를 mapping과 같게 거절합니다 |
| TD-225 | NEW | 8 | `Benchmark/Benchmark.cpp:386-389`, `:369-370` | Low | S | 콘솔 Benchmark는 `GetTempPathA`의 결과를 보지 않고 255바이트 버퍼를 문자열로 읽습니다. 임시 폴더의 이름이 그보다 길거나 호출이 실패하면 초기화되지 않은 메모리를 읽습니다. CSV를 쓰는 `ofstream`도 열렸는지 보지 않아, 쓸 수 없는 자리를 주면 말없이 아무것도 쓰지 않습니다. 개발 도구라 영향은 작습니다. `[코드]` | `std::filesystem::temp_directory_path()`를 쓰고, CSV는 열지 못하면 오류로 끝냅니다. 380줄짜리 `main`(TD-38)을 나눌 때 함께 고칩니다 |
| TD-226 | NEW | 9 | `.github/workflows/biweekly-audit.yml:519-536`, `CLAUDE.md:128` | Low | S | 격주 감사에 주는 프롬프트의 환경 설명이 저장소와 어긋납니다. Qt 앱을 둘로 적고(BenchmarkApp이 빠졌습니다), 의존성 목록에 ASIO SDK가 없으며, `CLAUDE.md`가 테스트 실행 파일의 PATH 설정을 적었다고 하는데 `CLAUDE.md:128`은 PATH가 필요 없다고 적습니다. Qt의 위치에는 버전이 글자 그대로 들어 있습니다. 이 프롬프트가 쓰라고 하는 `Build-Solution.ps1`이 이 세션에서 exit 1로 끝나는 것은 TD-184에 적었습니다. `[코드]` | 세 문장을 고치고 Qt의 위치는 `QT_ROOT`로 가리킵니다 |
| TD-227 | NEW | 9 | `setup-build.ps1:128-129`, `docs/LocalDependencySetup.md:41`, `docs/ConvolutionRegressionTests.md:20-22`, `README.md:16-20` | Low | S | 문서 네 곳이 저장소와 어긋납니다. `setup-build.ps1`의 끝 안내와 `docs/LocalDependencySetup.md`는 Qt 앱을 Editor와 DeviceSelector 둘로 적습니다. `docs/ConvolutionRegressionTests.md`는 MSBuild를 한 PC의 절대 위치로 부릅니다. README의 '지금 진행 중인 작업'은 2026-12-02 감사(#566)를 처리한 이야기에서 끝나고, 그 뒤의 감사(#669)와 그 처리(#670, #671)는 없습니다. `[코드]` | 네 곳을 고칩니다. README는 규칙대로 영어판과 한국어판을 함께 고칩니다 |
| TD-228 | NEW | 9 | `filters/DitherCommand.h:50-52`, `audio/SilenceLevel.h:14-16`, `services/registry/RegistrySettings.h:22`, `:27`, `platform/windows/NamedPipeSecurity.h:40-41`, `:54-57`, `android/session/VstSelfTest.cpp:27`, `Editor/helpers/PanelFeedEngine.cpp:324`, `android/session/VstEditCore.cpp:456-458`, `devices/AsioAPOInfo.h:68-77`, `Installer/AutoInstaller.cpp:391`, `asio/DriftFollower.h:143-146`, `asio/WasapiExclusiveTarget.h:421`, `docs/ErrorHandlingPolicy.md:38`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp:311-319`, `Editor/widgets/cards/ConvolutionReadout.h:76`, `:145`, `Editor/helpers/BackgroundProbe.h:47`, `Editor/widgets/CommandRowInfo.h:56-59`, `common.pri:1`, `:7`, `.github/workflows/android.yml:774-777`, `.github/simd-variants.psd1:13-30`, `:74-84`, `.github/workflows/codeql.yml:63-64` | Low | S | 코드와 어긋난 주석이 25곳입니다(엔진과 ConfigCheck 6, VST와 Android 3, ASIO·장치·설치기 5, Qt 앱 7, CI와 빌드 파일 4). 예를 다섯 들면, 이제 없는 세 인자 `parse`를 설명하는 주석(`DitherCommand.h:50-52`), 지워진 접근자들의 주석(`AsioAPOInfo.h:68-77`), 코드가 이름 붙은 상수로 바뀐 뒤에도 남은 "1.75 periods"(`WasapiExclusiveTarget.h:421`), Qt 앱 둘을 위한 파일이라고 적은 `common.pri:1`, 설명하는 job보다 45줄 위에 놓인 주석(`android.yml:774-777`)입니다. `[코드]`(`DitherCommand.h`), `[보고]`(나머지) | 적힌 자리를 고치거나 지웁니다 |
| TD-229 | NEW | 9 | `Editor/widgets/CommandRowInfo.h:87-93`, `Editor/skins/HeritageSkin.h:9`, `Editor/widgets/FilterRowGuiPolicy.h:10`, `Editor/widgets/cards/VSTPanelIntent.h:10`, `Editor/widgets/cards/AllPassCardEditor.cpp:77-82` | Low | M | 코드가 아닌 편집의 내력을 적은 주석입니다. Qt 앱 범위에서 'used to'가 약 77번, 'no longer'가 35번, 'was removed'가 8번 나오고(기준 뒤에 는 것은 셋쯤입니다), 엔진 쪽에 내력 문장이 15개쯤, VST와 Android 쪽에 10개쯤 있습니다. 까닭을 적은 주석과 감사 ID를 인용한 주석은 세지 않았습니다. `[보고]` | 파일을 고칠 때 그 파일의 내력 주석을 지우거나 지금 왜 이런지로 고쳐 씁니다. 한꺼번에 지우는 PR은 리뷰할 수 없으므로 권하지 않습니다 |
| TD-230 | NEW | 10 | `engine/FilterEngine.Configuration.cpp:311-317`, `:330-336`, `:531-537`, `:648-654` | Low | S | 팩토리마다 hook을 불러 받은 필터를 `addFilters`에 넘기는 loop가 네 번 같은 모양으로 적혀 있고, 다른 것은 부르는 hook뿐입니다. 반복자를 손으로 돌리는 모양이기도 합니다. `[코드]`(첫 자리), `[보고]`(나머지) | hook을 받는 함수 하나로 모으고 범위 기반 for를 씁니다 |
| TD-231 | NEW | 10 | `Editor/widgets/cards/VSTCardEditor.cpp`, `Editor/MainWindowParts/MainWindow.Preferences.cpp`, `Editor/widgets/cards/MultiConvolutionCardEditor.cpp`, `Editor/widgets/cards/IncludeCardEditor.cpp`, `Editor/widgets/cards/StageCardEditor.cpp:56`, `docs/CodeRules.ko.md:408` | Low | M | Legacy 편집기(`Editor/guis/`) 밖의 Qt 앱 코드에 문자열로 쓴 `SIGNAL()`과 `SLOT()` 연결이 63번 있습니다. `docs/CodeRules.ko.md:408`은 이런 연결이 실행할 때에야 검사된다고 적었고, 새 코드(`StageCardEditor.cpp:56`)에도 들어왔습니다. 많은 파일은 `VSTCardEditor.cpp`(8번), `MainWindow.Preferences.cpp`(6번), `MultiConvolutionCardEditor.cpp`, `IncludeCardEditor.cpp`, `AllPassCardEditor.cpp`(각 5번)입니다. `[코드]` | 파일 하나씩 함수 포인터 연결로 바꿉니다. clazy의 `old-style-connect` 검사가 자리를 찾아 줍니다(이 저장소에서 돌려 보지는 못했습니다) |
| TD-232 | NEW | 10 | `filters/loudnessCorrection/LoudnessCorrectionFilter.h:66-68`, `filters/BiQuadFilter.h:34`, `filters/ConvolutionFilter.h:45`, `filters/IIRFilter.h:30`, `filters/PreampFilter.h:33`, `filters/NewChannelFilter.h:20`, `:22`, `filters/DynamicsFilter.h:39`, `filters/DynamicsFilter.cpp:80` | Low | S | 필터 헤더의 작은 어긋남입니다. 재정의 셋이 `override` 없이 `virtual`로 선언돼 있고, 재정의 여섯은 `IFilter`의 기본 동작을 그대로 다시 적습니다. Dynamics의 factory는 다른 필터와 달리 필터 파일 안에 있습니다. `[보고]` | `override`를 붙이고 기본 동작을 다시 적은 여섯을 지웁니다. clang-tidy의 `modernize-use-override`가 같은 자리를 찾습니다 |

---

## 기준 이후 해결된 것

기준의 76건 가운데 58건이 지금 코드에는 해당하지 않습니다. 고친 커밋은 따로 적지 않으면 `797ad3bf`(#670)입니다. 줄 번호는 하위 감사가 보고한 것이고, 주 감사자는 TD-90, TD-123, TD-127, TD-144의 자리를 직접 읽었습니다. 근거로 든 C++ 테스트는 이번에 통과한 스위트에 들어 있고, Pester 테스트와 Android 쪽 단계는 돌리지 않았습니다.

- **TD-04:** hook의 실행과 넘겨주기가 주입할 수 있는 `winutil::ElevatedLauncher`를 거치고(`platform/windows/ElevatedLaunch.h:14-20`, `Editor/import/LegacyMigration.cpp:340-374`), fake로 시험합니다(`Tests/EditorLogicTests/LegacyMigrationHookTests.cpp:121-196`). 실제 UAC 창을 띄우는 게이트는 없습니다.
- **TD-34:** 재설치가 `DeviceChange::apply`를 거칩니다(`DeviceSelector/DeviceTestDialog.cpp:78-80`).
- **TD-35:** `.github/workflows/audio-uninstall-repro.yml:256`, `:260`, `:422`, `:426`이 채널을 `Resolve-BuildVariant`에서 받습니다.
- **TD-48:** Dither와 SpatialObjects의 codec이 `parse(command, parameters, out, error)` 모양을 따르고 팩토리가 keyword를 먼저 봅니다(`filters/DitherCommand.cpp:47-90`, `filters/DitherFilterFactory.cpp:30-35`, `filters/SpatialObjectsCommand.cpp:74-83`). 남은 옛 필드는 TD-202에 적었습니다.
- **TD-78:** `.github/scripts/Tests/ChangelogSections.Tests.ps1:36-50`이 CHANGELOG의 절을 원격 태그에 견줍니다. 버전 커밋을 빌드보다 먼저 push하는 것은 그대로이고 의도입니다.
- **TD-80:** `services/diagnostics/InstallDiagnostics.cpp:348`, `Installer/AutoInstallerLogic.cpp:124-141`, 결과 확인은 `Installer/AutoInstaller.cpp:405`, `:551`입니다.
- **TD-90:** 기준이 지목한 자리가 모두 가드 안에 있습니다. VST3 `initializeImpl`의 플러그인 호출(`vst/VST3Instance.cpp:49-190`, catch는 `:200-210`), 모듈 적재(`vst/VSTPluginLibrary.cpp:335-383`), 협상(`vst/VSTPluginInstance.cpp:113-167`), metadata(`vst/InstanceBringUp.cpp:116-122`)이고, fixture가 단계마다 있습니다(`Tests/HybridConvTests/Vst3HostTests.cpp:557-560`, `:796-825`). 해제 쪽에 남은 같은 종류의 문제는 TD-181에 새 번호로 적었습니다.
- **TD-119:** 편집 서버의 플러그인 호출이 모두 `EditPlugin::guarded`를 거치고(`asio/HostEditServer.cpp:213-227`) 결함 난 인스턴스는 버려집니다(`:234-247`). 테스트는 `Tests/HybridConvTests/HostEditServerTests.cpp:113-171`입니다.
- **TD-120:** 열 sheet가 모두 `QToolButton[chipRow="true"]`에 평상, 선택, 비활성 규칙을 갖고(`Editor/skins/studio/qss/studio_dark.qss:1712-1770` 등) `ChipSheetTests`가 고정합니다(`338dc2f4`). gallery 그림은 이번에 다시 보지 않았습니다.
- **TD-121:** mutex에 명시한 SDDL과 낮은 권한으로 여는 대안, '다른 계정' 문구가 붙었습니다(`services/power/ProcessorFloor.cpp:208-221`, `:237-241`, `:348-358`). 계정 둘로 실행하지는 못했습니다.
- **TD-122:** `asio/WasapiExclusiveTarget.cpp:1739-1745`, 테스트는 `Tests/AsioTests/AsioTests.cpp:2109-2138`입니다. 다른 HRESULT의 처리는 TD-219에 적었습니다.
- **TD-123:** `Editor/widgets/ChannelFlow.cpp:211-223`에 SpatialObjects 분기가 있고 `Tests/EditorLogicTests/ChannelFlowTests.cpp:45`가 확인합니다. 엔진의 규칙을 Editor가 다시 적는 구조는 `ARCHITECTURE_AUDIT.md` C1입니다.
- **TD-124:** `android.yml:732`가 host에서 QuantumAdapterTests를 돌리고, fixture가 필요 없는 테스트 둘이 host의 PluginFolderTests로 옮겨졌습니다(`Tests/PluginFolderTests/PluginFolderTests.cpp:110`, `:156`).
- **TD-125:** `CLAUDE.md`에 `android/` 항목, Qt 앱 셋, `New-VelopackRelease.ps1`이 들어갔고 `Invoke-MemcheckTests.ps1:56`에 `#requires -Version 7.0`이 붙었습니다. 그 뒤에 생긴 어긋남은 TD-185입니다.
- **TD-126:** `android.yml:785-817`이 host Editor를 빌드하고 `--phone-touch-check`를 돌립니다.
- **TD-127:** Windows 런타임 스위트의 건너뛰기를 세고 목록과 견줍니다(`.github/expected-test-skips.psd1:12-26`, `.github/scripts/TestExecution.psm1:136-176`, `Build-Solution.ps1:150-156`). 이번 실행에서 게이트가 실제로 작동했습니다. 빈자리는 TD-184와 TD-203입니다.
- **TD-128:** `Editor/android/gradle/verification-metadata.xml`, `.github/dependabot.yml:16-28`, `android.yml:555-560`, `:578-595`입니다.
- **TD-130:** 편집 서버는 `--edit-pipe`를 줄 때만 뜨고(`EqualizerAPOHost/main.cpp:55`, `:86`) 무결성이 낮은 클라이언트를 거절합니다(`platform/windows/NamedPipeSecurity.h:117-205`, 테스트 `HostEditServerTests.cpp:217`).
- **TD-131:** 제어 서버는 실패한 accept를 적고 계속 돌며(`asio/HostControlServer.cpp:153-154`, `:163-164`) 편집 서버는 다음 instance를 먼저 만듭니다(`asio/HostEditServer.cpp:1064-1071`). loop가 말없이 끝나는 자리는 TD-220입니다.
- **TD-132:** `.github/scripts/Test-SourceSync.ps1:107-207`이 CMake 목록을 견줍니다. 하위 감사가 돌려 exit 0을 받았습니다.
- **TD-133:** `check_relay`(`android/runtime/build.py:581-600`)가 `RELAY_FACTS`를 고정한 태그의 헤더와 견줍니다.
- **TD-134:** 디코더가 `vst/ChunkBase64.cpp:32-108` 하나입니다.
- **TD-135:** `filters/VSTPluginFilterFactoryPosix.cpp:52-61`이 `inspectPluginFile`을 부르고 다른 기계용 파일과 플러그인이 아닌 파일을 거절합니다.
- **TD-136:** Hello 앞의 크기 한도(`asio/HostEditServer.cpp:948-953`, 테스트 `HostEditServerTests.cpp:199`), 클라이언트는 예외가 나면 세션을 버립니다(`vst/winehost/HostEditClient.cpp:418-423`).
- **TD-137:** `PluginFolder::install`이 원인을 이름으로 돌려주고 errno를 적습니다(`vst/isolated/PluginFolder.cpp:329`, `:332`, `:366`, `:407-421`). isolated backend의 남은 세 자리는 TD-217입니다.
- **TD-140:** `asio/DriftFollower.h:50-52`, `asio/DriftFollower.cpp:406`, `:416`, `asio/WasapiExclusiveTarget.cpp:2154`입니다.
- **TD-141:** `asio/WasapiExclusiveTarget.cpp:508-511`, `:1339-1340`, `:1363-1364`, `asio/AsioWrapper.cpp:1195-1199`입니다.
- **TD-143:** 접근자는 `getEntryOptions`와 `setEntryOptions`만 남았고(`devices/AsioAPOInfo.h:78-79`) `RegistryChosenRates`는 구체 클래스입니다(`asio/ChosenRates.h:35`).
- **TD-144:** 동적인 글은 `javaStringUtf8`을 거치고(`android/session/JniString.h:14-20`) 모르는 상태 이름은 로그에 남습니다(`Editor/phone/AndroidAppUpdates.cpp:52-64`). 상태를 JNI 호출 여러 번으로 읽는 것은 그대로입니다.
- **TD-146:** 평소의 줄은 trace로 내려갔습니다(`EqualizerAPO/EqualizerAPO.cpp:510`, `:523`, `:547`, `EqualizerAPO/SpatialObjectTap.cpp:197`, `:201`, `:225`).
- **TD-147:** 상수 하나와 비교 하나입니다(`audio/SilenceLevel.h:21-33`, `filters/DitherFilter.cpp:98`).
- **TD-148:** 동작은 그대로이고, 롤백 없이 CPU 옵션을 먼저 적용하는 것이 의도라는 결정이 그 자리에 적혔습니다(`engine/FilterEngine.Configuration.cpp:273-278`).
- **TD-149:** 옵션 표 하나와 `readOption` 하나입니다(`services/registry/RegistrySettings.cpp:24-33`, `:70-84`).
- **TD-150:** `toWideString(e.what()`이 남아 있지 않습니다(`engine/FilterEngine.Configuration.cpp:618`, `:706`은 `text::fromUtf8`을 씁니다).
- **TD-152:** gain의 범위와 유한성 검사가 들어갔습니다(`filters/SpatialObjectsCommand.cpp:162-165`, `:175-177`).
- **TD-153:** `EngineHost::Android`가 있고 쓰입니다(`engine/FilterEngine.h:52-62`, `android/session/SessionCore.cpp:143`).
- **TD-154:** `helperLaunch`가 두 인자이고(`services/shell/UnelevatedLaunch.h:28-35`) `guardedAccess`를 함께 쓰며(`platform/windows/GuardedRead.h:21-48`) `DeviceSelector/ReceiveThread.*`는 지워졌습니다.
- **TD-155:** RAII 핸들입니다(`diagnostics/benchmark/MeasurementRun.cpp:25-28`, `:100-107`, `services/power/ProcessorFloor.cpp:142`, `:213`).
- **TD-156:** `devices/DeviceTestReceiver.cpp:212-220`, 기한 있는 정지는 `:46-64`입니다.
- **TD-157:** `gotFrames == chunkFrameCapacity`입니다(`filters/IrCache.cpp:387`, `:406`).
- **TD-159:** watchdog과 기한 있는 종료입니다(`BenchmarkApp/BenchRunner.cpp:29-31`, `:76-83`, `:265-277`).
- **TD-161:** 네 카드가 이전 흐름과 견줍니다(`Editor/widgets/cards/ChannelCardEditor.cpp:93`, `NewChannelCardEditor.cpp:93`, `MultiConvolutionCardEditor.cpp:155`, `SendCardEditor.cpp:290`). Hilbert 카드에 남은 같은 모양은 TD-214입니다.
- **TD-162:** `Editor/helpers/BackgroundProbe.h:19-22`, `:36-41`, 쓰는 자리는 `Editor/MainWindow.cpp:401`, `:559`입니다.
- **TD-163:** default 없는 switch와 종류 표입니다(`Editor/skins/matrix/MatrixSkin.CommandRows.cpp:42-105`, `Editor/widgets/FilterCardKind.h:71-105`, 테스트 `FilterCommandCatalogTests.cpp:104-121`).
- **TD-165:** Matrix와 Minimal의 `*.FileDialog.cpp`가 지워졌습니다(`Editor/skins/shared/SkinFileIcons.h:71-77`).
- **TD-166:** `Editor/widgets/SpatialFieldRefresh.cpp`가 살아 있을 때 33 ms, 쉴 때 500 ms로 poll합니다(`338dc2f4`, 테스트 `SpatialFieldRefreshTests.cpp`).
- **TD-167:** `Editor/widgets/cards/ChipRow.cpp`를 세 카드가 씁니다(`338dc2f4`).
- **TD-168:** 지목한 주석을 다시 읽었고 코드와 맞습니다(`DeviceSelector/main.cpp:58-59`, `services/app/QtAppBootstrap.h:30-31`, `BenchmarkApp/BenchRunner.h:71-74`).
- **TD-169:** `.github/scripts/Test-SourceSync.ps1:299`, `.github/workflows/build.yml:292`, `:398`, `.github/scripts/ReleaseAssets.psm1:56`입니다.
- **TD-170:** 지목한 자리는 고쳐졌습니다(`Editor/widgets/ChannelFlow.h:7-15`, `Editor/skins/ISkin.cpp:433-436`, `Editor/FilterTable.cpp:690-694` 등). 같은 종류의 주석이 다른 자리에 있는 것은 TD-229입니다.
- **TD-172:** `.github/scripts/Test-VariantSync.ps1:193-229`이 공유 핀 넷을 견줍니다. 하위 감사가 돌려 exit 0을 받았습니다.
- **TD-173:** `.github/scripts/Tests/ScriptIntegrity.Tests.ps1:54-87`, `android/scripts/test-publish-beta.sh:12-14`입니다.
- **TD-174:** `.github/scripts/Test-SourceSync.ps1:470-483`이 `EAPO_*` 환경 변수 61개를 견줍니다.
- **TD-175:** ASTRA의 job이 모두 `ubuntu-24.04`에서 돌고(`.github/workflows/astra-review.yml:48`, `:84`, `:188`) 컴파일러 판이 기록됩니다(`android.yml:262-268`). apt 패키지는 판을 고정하지 않은 채입니다.
- **TD-176:** `.github/workflows/publish-gallery.yml:22`가 `permissions: {}`입니다.
- **TD-177:** `Tests/AsioSupport/Rig.h:22`, `:42`를 AsioTests 파일 넷이 쓰고 `Tests/PluginFolderTests/PluginFolderFixtures.h`가 생겼습니다.
- **TD-178:** `README.md:236-250`, `:374-376`, `CONTRIBUTING.md:217-218`이 고쳐졌고 ADR은 `docs/adr/0003-android-port.md`로 번호가 바뀌었습니다.
- **TD-179:** `Tests/EngineOrchestrationTests/DeviceTestRunTests.cpp:222-273`의 검사 넷입니다.

---

## 고칠 것이 다섯뿐이라면

아래의 코드는 고칠 모양을 보이는 밑그림입니다. 형과 함수의 이름은 실제 코드에 맞춰야 하고, 이 감사는 어느 것도 저장소에 적용하지 않았습니다.

### 1. TD-180: 변환 비율의 내림 쪽에도 한도 두기

`rateRatio`는 약분한 비율의 한쪽만 봅니다. `Kernel`의 크기는 두 쪽 가운데 큰 값으로 정해지므로, 한도는 두 쪽에 모두 걸어야 뜻이 있습니다.

```cpp
// dsp/IrRateConversion.cpp
         const unsigned divisor = std::gcd(in, out);
-        if (out / divisor > 4096)
+        // Kernel은 max(up, down)으로 길이를 정합니다. 한쪽만 막으면 다른 쪽이 길이를 키웁니다.
+        if (out / divisor > 4096 || in / divisor > 4096)
             return {};
         return {out / divisor, in / divisor};
```

실제로 쓰이는 레이트의 쌍은 이 한도 안에 있습니다. 44.1 kHz와 768 kHz 사이가 147과 2560이고, 그 쌍을 한도의 근거로 적은 주석이 `asio/RateConverter.h:42`에 있습니다. 테스트는 지원 범위를 보는 자리에 두 줄을 더합니다.

```cpp
// Tests/HybridConvTests/IrRateConversionTests.cpp, :56 근처
harness.expectFalse(irRateConversionSupported(4800012, 44100), "a down factor above the limit is refused");   // 525 / 57143
harness.expectTrue(irRateConversionSupported(768000, 44100), "the widest real pair still converts");         // 147 / 2560
```

덧붙여 `convertIrRate`에서 결과 길이 검사(:280)를 `Kernel`을 만드는 줄(:273)보다 앞으로 옮기면, 비율이 한도 안이어도 결과가 너무 긴 경우에 `Kernel`을 만들지 않고 거절합니다. Editor의 카드(`IrRateVerdict.cpp:63`)는 같은 함수를 부르므로 따로 고칠 것이 없습니다.

### 2. TD-181: VST3 해제를 초기화와 같은 가드 안으로

초기화 쪽은 이미 세 가지를 갖췄습니다. mutex를 `__finally`로 푸는 `underSetupLock`, 결함을 값으로 돌려주는 가드, 결함 난 객체에 다시 들어가지 않는 `detachAfterSetupFault()`입니다. 해제 쪽이 같은 셋을 쓰게 합니다.

```cpp
// vst/VST3Lifecycle.cpp
 void VST3Lifecycle::stopProcessing()
 {
-    lock_guard<std::mutex> lock(mutex);
-    /* setProcessing(false), deactivateLocked() */
+    underSetupLock([&] { /* 같은 본문 */ });   // SEH가 지나가도 __finally가 mutex를 풉니다
 }
 // beginEditorSession, endEditorSession도 같게 바꿉니다
```

```cpp
// vst/VSTPluginInstance.h
-    void stopProcessingSafely() noexcept { pluginCallGuarded([&] { stopProcessing(); }); }
+    [[nodiscard]] auto stopProcessingSafely() noexcept { return pluginCallGuarded([&] { stopProcessing(); }); }
```

```cpp
// vst/VST3Instance.cpp
 void VST3Instance::releaseVST3()
 {
     clearCallbacks();
     stopEditing();
-    stopProcessingSafely();
+    if (!stopProcessingSafely())
+    {
+        detachAfterSetupFault();   // terminate도 release도 부르지 않습니다(detachImpl의 주석과 같은 까닭)
+        return;
+    }
     ...
-        vst3Controller->setComponentHandler(NULL);
+        if (!guarded("setComponentHandler", [&] { vst3Controller->setComponentHandler(NULL); })) return abandon();
     // disconnect, terminate, 마지막 release도 같은 모양으로 감쌉니다
```

`filters/VSTPluginFilter.cpp:788`과 `vst/VSTPluginInstance.cpp:265`의 호출자도 돌려받은 결과를 봐야 합니다. fixture에는 `setActive(false)`에서 죽는 모드와 `terminate`에서 죽는 모드를 더합니다. 지금의 `FaultActive`는 켤 때만 죽습니다(`Tests/TestVst3Plugin/TestVst3Plugin.cpp:746-748`). 그 두 모드로 `testEngineFaultContainment`가 설정을 두 번 이어 적재하게 하면, 잠긴 채 남은 mutex나 가드 밖의 `terminate`는 둘째 적재에서 드러납니다. 해제의 순서를 호출자마다 적지 않고 한 module에 두는 것은 `ARCHITECTURE_AUDIT.md`의 C3이고, 위의 수정은 그 전에 따로 넣을 수 있습니다.

### 3. TD-182: 다 올라갈 때까지 릴리스를 prerelease로 두기

마지막 단계는 이미 `gh release edit --prerelease=false --latest`를 부릅니다(`build.yml:1626`). 올리는 쪽만 맞추면 됩니다.

```powershell
# .github/scripts/New-VelopackRelease.ps1
     vpk upload github `
         ...
         --publish `
+        --pre `        # 플래그 이름은 vpk upload github --help로 확인해야 합니다
         --merge `
```

이렇게 하면 `/releases/latest/download/`는 설치기와 `SHA256SUMS.txt`와 노트가 다 붙을 때까지 앞 릴리스를 가리키고, 업데이터(`services/update/VelopackBootstrap.cpp:105`)는 prerelease를 보지 않으므로 마찬가지입니다. vpk에 그 플래그가 없으면 `gh release create --prerelease`로 빈 릴리스를 먼저 만들고 vpk가 `--merge`로 거기에 붙이게 합니다. 확인해야 할 것은 둘입니다. 다시 돌린 job이 prerelease 상태의 릴리스를 `gh release view`로 찾는지(`Publish-Release.ps1:16`), 그리고 `needs_notes`가 거짓인 재실행에서도 마지막 단계가 prerelease를 푸는지입니다. 뒤의 것은 `Assert release completeness` 단계에 prerelease가 아닌지 보는 조건 하나를 더하면 막힙니다.

### 4. TD-183: 커밋된 실행 파일을 다시 빌드해 견주기

```powershell
# .github/scripts/Tests/ClaudePlugin.Tests.ps1
It "ships the program that the current source builds" -Skip:(-not $IsWindows) {
    $program = Join-Path $Plugin "programs\eqapo-xt.exe"
    $committed = (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash
    & (Join-Path $PSScriptRoot "..\Build-PluginLauncher.ps1") -WorkspaceRoot $Repo
    (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash | Should -Be $committed
}
```

`Build-PluginLauncher.ps1`은 컴파일과 링크에 이미 `/Brepro`를 줍니다. 같은 컴파일러 판에서 같은 바이트가 나오는지는 이번에 확인하지 못했으므로 먼저 두 번 빌드해 견줘 봐야 합니다. 러너 이미지의 컴파일러가 바뀌어 바이트가 달라지면 이 검사가 실패하는데, 그때 다시 빌드해 커밋하는 것으로 충분합니다. 그것이 번거로우면 `built-from.txt`에 exe의 SHA-256과 `cl.exe`의 판을 함께 적고, 테스트가 기록된 해시와 커밋된 exe를 견주며 판이 같을 때만 다시 빌드하게 합니다. 어느 쪽이든 exe만 바꾼 커밋은 실패합니다.

### 5. TD-184, TD-226: 감사 세션이 자기 환경에서 통과하는 검증을 받게 하기

건너뛰기를 없애는 쪽이 목록에 더하는 쪽보다 낫습니다. deny ACE 검사는 어느 토큰에서도 돌아야 하는 검사이기 때문입니다.

```cpp
// Tests/EditorLogicTests/ConfigImportTests.cpp, deny ACE를 다는 자리 앞
// SeBackupPrivilege가 켜진 토큰은 폴더를 열 때 ACL 검사를 건너뜁니다. 이 프로세스에서만 끕니다.
disablePrivilegeForThisProcess(SE_BACKUP_NAME);   // OpenProcessToken + AdjustTokenPrivileges
```

끄고도 deny 항목이 통하지 않는 경우에만 지금의 건너뛰기가 남습니다. 그 전에 넣을 수 있는 한 줄짜리 수정은 목록입니다.

```powershell
# .github/expected-test-skips.psd1
     Expected = @(
+        # 감사 세션(biweekly-audit.yml의 bash 단계)의 토큰에서만 나옵니다.
+        'EditorLogicTests: the deny entry does not stop this process from listing the folder; the unreadable-resources check was skipped'
```

프롬프트(`biweekly-audit.yml:519-536`)는 Qt 앱을 셋으로, 의존성에 ASIO SDK를 더하고, PATH 이야기를 `CLAUDE.md:128`과 같게 고칩니다. 목록에만 더하는 경우에는 '이 줄이 나오면 실패가 아니다'라는 한 문장을 프롬프트에 함께 적어야, 다음 감사가 같은 원인을 다시 찾지 않습니다.

---

## 빨리 고칠 수 있는 것

공수가 S이고 심각도가 Medium 이상인 것입니다.

- [ ] **TD-180:** `rateRatio`가 내림 비율도 4096으로 제한하게 하고 테스트 두 줄을 더합니다.
- [ ] **TD-182:** 채널을 올리는 동안 릴리스를 prerelease로 두고 마지막 단계가 공개하게 합니다.
- [ ] **TD-183:** CI가 launcher를 다시 빌드해 커밋된 exe와 SHA-256을 견줍니다.
- [ ] **TD-184:** deny ACE 검사가 `SeBackupPrivilege`를 끄고 돌게 하거나, 그 이유 글을 `expected-test-skips.psd1`에 더합니다.
- [ ] **TD-185:** `CLAUDE.md:147`을 :112에 맞추고 :42의 범위를 적습니다(질문 1과 2의 답이 먼저입니다).

---

## 나빠 보이지만 괜찮은 것

기준의 28개 항목 가운데 근거 코드가 옮겨진 일곱을 다시 찾았고 모두 성립합니다(`asio/WasapiExclusiveTarget.cpp:1915-1941`의 rebridge, `asio/AsioWrapper.cpp:1193`과 `:1264`의 `needsBridge`, `filters/VSTPluginFilter.cpp:592-616`의 늦춘 결함 보고, phone 미리보기의 도우미, beacon reader의 다시 열기, `audio/SilenceLevel.h:21`과 `ApoFormat.h`의 서로 다른 무음 기준, `filters/MultiConvolutionFilter.cpp:203-208`). 나머지 21개는 이번에 다시 보지 않았습니다.

새로 적는 항목은 일곱입니다. 하위 감사가 보고한 것도 주 감사자가 근거 자리를 읽어 확인했습니다.

- **`VST3Lifecycle`이 `lock_guard` 대신 `mutex.lock()`과 `__try/__finally`를 씁니다**(`vst/VST3Lifecycle.cpp:22-34`, `:174-200`). RAII 규칙을 어긴 것으로 보이지만, 그 자리의 주석대로 `/EHsc`에서는 SEH가 지나갈 때 `lock_guard`의 소멸자가 돌지 않습니다. TD-181은 이 모양을 쓰지 않은 나머지 세 함수를 지목한 것입니다.
- **BassShape 줄을 팩토리가 두 번 parse합니다**(`filters/EffectFilterFactory.cpp:44-52`). 압축이 있는 줄인지 먼저 보고 아니면 일반 effect로 다시 보내는 것이고, 분석 모드에서 압축을 빼는 까닭(분석이 보내는 큰 impulse를 압축기가 줄이므로 조용한 소리가 받는 곡선을 보인다)이 :46-47에 적혀 있습니다.
- **릴리스 단계가 스크립트 뒤에 `exit 0`을 둡니다**(`.github/workflows/build.yml:1475`, `:1517`). 실패를 덮는 것으로 보이지만 스크립트는 `$ErrorActionPreference = "Stop"`으로 돌고 vpk의 실패를 throw합니다(`.github/scripts/New-VelopackRelease.ps1:263`). `exit 0`은 성공한 뒤에 남은 native 명령의 종료 코드를 지웁니다.
- **자동 감지 설치기가 같은 릴리스의 `SHA256SUMS.txt`로 내려받은 파일을 확인합니다**(`Installer/AutoInstallerLogic.cpp:259-286`). 릴리스를 바꿀 수 있는 공격자는 체크섬도 바꿀 수 있으므로 진위를 확인하지는 못합니다. :285-286의 주석이 이것이 온전함의 검사이고 진위의 검사가 아니라고 적었습니다.
- **편집 서버가 결함 난 플러그인 인스턴스를 해제하지 않고 버립니다**(`asio/HostEditServer.cpp:234-247`). 누수로 보이지만 결함 난 객체에 다시 들어가지 않으려는 것이고, `HostEditServerTests.cpp:113-171`이 그 뒤에도 서버가 답하는지 확인합니다.
- **한 번 올린 플러그인 DLL을 프로세스가 끝날 때까지 내리지 않습니다**(`EqualizerAPO/DllMain.cpp:47`, `vst/VSTPluginLibrary.cpp:147-162`). 누수로 보이지만 `vst/PluginResidency.h:9-35`가 까닭과 비용을 적었습니다. 어떤 플러그인은 `LoadLibraryW` 안에서 3초에서 18초를 쓰며 loader lock을 쥐므로, 스트림이 시작될 때마다 다시 올리면 audiodg의 모든 스레드 생성이 그만큼 기다립니다. 비용은 서비스를 다시 띄울 때까지 그 파일을 덮어쓸 수 없다는 것입니다.
- **`WindowsService`가 멈추지 않는 오디오 서비스의 프로세스를 끝냅니다**(`services/windows/WindowsService.cpp:177-182`). 2.94.1에서 2.111.0 사이의 판이 오디오 서비스에 세션 기록을 수백만 개 남기는 경우가 있었고, 그것을 버리는 서비스는 아주 오래 '멈추는 중'에 머뭅니다. 수정을 담은 업데이트가 거기서 멈추지 않게 오디오 서비스 하나만 끝낸다는 까닭이 그 줄들에 적혀 있습니다.

ConfigCheck가 엔진의 문구를 앞머리로 맞춰 거르는 것(`ConfigCheck/ConfigChecker.cpp:436`, `:449-450`)은 여기에 넣지 않았습니다. `ConfigCheckerTests.cpp:305-313`, `:335-338`, `:357-362`가 결과로 고정하고 있어 문구가 바뀌면 테스트가 실패하지만, 구조로는 `ARCHITECTURE_AUDIT.md`의 C2가 다루는 자리입니다.

---

## 메인테이너에게 묻는 것

기준의 질문 12개 가운데 아홉은 답이 났습니다. 질문 1, 2, 5, 6은 #670의 코드가(`--edit-pipe`, 명시한 SDDL, `audio/AudioObjectBeds.h`, 두 codec의 parse 모양), 질문 4는 `CONTRIBUTING.md:61-65`가, 질문 7은 `ChangelogSections.Tests.ps1`이, 질문 9는 `docs/adr/0003-android-port.md`가, 질문 10은 `Invoke-HeavyVstRealtime.ps1:374-379`(해시가 없으면 내려받은 설치기를 돌리지 않습니다)가 답했고, 질문 12는 이의가 없었습니다. 남은 셋(기준의 3, 8의 뒷부분, 11)은 아래 4, 5, 6에 다시 적었습니다.

1. **TD-185:** `CLAUDE.md:147`("단일 테스트 명령이 따로 정리되어 있지 않습니다")과 `CLAUDE.md:112`(`Build-Solution.ps1`이 런타임 스위트를 돌린다) 가운데 어느 쪽이 지금의 규칙입니까?
2. **TD-185:** `CLAUDE.md:42`의 "범용 `helpers/` 폴더는 사용하지 않습니다"는 저장소 루트의 공용 모듈에만 해당합니까, `Editor/helpers/`(파일 43개)도 옮길 대상입니까?
3. **`CLAUDE.md`의 범위:** :15-24의 끝난 TODO 목록은 기록으로 남기는 것입니까? :228은 응답 스타일이 이 프로젝트 밖에도 적용된다고 적고 :242는 퍼플렉시티 MCP를 쓰라고 적는데, 외부 기여자의 에이전트와 CI 세션(이 감사처럼 그 도구가 없는 환경)도 이 절을 따라야 합니까?
4. **TD-186:** `runtime/ipc/EngineBeacon.cpp:26`의 SDDL에만 owner 항목이 없습니다. 의도한 차이입니까? 세 beacon이 함께 쓸 함수가 어느 쪽을 따를지가 여기에 달려 있습니다.
5. **TD-193:** `decodeLines`가 Windows에서는 CP_ACP로 물러나고 POSIX에서는 UTF-16LE BOM을 읽습니다. 플랫폼마다 다르게 읽는 것이 의도입니까?
6. **`sameContainer`:** 기준의 질문 11이 그대로입니다. 이 함수가 `asioType`만 견주므로 32비트 그릇에 유효 24비트인 장치 형식이 32/32 후보를 가린다는 보고였고, 이번에도 실제 장치로 확인하지 못했습니다.
7. **TD-182:** 채널이 덜 올라간 릴리스가 잠시 공개되는 것은 받아들인 동작입니까? 받아들인 것이면 그 까닭을 `New-VelopackRelease.ps1`에 적어 두면 다음 감사가 다시 묻지 않습니다.
8. **TD-184:** 감사 세션의 실행도 hosted runner의 건너뛰기 목록으로 판정해야 합니까, 감사 세션에서는 목록 없이 건너뛰기를 적기만 해야 합니까?
9. **TD-188:** `Editor/tests/`의 테스트 둘은 돌릴 것입니까, 지울 것입니까?
10. **TD-180:** 약분한 내림 비율이 4096을 넘는 IR을 지원해야 하는 경우가 있습니까? 흔한 레이트의 쌍에서는 찾지 못했습니다.
11. **TD-195:** IIR 카드가 `Filter N:`을 `Filter:`로 고쳐 쓰는 것은 의도입니까? AllPass 카드는 이름을 지킵니다.
12. **effect 값의 한도(TD-196):** 엔진이 말없이 자르는 값(BassShape의 Compression)을 줄 오류로 알려야 합니까? 하위 감사 보고로는 effect의 `Amount`에 위쪽 한도가 없어 `BassShape: Amount=1000%`가 약 +214 dB가 되는데, 다른 명령은 ±200 dB 밖의 gain을 거절합니다. 이 계산은 다시 확인하지 못했습니다.
13. **TD-142:** `ReadyTimeoutMs`에 둘 위쪽 한도는 얼마입니까? `syncDeadlineUs`를 주기에 견줘 자를지도 함께 묻습니다.
14. **TD-138:** Android의 편집 호출을 한 스레드로 두는 것이 결정이면 `VstEditCore`의 잠금(`android/session/VstEditCore.cpp:165`, `:274`, `:456-473`, `:605`)을 단순하게 해도 됩니까, 여러 스레드로 갈 계획이 있습니까?
15. **TD-158:** MCP의 `config`가 설정 폴더 밖의 파일을 받는 것은 의도입니까?
16. **TD-218:** 엔진 호스트가 죽을 때 minidump를 남겨도 됩니까? 서드파티 플러그인의 메모리가 dump에 들어갑니다.
17. **TD-219:** `AUDCLNT_E_RESOURCES_INVALIDATED`나 `AUDCLNT_E_SERVICE_NOT_RUNNING`을 받으면 스트림을 끝내야 합니까, 지금처럼 신호가 오는 동안 계속 돌아야 합니까?
18. **플러그인의 실패 정책(TD-181, TD-216, C3):** 해제에서 죽은 플러그인도 격리 목록에 올립니까? 저장된 상태를 플러그인이 거절했을 때 엔진과 패널은 같은 동작을 해야 합니까? `LoadLibraryW` 안에서 플러그인의 `DllMain`이 죽는 경우(`vst/AbstractLibrary.cpp:97`)를 Windows의 loader가 받아 주는지는 확인하지 못했습니다.
19. **`SplitRails`:** `Editor/skins/ISkin.h:650-652`는 어느 스킨도 이 배치를 쓰지 않는다고 적었습니다. 그 배치와 `paintVstSlotFillRail`, rail 위젯은 앞으로 올 스킨을 위해 남긴 것입니까?
20. **TD-205:** StereoWidth, Compressor, Limiter가 무음 채널을 건너뛰지 않는 것은 의도입니까? 의도이면 `docs/features/silent-channels.md`의 '일부러 다루지 않는 것'에 적을 항목입니다.
21. **감사 ID 주석:** 코드 주석의 `audit #NNN TD-NN`은 이슈 번호로 찾을 수 있습니다. 후보 번호는 감사마다 다시 1부터 매기므로, `Tests/EditorLogicTests/ChipSheetTests.cpp:11-12`의 `audit #669 C2`는 이번 `ARCHITECTURE_AUDIT.md`의 C2와 다른 후보입니다. 후보를 인용하는 주석에는 내용을 한 구절 함께 적게 할지 묻습니다.
22. **TD-214:** Hilbert 카드의 채널 목록은 늘기만 하고, 범위를 벗어난 이름도 계속 내놓습니다(`Editor/widgets/cards/HilbertCardEditor.cpp:325-333`). 의도입니까?
23. **`ARCHITECTURE_AUDIT.md`의 'Fine as is':** 이의 없습니다. TD-186은 beacon 셋을 합치자는 것이 아니고 그 문서가 이 감사로 넘긴 section 생성 블록만 함수로 모으자는 것이며, TD-187도 그 문서가 넘긴 카드별 선택자 반복만 다루고 dark와 light의 짝은 그대로 둡니다.
