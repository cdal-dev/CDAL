<!-- translated from QUICKSTART.md#players @ 16ecd1c3 -->
# クイックスタート：プレイヤー

> このページは自動翻訳です。[英語版](../QUICKSTART.md#players)が正となります。誤りは CDAL の Discord の #help でお知らせください。翻訳しているのはプレイヤー向けの部分だけで、プラグイン作者向けの部分は[英語](../QUICKSTART.md#plugin-authors)です。

CDAL は Crimson Desert の MOD 向けの共有アドレスライブラリです。MOD が必要とする `CrimsonDesert.exe` 内の各場所には、決まった番号である **ID** があります。MOD が ID を求めると、実行中のゲームバージョンでのアドレスが返ります。

## 始める前に

必要なもの：

1. ゲームの `bin64` フォルダーにある **Ultimate ASI Loader**（その `winmm.dll`）。ほとんどの `.asi` MOD が求めるローダーです。`.asi` ファイルは DLL 形式の MOD で、このローダーがゲームと一緒に起動します。
2. **CDAL を使う MOD。** CDAL 単体では何もしません。

## CDAL のインストール

Windows でワンクリックセットアップ（Ultimate ASI Loader と BSX を含む）を行うには **[CDAL Companion](STUDIO.md#プレイヤー画面)** を使ってください。手動インストール:

1. [リリース](https://github.com/cdal-dev/CDAL/releases)（または Nexus Mods）から `CDAL-<version>.zip` をダウンロードしてください。
2. `CrimsonDesert.exe` があるフォルダーに展開してください。Steam なら `steamapps/common/Crimson Desert/bin64` です。実行ファイルの横に `cdal.dll` と `CDAL/` フォルダーができます。
3. これで終わりです。CDAL を使う MOD は自分で見つけ、使わない MOD には影響しません。

Linux や Steam Deck では、[Linux and Steam Deck](../../../bsx/README.md#linux-and-steam-deck)（英語）の手順に従ってください。

CDAL は手作業で、すべての MOD のために一度だけインストールしてください。MOD の zip に入っている 2 つ目の `cdal.dll` は決してインストールしないでください。ゲームのフォルダーごとに 1 つだけです。

動作を確かめるには、CDAL 経由で hook する MOD を入れてゲームを起動してください（**hook** はゲームの関数を MOD のコードへ向け直します）。`bin64\CDAL\hooks.log` に、CDAL 経由で置かれたすべての hook、その所有者の MOD、同じアドレスで見つかったほかの hook が載ります。

CDAL と BSX を外すには、ゲームを閉じて `bin64\CDAL` の `Uninstall CDAL.cmd` をダブルクリックしてください。このファイルがない場合は、先に `Update CDAL.cmd` を実行してください。削除する前に確認があり、[自動アップデート](#自動アップデート)もオフになります。CDAL や BSX が必要な MOD は読み込まれなくなります。ASI ローダー、ほかの MOD、あなたの BSX スクリプトと設定は残ります。スクリプトと設定も削除するには、`bin64` のアドレスバーに `powershell` と入力して Enter を押し、`& '.\CDAL\Uninstall CDAL.cmd' -DeleteUserFiles` を実行してください。BSX だけを外すには、そこで `& '.\CDAL\Update CDAL.cmd' -UninstallBsx` を実行してください。[CDAL Companion](STUDIO.md#プレイヤー画面) ならどれもボタンでできます。フォルダーを手作業で削除しないでください。ほかの MOD のファイルが入っていることがあり、自動アップデートの Windows タスクも残ってしまいます。

## ゲームのアップデート後

ひと言で言うと、ツールを 1 つ実行するだけで、CDAL を使う MOD の更新は不要です。[ゲームがアップデートされると何が起きるか](GAME_UPDATES.md)で、プレイヤーと MOD 作者それぞれがすることを説明しています。

CDAL を使う MOD は動き続け、新しいアドレスが出るまでオフになるのはせいぜい個々の機能だけです。新しいアドレスを入手するには：

1. ゲームを閉じてください。
2. `bin64\CDAL` の `Update CDAL.cmd` をダブルクリックしてください。Windows が「Windows によって PC が保護されました」と表示したら、**詳細情報** をクリックしてから **実行** をクリックしてください。
3. ゲームを見つけ、ゲームバージョンに合った CDAL データ（[リリース](https://github.com/cdal-dev/CDAL/releases)のページの `CDAL-data-<build>.zip`）をダウンロードし、確認して `bin64\CDAL` に置きます。ほかは何も変えません。
4. 新しい CDAL のリリースが出ていれば、`Install CDAL v<version> now?` と尋ねます。インストールするには `Y` と入力して Enter、飛ばすには Enter だけを押してください。

MOD のページが新しい CDAL データを求めたら、そのたびにもう一度実行してください。MOD が新しい ID を得ると、同じ zip が更新されます。

### 新しい CDAL のリリースをインストールする

`Update CDAL.cmd` は、あなたの `cdal.dll` のバージョンを最新のリリースと比べます（`cdal.dll` がまったくない場合は、最新のリリースのインストールを提案します）。最新なら `CDAL v<version> is installed, the newest release.` と表示します。BSX がそのリリースのものでなければ、更新を提案します。新しいリリースに `Y` と答えると、次のことをします：

1. そのリリースの `CDAL-<version>.zip` を、BSX があれば `CDAL-BSX-<version>.zip` も（`cdal.dll` と `BSX.asi` は同じリリースのものである必要があります）ダウンロードし、両方を GitHub 上の SHA-256 と照合します。
2. 置き換えるファイルをすべて `bin64\CDAL\backup\<old version>` にコピーします。コピーし直せば元に戻せます。
3. 新しいファイルをインストールします。あなたの `BSX\bsx.ini`、`BSX\plugins\BSX.Overlay.dll.ini` と、このツールが入れた CDAL データ（少なくともリリースに含まれるものと同じくらい新しいもの）は残します。

新しいリリースが必要なのは、MOD のページがそれを求めるとき（例：「Requires CDAL 0.7」）だけです。飛ばしても問題ありません。自動アップデートはリリースを決してインストールせず、出たことを通知するだけです。

古い `Update CDAL.cmd` は、新しいリリースをインストールできないことがあります。CDAL 0.7.0 以前のものは、出たことを伝えるだけです。0.7.1 から 0.9.2 のものは、BSX があると `... holds a file this tool doesn't install` と表示して止まることがあります。そのリリースを一度だけ手作業でインストールしてください。`CDAL-<version>.zip` と、BSX があれば `CDAL-BSX-<version>.zip` を `bin64` に展開し、古いファイルを置き換えます（自分で変更した `BSX\bsx.ini` は残してください）。以後は `Update CDAL.cmd` がリリースについて尋ね、自分でインストールします。

### ゲームバージョンのデータがまだないとき

パッチ適用後、`Update CDAL.cmd` は [Hub](https://cdal-dev.github.io/status/) で公開状況を確認します。

| 表示 | 意味 |
|---|---|
| "CDAL data is being checked ..." | CDAL が新しいデータを確認中です。 |
| "CDAL data is being published ..." | ZIP とカタログを公開中です。 |
| "CDAL download verification failed ..." | ダウンロードの検証に失敗しました。後でもう一度お試しください。 |
| "CDAL download status unknown ..." | 公開状況を確認できません。後でもう一度お試しください。 |

一部の機能がオフになっても、MOD は引き続き動作できます。GitHub のリリースへのリンクは Discord の `#updates` に掲載されます。`Update CDAL.cmd` でダウンロードを検証できない場合は、しばらくしてから再試行してください。

### 自動アップデート

`Update CDAL.cmd` を自分で実行しなくて済むよう、自動アップデートを一度オンにしてください：

1. `bin64\CDAL` の `Keep CDAL updated.cmd` をダブルクリックしてください。管理者権限は不要です。まずオンにするかどうかを聞かれるので、`Y` と入力して Enter を押してください。次に、確認の間隔と、確認のたびに開く PowerShell のウィンドウを隠すかどうかを聞かれます。隠れて動くスクリプトを疑うウイルス対策ソフトもあるため、既定ではウィンドウが表示されます。
2. 以後、Windows にサインインしている間は 既定では 2 時間ごとに、CDAL がゲームバージョンの新しいデータを確認してインストールします。ゲームの実行中に更新することはなく、`cdal.dll` を変えることもありません。
3. 新しいデータをインストールしたときと、ゲームバージョンごとにまだデータがないときに一度、Windows の通知が届きます。データがいつ出るかは約束しません。ログは `bin64\CDAL\auto-update.log` です。
4. 設定を変えたりオフにしたりするには、もう一度 `Keep CDAL updated.cmd` をダブルクリックしてください。または Windows のタスク スケジューラーでタスク **CDAL data update** を削除してください。

## BSX（Public Alpha）

BSX（`0.9.0`、Public Alpha）は CDAL の上で動くプラグインローダー兼 Lua スクリプト実行環境です。MOD やスクリプトに求められたときだけインストールしてください。（`BSX.Overlay.dll` は実験的機能で、既定では無効です。）

1. `cdal.dll` を入手したのと**同じリリース**を開き、そこから `CDAL-BSX-<version>.zip` をダウンロードしてください。`<version>` は `CDAL-<version>.zip` と同じでなければなりません。
2. `bin64` に展開してください。`BSX.asi` と `BSX/` フォルダーができます（`BSX.Overlay.dll` も同梱されており、`BSX/plugins/BSX.Overlay.dll.ini` で既定は無効です）。
3. 各 MOD のページの指示に従って、BSX プラグインは `BSX/plugins` に、BSX Lua スクリプトは `BSX/scripts` に入れてください。
4. ゲームを一度起動し、`bin64\BSX\bsx.log` を開いてください。BSX の起動と、読み込んだ、またはオフにした各プラグインが理由付きで表示されます。

`cdal.dll` と `BSX.asi` は同じリリースのものをインストールしてください。新しい `BSX.asi` には対応する `cdal.dll` が必要です。`cdal.dll` が古いと、Windows は `BSX.asi` とそのプラグインを読み込まず、BSX は何もログに残しません。`bsx.log` がまったくないなら、BSX は読み込まれていません。まず ASI ローダーを、次に 2 つのファイルが同じリリースのものかを確認してください。詳しくは [BSX のガイド](../../../bsx/README.md#installing)と [BSX Lua のガイド](../../../bsx/lua/README.md)を参照してください。

## 問題がありましたか？

`bin64\CDAL` の `Collect report.cmd` をダブルクリックしてください。必要なログを zip にまとめ、ほとんど記入済みのバグ報告フォームを開きます。手順は [REPORTING.md](../REPORTING.md) にあります。

ゲーム内で CDAL が有効になっている間にゲームが落ちた場合、CDAL は `bin64\CDAL` に `crash-<date>-<time>-<number>.txt` という名前のクラッシュメモを残します。ゲームがどこで落ちたか、落ちたコードの経路上にどの MOD があったかが書かれ、すべての hook とパッチが一覧になり、疑わしいものに `<<` が付きます。疑わしいものを示せても、原因を証明はできません。レポートツールはこれを含めます。CDAL は最新の 5 つを残します。作らないようにするには、`bin64\CDAL` に `crash-notes.off` という空のファイルを作ってください。

## ウイルス対策ソフトが CDAL を検出したら

`cdal.dll` と `BSX.asi` は、hook するすべての MOD と同じく、ゲームに読み込まれてメモリ上のコードを変更します。そうするファイルを一律に検出するウイルス対策ソフトもあるため、これらへの警告はたいてい誤検出です。信頼する前にファイルを確認してください：

1. エクスプローラーで `bin64` を開き、アドレスバーに `powershell` と入力して Enter を押してください。
2. `Get-FileHash cdal.dll`（または `Get-FileHash BSX.asi`）を実行してください。
3. [リリース](https://github.com/cdal-dev/CDAL/releases)のページで、インストールしたリリースを開いてください。リリースノートの最後に **SHA-256** の一覧があります（そこの `SHA256SUMS.txt` にもあります）。PowerShell が表示した `Hash` を、そのファイルの行と比べてください。大文字と小文字は区別しません。
4. **一致する：** ファイルは CDAL が公開したものです。元に戻し、そのファイルだけを許可してください。Windows セキュリティの **ウイルスと脅威の防止** > **保護の履歴** で項目を開き、**操作** > **復元** です。ほかのウイルス対策ソフトでも隔離の中に同じ機能があります。ウイルス対策ソフトをオフにしたり、ゲームのフォルダー全体を除外したりしないでください。
5. **一致しない：** ファイルを削除し、リリースのページからだけ CDAL をダウンロードし直してください。

どちらの場合も、どのウイルス対策ソフトがどのファイルを検出したかを教えてください（バグ報告フォームか Discord）。そのメーカーに誤検出として報告できます。Microsoft は [microsoft.com/wdsi/filesubmission](https://www.microsoft.com/wdsi/filesubmission) でこうした報告を受け付けています。
