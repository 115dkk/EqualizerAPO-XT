# ADR 0002: 기기 전체 등록이 사용자별 설치 폴더를 가리키는 구성을 유지합니다

- 상태: 채택
- 날짜: 2026-12-02
- 결정한 사람: 메인테이너
- 관련: 감사 #566 TD-16(감사 #467도 같은 질문을 했습니다), `services/install/ApoRegistration.cpp`,
  `asio/AsioRegistration.cpp`, `services/shell/StartMenuShortcuts.cpp`

## 배경

Velopack은 이 제품을 사용자별로 설치합니다. 설치 폴더는 설치한 사용자의 `%LocalAppData%` 아래에
있고, 프로그램 파일은 그 안의 `current` 폴더에 있습니다(`services/update/VelopackBootstrap.h`).

이 결정이 다루는 것은 설치와 장치 설정이 Windows에 남기는 등록 가운데 아래 넷입니다. 넷 모두 기기
전체에 적용되고 이 설치 폴더 안의 파일을 가리킵니다.

- **APO의 COM 서버:** `EqualizerAPO.dll`의 `DllRegisterServer`가
  `HKEY_LOCAL_MACHINE\SOFTWARE\Classes\CLSID` 아래 두 클래스(pre-mix, post-mix)의 `InprocServer32`
  값으로 DLL 파일의 위치를 등록합니다(`EqualizerAPO/DllMain.cpp`). 같은 설치 훅이
  `HKEY_LOCAL_MACHINE\SOFTWARE\EqualizerAPO`의 `InstallPath` 값에도 설치 폴더를 저장합니다.
- **ASIO 래퍼의 COM 서버와 드라이버 항목:** `AsioRegistration::registerWrapper`가
  `HKEY_LOCAL_MACHINE\SOFTWARE\ASIO` 아래에 드라이버 항목을 만들고, 그 항목의 CLSID가
  `EqualizerAPOAsio.dll`을 가리키도록 `SOFTWARE\Classes\CLSID` 아래에 등록합니다
  (`asio/AsioRegistration.cpp`).
- **`Run` 값:** `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Run`의
  `EqualizerAPOHost` 값은 로그온할 때 상주 엔진 호스트 `EqualizerAPOHost.exe`를 시작합니다. 켜 둔 ASIO
  항목 가운데 자동 시작 옵션을 켠 것이 있거나 Send를 받는 엔드포인트가 있는 동안 이 값이 있습니다
  (`AsioRegistration::setAutoStart`, `devices/HostAutoStart.cpp`).
- **모든 사용자용 시작 메뉴 바로 가기:** 설치 훅이 `FOLDERID_CommonPrograms` 아래에
  `EqualizerAPO-XT\Device Selector.lnk`를 만들고, 이 바로 가기는 설치 폴더의 `DeviceSelector.exe`를
  가리킵니다(`services/shell/StartMenuShortcuts.cpp`).

이렇게 된 까닭은 두 가지입니다. APO는 Windows 오디오 서비스의 `audiodg.exe`(LOCAL SERVICE)가
불러오고, ASIO 드라이버는 DAW가 `HKEY_LOCAL_MACHINE\SOFTWARE\ASIO`에서 찾습니다. 두 등록은
사용자별로 둘 수 없으므로, 설치가 사용자별인 동안에는 기기 전체 등록이 사용자 프로필 안을 가리킵니다.

감사 #467과 감사 #566은 이 구성을 받아들인 것인지 물었습니다. 그때까지 저장소에는
`ApoRegistration::install`의 주석 한 곳 말고 답이 없었습니다.

## 검토한 방안

1. 지금 구성을 그대로 두고 그 이유와 한계를 기록합니다.
2. `Run` 값과 바로 가기만 설치한 사용자의 것으로 옮깁니다(`HKEY_CURRENT_USER`의 `Run`, 사용자별 시작
   메뉴). COM 서버 둘은 그대로 남고, 다른 계정에서는 호스트의 자동 시작과 Device Selector 바로 가기가
   없어집니다.
3. 설치 폴더를 프로필 밖으로 옮깁니다. 설치 방식이 달라지고, 이미 설치한 사용자에게는 호환되지 않는
   변경입니다.

## 결정

1번을 택합니다. 이 제품은 한 사람이 자기 PC에 설치해 쓰는 프로그램입니다. 기기 전체 등록은 그 사람이
UAC 창에서 승인한 승격 프로세스만 만듭니다. 설치할 때는 Editor의 첫 실행이 `Editor/InstallCompletion.cpp`의
`offer`로 승격하고, Device Selector는 `requireAdministrator`로 링크합니다.

2번은 COM 서버 둘을 그대로 둔 채 다른 계정의 동작만 바꾸므로 택하지 않습니다. 3번은 설치 방식을
바꾸는 별개의 작업입니다.

## 결과

- 여러 계정이 쓰는 PC에서는 다른 계정의 `Run` 값, 시작 메뉴 바로 가기, ASIO 드라이버 항목도 설치한
  사용자의 프로필 안을 가리킵니다. 설치 훅은 설치 폴더에 LOCAL SERVICE와 Users의 읽기·실행 권한을
  줍니다. 승격하기 전에 `AudioEngineAccess::grantOwnedEngineAccess`로 주고, 그것이 실패하면 승격한 뒤
  `grantEngineAccess`로 줍니다. 둘 다 실패해도 설치는 끝나고(`ApoRegistration::hookCanComplete`), 그때
  다른 표준 사용자 계정은 그 항목이 가리키는 파일을 읽지 못합니다.
- 설치한 사용자는 승격하지 않고도 설치 폴더의 파일을 바꿀 수 있습니다. 그 폴더에는 `audiodg.exe`가
  불러오는 DLL, 다른 계정의 DAW가 불러오는 DLL, 다른 계정이 로그온할 때 시작되는 호스트, 관리자
  권한으로 시작되는 Device Selector가 있습니다. `ApoRegistration::install`의 주석은 이 폴더를 다른
  표준 사용자가 고칠 수 없다고 가정합니다.
- 승격은 Velopack의 설치 훅 안에서 하지 않습니다. 훅에는 UI를 표시할 수 없고 30초가 지나면 Velopack이
  훅을 끝내므로, 승인이 늦거나 거절되면 등록이 통째로 빠졌습니다(이슈 #716). 설치 파일 자체를 관리자
  권한으로 실행하게 하는 방안은 택하지 않습니다. Velopack은 실행한 계정의 프로필에 설치하므로, 표준
  사용자가 다른 관리자 계정으로 승인하면 그 관리자의 프로필에 설치됩니다.
- 기기 단위 설치 방식(per-machine install)을 들이면 이 결정을 다시 검토합니다.
