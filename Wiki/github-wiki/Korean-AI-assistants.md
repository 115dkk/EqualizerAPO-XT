# AI 도구

AI에게 Equalizer APO 설정을 맡기면 대개 몇 줄은 틀립니다. 문법이 다른 이퀄라이저와 다르고, 틀린 줄이 있어도 이퀄라이저가 아무 말 없이 지나가기 때문입니다. 줄은 있는데 소리는 그대로입니다. EqualizerAPO-XT에는 적힌 대로 동작하지 않는 줄을 찾는 검사기와, [Claude Code](https://code.claude.com/docs/ko)가 쓰는 설정을 이 검사기로 확인하는 플러그인이 들어 있습니다.

## Claude Code

컴퓨터에 EqualizerAPO-XT 2.119 이상이 있어야 합니다.

**claude.ai에서 설치하기:** 플러그인 화면에서 추가, 마켓플레이스 추가를 차례로 고르고 `115dkk/EqualizerAPO-XT`를 입력하십시오. 그다음 Equalizer APO XT 플러그인을 켜십시오. 같은 계정으로 로그인한 Claude Code에도 적용됩니다(터미널에서는 2.1.273 이상). claude.ai의 채팅에서는 문법 안내만 쓸 수 있고, 검사는 이퀄라이저가 설치된 컴퓨터에서만 합니다.

**터미널에서 설치하기:** 이 컴퓨터에서만 쓰려면 다음 명령을 실행하십시오.

```
claude plugin marketplace add 115dkk/EqualizerAPO-XT --sparse .claude-plugin ConfigCheck/claude-plugin
claude plugin install eqapo-xt@equalizer-apo-xt
```

플러그인에는 작은 프로그램 `eqapo-xt.exe`가 들어 있습니다. 설치된 이퀄라이저를 찾아 그 안의 `ConfigCheck.exe`를 실행하므로, 검사는 언제나 설치된 판의 엔진으로 합니다. 이퀄라이저가 없는 컴퓨터에서는 아무 일도 하지 않습니다.

그다음에는 Claude에게 원하는 것을 말하면 됩니다. 예를 들어 "USB 헤드셋에만 적용되는 헤드폰 보정을 Equalizer APO에 넣어 줘"라고 요청하십시오.

* **Claude가 설치된 판의 문법을 압니다.** 플러그인에 모든 명령의 설명이 들어 있습니다.
* **틀린 설정이 소리에 적용되지 않습니다.** 이퀄라이저는 `config.txt`와 그 안에서 Include하는 파일이 저장되는 순간 새 설정을 적용합니다. Claude가 이런 파일에 이퀄라이저가 따르지 않을 줄을 넣으려고 하면, 파일은 저장되지 않고 Claude가 이유를 받아 고칩니다.
* **원래 있던 줄은 문제 삼지 않습니다.** Claude의 변경 때문에 새로 생긴 문제만 알립니다.
* **아직 쓰이지 않는 파일**은 그대로 저장되고, 무엇이 틀렸는지 Claude에게 알립니다. 설정 폴더에 새로 만들었지만 `config.txt`에서 Include하지 않은 파일과, 다른 폴더에 만든 초안이 여기에 해당합니다.
* **셸 명령**은 텍스트 파일이나 설정 폴더의 이름이 들어 있을 때, 실행된 뒤에 검사합니다. 이때는 명령이 저장한 내용이 이미 소리에 적용되어 있습니다.

검사는 이 컴퓨터에서 합니다. 설정을 바꾸거나 VST 플러그인을 불러오지 않고, 네트워크에 연결하지도 않습니다. 찾은 문제와 해당 줄은 Claude에게 전달됩니다.

## 다른 AI 도구와 직접 검사하기

`ConfigCheck.exe`는 설치 폴더의 `Editor.exe` 옆에 있습니다. 프로그램을 실행할 수 있는 AI 도구라면 무엇이든 쓸 수 있고, 직접 실행해도 됩니다.

```
ConfigCheck check                 config.txt와 그 안에서 Include하는 파일을 모두 검사
ConfigCheck check "my eq.txt"     파일 하나와 그 파일이 Include하는 파일을 검사
ConfigCheck info                  설정 파일의 위치와, Device: 줄에 쓸 장치 이름을 출력
```

`check`의 종료 코드는 오류가 없으면 0, 있으면 1입니다. 찾은 문제는 하나씩 다음과 같이 출력됩니다. 내용은 영어로 나옵니다.

```
config.txt:3: error: Only part of this line is read: the engine takes it as "Copy: L=0.5*L". ...
    Copy: L=0.5*L + 0.5*R
```

error는 이퀄라이저가 적힌 대로 하지 않을 줄입니다. warning은 동작은 하지만 의도와 다를 수 있거나, 검사기가 알 수 없는 조건에 따라 달라지는 줄입니다.

채팅창에서 쓰는 AI라면 [설정 레퍼런스](Korean-Configuration-reference)를 대화에 붙여 넣거나, 같은 내용을 더 짧게 정리한 설치 폴더의 `claude-plugin\skills\config\reference.md`를 첨부하십시오.

## 검사기가 모르는 것

* 듣기에 좋은지는 모릅니다. 이퀄라이저가 적힌 대로 동작하는지만 압니다.
* VST 플러그인이 실제로 열리는지, 임펄스 응답이 읽을 수 있는 형식인지는 모릅니다. 파일이 있는지만 확인합니다. 나머지는 Editor가 해당 줄에 표시합니다.
* 출력이 너무 커지는지는 모릅니다. [벤치마크](Korean-Benchmark)로 측정하십시오.
