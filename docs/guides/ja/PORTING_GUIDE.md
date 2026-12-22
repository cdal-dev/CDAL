<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# .asi MOD を CDAL に移行する、ステップごとのガイド

> このページは自動翻訳です。[英語版](../PORTING_GUIDE.md)が正となります。誤りは CDAL の Discord の #porting-help でお知らせください。リンク先のページは、日本語と書かれたもの以外は英語です。

このガイドでは、Crimson Desert の `.asi` MOD を「独自のバイトパターンを持ち、ゲームのアップデートのたびに壊れる」状態から、「CDAL の上で動き、テスト済みで、登録され、ゲームのアップデートを乗り越える」状態にします。移植そのものの方法は選べます。その前後の手順はどの方法でも同じです。BSX プラグインと BSX Lua スクリプトには専用のガイドがあります（[BSX](../../../bsx/README.md)、[BSX Lua](../../../bsx/lua/README.md)）。

スクリーンショットは、ベーシックモードの CDAL Companion（英語表示）で Lantern Tweaks という小さなサンプル MOD を移植している様子です。画像の中のオレンジ色の番号は、本文の番号に対応しています。

## 何が変わるか

今の MOD は、おそらくバイトパターン（`48 8B 05 ?? ?? ?? ??`）でゲームのコードを探し、MinHook、SafetyHook、Detours で hook しています。ゲームがアップデートされるとパターンが合わなくなり、新しいバージョンを出すことになります。

CDAL を使うと：

1. MOD が使う `CrimsonDesert.exe` 内の各場所に、`StatusComponent::ApplyStatDelta` のような決まった **ID** があります。MOD が CDAL に ID を求めると、実行中のゲームバージョンでのアドレスが返ります。
2. ゲームがアップデートされると CDAL のデータが一度更新され、その ID を使うすべての MOD が動き続けます。**ゲームのアップデートのたびに MOD をビルドし直したりアップロードし直したりする必要はありません。**
3. CDAL がある ID を見つけられないとき、MOD はその ID が必要な機能だけをオフにし、ログに 1 行書きます。クラッシュはしません。
4. hook は CDAL の共有 hook マネージャーを通るので、同じ関数を hook する 2 つの MOD がどちらも動き続けます。

## 移植の方法を選ぶ

| 方法 | あなたがすること | 向いている人 |
|---|---|---|
| **A. CDAL Companion** | Studio が MOD をスキャンし、コピーに CDAL をセットアップし、hook ごとに貼り付けるコードを示し、チェック、ビルド、インストールをします。 | すべての変更を自分の目で見たい人、AI エージェントを使わない人。スクリーンショットはこの方法です。 |
| **B. AI コーディングエージェント** | Claude Code、Codex、Cursor、Copilot が、CDAL のエージェント向けルールに従ってコードを変更します。あなたは質問に答え、レビューします。 | すでに AI エージェントを使っている人。 |
| **C. 手作業** | 移植の手順とレシピに自分で従います。 | Studio をインストールしたくない人、ビルド方法が特殊な人。 |
| **D. CDAL のメンテナー** | ソースを共有すると、メンテナーが移植、ビルド、テストをします。 | 自分で移植したくない人。 |

組み合わせもできます。たとえば Studio でスキャンし、エージェントに移植させ、Studio の「チェック」と「ビルド」を使う、などです。

## 始める前に

必要なもの：

1. **Ultimate ASI Loader と CDAL を入れたゲーム**（[CDAL のインストール](QUICKSTART.md)）。
2. **CDAL SDK**：[リリース](https://github.com/cdal-dev/CDAL/releases)のページの `CDAL-SDK-<version>.zip` を、ゲームの外にある専用のフォルダー（例：`C:\CDAL-SDK`）に展開してください。`bin64` には展開しないでください。その `tools` フォルダーに Studio のコマンドライン `cdal-studio.exe` があります（[STUDIO.md](../STUDIO.md#the-command-line)）。
3. **MOD のソース**と、「Desktop development with C++」を入れた Visual Studio 2022 またはその Build Tools。ビルド済みの `.asi` しかない場合は [Only have the .asi?](../STUDIO.md#only-have-the-asi) を参照してください。
4. **方法 A（と Studio から使う方法 B）の場合：CDAL Companion**（以下 Studio）。同じリリースのページの `CDAL-Companion-<version>-setup.exe` です（[Install](../STUDIO.md#install)）。
5. **方法 B の場合：AI エージェント**。インストールしてサインインしておいてください。

先にソースのバックアップを取るか、コミットしておいてください。Studio はコピーで作業しますが、エージェントや自分での変更はあなたのフォルダーを書き換えます。

## ステップ 1：MOD をスキャンする

スキャンはソースを読むだけで何も変えず、MOD が使うゲームのアドレスをすべて CDAL で調べます。

**Studio の場合：** CDAL Companion を起動し、**自分の AI エージェントで移植する** ①（方法 B）か **AI を使わず自分で移植する** ②（方法 A）の下で MOD のフォルダーを選ぶか、フォルダーをウィンドウにドラッグしてください。この PC で直すべきことがあると上部に表示されたら、先に **見せて** をクリックしてください。

![ベーシックモードの CDAL Companion のホーム。CDAL に移行する 3 つの方法がある](../img/porting/studio-home.png)

**Studio を使わない場合：** SDK で `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md` を実行するか、その `python` フォルダーで `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md` を実行してください。

![移植ページ：4 件のアドレスのうち 2 件が CDAL にあり、1 件はゲームから消え、1 件はまだ CDAL にない](../img/porting/studio-port.png)

結果は 4 つに分かれます：

1. **CDAL にあるもの：** ① CDAL の ID があるアドレス。そのまま移植できます。
2. **まだ CDAL にないもの：** ② ゲームにはまだそのコードがありますが、CDAL に ID がありません。ステップ 2 で扱います。
3. **ゲームから消えたもの：** ③ そのバイトは今のゲームにもう存在しないコードのものです。CDAL を使っても使わなくても MOD のその部分はもう動きません。代わりに何を使うかはステップ 3 で説明します。
4. **hook とパッチの呼び出し：** ④ CDAL の hook に置き換える MinHook、SafetyHook、Detours、`VirtualProtect` の呼び出しのそれぞれ。

Studio では、プレイヤーが知っている通りの MOD の名前も入力してください ⑤。それがすべての hook の所有者になります。

## ステップ 2：CDAL にないアドレスを扱う

| そのアドレスが | すること |
|---|---|
| ほかの MOD も使いそうなもの：よく知られた関数、シングルトン、構造体のオフセット | **CDAL の ID をリクエスト**します（[REQUEST_IDS.md](../REQUEST_IDS.md)）。Studio では **まだ CDAL にない** の下の **ID を探してリクエスト** です。 |
| この MOD だけが必要なもの：パッチを当てる命令、場所の長いリスト | **MOD のアドレスパックに入れます**（[PACKS.md](../PACKS.md)）。 |

ID を待つ間は、ほかをすべて移植してください。それが必要な機能はオフのままで、ログに 1 行書きます。ID が追加されたら、その機能に加えてください（[Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)）。

## ステップ 3：コードを移植する

どの方法でも、結果は同じルールに従います（理由は [AGENTS.md](../../../AGENTS.md#the-rules) にあります）：

- `DllMain` は自分が `CrimsonDesert.exe` の中で動いているかを確かめ、スレッドを 1 つ起動するだけです。CDAL はそのスレッドで起動します。
- 機能ごとに `require()` を 1 回呼び、その機能が使う ID をすべて並べます。失敗したらその機能だけがオフになり、ログに 1 行書きます。
- コードにゲームのアドレス、RVA、バイトパターンを残しません。
- ゲームのコードへの hook とパッチはすべて CDAL の hook を通し、MOD の名前を所有者にします。
- ビルドは `CDAL_SHARED` を定義して `cdal.lib` をリンクし、`cdal.dll` は決して同梱しません。

### 方法 A：CDAL Companion を使う

移植ページで **次：移植する** の下の **エージェントを使わない** を開き、**代わりにセットアップする** をクリックしてください。Studio はコピー `<your folder>-cdal` を作り、そこに CDAL の起動とビルドをセットアップして **チェック** を開きます。そのあと **移植の残り** ① に、コードの中の場所ごとに貼り付けるコード ② が並びます。ファイルを保存すると、その項目に自動でチェックが付きます ③。詳しくは [Next: port it](../STUDIO.md#next-port-it) を参照してください。

![「代わりにセットアップする」のあとのチェックページ：移植する場所が 4 つ残り、それぞれに貼り付けるコードがある](../img/porting/studio-check-todo.png)

`cdal_port::require("Feature", …)` の各機能には、`"Half damage"` のようにプレイヤーにわかる言葉で名前を付けてください。この名前がログと状態ボードに表示されます。

### 方法 B：AI エージェントを使う

Studio の場合：移植ページで **AI エージェントを使う** を開き、あなたのエージェントのボタンをクリックしてください。Studio を使わない場合：SDK を MOD のフォルダーの中に `third_party/cdal-sdk/` として展開し、`third_party/cdal-sdk/AGENTS.md` に従って MOD を移植するようエージェントに頼んでください。コードを変える前にエージェントが示す機能と ID の表を確認し、結果はほかのプルリクエストと同じようにレビューしてください。頼み方そのものは [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent) にあります。

Studio からは、Claude Code と Codex が専用の **CDAL port** ウィンドウで移植します。エージェントにはそこで答えてください。Studio は見守るだけです（[Next: port it](../STUDIO.md#next-port-it)）。

### 方法 C：手作業

エージェントと人の両方に向けて書かれた [PORTING.md](../../agents/PORTING.md) に従ってください。SDK をビルドに加え、起動をスレッドに移し、各アドレスを ID に対応させ、機能ごとに `require()` を 1 回呼び、レシピに従って hook、パッチ、検索をそれぞれ置き換えます。[examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp) と [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp) は、そのまま真似できる完全な MOD です。

### 方法 D：CDAL のメンテナーに移植してもらう

Studio で **CDAL のメンテナーに移植を頼む** の下の **フォームを開く** をクリックするか、GitHub の **Port my mod** フォームを使うか、Discord で尋ねてください。ソースを共有すると、テスト済みのビルドが届きます。あなたの同意なしに何かが公開されることはありません（[We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)）。そのあと[ステップ 6](#ステップ-6ゲームでテストする)から続けてください。

## ステップ 4：移植をチェックする

**Studio の場合：** **チェック** をクリックしてください。保存するたびに CDAL のルールを確認するので、エディターの横に開いておいてください。赤い行をすべて直し、**公開できます** ① と表示されれば、ステップ 3 のルールはすべて満たしています。**MOD のページと README 用** ② に、ステップ 7 で使う「Requires CDAL x.y」の行が出ます。

![移植後のチェックページ：移植するものは残っておらず、すべてのチェックに合格し、MOD のページ用の行と「ビルド」ボタンがある](../img/porting/studio-check-done.png)

**Studio を使わない場合：** `tools\cdal-studio.exe check <your port>` を実行してください。エージェントを使うときは、[AGENTS.md](../../../AGENTS.md#done-means) の「Done means」のチェックリストを埋めさせ、このチェックを実行させてください。

## ステップ 5：ビルドしてゲームに入れる

**Studio の場合：** **チェック** ページで **ビルド** ③ をクリックし、次に **ゲームに入れる** ④ をクリックしてください。Studio は MOD を `bin64` にコピーし、その前に同じ名前の古いファイルを `bin64\CDAL\backup\mods` に移します。ファイル名が違う古いバージョンは自分で移してください。

**Studio を使わない場合：** いつも通りビルドし（Release、x64）、`.asi` を `bin64` にコピーするか、`tools\cdal-studio.exe build <your port> --install` を実行してください。

`cdal.dll` を出力や MOD の zip に決してコピーしないでください。プレイヤーはすべての MOD のために CDAL を一度だけインストールします。

## ステップ 6：ゲームでテストする

1. 移植していない古いバージョンが `bin64` にないことを確かめてください。
2. Studio で **ライブログ** を開く（「チェック」ページから）か、プレイ後に `bin64\CDAL\hooks.log` を見るか、`tools\cdal-studio.exe hooks --owner "Your Mod"` を実行してください。
3. ゲームを起動してセーブデータを読み込み、各機能を一度ずつ使ってください。
4. ログでは、あなたの hook それぞれに `owner=<your mod's name>` 付きの `hook` の行 ① があり、あなたの MOD を挙げた `refused` の行 ② は 1 つもないはずです。拒否には理由が書かれます。その ID にこのゲームバージョンでのアドレスがない、またはほかの MOD と衝突した（その MOD の名前が書かれます）、のどちらかです。

   ![hooks.log を追うライブログ：所有者とチェーン付きの hook](../img/porting/studio-livelog.png)

5. MOD 自身のログ（Studio でセットアップした移植なら `<YourMod>.asi.cdal.log`）は `CDAL <game version>` で始まります。「off」の行があってよいのは、新しい ID を待っている機能だけです。
6. ほかの MOD があなたと同じ関数を hook しているなら、両方を一緒に動かしてください。`hooks.log` には `chain: Other Mod(0) > Your Mod(0)` のように 1 つのチェーンとして表示されます。
7. 行き詰まった場合やフィードバックが欲しい場合は、`CDAL\hooks.log` と MOD のログを Discord の #porting-help に投稿してください。

ゲームが落ちたら、`bin64\CDAL\crash-<date>-<time>-<number>.txt` を報告に添付してください（[REPORTING.md](../REPORTING.md)）。

## ステップ 7：公開する

1. **MOD だけを配布してください**（`.asi` と、あれば設定ファイル）。`cdal.dll` や `CDAL\` フォルダーは決して同梱しないでください。
2. **どの CDAL が必要かを書いてください**：ステップ 4 で得た行を説明と変更履歴に入れます（Studio を使わない場合は [What to ship](../MOD_AUTHORS.md#what-to-ship)）。
3. **Nexus Mods では**、新しいファイルの必要条件に CDAL を追加してください（[On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)）。
4. 新しい ID を待っている機能があれば、どの CDAL データが必要かを書いてください。
5. CDAL を使わない最後のファイルは **Old versions** に移してください。

## ステップ 8：登録する

登録すると MOD が MOD 状態ボードに載り、ゲームのアップデートのたびにまだ動くかが誰にでもわかります。Studio で **登録** をクリックし、名前 ① ② を確認してから、Studio がコピーした登録コード ③ を Discord のフォームに貼り付けてください。Studio を使わない場合はコマンド 1 つです。[MOD を登録する](ENROLL.md)に両方の方法があります。

![登録：ソースから読んだ機能、今のゲームでのそれぞれの状態、登録フォームのボタン](../img/porting/studio-enroll.png)

## ゲームのアップデート後

MOD に独自のアドレスパックがあるか、ゲームが削除したコードを使っていない限り、何もする必要はありません。新しいデータが出たら、プレイヤーは `Update CDAL.cmd` を実行するだけです。[ゲームがアップデートされると何が起きるか](GAME_UPDATES.md)にすべての場合があります。

## 助けを求める

- **移植の質問：** Discord の #porting-help。スキャン結果か Studio のチェックリストと、`CDAL\hooks.log` を添えてください。
- **ID のリクエスト：** ID request のタグを付けて #porting-help に投稿するか、GitHub の **Request an ID** フォームを使ってください。
- **代わりに移植してもらう：** **Port my mod** フォーム（[We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)）。
- **何かがおかしい：** `bin64\CDAL` の `Collect report.cmd`（[REPORTING.md](../REPORTING.md)）。Studio の問題は **設定** > **バグのレポートを作る**（[STUDIO.md](../STUDIO.md#when-something-goes-wrong)）。

さらに詳しく：[MOD_AUTHORS.md](../MOD_AUTHORS.md) はルールと hook マネージャーを、[STUDIO.md](../STUDIO.md) は Studio のすべての画面を、[docs/agents/API.md](../../agents/API.md) はすべての関数を説明しています。
