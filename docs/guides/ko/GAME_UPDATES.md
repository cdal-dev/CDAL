<!-- translated from GAME_UPDATES.md @ 3b107bc9 -->
# 게임이 업데이트되면 무슨 일이 일어나나요

> 이 페이지는 자동 번역이에요. [영어 원문](../GAME_UPDATES.md)이 기준이에요. 오류는 CDAL Discord의 #help에 알려 주세요.

한마디로, **플레이어는 CDAL 데이터를 업데이트하고, CDAL을 쓰는 모드의 작성자는 아무것도 하지 않아요.**

모드는 `WorldSystem::sInstance` 같은 고정 ID로 CDAL에 주소를 요청해요. 한 번의 데이터 업데이트로 여러 모드의 기능을 복구할 수 있어요. 일부 수정 사항은 나중에 적용돼요.

## 플레이어용

1. CDAL은 한 번만 설치해요: [Install CDAL](../QUICKSTART.md#install-cdal)(영어. [플레이어용 한국어판](QUICKSTART.md)). 모드마다 다시 설치할 필요가 없어요.
2. 게임이 업데이트되어도 CDAL을 쓰는 모드는 계속 동작해요. 업데이트 직후에는 CDAL이 새 게임 버전의 데이터를 갖출 때까지 일부 기능이 자동으로 꺼질 수 있어요. 각 모드의 나머지는 계속 동작해요.
3. 게임을 닫고 `bin64\CDAL`의 `Update CDAL.cmd`를 더블클릭하세요. 게임 버전에 맞는 데이터를 내려받아 설치해요([자세히](../QUICKSTART.md#after-a-game-patch)).
4. [메시지](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet)에 확인 중, 게시 중, 다운로드 검증 실패 또는 상태를 알 수 없음이라고 표시되면 나중에 다시 시도하세요. 배포 소식은 Discord의 `#updates`에서 확인하세요.
5. 이게 전부예요. CDAL을 다시 설치할 필요도, 모드를 업데이트할 필요도 없어요.

3단계를 건너뛰려면 `bin64\CDAL`의 `Keep CDAL updated.cmd`를 한 번 더블클릭하세요. 그 뒤로 CDAL이 정기적으로 확인하고, 데이터가 나오면 자동으로 설치한 뒤 Windows 알림을 띄워요([자동 업데이트](../QUICKSTART.md#automatic-updates)).

CDAL 데이터는 최신 게임 버전과 그 이전 두 버전을 대상으로 해요. 더 오래된 버전에서도 모드는 동작해요. CDAL이 스캔으로 주소를 찾기 때문에 첫 실행이 느려지고 꺼지는 기능이 조금 늘 수 있어요. 정확한 데이터로 돌아가려면 게임을 업데이트하세요. 이전 버전을 계속 쓴다면 [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) 릴리스에 그 버전의 정확한 데이터가 있어요. CDAL 0.11부터는 `Update CDAL.cmd`가 알아서 설치하고, CDAL Companion의 **설정**에서 어떤 버전의 데이터든 추가할 수 있어요.

새 CDAL 릴리스는 모드 페이지에서 요구할 때만 설치하세요(예: "Requires CDAL 0.7"). 새 릴리스가 있으면 `Update CDAL.cmd`가 설치할지 묻고, `Y`를 입력했을 때만 설치해요([방법](../QUICKSTART.md#installing-a-newer-cdal-release)).

모드가 새 게임 버전에서 동작하는지는 [CDAL & BSX Hub](https://cdal-dev.github.io/status/), CDAL Discord 서버 #mod-status의 모드 상태 보드, 또는 [mods.md](../../reference/mods.md)에서 확인할 수 있어요.

Hub에서는 다운로드 상태와 각 기능의 호환성을 따로 표시해요. 호환성은 **Enrolled Mods** 탭에서 확인하세요.

## 패치 당일에 예상할 점

패치 당일 배포는 속도보다 안전을 우선하므로 단계적으로 나오는 경우가 많아요:

1. **첫 데이터 업데이트.** CDAL은 ID를 자동으로 대조해요. 플레이어용 ZIP 파일과 Studio 카탈로그를 모두 내려받아 검증한 뒤에 Hub에 데이터가 사용 가능하다고 표시돼요.
2. **격리(`none`)된 ID는 시간이 더 걸려요:** 패치에서 함수가 재작성되거나 구조체 레이아웃, 호출 규약, 보호 코드가 바뀌면 깨진 ID는 추측하지 않고 격리(`none`) 상태로 둬요. 그래야 충돌이나 세이브 손상 없이 해당 기능만 안전하게 꺼져요.
3. **후속 업데이트와 BSX 점검:** 나머지 ID는 관리자와 기여자가 검증하는 대로 후속 데이터 업데이트로 복구되며, BSX 이벤트도 새 빌드에서 확인될 때까지 잠겨 있어요. 후속 업데이트가 나오면 `Update CDAL.cmd`를 다시 실행하세요(`Keep CDAL updated.cmd`를 쓰면 자동으로 받아요).
4. **폐기된 ID:** 드물게 게임이 해당 위치 자체를 없애거나 의미를 바꾸면(`changed meaning`) CDAL이 그 ID를 폐기하고 대체 ID를 안내해요.

패치 당일 복구를 돕고 싶다면 [Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day)(영어)를 참고하세요.

## 모드 작성자용

### 할 일: 없음

모드가 게임 주소를 CDAL ID에서 얻는다면:

1. 모드를 다시 빌드하거나, 새 파일을 올리거나, 코드를 바꿀 필요가 없어요. ID는 그대로이고 바뀌는 것은 그 뒤의 주소뿐이며, 그것은 CDAL 데이터에서 와요.
2. 업데이트 직후 CDAL은 각 ID의 바이트 패턴으로 게임을 검색해 대부분의 주소를 스스로 다시 찾아요. 아직 찾지 못한 것은 그것이 필요한 기능만 끄고, 모드 로그에 이유를 남겨요.
3. 플레이어는 `Update CDAL.cmd`로 검증된 데이터를 설치해요. CDAL이 필요한 ID를 모두 찾고 해당 기능에 필요한 BSX 검사도 통과하면 기능을 다시 쓸 수 있어요.
4. 상태 보드에는 [등록한](ENROLL.md) 모드의 호환성이 표시돼요. Discord 사용자 ID를 입력했다면 모드의 상태가 바뀔 때 봇이 멘션해요.

등록해도 모드의 동작은 바뀌지 않아요. 늘어나는 것은 상태 보드, [mods.md](../../reference/mods.md)의 한 줄, 그리고 멘션뿐이에요. 등록하지 않은 CDAL 모드도 업데이트 후 똑같이 계속 동작해요.

### 무언가 해야 할 때

| 경우 | 할 일 |
|---|---|
| 모드에 자체 [주소 팩](../PACKS.md)이 있다(CDAL에 ID가 없는 주소) | 새 게임 버전에서 팩 도구를 실행하고 새 팩 파일을 게시하세요: [PACKS.md 6단계](../PACKS.md#6-after-every-game-update). 그때까지는 게임 시작 시 CDAL이 팩의 주소를 스캔하므로 대부분의 기능이 계속 동작해요. |
| 기능이 쓰는 코드를 게임이 삭제했다 | 드문 일이에요. CDAL은 그 ID를 폐기하고, 상태 보드는 그 기능을 꺼짐으로 표시하며, ID 설명에 대체할 것이 적혀요. 그 기능의 코드를 대체할 것으로 바꾸세요. CDAL Companion의 검사 단계에서 쓸 코드를 알려 줘요. |
| 모드가 게임 데이터 파일을 수정하거나, CDAL에 오프셋 ID가 없는 구조체 필드를 읽는다 | CDAL의 대상이 아니에요. 지금까지처럼 업데이트 후 직접 확인하세요. |
| 새 CDAL 릴리스의 기능을 쓰고 싶다 | 모드 페이지의 "Requires CDAL" 줄을 올리세요([What to ship](../MOD_AUTHORS.md#what-to-ship)). |

### 아직 CDAL을 쓰지 않나요?

[.asi 모드를 CDAL로 옮기는 단계별 가이드](PORTING_GUIDE.md)가 순서대로 안내해요. 방법은 세 가지예요:

- **AI 에이전트로 포팅:** [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent), 또는 모든 것을 준비하고 에이전트를 실행해 주는 [CDAL Companion](../STUDIO.md).
- **관리자에게 포팅 요청:** [We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you).
- **직접 포팅:** [docs/agents/PORTING.md](../../agents/PORTING.md)에 모든 단계가 있고, CDAL Companion가 설정을 대신해 줘요.

그다음 [등록](ENROLL.md)하세요.
