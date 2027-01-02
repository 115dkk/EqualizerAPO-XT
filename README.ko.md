# EqualizerAPO-XT

[English](README.md) | **한국어**

EqualizerAPO-XT는 Windows용 시스템 전체 이퀄라이저인 [Equalizer APO 1.4.2](https://sourceforge.net/p/equalizerapo/)를 바탕으로 활발히 개발 중인 포크입니다. Equalizer APO의 시스템 전체 오디오 처리 모델은 그대로 두고, 오디오 엔진과 빌드 파이프라인, GUI 도구를 현대화했습니다.

이 포크는 [equalizer-apo-64](https://github.com/chebum/equalizer-apo-64)의 double 정밀도 작업과, 그 뒤를 이은 TheFireKahuna의 Equalizer APO 포크들의 SIMD/빌드 작업을 이어받았습니다.

설정 방법이 궁금하다면 [GitHub Wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki)를 보십시오. 설치 안내와 모든 필터 명령을 다루는 [설정 레퍼런스](https://github.com/115dkk/EqualizerAPO-XT/wiki/Korean-Configuration-reference)가 영어판과 한국어판으로 있습니다.

## 프로젝트 현황

포크가 처음 목표로 잡았던 작업은 모두 끝났습니다. 컨볼루션 꼬리가 끊기던 버그를 고쳤고, 엔진 코드를 리팩토링해 회귀 테스트로 보호했으며, Editor UI를 새로 만들었고, SIMD 지원을 정리했습니다. 릴리스는 자동 업데이트가 되는 Velopack 패키지로 나갑니다. 포크 이후의 전체 이력은 [CHANGELOG.ko.md](CHANGELOG.ko.md)에 있습니다.

지금 진행 중인 작업은 다음과 같습니다.

1. 격주 자동 코드 감사가 찾아낸 문제를 처리합니다. 2026-12-02 감사
   ([#566](https://github.com/115dkk/EqualizerAPO-XT/issues/566))는 PR 넷
   ([#568](https://github.com/115dkk/EqualizerAPO-XT/pull/568),
   [#569](https://github.com/115dkk/EqualizerAPO-XT/pull/569),
   [#570](https://github.com/115dkk/EqualizerAPO-XT/pull/570),
   [#571](https://github.com/115dkk/EqualizerAPO-XT/pull/571))에서
   처리했습니다. 24비트 샘플을 32비트 컨테이너에 담는 장치가 엔드포인트의 ASIO
   항목에서 제 음량으로 재생되고, 불러오기에 실패한 설정이 일부만 적용되거나
   빈 설정으로 바뀌지 않으며, VST 패널을 여는 순서를 모듈 하나가 갖고,
   Editor의 오프스크린 검사들이 harness 하나를 함께 쓰며 그 안에 반드시
   실패해야 하는 검사가 있습니다. 이 감사가 남긴 질문에 대한 메인테이너의 답은
   [#584](https://github.com/115dkk/EqualizerAPO-XT/pull/584)와
   [#585](https://github.com/115dkk/EqualizerAPO-XT/pull/585)에서 반영했습니다. ASIO 항목이 설정의 지연을 DAW에
   알리고, data 크기를 모르는 WAV 임펄스 응답을 불러오며, Send 카드의 채널
   보드가 카드보다 넓으면 가로로 스크롤됩니다. 2026-10-15 감사
   ([#422](https://github.com/115dkk/EqualizerAPO-XT/issues/422))는 PR 하나
   ([#423](https://github.com/115dkk/EqualizerAPO-XT/pull/423))에서
   처리했습니다. 컴파일러 경고가 있으면 빌드가 실패하도록 바꿨고, 엔진, ASIO,
   VST, Editor 코드에 흩어져 있던 같은 규칙의 사본을 한 곳으로 모았으며, 랙
   스킨의 브러시 레시피를 하나로 합쳤습니다. 후속으로 스테레오 읽기 변환을
   개선했습니다. 로컬 i5-12600KF에서 480프레임을 변환하는 데 걸린 시간은
   SSE2 수정 전 217ns에서 수정 후 120ns로 줄었습니다. ARM64 CI에서는 새 경계
   시험을 통과했고 141~142ns를 기록했습니다. 이전 CI의 277ns와 비교한 수치이며,
   같은 기계에서 조건을 통제한 비교는 아닙니다. 일치하는 DLL과 PDB로 실제 명령을
   확인한 결과, NEON으로 채널을 분리하고 기존의 스택 저장·재읽기를 없앴습니다.
   다른 SIMD 변형의 읽기 커널은 유지합니다
   ([#425](https://github.com/115dkk/EqualizerAPO-XT/pull/425)).
2. 커뮤니티 피드백 라운드를 반영해 Editor 스킨을 다듬습니다. 다섯 스킨은
   공용 동작을 유지하면서 시각 작업이 각 스킨 안에 머물도록 전용 모듈과 자동
   경계 검사를 갖췄습니다. 최근 작업에서는 오른쪽 분석 그래프의 처음 너비를
   균형 있게 잡고, 마우스로 바꾼 카드 선택과 포커스가 어긋나지 않게 했습니다
   ([#266](https://github.com/115dkk/EqualizerAPO-XT/pull/266)). 스킨 모듈 경계는
   [#264](https://github.com/115dkk/EqualizerAPO-XT/pull/264)에서 마련했습니다.
   앞선 라운드에서는 Soft 파스텔 재작업, 다크 모드 상태 대비, 분석 패널 한칸
   배치, 그래픽 EQ 모던 카드, 카드 추가·삽입 계약, Device Selector 스킨
   동기화를 다뤘습니다([#172](https://github.com/115dkk/EqualizerAPO-XT/pull/172)).
   Soft Lab 스킨은 평범한 데스크톱 앱으로 다시 만들고 이름을 Stock Flat으로 바꿨습니다
   ([#500](https://github.com/115dkk/EqualizerAPO-XT/pull/500)). Device
   Selector의 설치 확인 화면은 스킨을 따르고 장치마다 문제와 할 일을
   표시하도록 다시 만들었습니다
   ([#503](https://github.com/115dkk/EqualizerAPO-XT/pull/503)).
3. 위상과 시간. 분석 그래프가 크기·위상·그룹 지연을 전환하고, 올패스 필터에 전용 카드와 1차 섹션이 생겼으며, `Delay`와 올패스가 픽커의 'Phase & Time' 분류로 묶였습니다. 올패스는 음량을 전혀 바꾸지 않으므로 크기만 그리는 그래프로는 볼 수 없는 필터였습니다([#228](https://github.com/115dkk/EqualizerAPO-XT/issues/228), [docs/features/phase-and-time.md](docs/features/phase-and-time.md)).
4. 프로그래밍 계열 설정 명령(`If:`/`ElseIf:`/`Else:`/`EndIf:`/`Eval:`) 전용 에디터 — 완료. 다섯 스킨이 분석 판정으로 블록을 각자의 계기로 표현하고, 픽커가 이 명령들을 삽입하며, 계수 직접 입력 IIR 줄과 백틱 인라인 식이 든 줄도 각자의 카드를 유지합니다([#178](https://github.com/115dkk/EqualizerAPO-XT/pull/178), [#182](https://github.com/115dkk/EqualizerAPO-XT/pull/182), [#183](https://github.com/115dkk/EqualizerAPO-XT/pull/183), [#184](https://github.com/115dkk/EqualizerAPO-XT/pull/184)).

   `Eval: inL=1;inR=2`처럼 세미콜론으로 나눈 기존 수식도 읽습니다. SECS의 채널
   매핑을 비롯해 원본 Equalizer APO의 구형 파서에 맞춰 작성한 설정과 호환됩니다.
   장치와 샘플레이트가 다른 임펄스 응답은 불러올 때 변환합니다.
   [재현 결과와 호환 처리](docs/architecture/legacy-expression-separators.md)에
   확인 범위를 정리했습니다
   ([#426](https://github.com/115dkk/EqualizerAPO-XT/pull/426)).
5. 서브우퍼 라우팅([#246](https://github.com/115dkk/EqualizerAPO-XT/issues/246)) — 핵심 기능은 완료됐습니다. `SubwooferRouting:` 명령, MIT SubwooferRoutingCore DSP 라이브러리, 독립 실행형 VST3 플러그인, 4.1 호스트 협상 수정, 다섯 스킨 각각의 카드 계기, 그리고 두 라우팅 행렬과 응답 뷰를 갖춘 전체 편집기까지 들어갔습니다. 남은 후속 작업은 연결된 프로필 파일로의 변경 사항 되쓰기(현재는 행을 인라인 상태로 전환), audition/solo 오버라이드, 새 문자열의 한국어 번역, 전용 VST3 편집기 화면(현재는 호스트의 일반 파라미터 화면)입니다.
6. VST3 버스 레이아웃 명시([#216](https://github.com/115dkk/EqualizerAPO-XT/issues/216)) — 비대칭 입출력, 4.1, 엄격한 실패 처리, VST2에서의 조용한 무시를 포함한 백엔드 `VSTPlugin:` `Input`/`Output` 문법과 결정적 호스트 테스트를 마쳤습니다. Qt Editor에도 플러그인 이름 옆에 Input/Output 선택기가 들어갔습니다. 다섯 스킨이 각자의 시각 언어로 그리고, 판정 램프가 실제 체결된 버스를 알려 주며, VST2 잠금·잔존 키 제거와 구형 `StereoInput` 이전까지 처리합니다([#265](https://github.com/115dkk/EqualizerAPO-XT/pull/265)). 이번 라운드에서는 협상된 슬롯에 임의 설정 채널을 넣는 슬롯별 채널 채우기(`InputChannels`/`OutputChannels`, 지정하지 않은 채널은 그대로 통과)와 레거시 행의 Input/Output 드롭다운이 들어갔고([#290](https://github.com/115dkk/EqualizerAPO-XT/pull/290)), 채우기 목록의 편집기가 모든 스킨에 들어갔습니다. 카드 안의 레일 두 줄이 슬롯별 채널 드롭다운을 들고 라인의 `Channel:`/`Copy:` 흐름을 따르며, 양쪽 레일이 있으면 접기 스위치가 붙고, 레거시 표시에는 콤보 행이 들어갑니다([#292](https://github.com/115dkk/EqualizerAPO-XT/pull/292)).
7. ASIO([#310](https://github.com/115dkk/EqualizerAPO-XT/issues/310)) —
   머지됐습니다([#314](https://github.com/115dkk/EqualizerAPO-XT/pull/314)). 래퍼
   드라이버, 엔진 호스트 프로세스, 둘 사이의 링, 장치 기록, 장치 선택기 옵션, CI
   게이트가 들어갔고, CI의 가짜 드라이버와 Topping USB Audio Device(장치 선택기로
   항목을 등록한 뒤 DAW가 여는 방식 그대로 열어서)로 검증했습니다. 이제
   드라이버와 엔진 사이를 샘플이 64비트 부동소수점 그대로 오가고, 항목이 앱에
   모든 채널을 64비트 부동소수점으로 보고하게 할 수 있습니다. 장치 선택기의
   항목 옵션이고 기본값은 꺼짐입니다
   ([#530](https://github.com/115dkk/EqualizerAPO-XT/pull/530),
   [#531](https://github.com/115dkk/EqualizerAPO-XT/pull/531), 제안은
   [#528](https://github.com/115dkk/EqualizerAPO-XT/issues/528)). 진행 중인
   것은 항목이 장치를 한 샘플레이트에 묶어 두고 앱의 샘플레이트를 변환하는
   기능으로, 48 kHz용으로 만든 설정에서 44.1 kHz 파일을 재생할 수 있게
   합니다([#556](https://github.com/115dkk/EqualizerAPO-XT/pull/556)). 장치 선택기의
   **리샘플링 허용**으로 켜고 끌 수 있습니다([#557](https://github.com/115dkk/EqualizerAPO-XT/pull/557)). 남은 것은 더 많은 DAW에서의 구동, ARM64 기기에서 x64 DAW가 읽을
   x64 항목, 64비트 부동소수점을 출력하는 앱에서의 64비트 부동소수점 옵션 확인,
   실제 장치에서의 샘플레이트 고정 확인입니다.
8. 녹음 장치([#321](https://github.com/115dkk/EqualizerAPO-XT/pull/321)) —
   마이크에 EQ도 VST도 적용되지 않는다는 제보가 출발점입니다. 이제 이 경로는
   빌드마다 측정됩니다. CI 게이트가 가상 케이블 드라이버를 설치하고, 장치
   선택기로 녹음 쪽에 APO를 등록한 뒤, 녹음 앱이 설정한 프리앰프를 듣는지
   확인합니다. 그 과정에서 고친 것은 장치 선택기가 채우는 슬롯을 그 방향의 모든
   처리 모드에 올리는 일이라, 모드를 인식하는 드라이버의 음성 채팅 스트림에도
   EQ가 닿습니다. "(실험적)" 표기는 없앴습니다. 남은 것은 제보자의 환경을 모른다는
   점이며, 그 환경에서 돌려 볼 프로브는
   [docs/features/capture.md](docs/features/capture.md)에 있습니다.
9. WASAPI 독점 모드([#325](https://github.com/115dkk/EqualizerAPO-XT/pull/325)) —
   독점 모드 스트림은 APO에 닿지 않으므로, ASIO 래퍼에 두 번째 종류의 대상을
   붙였습니다. 어떤 Windows 엔드포인트든 WASAPI 독점 모드로 열어 ASIO 응용
   프로그램에 제공하며, 장치 선택기의 그 엔드포인트 행에서 켭니다. 가상
   케이블로 로컬과 CI에서 측정했고, 저지연 모드의 답까지 담은 조사는
   [docs/architecture/wasapi-exclusive-study.md](docs/architecture/wasapi-exclusive-study.md)에
   있습니다. 장치의 최소 주기보다 작은 버퍼도 받으므로, 리듬 게임이 권하는
   64나 128 설정이 거부되지 않습니다
   ([#410](https://github.com/115dkk/EqualizerAPO-XT/pull/410)). 남은 것은
   케이블 밖의 실제 하드웨어와 실제 게임에서의 확인입니다. REW 측정을 위한
   작업([#575](https://github.com/115dkk/EqualizerAPO-XT/issues/575))으로
   채널 이름에 장치 이름을 넣었고
   ([#590](https://github.com/115dkk/EqualizerAPO-XT/pull/590)), 재생
   엔드포인트의 항목이 다른 장치의 마이크를 재생 쪽 시계에 맞춰 입력으로 쓸
   수 있게 했으며([#593](https://github.com/115dkk/EqualizerAPO-XT/pull/593)),
   출력을 입력으로 되돌려 주는 루프백 출력을 만들었습니다
   ([#591](https://github.com/115dkk/EqualizerAPO-XT/pull/591)). REW와 실제
   측정 마이크로는 아직 돌려 보지 않았습니다. v2.97.2부터 Adobe Audition은
   엔드포인트 항목을 열지 못했고 foobar2000과 REW는 열었습니다. 64비트 래퍼가
   그 프로그램이 먼저 불러온 Visual C++ 런타임을 썼고, 판이 오래된 런타임에서
   죽었습니다. 이 PC에서 오래된 런타임으로 재현했지만 Audition에서는 아직
   확인하지 못했습니다. 이제 래퍼는 자기 런타임을 씁니다
   ([#632](https://github.com/115dkk/EqualizerAPO-XT/pull/632)).
10. 가상 채널과 다른 엔드포인트로 보내기. `NewChannel:`은 무음 가상 채널을
    선언하고 선택에 더하므로, 업믹서 플러그인이 장치에 없는 채널에 출력을 쓸 수
    있습니다([#407](https://github.com/115dkk/EqualizerAPO-XT/pull/407)).
    `Send:`는 같은 오디오 엔진 안의 다른 재생 엔드포인트 APO로 채널을
    넘깁니다. Topping E4x4 Pre처럼 Windows가 스테레오 엔드포인트 여러 개로
    잡는 인터페이스를 위한 기능이고, 장치 선택기의 전송 옵션이 받는
    엔드포인트를 계속 돌게 합니다
    ([#409](https://github.com/115dkk/EqualizerAPO-XT/pull/409),
    [docs/features/send.md](docs/features/send.md)). 남은 것은 실제 다중
    엔드포인트 인터페이스에서의 측정과, 받는 쪽 주기를 따르는 지연
    (`Latency=Auto`)입니다.
11. 필터 목록을 짧게 만듭니다([#491](https://github.com/115dkk/EqualizerAPO-XT/issues/491)). 원본의 행이 77px에
    보이던 줄 하나에 카드는 135~145px을 씁니다. 지금까지는 카드에서 필요 없던
    부품을 뺐습니다. 올패스와 Hilbert 카드의 그래프 스위치를 빼고
    ([#536](https://github.com/115dkk/EqualizerAPO-XT/pull/536), [#540](https://github.com/115dkk/EqualizerAPO-XT/pull/540)), 서브우퍼 라우팅 카드를 한 줄짜리
    참조 카드로 바꾸고([#539](https://github.com/115dkk/EqualizerAPO-XT/pull/539)), 늘 펼쳐져 있던 채널 매핑을 접을 수
    있게 했습니다([#533](https://github.com/115dkk/EqualizerAPO-XT/pull/533)). 세 번째 인터페이스인 Modern rows는
    필터 하나를 스킨의 모습 그대로 한 줄에 표시합니다. 원본의 행 배치는
    Legacy editor로 이름을 바꿨고([#546](https://github.com/115dkk/EqualizerAPO-XT/pull/546)), Hardware Rack 카드의 단추를
    낮추고 윤곽선이 네 면에 모두 나오게 했으며
    ([#547](https://github.com/115dkk/EqualizerAPO-XT/pull/547)), 다섯 스킨 모두에서 Modern rows를 쓸 수 있게
    했습니다([#550](https://github.com/115dkk/EqualizerAPO-XT/pull/550)). 필터 한 줄은 84px이고, 32줄짜리 시험
    설정의 높이는 카드에서 4,291px부터 4,778px까지, 행에서 3,501px부터
    3,628px까지입니다. 새로 설치하면 Modern rows로 열립니다. 남은 것은
    #550에 적었습니다. 좁은 창에서 좌석이 많은 Channel 줄은 줄바꿈하지 않고
    추가 칸을 줄이고, 독일어 행 이름 셋이 잘리며, 카드에 표시되는 값 몇 개가 아직
    잘립니다.

12. 안드로이드로 옮기는 작업([#567](https://github.com/115dkk/EqualizerAPO-XT/pull/567),
    [#576](https://github.com/115dkk/EqualizerAPO-XT/pull/576),
    [#578](https://github.com/115dkk/EqualizerAPO-XT/pull/578),
    [#580](https://github.com/115dkk/EqualizerAPO-XT/pull/580),
    [#587](https://github.com/115dkk/EqualizerAPO-XT/pull/587),
    [#595](https://github.com/115dkk/EqualizerAPO-XT/pull/595),
    [#596](https://github.com/115dkk/EqualizerAPO-XT/pull/596),
    [#598](https://github.com/115dkk/EqualizerAPO-XT/pull/598),
    [#601](https://github.com/115dkk/EqualizerAPO-XT/pull/601),
    [#602](https://github.com/115dkk/EqualizerAPO-XT/pull/602),
    [#603](https://github.com/115dkk/EqualizerAPO-XT/pull/603),
    [#605](https://github.com/115dkk/EqualizerAPO-XT/pull/605),
    [#609](https://github.com/115dkk/EqualizerAPO-XT/pull/609),
    [#610](https://github.com/115dkk/EqualizerAPO-XT/pull/610),
    [#611](https://github.com/115dkk/EqualizerAPO-XT/pull/611),
    [#613](https://github.com/115dkk/EqualizerAPO-XT/pull/613),
    [#614](https://github.com/115dkk/EqualizerAPO-XT/pull/614),
    [#617](https://github.com/115dkk/EqualizerAPO-XT/pull/617),
    [#618](https://github.com/115dkk/EqualizerAPO-XT/pull/618),
    [#625](https://github.com/115dkk/EqualizerAPO-XT/pull/625),
    [#628](https://github.com/115dkk/EqualizerAPO-XT/pull/628),
    [#629](https://github.com/115dkk/EqualizerAPO-XT/pull/629),
    [#631](https://github.com/115dkk/EqualizerAPO-XT/pull/631)). 베타는
    [릴리스 페이지](https://github.com/115dkk/EqualizerAPO-XT/releases)에
    `android-v`로 시작하는 태그의 프리릴리스로 나옵니다. 처음 한 번만 거기서
    설치하면 그다음 베타는 앱에서 받습니다. arm64 폰, Android 13 이상, Shizuku가
    필요합니다. 같은 필터 엔진을 안드로이드(arm64)에서 빌드해 Windows의
    오디오 회귀 기준 32개와 같은 출력을 내는 것을 확인했고, Editor를 안드로이드
    APK로 빌드했습니다. 그 앱은 재생 중인 소리를 화면 캡처 권한 없이 Shizuku를
    거쳐 받아 엔진으로 처리한 뒤 다시 내보냅니다. 실제 기기 한 대에서 음악을
    재생하며 끊김이 없는 것과 필터가 걸리는 것을 숫자로 쟀고, 귀로 듣는 음질은
    아직 확인하지 못했습니다. Editor는 폰 화면으로 뜹니다. 앱 바 하나, 아래에서
    올라오는 시트, 글자 한 줄 높이의 카드입니다. 앱 바의 단추로 처리를 켜고
    끕니다. 처리는 따로 둔 프로세스에서 돌아 Editor를 밀어 꺼도 계속됩니다. 켜 둔 처리는 폰을 다시 켠 뒤 Shizuku가 돌면 저절로 다시 켜집니다(메뉴의 스위치, 기본 켬).
    앱은 새 안드로이드 베타를 스스로 찾고, 사용자가 시키면 내려받아 Android 설치 창으로
    넘깁니다(메뉴의 '업데이트').
    VST 카드는 앱의 플러그인 폴더에서 플러그인을 고르고 그 매개변수를
    보여 줍니다. VST 플러그인은 따로 띄운 프로세스에서 돌리며, 그 호스트와
    워커가 앱에 들어가 설치된 앱에서 시험 플러그인이 도는 것까지 확인했습니다.
    리눅스용과 윈도우용으로 빌드된 실제 플러그인 다섯 개는
    런타임을 따로 넣은 시험 앱 안에서 소리를 처리하는 것까지 확인했습니다
    (리눅스용은 glibc 로더로, 윈도우용은 Wine과 FEX로). 그 가운데 넷은 같은
    시험 앱에서 실제로 재생 중인 음악을 처리했습니다. 리눅스용 하나와
    윈도우용 셋이고, 가장 무거운 윈도우용 하나는 지연을 20 ms 더 주어야
    놓치는 블록 없이 돕니다. 윈도우
    플러그인을 잇는 필터는 저장소에 들어왔고, 그 런타임은 빌드가 고정한
    입력에서 만들어 APK에 넣습니다. 앱은 리눅스나 윈도우 플러그인을 처음
    가져올 때 그 런타임을 폰에 풉니다(약 427 MB, 먼저 묻습니다). 플러그인
    시트는 리눅스(glibc, aarch64)와 윈도우(64비트 x86, 파일 하나짜리)
    플러그인을 받습니다. 윈도우 플러그인의 매개변수도 같은 시트에서
    고칩니다. 엔진 호스트가 편집용 인스턴스를 하나 더 띄우고, 카드는
    거기서 읽은 상태를 설정에 저장합니다. 카드에서 윈도우 플러그인의 원래
    패널도 열 수 있습니다. 한 손가락은 마우스처럼 쓰고, 두 손가락으로
    확대합니다. 설계와 측정값은
    [ADR 0003](docs/adr/0003-android-port.md)에 있습니다. 안드로이드가
    정식 릴리스에 들어가기 전까지는 최신 베타 하나만 릴리스 페이지에
    남깁니다.

## 주요 기능

- 기본 상태에서는 지연을 붙이지 않습니다. 엔진은 블록이 들어온 콜백 안에서 그 블록을 처리하고, 긴 컨볼루션과 다중 코어 처리와 플러그인 호스팅도 이 원칙을 지키도록 만들었습니다. 지연은 사용자가 고를 때만 생깁니다([docs/LatencyPolicy.ko.md](docs/LatencyPolicy.ko.md)).
- 오디오를 내부에서 double 정밀도로 처리해 복잡한 필터 체인에서도 정밀도를 잃지 않습니다.
- Convolution, GraphicEQ, 파라메트릭 EQ, VST2/VST3와 기존 Equalizer APO 필터를 지원합니다.
- ASIO: 모든 ASIO 드라이버가 장치 선택기의 재생·녹음 목록에 나타나고, 체크하면
  DAW 등 ASIO 호스트가 고를 수 있는 `<드라이버> (EQ APO XT)` 항목이 등록되어
  같은 `config.txt`가 적용됩니다. 엔진은 필요할 때 뜨는 별도 호스트
  프로세스에서 돌고, 애플리케이션 안에는 얇은 래퍼만 들어갑니다
  ([docs/features/asio.md](docs/features/asio.md)).
- ASIO로 측정할 때 쓰는 옵션이 셋 있습니다. Editor 설정 메뉴의 **가상 루프백
  수량**은 장치로 나가지 않고 입력으로 돌아오는 출력을 여덟 개까지
  추가합니다(`EQ ASIO Loopback Out 1`에 보낸 신호는 `EQ ASIO Loopback In 1`로
  돌아옵니다). Editor 문제 해결 메뉴의 **ASIO 버퍼**는 드라이버가 권하는 크기를
  그대로 쓰는 프로그램에 권할 버퍼 크기를 정합니다. 장치 선택기의 **입력
  버퍼링**은 한 장치로 재생하고 다른 장치로 녹음하는 항목에서, 마이크를 매번
  같은 지연으로 시작하고 재생 장치의 시계에 맞춰 계속 리샘플링합니다. 샘플이
  빠지거나 겹치지 않으므로 두 장치로도 루프백 시간 기준을 쓸 수 있습니다. 실제
  장치로 확인한 것과 확인하지 못한 것은 같은 문서에 있습니다.
- CPU 옵션이 Editor 설정 메뉴에 둘 있습니다. **재생 중 CPU 최소 속도 조절**은
  Windows의 최소 프로세서 상태를 측정된 처리 시간에 필요한 만큼만 올리고,
  소리가 멈추면 사용자가 정해 둔 값으로 되돌립니다(기본으로 켜져 있고 배터리로
  쓸 때는 올리지 않습니다). **효율 코어에서만 처리**는 성능 코어를 다른
  프로그램에 남겨 두려는 사용자를 위한 옵션으로, 엔진을 효율 코어(E코어)에만
  둡니다(기본으로 꺼져 있고 처리는 더 오래 걸립니다).
- 트루 스테레오와 BRIR(Binaural Room Impulse Response) 재생을 위한 MultiConvolution 필터가 있습니다. 각 매핑은 그 채널 자신의 신호를 다채널 임펄스 응답 파일에서 나열한 채널들과 컨볼루션해 합산하며, Channel 명령과 무관하게 동작합니다. 들어가는 신호는 그 채널 자신뿐이므로, 양쪽 귀가 두 스피커 소리를 모두 듣는 4트랙 스피커 BRIR에는 앞뒤에 `Copy:` 줄이 필요합니다. 귀 기준 순서 파일과 Impulcifer의 `jamesdsp.wav`에 맞는 줄은 위키의 설정 참조에 있습니다. 매핑에서 제외된 채널은 그대로 통과하므로, `MultiConvolution: L=0 R=1 C=2 SL=3 SR=4 correction.wav` 한 줄로 `Channel:` 줄 없이 7.1 배치의 스피커 다섯 개만 보정할 수 있습니다. 파일 채널마다 Copy와 같은 문법으로 배율을 붙일 수 있습니다(`L=0.5*0+1`, `-1`은 역위상, `-6dB`도 가능). Editor에서는 스킨마다 다른 라우팅 화면으로 매핑을 편집합니다.
- 1025탭 선형 위상 힐베르트 변환이 내장되어 있습니다.
  `Hilbert: Shift=SL,SR Align=L,R Direction=-90`처럼 위상을 ±90° 바꿀
  채널과 512샘플 지연만 맞출 채널을 명시적으로 나눕니다.
- 희소 벨벳 노이즈 비상관화 필터가 내장되어 있습니다.
  `Velvet: Mode=Dynamic`은 채널마다 독립적인 단위 에너지 커널을 만들고 동일
  전력 전환으로 커널을 계속 갱신합니다. 고정 모드와 양·시간 분산·밀도·변화
  주기·전환·감쇠·결정적 변형을 모두 직접 설정할 수 있습니다. 시간에 따라
  변하는 응답에는 영구적인 곡선 하나가 없으므로, 주파수 응답 분석은 동적
  모드를 결정적 커널 하나로 고정하고 그래프에 스냅샷임을 표시합니다. 같은
  휴대용 DSP를 EqualizerAPO-XT 밖에서 쓰는 독립 MIT 프로젝트
  [Dynamic Velvet Decorrelator VST3](https://github.com/115dkk/Velvet-Noise-Decorrelator-VST3)도
  별도로 배포합니다.
- 컴프레서와 리미터가 있습니다. `Compressor:`는 큰 소리를 줄이고,
  `Limiter:`는 소리가 정한 크기를 넘지 못하게 합니다. 선택한 채널을 모두
  똑같이 줄이므로 좌우 균형이 바뀌지 않고, 소리를 늦추지도 않습니다.
- 이펙터 다섯 가지를 각각의 명령과 카드로 쓸 수 있습니다. `Contour:`(중역은
  낮추고 고역은 올림), `BassShape:`(깊은 저음 또는 단단한 저음),
  `TrebleLift:`(고역 올림), `Harmonics:`(원래 소리는 그대로 두고 짝수 배음을
  추가), `StereoWidth:`(정한 주파수보다 높은 소리에만 적용할 수도 있음)입니다.
  어느 것도 소리를 늦추지 않습니다. 각각 무엇을 하는지는 위키의 [이펙터](https://github.com/115dkk/EqualizerAPO-XT/wiki/Korean-Effects) 문서에, 설정 방법은 설정 레퍼런스에 있습니다.
- 한 줄 서브우퍼 라우팅: `SubwooferRouting:`가 스피커 그룹별 크로스오버, 전용 베이스 경로, 물리 LFE 입력 보존, 경로별 게인·극성·지연·EQ, 출력 합산 행렬을 JSON 상태 하나로(인라인 또는 `*.swxt.json` 프로필) 실행합니다. 자동 헤드룸이 합산 출력을 지키고, 내장 프리셋은 이슈 #246의 원본 사슬을 샘플 단위로 재현합니다. 같은 MIT 라이선스 DSP 코어가 독립 실행형 `EAPO XT Subwoofer Routing` VST3 플러그인으로도 실려, 동일한 JSON 상태를 주고받습니다. 플러그인은 자기 C++ 런타임을 쓰므로 호스트의 오래된 런타임에 영향을 받지 않습니다([#633](https://github.com/115dkk/EqualizerAPO-XT/pull/633)).
- 엔드포인트 사이 전송: `Send: {엔드포인트} L=SUB1 R=SUB2`는 같은 컴퓨터의 다른 재생 엔드포인트 이퀄라이저로 채널을 넘기고, 이 엔드포인트의 채널을 그만큼 늦춰 시간을 맞추며, 받는 쪽 소리에 섞거나 대신할 수 있습니다. 장치 선택기의 전송 옵션을 켜면 받는 엔드포인트에서 아무것도 재생하지 않아도 처리가 돕니다. Editor의 Send 카드에서는 엔드포인트, 섞기와 바꾸기, 지연을 고르고, 지연은 노브로 돌리며 기본값이 늘 보입니다.
- 공간 음향 객체를 지정한 스피커 배치로: 장치의 공간 음향을 켠 뒤 `SpatialObjects: Layout 7.1.4`를 적으면, 게임과 앱의 소리 객체를 Windows 대신 Equalizer APO가 그 배치(5.1부터 9.1.6까지, 또는 이름, 방위각, 고도를 직접 적은 스피커)로 렌더하고, 뒤에 적은 줄(BRIR, 다운믹스)이 그 채널을 받습니다. 음악 같은 일반 재생은 그대로 지나갑니다. Dolby Atmos for Headphones(Dolby Access)를 고르면 Windows의 디코더로 재생하는 Dolby Atmos 파일의 객체도 같은 식으로 렌더합니다. Editor의 공간 음향 객체 카드에서 배치를 고르고 객체의 위치를 볼 수 있습니다. Windows 11 24H2에서 장치 하나에, 44.1 kHz나 48 kHz에서 동작합니다(장치를 48 kHz보다 높게 설정하면 Windows가 공간 음향을 끕니다). 샘플레이트나 버퍼 길이가 맞지 않으면 Windows가 예전처럼 공간 음향을 재생합니다.
- 재생이 멈춘 뒤의 잔향: 재생 엔드포인트에서 장치 선택기의 '무음 버퍼 수정 허용'을 켜면, 마지막 프로그램이 재생을 멈춘 뒤에도 늦춘 소리와 컨볼루션 잔향이 끝까지 재생됩니다. 출력이 조용해질 때까지 장치가 계속 동작합니다([docs/features/tails.md](docs/features/tails.md)).
- 마지막 디더: `Dither: TPDF auto`(또는 `NJAD`, `Naturalize`)는 줄의 위치와 관계없이 다른 모든 필터 뒤에서 모든 출력 채널을 장치가 받는 PCM 깊이로 줄입니다. NJAD와 Naturalize는 Airwindows에서 옮겼습니다. 공유 모드 16비트 장치에서는 Windows가 이미 디더를 넣으므로 이퀄라이저는 Windows에 맡깁니다([docs/features/dither.md](docs/features/dither.md)).
- 이름으로 가상 채널을 만듭니다. `NewChannel: VC VRL VRR`은 장치에 없는 무음 채널을 선언하고 채널 선택에 더하므로, VST 업믹서가 늘린 출력을 받아 두었다가 `Copy:` 줄로 장치 채널에 다시 섞을 수 있습니다.
- Steinberg VST3 SDK(MIT 라이선스 pluginterfaces)로 VST3를 네이티브 호스팅하며, 플러그인이 지원하면 64비트(double)로 처리합니다. 채널 배치는 실제 채널 이름으로 협상하므로 4.1 시스템이 5.0으로 잘못 알려지지 않습니다.
- Editor의 **문제 해결** 메뉴에서 오디오 처리 도중 오류로 중단된 VST 플러그인을 EQ 설정이 바뀔 때마다 다시 불러오도록 정할 수 있습니다. 중단된 플러그인이 사용한 메모리는 오디오 서비스를 다시 시작할 때까지 남으므로 기본값은 꺼짐입니다.
- `VSTPlugin: Library "...\\Plugin.vst3" Input Stereo Output 7.1`처럼 VST3 주 입력·출력 버스를 서로 다르게 지정할 수 있습니다. 각 방향은 Auto, Mono, Stereo, 4.0, 4.1, 5.0, 5.1, 6.1, 7.1, 7.1.2, 7.1.4, 13.1을 지원합니다. VST3가 계약을 거부하면 다른 폭으로 몰래 바꾸지 않고 입력을 그대로 통과시키며, VST2는 레이아웃 키를 무시합니다. 자세한 문법은 [설정 레퍼런스](https://github.com/115dkk/EqualizerAPO-XT/wiki/Korean-Configuration-reference#vstplugin-버스-레이아웃)에 있습니다.
- SIMD 커널은 [Google Highway](https://github.com/google/highway)로 한 번만 작성해 변형별로 컴파일합니다. x64는 SSE2, AVX, AVX2, AVX-512, AVX10.1, ARM64는 NEON입니다.
- Qt Editor를 현대화했습니다. 카드 기반 필터 UI와 행 chrome·노브 렌더링·Copy 라우팅 렌더러까지 서로 다른 5종 스킨([docs/skin-integration-report.md](docs/skin-integration-report.md)), 내장 폰트, 고해상도(High-DPI) 대응이 들어 있습니다.
- Editor가 새 릴리스를 백그라운드에서 내려받아 종료할 때 적용하는 자동 업데이트가 들어 있습니다. '설정 > 자동 업데이트'로 끌 수 있고, '문제 해결 > 업데이트 확인'으로 바로 확인할 수 있습니다.
- 벤치마크: Editor의 '문제 해결 > 벤치마크 열기'가 따로 뜨는 창 EQ APO XT Benchmark를 엽니다. 열린 설정을 고른 장치의 버퍼 크기로 실제 재생과 같은 속도로 처리해, 끊김 없이 재생되는지와 버퍼당 처리 시간, CPU 1코어 사용량, 메모리, 지연, 최대 출력량을 보여 줍니다. 설정 전체를 임펄스 응답 WAV로 저장할 수 있고, 측정 결과를 JSON 기록 파일로 저장할 수 있습니다. `BenchmarkApp.exe --mcp`는 같은 측정을 표준 입출력의 Model Context Protocol 서버로 AI 에이전트에 제공합니다(도구는 `list_devices`, `measure`, `save_impulse_response`). `--mcp-command`와 `--mcp-config`는 Claude Code나 다른 클라이언트에 등록할 내용을 출력합니다. 콘솔용 `Benchmark.exe`는 그대로 있습니다.
- AI 도구: `ConfigCheck.exe`가 설정에서 적힌 대로 동작하지 않을 줄을 찾습니다. 검사에는 엔진을 그대로 씁니다. Claude Code 플러그인은 Claude에게 문법을 알려 주고, 재생에 쓰이는 파일을 저장하기 전에 이 검사를 실행합니다. 자세한 내용은 [위키](https://github.com/115dkk/EqualizerAPO-XT/wiki/Korean-AI-assistants)에 있습니다.
- 자동 감지 설치기가 로컬 CPU에 맞는 SIMD 빌드를 골라 내려받고, 실행 전에 릴리스 체크섬으로 검증합니다.
- 오디오 처리는 AOCL-FFTW, libsndfile, muparserx, TCLAP을 쓰고, GUI 도구는 Qt로 만들었습니다.
- Windows 호환성을 위해 공유 VC++ 런타임 DLL을 함께 배포합니다.
- GitHub Actions 파이프라인이 빌드, 테스트, 설치 파일, 릴리스를 만들고, 격주 자동 코드 감사가 트리를 직접 빌드해 테스트까지 돌립니다.

## 설치

[Releases 페이지](https://github.com/115dkk/EqualizerAPO-XT/releases)에서 설치합니다. `main`에 push되면 CI가 지원하는 모든 변형을 빌드하고, Velopack으로 감싼 설치 파일과 소스 코드 zip을 담은 GitHub Release를 만듭니다.

권장 다운로드는 자동 감지 설치기인 **EqualizerAPO-XT-Setup.exe**입니다. CPU(아키텍처와 AVX 수준)를 감지해 맞는 빌드를 내려받으므로 SIMD 변형을 직접 고를 필요가 없으며, 다운로드 진행률과 SHA-256 검증 과정을 자체 창에 보여주고 릴리스의 `SHA256SUMS.txt`와 일치하는 파일만 실행합니다. 특정 빌드를 골라 설치하고 싶다면 채널별 `…-Setup.exe` 파일도 그대로 받을 수 있습니다. [docs/AutoDetectInstaller.md](docs/AutoDetectInstaller.md)를 참고하십시오.

릴리스는 아직 코드 서명이 없어서, 갓 받은 파일을 Windows Defender/SmartScreen이 알 수 없는 파일로 표시할 수 있습니다(제보된 라벨은 제네릭 `Trojan:Win32/Wacatac.B!ml`로, 실제 분석 결과가 아니라 서명 없는 새 파일에 붙는 평판 판정입니다). 모든 자산은 릴리스의 `SHA256SUMS.txt`로 직접 검증할 수 있고, 자동 감지 설치기는 실행 전에 이 검증을 자동으로 수행합니다.

설치하고 나면 시작 메뉴와 '설치된 앱' 목록에 **EQ APO XT** 뒤에 명령어 집합을
붙인 이름으로 표시됩니다. 기본 SSE2 빌드는 "EQ APO XT"이고, 나머지는
"EQ APO XT AVX", "EQ APO XT AVX2", "EQ APO XT AVX-512", "EQ APO XT AVX10",
"EQ APO XT Neon"입니다.

설치 후에는 Editor가 스스로 최신 상태를 유지합니다. 새 릴리스를 백그라운드에서 내려받아 두었다가 Editor를 닫을 때 적용합니다. 업데이트 뒤에도 Windows 오디오가 이전 엔진으로 동작하고 있으면, Editor를 시작할 때 Windows 오디오를 다시 시작할지 확인하는 창이 표시됩니다. '문제 해결' 메뉴에는 같은 다시 시작, 수동 업데이트 확인, 문제 신고 링크가 있습니다. 자세한 흐름은 [docs/VelopackUpdates.md](docs/VelopackUpdates.md)에 있습니다.

## 문서

사용자 문서는 [GitHub Wiki](https://github.com/115dkk/EqualizerAPO-XT/wiki)에 영어판과 한국어판이 있으며, 이 저장소의 `Wiki/github-wiki/`에서 동기화됩니다. 개발자 문서는 [docs/](docs/) 아래에 있습니다(영어).

## 빌드

프로젝트는 Visual Studio, Qt, Velopack과 몇 가지 외부 라이브러리를 사용합니다. [setup-build.ps1](setup-build.ps1)을 실행하면 로컬 빌드에 필요한 것(바이너리 의존성, 헤더 전용 체크아웃, Qt 6.12.0)이 모두 준비됩니다. 수동 배치 방법은 [docs/LocalDependencySetup.md](docs/LocalDependencySetup.md)에 있습니다.

미리 빌드된 의존성은 아래 저장소에서 받습니다. 이 저장소들은 TheFireKahuna가 같은 태그로 올린 릴리스를 바이트 단위로 똑같이 옮겨 둔 것이고, 각 파일의 SHA-256은 `.github/simd-variants.psd1`에 고정되어 있습니다.

- [AOCL-FFTW 5.1 / FFTW 3.3.10](https://github.com/115dkk/amd-fftw)
- [muparserx 4.0.13](https://github.com/115dkk/muparserx)
- [libsndfile 1.2.2](https://github.com/115dkk/libsndfile)
- [tclap 1.2.5](https://github.com/115dkk/tclap) (헤더 전용, 고정 커밋으로 체크아웃)

헤더 전용 의존성 두 개는 저장소에 넣지 않고 체크아웃합니다. [Google Highway](https://github.com/google/highway)는 `deps/highway`에, Steinberg [VST3 pluginterfaces](https://github.com/steinbergmedia/vst3_pluginterfaces)는 `deps/vst3sdk/pluginterfaces`에 둡니다.

프로젝트 파일은 기본적으로 저장소 안의 `deps/` 디렉터리에서 의존성을 찾습니다.

- `deps/fftw`
- `deps/libsndfile`
- `deps/muparserx`
- `deps/tclap`
- `deps/highway`
- `deps/vst3sdk`
- `deps/asiosdk/ASIOSDK`
- `deps/velopack_libc`

같은 기본값을 다음 환경 변수로 덮어쓸 수 있습니다.

- `FFTW_INCLUDE`, `FFTW_LIB`
- `LIBSNDFILE_INCLUDE`, `LIBSNDFILE_LIB`
- `MUPARSERX_INCLUDE`, `MUPARSERX_LIB`
- `TCLAP_ROOT`
- `HIGHWAY_INCLUDE`
- `VST3_SDK`
- `ASIO_SDK`
- `VELOPACK_INCLUDE`, `VELOPACK_LIB`

SIMD 변형 집합은 `.github/simd-variants.psd1` 한 곳에 정의합니다. 이 매니페스트가 CI 매트릭스, 태그와 SHA-256으로 고정한 의존성 다운로드, 설치 파일 채널 이름, 릴리스 노트를 모두 결정합니다. CI는 현재 다음 변형을 빌드합니다.

- `windows-x64-sse2`
- `windows-x64-avx`
- `windows-x64-avx2`
- `windows-x64-avx512`
- `windows-x64-avx10_1`
- `windows-arm64`

PR은 기본 변형인 `avx2`만 빌드합니다. `main` push는 자동 버전 bump로 새 버전이 나올 때만 여섯 개를 모두 빌드하며, 릴리스를 만들 수 없는 push(docs, CI, 리팩토링만 있는 변경)는 빌드 매트릭스를 건너뜁니다. 수동 `workflow_dispatch` 실행은 항상 여섯 개를 모두 빌드합니다. SIMD 매트릭스, 의존성 산출물 이름, 설치 파일 이름, 테스트 정책은 [docs/SimdBuildMatrix.md](docs/SimdBuildMatrix.md)에서 관리합니다.

Qt 도구는 CI에서도, 문서화된 로컬 설정에서도 qmake로 빌드합니다. Visual Studio 솔루션에는 MSBuild 프로젝트만 있고, Qt 앱에는 .vcxproj가 없습니다.

## 테스트

`Tests/`에는 테스트 스위트, 스위트가 불러 쓰는 픽스처, CI가 돌리는 프로브가 있습니다.

- **스위트:** `EditorLogicTests`와 `HybridConvTests`(단위 테스트), `EngineOrchestrationTests`(엔진 라우팅, 설정 교체, 장치와 레지스트리 동작), `AudioRegressionTests`(엔진 출력을 커밋된 기준값과 비교하며 CI에서는 SIMD 변형끼리도 비교), `AsioTests`(ASIO 래퍼, 호스트 연결, 엔진 호스트)가 있습니다.
- **픽스처:** `TestVst2Plugin`과 `TestVst3Plugin`(VST2·VST3 호스트를 시험하는 자체 플러그인), `FakeAsioDriver`(래퍼 테스트용 ASIO 드라이버), `TestChildApo`(고정 게인 -6 dB만 거는 실제 APO DLL로, EngineOrchestrationTests와 캡처 검사가 자식 효과로 불러 씁니다), `AsioSupport`(공용 테스트 헤더)가 있습니다.
- **프로브:** `VstPreviewProbe`(`vst3-preview-probe` 워크플로가 실제 엔드포인트에서 패널 실시간 미리 듣기를 확인), `AsioProbe`(ASIO 프로브 게이트), 가상 케이블 러너에서 캡처 검사를 실행하는 `ApoHostProbe`와 `CaptureProbe`가 있습니다. `SpatialProbe`는 공간 음향을 켠 장치에 움직이는 객체를 재생하는 수동 확인용 프로브이고 CI에서는 실행되지 않습니다.
- **Linux와 Android 스위트:** `android/engine/CMakeLists.txt`가 엔진 스위트를 Linux 호스트용과 Android용으로 빌드하고, 그 두 곳에서만 빌드되는 `IsolatedVstTests`, `PluginFolderTests`, `WineHostTests`도 함께 빌드합니다. Linux 호스트용 스위트는 `android.yml` 워크플로가 모든 PR에서 실행합니다.
- **패널 입력 게이트:** `.github/scripts/Invoke-PanelInputGate.ps1`이 DPF-Plugins의 3 Band EQ와 MVerb(VST2와 VST3, `Build-DpfTestPlugins.ps1`이 고정한 소스에서 빌드) 패널을 Editor에서 열고, 실제 마우스 입력으로 조작부를 끈 뒤 OK와 Save를 누릅니다. 그런 다음 저장된 상태, 다시 연 패널, 저장된 줄로 Benchmark가 낸 소리를 확인합니다. CI는 출시본 Editor와 AddressSanitizer로 빌드한 Editor 두 가지로 돌립니다.

변형별 테스트 정책은 [docs/SimdBuildMatrix.md](docs/SimdBuildMatrix.md)에 있습니다.

## 기여

PR을 환영합니다. 어느 언어로 써도 되지만 한국어를 권하고, AI로 만든 PR도
받습니다. PR을 반려하는 경우, 리뷰와 머지 절차, 라이선스 조건은
[CONTRIBUTING.ko.md](CONTRIBUTING.ko.md)에 있습니다. 보안 취약점은
[SECURITY.md](SECURITY.md)에 적힌 대로 비공개로 알려 주세요.

## 라이선스

Equalizer APO와 EqualizerAPO-XT 자체 코드는 GNU General Public License
버전 2 또는 (선택에 따라) 그 이후 버전입니다([License.txt](License.txt)).
ASIO 래퍼는 Steinberg ASIO SDK를 SDK의 GPL 버전 3 선택지로 빌드하므로, 그것을
포함한 바이너리(`EqualizerAPOAsio.dll`과 이를 담은 설치 파일)는 GPL 버전 3으로
배포합니다([License-gpl-3.0.txt](License-gpl-3.0.txt)). `spatial/`의 공간 음향 객체
믹서는 Bio가 만든 Native Spatial Pipe용 BIO 렌더러 플러그인에서 파생했고 GPL
버전 3 또는 그 이후 버전입니다. 이 코드를 포함한 바이너리도 GPL 버전 3으로
배포합니다. 같은 폴더의 객체 캡처 판독기는 Native Spatial Pipe(Copyright 2026
BestGreed and Native Spatial Pipe contributors, Apache License 2.0)에서 파생했고
이 파일들도 GPL 버전 3 또는 그 이후 버전입니다. 두 GPL 전문은 프로그램과 함께 설치됩니다.

`filters/`의 `Contour`, `BassShape`, `TrebleLift`, `Harmonics`, `StereoWidth`는
DDALKKAK EQ의 `engine/core/Vital`(Copyright 2026 tetomikubobim)을 바탕으로
구현했습니다. 이 코드에는 GPL 버전 3 또는 그 이후 버전(`GPL-3.0-or-later`)을 적용합니다.

서브우퍼 라우팅 DSP 코어와 VST3 플러그인은 MIT
라이선스입니다([SubwooferRoutingCore/LICENSE](SubwooferRoutingCore/LICENSE)).

ASIO is a trademark and software of Steinberg Media Technologies GmbH.

## Special Thanks

- **Mephistos (DCinside)** - Editor의 VST3 플러그인 패널에서 레벨 미터와 그래프가 살아나지 않는 원인을 진단하고, 동작하는 WASAPI 루프백 패치를 GPL로 공개했으며, 수정 사항을 검증할 때 사용한 Open-XTC 플러그인을 제공해 주셨습니다. 패널 프리뷰 피드(`Editor/vst/PanelPreviewFeeder`)는 이 기여에서 파생되었습니다.
- **[tetomikubobim](https://github.com/tetomikubobim)** - [딸깍EQ(DDALKKAK EQ)](https://github.com/tetomikubobim/DDALKKAK-EQ_Customization_AutoEQ_Tool)를 만들었습니다(GPL 버전 3 이상). V자 음색, 저음 강화, 고음 강화, 배음 추가, 스테레오 폭 이펙터는 이 프로그램의 엔진에서 파생했습니다.
- **[xing-cg](https://github.com/xing-cg)** - 컴프레서와 리미터를 작성했습니다([#682](https://github.com/115dkk/EqualizerAPO-XT/pull/682)).
- **[weirdsoup](https://github.com/weirdsoup)** - Custom Audio Manager의 소스(MIT)를 공유해 주셨습니다. EqualizerAPO-XT의 플러그인 방어와 진단 몇 가지를 이 소스에서 가져왔으며, 그 목록과 고지문은 [ThirdPartyNotices.txt](ThirdPartyNotices.txt)에 있습니다.

## 구걸

개발자는 돈이 필요합니다.\
이 프로그램이 좋다고 생각하시면 한 푼만 주십시오...

**지금 모으는 돈:** EV 인증서, 딱 한 번 $359. 개인 BRIR로 헤드폰에서 Dolby Atmos를 듣는 새 앱의 드라이버를 Microsoft 서명으로 내기 위한 비용입니다. 이게 있으면 Secure Boot를 끄지 않고 설치되는 앱을 낼 수 있습니다. (현재 $15 / $359)

**그 앱은 지금 개발 중입니다:** [spatial-audio-softreceiver](https://github.com/115dkk/spatial-audio-softreceiver)

**초과분은 이렇게 씁니다:**

- AI 구독료
- AI 개발사들이 요구하는 하드웨어 키 비용
- 개발자의 집값 대출 상환에 보탬

[GitHub Sponsors](https://github.com/sponsors/115dkk)
