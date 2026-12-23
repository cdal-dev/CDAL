<!-- translated from GAME_UPDATES.md @ 9028d558 -->
# ゲームがアップデートされると何が起きるか

> このページは自動翻訳です。[英語版](../GAME_UPDATES.md)が正となります。誤りは CDAL の Discord の #help でお知らせください。

ひと言で言うと、**プレイヤーは CDAL のデータを更新し、CDAL を使う MOD の作者は何もしません。**

MOD は `WorldSystem::sInstance` のような固定 ID を使って CDAL にアドレスを問い合わせます。1 回のデータ更新で複数の MOD の機能を復旧できます。一部の修正は後から届きます。

## プレイヤー向け

1. CDAL は一度だけインストールします：[Install CDAL](../QUICKSTART.md#install-cdal)（英語。[プレイヤー向けの日本語版](QUICKSTART.md)）。MOD ごとに入れ直す必要はありません。
2. ゲームがアップデートされても、CDAL を使う MOD は動き続けます。アップデート直後は、CDAL が新しいゲームバージョンのデータを持つまで、いくつかの機能が自動でオフになることがあります。各 MOD の残りは動き続けます。
3. ゲームを閉じて、`bin64\CDAL` の `Update CDAL.cmd` をダブルクリックしてください。ゲームバージョンに合ったデータをダウンロードしてインストールします（[詳細](../QUICKSTART.md#after-a-game-patch)）。
4. [メッセージ](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet) に確認中、公開作業中、ダウンロードの検証失敗、または状態不明と表示されたら、しばらくしてから再試行してください。公開のお知らせは Discord の `#updates` に掲載されます。
5. これで終わりです。CDAL の再インストールも、MOD の更新も不要です。

ステップ 3 を省くには、`bin64\CDAL` の `Keep CDAL updated.cmd` を一度ダブルクリックしてください。以後 CDAL は 2 時間ごとに確認し、データが出たら自動でインストールして Windows の通知を出します（[自動アップデート](../QUICKSTART.md#automatic-updates)）。

CDAL のデータは最新のゲームバージョンとその前の 2 つを対象にしています。それより古いバージョンでも MOD は動きます。CDAL がスキャンでアドレスを探すため、初回起動が遅くなり、オフになる機能が少し増えることがあります。正確なデータに戻すにはゲームをアップデートしてください。古いバージョンを使い続ける場合は、リリース [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) にそのバージョンの正確なデータがあります。CDAL 0.11 以降は `Update CDAL.cmd` が自動でインストールし、CDAL Companion の**設定**でどのバージョンのデータも追加できます。

新しい CDAL のリリースをインストールするのは、MOD のページがそれを求めるとき（例：「Requires CDAL 0.7」）だけです。新しいリリースがあると、`Update CDAL.cmd` がインストールするか尋ね、`Y` と入力したときだけインストールします（[方法](../QUICKSTART.md#installing-a-newer-cdal-release)）。

MOD が新しいゲームバージョンで動くかは、[CDAL & BSX Hub](https://cdal-dev.github.io/status/)、CDAL の Discord サーバーの #mod-status にある MOD の状態ボード、または [mods.md](../../reference/mods.md) で確認できます。

Hub ではダウンロード状況と各機能の互換性を別々に表示します。互換性は **Enrolled Mods** タブで確認できます。

## パッチ当日に起きること

パッチ当日の配信は速度より安全性を優先するため、段階的に公開されることがよくあります：

1. **最初のデータ更新。** CDAL は ID を自動で照合します。プレイヤー向け ZIP と Studio カタログの両方をダウンロードして検証した後、Hub でデータが利用可能と表示されます。
2. **隔離（`none`）された ID には時間がかかります：** パッチで関数が書き換えられたり、構造体レイアウトや呼び出し規約、保護コードが変わった場合、壊れた ID は推測で埋めず隔離（`none`）のままにします。これにより影響する機能だけをオフにし、クラッシュやセーブ破損を防ぎます。
3. **追加更新と BSX の確認：** 残りの ID はメンテナーとコントリビューターが確認しだい追加のデータ更新で戻り、BSX イベントも新ビルドで確認されるまでゲートされたままになります。追加更新が出たら `Update CDAL.cmd` を再実行（または `Keep CDAL updated.cmd` で自動確認）してください。
4. **廃止された ID：** まれに、ゲーム側が箇所そのものを削除または別用途へ変更します（`changed meaning`）。その場合 CDAL はその ID を廃止し、代替 ID を案内します。

パッチ当日の復旧に協力したい場合は、[Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day)（英語）をご覧ください。

## MOD 作者向け

### あなたがすること：何もなし

MOD がゲームのアドレスを CDAL ID から得ている場合：

1. MOD の再ビルドも、新しいファイルのアップロードも、コードの変更も不要です。ID は変わらず、変わるのはその裏のアドレスだけで、それは CDAL のデータから来ます。
2. アップデート直後、CDAL は各 ID のバイトパターンでゲームを探し、ほとんどのアドレスを自力で見つけ直します。まだ見つからないものは、それを必要とする機能だけをオフにし、MOD のログに理由が書かれます。
3. プレイヤーは `Update CDAL.cmd` で検証済みのデータをインストールします。必要な ID がすべて見つかり、該当する BSX の確認が済むと、その機能を再び使えるようになります。
4. 状態ボードには[登録済み](ENROLL.md)の MOD の互換性が表示されます。Discord のユーザー ID を登録している場合、MOD の状態が変わるとボットがメンションします。

登録しても MOD の動き方は変わりません。増えるのは状態ボード、[mods.md](../../reference/mods.md) の 1 行、そしてメンションだけです。登録していない CDAL の MOD も、アップデート後に同じように動き続けます。

### 何かする必要があるとき

| 場合 | すること |
|---|---|
| MOD が独自の[アドレスパック](../PACKS.md)を持っている（CDAL に ID のないアドレス） | 新しいゲームバージョンでパックのツールを実行し、新しいパックのファイルを公開してください：[PACKS.md のステップ 6](../PACKS.md#6-after-every-game-update)。それまでは、ゲームの起動時に CDAL がパックのアドレスをスキャンするので、ほとんどの機能は動き続けます。 |
| 機能が使うコードをゲームが削除した | まれです。CDAL はその ID を廃止し、状態ボードはその機能をオフと表示し、ID の説明に代わりのものが書かれます。その機能のコードを代わりのものに変えてください。CDAL Companion のチェックのステップで使うコードがわかります。 |
| MOD がゲームのデータファイルを変更している、または CDAL にオフセット ID のない構造体のフィールドを読んでいる | CDAL の対象外です。これまでどおり、アップデート後にご自身で確認してください。 |
| 新しい CDAL のリリースの機能を使いたい | MOD のページの「Requires CDAL」の行を上げてください（[What to ship](../MOD_AUTHORS.md#what-to-ship)）。 |

### まだ CDAL を使っていませんか？

[.asi の MOD を CDAL に移す手順](PORTING_GUIDE.md)で順を追って説明しています。方法は 3 つです：

- **AI エージェントで移植する：** [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent)、またはすべてを用意してエージェントを起動してくれる [CDAL Companion](../STUDIO.md)。
- **メンテナーに移植を頼む：** [We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)。
- **自分で移植する：** [docs/agents/PORTING.md](../../agents/PORTING.md) にすべての手順があり、CDAL Companion がセットアップをしてくれます。

そのあと[登録](ENROLL.md)してください。
