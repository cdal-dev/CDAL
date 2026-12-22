<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# .asi 모드를 CDAL로 옮기기, 단계별 가이드

> 이 페이지는 자동 번역이에요. [영어 원문](../PORTING_GUIDE.md)이 기준이에요. 오류는 CDAL Discord의 #porting-help에 알려 주세요. 링크된 페이지는 한국어라고 적힌 것 외에는 영어예요.

이 가이드는 Crimson Desert `.asi` 모드를 "자체 바이트 패턴을 가지고 게임 업데이트마다 고장 나는" 상태에서 "CDAL 위에서 동작하고, 테스트되고, 등록되어, 게임 업데이트를 견디는" 상태로 바꿔요. 포팅 자체의 방법은 고를 수 있어요. 그 전후의 단계는 어떤 방법이든 같아요. BSX 플러그인과 BSX Lua 스크립트에는 별도 가이드가 있어요([BSX](../../../bsx/README.md), [BSX Lua](../../../bsx/lua/README.md)).

스크린샷은 기본 모드의 CDAL Companion(영어 화면)에서 Lantern Tweaks라는 작은 예제 모드를 포팅하는 모습이에요. 그림 속 주황색 번호는 본문의 번호와 같아요.

## 무엇이 바뀌나요

지금 모드는 아마 바이트 패턴(`48 8B 05 ?? ?? ?? ??`)으로 게임 코드를 찾고 MinHook, SafetyHook, Detours로 hook할 거예요. 게임이 업데이트되면 패턴이 맞지 않게 되어 새 버전을 내야 해요.

CDAL을 쓰면:

1. 모드가 쓰는 `CrimsonDesert.exe` 안의 각 위치에 `StatusComponent::ApplyStatDelta` 같은 고정된 **ID**가 있어요. 모드가 CDAL에 ID를 요청하면 실행 중인 게임 버전의 주소를 받아요.
2. 게임이 업데이트되면 CDAL 데이터가 한 번 업데이트되고, 그 ID를 쓰는 모든 모드가 계속 동작해요. **게임 업데이트 때마다 모드를 다시 빌드하거나 다시 올릴 필요가 없어요.**
3. CDAL이 어떤 ID를 찾지 못하면, 모드는 그 ID가 필요한 기능만 끄고 로그에 한 줄을 남겨요. 충돌하지 않아요.
4. hook은 CDAL의 공유 hook 관리자를 거치므로, 같은 함수를 hook하는 두 모드가 모두 계속 동작해요.

## 포팅 방법 고르기

| 방법 | 할 일 | 이런 분께 맞아요 |
|---|---|---|
| **A. CDAL Companion** | Studio가 모드를 스캔하고, 사본에 CDAL을 설정하고, hook마다 붙여 넣을 코드를 보여 주고, 검사·빌드·설치를 해요. | 모든 변경을 직접 보고 싶고 AI 에이전트를 쓰지 않는 분. 스크린샷은 이 방법이에요. |
| **B. AI 코딩 에이전트** | Claude Code, Codex, Cursor, Copilot이 CDAL의 에이전트용 규칙에 따라 코드를 바꿔요. 당신은 질문에 답하고 검토해요. | 이미 AI 에이전트를 쓰는 분. |
| **C. 직접** | 포팅 절차와 레시피를 직접 따라요. | Studio를 설치하고 싶지 않거나 빌드 방식이 특이한 분. |
| **D. CDAL 관리자** | 소스를 공유하면 관리자가 포팅, 빌드, 테스트를 해요. | 직접 포팅하고 싶지 않은 분. |

섞어 쓸 수도 있어요. 예를 들어 Studio로 스캔하고, 에이전트에게 포팅을 맡기고, Studio의 "검사"와 "빌드"를 쓰는 식이에요.

## 시작하기 전에

필요한 것:

1. **Ultimate ASI Loader와 CDAL을 설치한 게임**([CDAL 설치하기](QUICKSTART.md)).
2. **CDAL SDK**: [릴리스](https://github.com/cdal-dev/CDAL/releases) 페이지의 `CDAL-SDK-<version>.zip`을 게임 밖의 별도 폴더(예: `C:\CDAL-SDK`)에 압축 해제하세요. `bin64`에는 풀지 마세요. 그 `tools` 폴더에 Studio의 명령줄 `cdal-studio.exe`가 있어요([STUDIO.md](../STUDIO.md#the-command-line)).
3. **모드 소스**와, "Desktop development with C++"를 포함한 Visual Studio 2022 또는 그 Build Tools. 빌드된 `.asi`만 있다면 [Only have the .asi?](../STUDIO.md#only-have-the-asi)를 보세요.
4. **방법 A(그리고 Studio로 하는 방법 B)라면: CDAL Companion**(아래에서는 Studio). 같은 릴리스 페이지의 `CDAL-Companion-<version>-setup.exe`예요([Install](../STUDIO.md#install)).
5. **방법 B라면: AI 에이전트**. 설치하고 로그인해 두세요.

먼저 소스를 백업하거나 커밋해 두세요. Studio는 사본에서 작업하지만, 에이전트나 직접 하는 변경은 당신의 폴더를 바꿔요.

## 1단계: 모드 스캔하기

스캔은 소스를 읽기만 하고 아무것도 바꾸지 않으며, 모드가 쓰는 모든 게임 주소를 CDAL에서 찾아요.

**Studio로:** CDAL Companion를 시작하고 **내 AI 에이전트로 포팅** ①(방법 B) 또는 **AI 없이 직접 포팅** ②(방법 A) 아래에서 모드 폴더를 고르거나, 폴더를 창으로 끌어 놓으세요. 이 PC에서 고칠 것이 있다는 안내가 위쪽에 나오면 먼저 **보여 주세요**를 클릭하세요.

![기본 모드의 CDAL Companion 홈. CDAL로 옮기는 세 가지 방법이 있다](../img/porting/studio-home.png)

**Studio 없이:** SDK에서 `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md`를 실행하거나, 그 `python` 폴더에서 `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md`를 실행하세요.

![포팅 페이지: 주소 4개 중 2개가 CDAL에 있고, 1개는 게임에서 사라졌고, 1개는 아직 CDAL에 없다](../img/porting/studio-port.png)

결과는 네 부분으로 나뉘어요:

1. **CDAL에 있음:** ① CDAL ID가 있는 주소. 그대로 포팅하면 돼요.
2. **아직 CDAL에 없음:** ② 게임에는 아직 그 코드가 있지만 CDAL에 ID가 없어요. 2단계에서 다뤄요.
3. **게임에서 사라짐:** ③ 그 바이트는 지금 게임에 더 이상 없는 코드를 가리켜요. CDAL을 쓰든 안 쓰든 모드의 그 부분은 이미 동작하지 않아요. 대신 무엇을 쓸지는 3단계에서 설명해요.
4. **hook과 패치 호출:** ④ CDAL hook으로 바꿀 MinHook, SafetyHook, Detours, `VirtualProtect` 호출 각각.

Studio에서는 플레이어가 아는 그대로 모드 이름도 입력하세요 ⑤. 그것이 모든 hook의 소유자가 돼요.

## 2단계: CDAL에 없는 주소 처리하기

| 그 주소가 | 할 일 |
|---|---|
| 다른 모드도 쓸 만한 것: 잘 알려진 함수, 싱글턴, 구조체 오프셋 | **CDAL ID를 요청**하세요([REQUEST_IDS.md](../REQUEST_IDS.md)). Studio에서는 **아직 CDAL에 없음** 아래의 **ID 찾고 요청하기**예요. |
| 이 모드만 필요한 것: 패치하는 명령어, 위치의 긴 목록 | **모드의 주소 팩에 넣으세요**([PACKS.md](../PACKS.md)). |

ID를 기다리는 동안 나머지를 모두 포팅하세요. 그것이 필요한 기능은 꺼진 채로 로그에 한 줄을 남겨요. ID가 추가되면 그 기능에 넣으세요([Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)).

## 3단계: 코드 포팅하기

어떤 방법이든 결과는 같은 규칙을 따라요(이유는 [AGENTS.md](../../../AGENTS.md#the-rules)에 있어요):

- `DllMain`은 자신이 `CrimsonDesert.exe` 안에서 실행 중인지 확인하고 스레드 하나를 시작하기만 해요. CDAL은 그 스레드에서 시작해요.
- 기능마다 `require()`를 한 번 호출하고, 그 기능이 쓰는 ID를 모두 나열해요. 실패하면 그 기능만 꺼지고 로그에 한 줄을 남겨요.
- 코드에 게임 주소, RVA, 바이트 패턴을 남기지 않아요.
- 게임 코드에 대한 모든 hook과 패치는 CDAL hook을 거치며, 모드 이름을 소유자로 써요.
- 빌드는 `CDAL_SHARED`를 정의하고 `cdal.lib`를 링크하며, `cdal.dll`은 절대 함께 배포하지 않아요.

### 방법 A: CDAL Companion로

포팅 페이지에서 **다음: 포팅하기** 아래의 **에이전트 없이**를 열고 **대신 설정해 주세요**를 클릭하세요. Studio가 사본 `<your folder>-cdal`을 만들고, 거기에 CDAL 시작과 빌드를 설정한 뒤 **검사**를 열어요. 그러면 **포팅 남음** ①에 코드의 위치마다 붙여 넣을 코드 ②가 나열돼요. 파일을 저장하면 그 항목이 자동으로 체크돼요 ③. 자세한 내용은 [Next: port it](../STUDIO.md#next-port-it)을 보세요.

![“대신 설정해 주세요” 뒤의 검사 페이지: 포팅할 위치가 네 곳 남아 있고, 각각 붙여 넣을 코드가 있다](../img/porting/studio-check-todo.png)

`cdal_port::require("Feature", …)`의 각 기능에는 `"Half damage"`처럼 플레이어가 알아볼 수 있는 이름을 붙이세요. 이 이름이 로그와 상태 보드에 표시돼요.

### 방법 B: AI 에이전트로

Studio로: 포팅 페이지에서 **AI 에이전트와 함께**를 열고 당신의 에이전트 버튼을 클릭하세요. Studio 없이: SDK를 모드 폴더 안에 `third_party/cdal-sdk/`로 압축 해제하고, `third_party/cdal-sdk/AGENTS.md`에 따라 모드를 포팅하라고 에이전트에게 요청하세요. 코드를 바꾸기 전에 에이전트가 보여 주는 기능과 ID 표를 확인하고, 결과는 다른 풀 리퀘스트처럼 검토하세요. 정확한 요청 문구는 [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent)에 있어요.

Studio에서는 Claude Code와 Codex가 별도의 **CDAL port** 창에서 포팅해요. 에이전트에게는 그 창에서 답하세요. Studio는 지켜보기만 해요([Next: port it](../STUDIO.md#next-port-it)).

### 방법 C: 직접

에이전트와 사람 모두를 위해 쓰인 [PORTING.md](../../agents/PORTING.md)를 따르세요. SDK를 빌드에 추가하고, 시작을 스레드로 옮기고, 각 주소를 ID에 대응시키고, 기능마다 `require()`를 한 번 호출하고, 레시피에 따라 hook, 패치, 검색을 하나씩 바꿔요. [examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp)과 [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp)는 그대로 따라 할 수 있는 완전한 모드예요.

### 방법 D: CDAL 관리자에게 포팅 맡기기

Studio에서 **CDAL 관리자에게 포팅 요청** 아래의 **양식 열기**를 클릭하거나, GitHub의 **Port my mod** 양식을 쓰거나, Discord에서 물어보세요. 소스를 공유하면 테스트된 빌드를 받게 되며, 당신의 동의 없이 아무것도 게시되지 않아요([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)). 그다음 [6단계](#6단계-게임에서-테스트하기)부터 계속하세요.

## 4단계: 포팅 검사하기

**Studio로:** **검사**를 클릭하세요. 저장할 때마다 CDAL 규칙을 확인하므로 편집기 옆에 열어 두세요. 빨간 줄을 모두 고치고 **배포 준비 완료** ①가 나오면 3단계의 규칙을 모두 만족한 거예요. **모드 페이지와 README용** ②에 7단계에서 쓸 "Requires CDAL x.y" 줄이 나와요.

![포팅 후의 검사 페이지: 포팅할 것이 남지 않았고, 모든 검사를 통과했으며, 모드 페이지용 줄과 “빌드” 버튼이 있다](../img/porting/studio-check-done.png)

**Studio 없이:** `tools\cdal-studio.exe check <your port>`를 실행하세요. 에이전트를 쓸 때는 [AGENTS.md](../../../AGENTS.md#done-means)의 "Done means" 체크리스트를 채우고 이 검사를 실행하게 하세요.

## 5단계: 빌드하고 게임에 넣기

**Studio로:** **검사** 페이지에서 **빌드** ③를 클릭한 다음 **게임에 넣기** ④를 클릭하세요. Studio는 모드를 `bin64`에 복사하고, 그 전에 같은 이름의 오래된 파일을 `bin64\CDAL\backup\mods`로 옮겨요. 파일 이름이 다른 오래된 버전은 직접 옮기세요.

**Studio 없이:** 평소처럼 빌드하고(Release, x64) `.asi`를 `bin64`에 복사하거나, `tools\cdal-studio.exe build <your port> --install`을 실행하세요.

`cdal.dll`을 출력물이나 모드 zip에 절대 복사하지 마세요. 플레이어는 모든 모드를 위해 CDAL을 한 번만 설치해요.

## 6단계: 게임에서 테스트하기

1. 포팅하지 않은 오래된 버전이 `bin64`에 없는지 확인하세요.
2. Studio에서 **실시간 로그**를 열거나("검사" 페이지에서), 플레이 후 `bin64\CDAL\hooks.log`를 보거나, `tools\cdal-studio.exe hooks --owner "Your Mod"`를 실행하세요.
3. 게임을 시작하고 세이브를 불러온 뒤, 각 기능을 한 번씩 써 보세요.
4. 로그에는 당신의 hook마다 `owner=<your mod's name>`이 붙은 `hook` 줄 ①이 있고, 당신의 모드를 언급하는 `refused` 줄 ②은 하나도 없어야 해요. 거부에는 이유가 적혀요. 그 ID에 이 게임 버전의 주소가 없거나, 다른 모드와 충돌했거나(그 모드 이름이 적혀요) 둘 중 하나예요.

   ![hooks.log를 따라가는 실시간 로그: 소유자와 체인이 붙은 hook](../img/porting/studio-livelog.png)

5. 모드 자체의 로그(Studio로 설정한 포팅이라면 `<YourMod>.asi.cdal.log`)는 `CDAL <game version>`으로 시작해요. "off" 줄이 있어도 되는 것은 새 ID를 기다리는 기능뿐이에요.
6. 다른 모드가 당신과 같은 함수를 hook한다면 둘을 함께 실행하세요. `hooks.log`에 `chain: Other Mod(0) > Your Mod(0)`처럼 하나의 체인으로 표시돼요.
7. 막히는 부분이 있거나 피드백을 받고 싶다면 `CDAL\hooks.log`와 모드 로그를 Discord #porting-help에 올려 주세요.

게임이 충돌하면 `bin64\CDAL\crash-<date>-<time>-<number>.txt`를 보고에 첨부하세요([REPORTING.md](../REPORTING.md)).

## 7단계: 게시하기

1. **모드만 배포하세요**(`.asi`와, 있다면 설정 파일). `cdal.dll`이나 `CDAL\` 폴더는 절대 함께 넣지 마세요.
2. **어떤 CDAL이 필요한지 적으세요**: 4단계에서 얻은 줄을 설명과 변경 기록에 넣어요(Studio 없이라면 [What to ship](../MOD_AUTHORS.md#what-to-ship)).
3. **Nexus Mods에서는** 새 파일의 요구 사항에 CDAL을 추가하세요([On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)).
4. 새 ID를 기다리는 기능이 있다면, 어떤 CDAL 데이터가 필요한지 적으세요.
5. CDAL을 쓰지 않는 마지막 파일은 **Old versions**로 옮기세요.

## 8단계: 등록하기

등록하면 모드가 모드 상태 보드에 올라, 게임 업데이트마다 아직 동작하는지 누구나 볼 수 있어요. Studio에서 **등록**을 클릭하고 이름 ① ②을 확인한 뒤, Studio가 복사한 등록 코드 ③를 Discord 양식에 붙여 넣으세요. Studio 없이는 명령 하나면 돼요. [모드 등록하기](ENROLL.md)에 두 방법이 모두 있어요.

![등록: 소스에서 읽은 기능, 현재 게임에서 각각의 상태, 등록 양식 버튼](../img/porting/studio-enroll.png)

## 게임 업데이트 후

모드에 자체 주소 팩이 있거나 게임이 삭제한 코드를 쓰지 않는 한, 할 일은 없어요. 새 데이터가 나오면 플레이어는 `Update CDAL.cmd`만 실행하면 돼요. [게임이 업데이트되면 무슨 일이 일어나나요](GAME_UPDATES.md)에 모든 경우가 있어요.

## 도움 받기

- **포팅 질문:** Discord #porting-help. 스캔 결과나 Studio 검사 목록과 `CDAL\hooks.log`를 함께 올려 주세요.
- **ID 요청:** ID request 태그를 붙여 #porting-help에 올리거나, GitHub의 **Request an ID** 양식을 쓰세요.
- **대신 포팅 받기:** **Port my mod** 양식([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)).
- **뭔가 잘못되었을 때:** `bin64\CDAL`의 `Collect report.cmd`([REPORTING.md](../REPORTING.md)). Studio 문제는 **설정** > **버그 보고서 만들기**([STUDIO.md](../STUDIO.md#when-something-goes-wrong)).

더 알아보기: [MOD_AUTHORS.md](../MOD_AUTHORS.md)는 규칙과 hook 관리자를, [STUDIO.md](../STUDIO.md)는 Studio의 모든 화면을, [docs/agents/API.md](../../agents/API.md)는 모든 함수를 설명해요.
