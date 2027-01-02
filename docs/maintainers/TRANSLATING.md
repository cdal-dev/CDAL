# Translating CDAL

The author path works in more languages than English: the status page, CDAL Companion, the Discord bot's forms and the author guides (the short ones and STUDIO.md). The translations are written by an AI and marked as such; English is always the reference. Native speakers are asked to review them.

## What is translated

For the BSX player view, check **Advanced**, **Player** and the per-mod page buttons in `bsx/overlay/locales/`. Regenerate the locale tables after edits. Mod authors supply their own page titles and widget labels.

For ID coverage, translate `held` as a deliberate hold. The same label covers a shared address and a BSX hold. Name BSX only where the source explicitly identifies it.

| Surface | Translated | Stays English |
|---|---|---|
| Status page templates | Localized `site.render` / `site.render_builds` / `site.render_lua_api` helpers (`site_locales/`) while the published Hub (`cdal site`) currently renders in English | Mod names, author names, `status.json`, Hub pages |
| CDAL Companion | Every screen, and the messages from the Rust core and the app's commands that the screens show | `studio.log`, the command line's `--help`, files Studio writes into a mod (plan, code comments) |
| Discord bot | Forms, button replies and DMs, in the member's Discord language | Channel posts, staff channels, the #mod-status board |
| Discord onboarding posts | #welcome and the #porting-help guide, shown privately with **Read this in your language** | The posts in the channels |
| Guides | ENROLL.md, GAME_UPDATES.md, PORTING_GUIDE.md, STUDIO.md and QUICKSTART.md's player part, in `docs/guides/<lang>/` | Agent docs, reference, research, maintainer docs, CHANGELOG, issue forms |

AI agents read English well, so the agent docs stay English. CDAL Companion's AI prompt asks the agent to reply to the author in the author's language.

## Languages

English (`en`, the source), French (`fr`), German (`de`), Spanish (`es`), Simplified Chinese (`zh-CN`), Japanese (`ja`) and Korean (`ko`), on every surface above. Adding a language is one new catalog file per codebase, plus its guide folder, the bot's import line (`worker/src/i18n.js`) and, for CDAL Companion's installer, the language's NSIS name in `studio/app/src-tauri/tauri.conf.json` (`bundle.windows.nsis.languages`) and its texts in `studio/app/src-tauri/windows/hooks.nsh`.

## How it works

Every codebase uses the same catalog format: one flat JSON file per language, a key to a text with `{name}` placeholders. `en.json` is the source.

| Codebase | Catalogs | Read by |
|---|---|---|
| Status page | `python/cdal_tools/site_locales/<lang>.json` | `cdal_tools/site.py`; the page's script gets its texts as JSON in the page. The update banners are `update_*`, `patch_day_*` and `repairs_*` (the Wave 2 notice; `repairs_body_open` is its text without counts), and `ids_breakdown` with `ids_part_gone` and `ids_part_held`, the line under found of total that names the gone and held IDs and the cataloged count |
| CDAL Companion | `studio/locales/<lang>.json` | the Svelte app's `t()` and `tn()` (`studio/app/src/lib/i18n.svelte.ts`, including **Last game run**) and the Rust core's `tr()` (`studio/core/src/i18n.rs`, embedded by `build.rs`; the app's commands in `studio/app/src-tauri/src` use the same `tr()`) |
| Discord bot | `worker/locales/<lang>.json` (crimson-discord) | `worker/src/i18n.js` |

In CDAL Companion the key is the English text itself: `t("Check")` looks up `"Check"`, and `en.json` maps each text to itself. A test reads every `t("...")`, `tn("...")` and `tr("...")` in `studio/app/src`, `studio/core/src` and `studio/app/src-tauri/src` (the app's own commands, whose errors and notes the window shows) and fails when `en.json` has a text no screen uses or lacks one a screen does. Studio strings that refer to the mode-dependent Port/Map tab use `{tab}` rather than hardcoding an English tab name. `tn(text, n)` counts something: `"<text>#one"` is the form for one (`"{n} matches#one": "{n} match"`), chosen with the language's plural rules; a language without that form (Japanese, Korean, Chinese) leaves it out. To add a text, write it in the code, add it to `en.json` with the same text as value, then translate it everywhere.

Every language file other than English also has `"@source"`: for each key, the first eight hex digits of the SHA-256 of the English text it was translated from. A translated guide starts with `<!-- translated from <file> @ <hash> -->`, the hash of the whole English file, or `<!-- translated from <file>#<anchor> @ <hash> -->` for one `## ` section of it (QUICKSTART.md's players' part is `QUICKSTART.md#players`), the hash of that section only. Below the title comes a quoted note that it was translated automatically, linking the English page as the reference. Links to pages that aren't translated point at the English ones (`../STUDIO.md`).

**Stale translations fail CI.** `python/tests/test_translations.py` (and `worker/test/i18n.test.js` in crimson-discord) fails when an English text changed and a translation didn't, when a key or placeholder differs from English, when a Discord label is over its length limit, or when a translated guide's English changed. So the pull request that changes English also updates every language, in the same pull request. That is how the docs-never-go-stale rule holds for translations.

To change an English text:

1. Change it in `en.json` (or the English guide).
2. Translate the change into every other language file, following the glossary below.
3. Record which texts you translated again: `python -m cdal_tools translations <folder> --stamp <lang> <key> [<key> ...]` sets their `@source` hash to today's English. For a guide, `python -m cdal_tools translations --guide docs/guides/<lang>/<file>.md` updates the hash in its first line.
4. Check: `python -m cdal_tools translations <folder>` lists every problem, and exits with 1 while there is one.

The **pseudo-language** (`pseudo`) makes every text a third longer, in brackets, so a clipped button shows up before German does. The status page renders it with `site.render(data, "pseudo")`; CDAL Companion has it under **Settings**, **Language**, at the bottom of the list.

Text that is too long for a button wraps or is cut off. Check the pseudo-language on every Studio page after a layout change. `python/tests/test_text_budgets.py` also keeps a word limit per Studio page, counted over the English texts the page shows.

## Honesty

Every translated page and post says it was translated automatically, that English is the reference, and where to report a mistake (the CDAL Discord). Mod names, file names, commands and IDs are never translated.

## Glossary

For Visual Flow, translate the labels **Mount Changed** and **Held Target Changed**. Keep event names such as `mount_changed`, `grab_changed` and `wanted_changed` literal. A held target can also be an object or a fishing catch.

Never translated, in any language: **CDAL**, **CDAL Companion** (the app; `cdal-studio` is its command line), **BSX**, **ID** (a CDAL ID), **hook**, **.asi**, **Nexus Mods**, **Discord**, **GitHub**, file names (`hooks.log`, `Update CDAL.cmd`), command names (`cdal-studio`, `enroll`), recipe operations in Studio’s requirement messages (`read store32`, `find_ptr`) and ID names (`StatusComponent::ApplyStatDelta`).

The chosen word for each term:

| English | fr | de | es | zh-CN | ja | ko |
|---|---|---|---|---|---|---|
| enroll | inscrire | anmelden | inscribir | 登记 | 登録する | 등록하다 |
| enrollment | inscription | Anmeldung | inscripción | 登记 | 登録 | 등록 |
| enrollment code | code d’inscription | Anmeldecode | código de inscripción | 登记码 | 登録コード | 등록 코드 |
| port (a mod) | porter | portieren | portar | 移植 | 移植する | 포팅하다 |
| patch, game update | mise à jour du jeu | Spielupdate | actualización del juego | 游戏更新 | ゲームのアップデート | 게임 업데이트 |
| game build | build du jeu | Spiel-Build | build del juego | 游戏版本 | ゲームビルド | 게임 빌드 |
| site pack | pack d’adresses | Adresspaket | paquete de direcciones | 地址包 | アドレスパック | 주소 팩 |
| mod status | état du mod | Mod-Status | estado del mod | 模组状态 | MODの状態 | 모드 상태 |
| mod | mod | Mod | mod | 模组 | MOD | 모드 |
| feature (of a mod) | fonction | Funktion | función | 功能 | 機能 | 기능 |
| status board | tableau d’état | Statusübersicht | tablero de estado | 状态面板 | 状態ボード | 상태 보드 |
| scan | analyse | Scan | análisis | 扫描 | スキャン | 스캔 |
| byte pattern | motif d’octets | Bytemuster | patrón de bytes | 字节特征码 | バイトパターン | 바이트 패턴 |
| maintainer | mainteneur | Maintainer | mantenedor | 维护者 | メンテナー | 관리자 |

Tone: plain and friendly, as the English. French uses *vous* (*Cliquez*), Spanish *tú* (*Haz clic*) and German *du*, as the modding community does; Japanese uses polite です・ます form; Korean uses 해요체; Chinese uses plain written Mandarin without 您 in every sentence. crimson-discord uses the same glossary.
