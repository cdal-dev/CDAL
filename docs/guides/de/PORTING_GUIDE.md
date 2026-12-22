<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# Deinen .asi-Mod Schritt für Schritt auf CDAL bringen

> Diese Seite wurde automatisch übersetzt. Maßgeblich ist die [englische Fassung](../PORTING_GUIDE.md); melde Fehler in #porting-help auf dem CDAL-Discord. Die verlinkten Seiten sind auf Englisch, außer die als deutsch markierten.

Dieser Guide bringt einen `.asi`-Mod für Crimson Desert von „er hat eigene Bytemuster und geht bei jedem Spielupdate kaputt“ zu „er ist auf CDAL, getestet, angemeldet und übersteht Spielupdates“. Wie du das Portieren selbst machst, wählst du; die Schritte davor und danach sind für jeden Weg gleich. BSX-Plugins und BSX-Lua-Skripte haben eigene Guides ([BSX](../../../bsx/README.md), [BSX Lua](../../../bsx/lua/README.md)).

Die Screenshots zeigen CDAL Companion im einfachen Modus, auf Englisch, beim Portieren eines kleinen Beispiel-Mods namens Lantern Tweaks. Orange Zahlen in einem Bild passen zu denen im Text.

## Was sich für dich ändert

Heute findet dein Mod den Spielcode wahrscheinlich mit Bytemustern (`48 8B 05 ?? ?? ?? ??`) und hookt ihn mit MinHook, SafetyHook oder Detours. Wenn das Spiel aktualisiert wird, passt ein Muster nicht mehr, und du veröffentlichst eine neue Version.

Auf CDAL:

1. Jede Stelle in `CrimsonDesert.exe`, die dein Mod nutzt, hat eine feste **ID**, etwa `StatusComponent::ApplyStatDelta`. Dein Mod fragt CDAL nach der ID und bekommt die Adresse für die laufende Spielversion.
2. Wenn das Spiel aktualisiert wird, werden CDALs Daten einmal aktualisiert, und jeder Mod, der die ID nutzt, funktioniert weiter. **Für ein Spielupdate baust du deinen Mod nicht neu und lädst ihn nicht neu hoch.**
3. Wenn CDAL eine ID nicht findet, schaltet dein Mod nur die Funktion ab, die sie braucht, mit einer Zeile in seinem Log. Nichts stürzt ab.
4. Deine Hooks laufen über CDALs gemeinsamen Hook-Manager, also funktionieren zwei Mods, die dieselbe Funktion hooken, beide weiter.

## Wähle, wie du portierst

| Weg | Was du tust | Nimm ihn, wenn |
|---|---|---|
| **A. CDAL Companion** | Studio scannt den Mod, richtet CDAL in einer Kopie ein, gibt dir für jeden Hook den Code zum Einfügen, prüft, baut und installiert ihn. | Du jede Änderung sehen willst und keinen KI-Agenten nutzt. Die Screenshots folgen diesem Weg. |
| **B. Dein KI-Coding-Agent** | Claude Code, Codex, Cursor oder Copilot ändert den Code nach CDALs Regeln für Agenten. Du beantwortest seine Fragen und prüfst. | Du schon einen KI-Agenten nutzt. |
| **C. Von Hand** | Du folgst selbst dem Portierungsablauf und seinen Rezepten. | Du Studio lieber nicht installierst oder der Build ungewöhnlich ist. |
| **D. Der CDAL-Maintainer** | Du teilst den Quellcode; der Maintainer portiert, baut und testet. | Du ihn lieber nicht selbst portierst. |

Du kannst sie kombinieren: zum Beispiel mit Studio scannen, einen Agenten portieren lassen und dann Studios Prüfen und Bauen nutzen.

## Bevor du anfängst

Du brauchst:

1. **Das Spiel mit Ultimate ASI Loader und installiertem CDAL** ([CDAL installieren](QUICKSTART.md)).
2. **Das CDAL-SDK**: `CDAL-SDK-<version>.zip` von den [Releases](https://github.com/cdal-dev/CDAL/releases), in einen eigenen Ordner außerhalb des Spiels entpackt, etwa `C:\CDAL-SDK`, nie in `bin64`. Sein Ordner `tools` enthält `cdal-studio.exe`, Studios Kommandozeile ([STUDIO.md](../STUDIO.md#the-command-line)).
3. **Den Quellcode deines Mods** und Visual Studio 2022 oder seine Build Tools mit „Desktop development with C++“. Nur die gebaute `.asi`? Siehe [Only have the .asi?](../STUDIO.md#only-have-the-asi).
4. **Für Weg A (und B aus Studio): CDAL Companion** (unten Studio genannt), `CDAL-Companion-<version>-setup.exe` von derselben Release-Seite ([Install](../STUDIO.md#install)).
5. **Für Weg B: deinen KI-Agenten**, installiert und angemeldet.

Sichere deinen Quellcode oder committe ihn zuerst. Studio arbeitet in einer Kopie, aber ein Agent oder deine eigenen Änderungen verändern deinen Ordner.

## Schritt 1. Deinen Mod scannen

Der Scan liest deinen Quellcode, ändert nichts und sucht jede Spieladresse, die dein Mod nutzt, in CDAL.

**Mit Studio:** Starte CDAL Companion und wähle den Ordner deines Mods unter **Mit meinem KI-Agenten portieren** ① (Weg B) oder **Selbst portieren, ohne KI** ② (Weg A), oder zieh den Ordner auf das Fenster. Wenn oben ein Kasten sagt, dass auf diesem PC etwas zu beheben ist, klick zuerst auf **Zeig es mir**.

![CDAL Companions Startseite im einfachen Modus, mit den drei Wegen zu CDAL](../img/porting/studio-home.png)

**Ohne Studio:** Führe `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md` im SDK aus, oder `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md` in seinem Ordner `python`.

![Die Seite Portieren: 2 von 4 Adressen sind in CDAL, eine ist aus dem Spiel verschwunden, eine ist noch nicht in CDAL](../img/porting/studio-port.png)

Das Ergebnis hat vier Teile:

1. **In CDAL:** ① Adressen mit CDAL-ID. Diese portierst du direkt.
2. **Noch nicht in CDAL:** ② Das Spiel hat den Code noch, aber CDAL hat keine ID. Schritt 2 klärt das.
3. **Aus dem Spiel verschwunden:** ③ Deine Bytes passen zu Code, den das aktuelle Spiel nicht mehr hat. Dieser Teil deines Mods funktioniert schon jetzt nicht, mit oder ohne CDAL; Schritt 3 zeigt, was du stattdessen nutzt.
4. **Hook- oder Patch-Aufrufe:** ④ jeder Aufruf von MinHook, SafetyHook, Detours oder `VirtualProtect`, der auf CDALs Hooks wechselt.

Tipp in Studio auch den Namen deines Mods ein, wie Spieler ihn kennen ⑤. Er wird der Besitzer jedes Hooks.

## Schritt 2. Die Adressen klären, die CDAL nicht hat

| Die Adresse ist | Tu dies |
|---|---|
| Etwas, das auch andere Mods nutzen könnten: eine bekannte Funktion, ein Singleton, ein Struktur-Offset | **Frag eine CDAL-ID an** ([REQUEST_IDS.md](../REQUEST_IDS.md)). In Studio: **IDs finden und anfragen** unter **Noch nicht in CDAL**. |
| Etwas, das nur dein Mod braucht: der genaue Befehl, den du patchst, eine lange Liste von Stellen | **Leg sie in das Adresspaket deines Mods** ([PACKS.md](../PACKS.md)). |

Während du auf eine ID wartest, portiere alles andere. Die Funktion, die sie braucht, bleibt mit einer Logzeile aus; wenn die ID hinzukommt, fügst du sie dieser Funktion hinzu ([Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)).

## Schritt 3. Den Code portieren

Egal, welchen Weg du wählst, das Ergebnis folgt denselben Regeln ([AGENTS.md](../../../AGENTS.md#the-rules) hat sie mit Begründung):

- `DllMain` prüft nur, dass es in `CrimsonDesert.exe` läuft, und startet einen Thread. CDAL startet in diesem Thread.
- Jede Funktion ruft `require()` einmal auf, mit jeder ID, die sie nutzt. Schlägt das fehl, schaltet sich nur diese Funktion ab, mit einer Logzeile.
- Keine Spieladresse, RVA und kein Bytemuster bleibt im Code.
- Jeder Hook und Patch auf Spielcode läuft über CDALs Hooks, mit dem Namen deines Mods als Besitzer.
- Der Build definiert `CDAL_SHARED`, linkt `cdal.lib` und liefert nie `cdal.dll` mit.

### Weg A: mit CDAL Companion

Öffne auf der Seite Portieren **Ohne Agenten** unter **Als Nächstes: portieren** und klick auf **Für mich einrichten**. Studio erstellt eine Kopie, `<your folder>-cdal`, richtet darin CDALs Start und Build ein und öffnet **Prüfen**. **Noch zu portieren** ① listet dann jede Stelle in deinem Code mit dem einzufügenden Code ②; speichere die Datei, und der Eintrag hakt sich selbst ab ③. [Next: port it](../STUDIO.md#next-port-it) hat alle Details.

![Prüfen nach Für mich einrichten: vier Stellen sind noch zu portieren, jede mit dem einzufügenden Code](../img/porting/studio-check-todo.png)

Benenne jede Funktion in `cdal_port::require("Feature", …)` mit Worten, die Spieler kennen, etwa `"Half damage"`: Der Name erscheint in deinem Log und in der Statusübersicht.

### Weg B: mit deinem KI-Agenten

Aus Studio: Öffne auf der Seite Portieren **Mit einem KI-Agenten** und klick auf den Button deines Agenten. Ohne Studio: Entpacke das SDK in den Ordner deines Mods als `third_party/cdal-sdk/` und bitte den Agenten, den Mod nach `third_party/cdal-sdk/AGENTS.md` zu portieren. Prüf die Tabelle der Funktionen und IDs, die er zeigt, bevor er Code ändert, und prüf das Ergebnis wie jeden Pull Request. [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent) hat die genaue Anfrage.

Aus Studio portieren Claude Code und Codex in ihrem eigenen Fenster **CDAL port**: Antworte dem Agenten dort. Studio schaut nur zu ([Next: port it](../STUDIO.md#next-port-it)).

### Weg C: von Hand

Folge [PORTING.md](../../agents/PORTING.md), geschrieben für Agenten und Menschen gleichermaßen: Füg das SDK zum Build hinzu, verleg den Start in einen Thread, ordne jede Adresse einer ID zu, ein `require()` pro Funktion, und ersetze jeden Hook, Patch und jede Suche nach ihrem Rezept. [examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp) und [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp) sind vollständige Mods zum Abschauen.

### Weg D: Der CDAL-Maintainer portiert ihn

Klick in Studio auf **Formular öffnen** unter **Den CDAL-Maintainer bitten, ihn zu portieren**, oder nutze das Formular **Port my mod** auf GitHub, oder frag auf Discord. Teile den Quellcode; du bekommst ihn getestet zurück, und nichts wird ohne dein OK veröffentlicht ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)). Mach dann bei [Schritt 6](#schritt-6-im-spiel-testen) weiter.

## Schritt 4. Den Port prüfen

**Mit Studio:** Klick auf **Prüfen**. Es prüft CDALs Regeln bei jedem Speichern, also lass es neben deinem Editor offen. Behebe jede rote Zeile; wenn es **Bereit zur Veröffentlichung** ① sagt, sind die Regeln aus Schritt 3 erfüllt. **Für deine Mod-Seite und README** ② gibt die Zeile „Requires CDAL x.y“ für Schritt 7.

![Prüfen nach dem Portieren: nichts mehr zu portieren, alle Prüfungen bestanden, die Zeile für deine Mod-Seite und der Button Bauen](../img/porting/studio-check-done.png)

**Ohne Studio:** Führe `tools\cdal-studio.exe check <your port>` aus. Mit einem Agenten bitte ihn, die „Done means“-Liste aus [AGENTS.md](../../../AGENTS.md#done-means) auszufüllen und diese Prüfung auszuführen.

## Schritt 5. Bauen und ins Spiel legen

**Mit Studio:** Klick unter **Prüfen** auf **Bauen** ③ und dann auf **Ins Spiel legen** ④. Studio kopiert den Mod nach `bin64` und verschiebt vorher eine alte Datei gleichen Namens nach `bin64\CDAL\backup\mods`. Eine alte Version mit anderem Dateinamen nimmst du selbst heraus.

**Ohne Studio:** Bau wie gewohnt (Release, x64) und kopier die `.asi` nach `bin64`, oder führe `tools\cdal-studio.exe build <your port> --install` aus.

Kopier nie `cdal.dll` in deine Ausgabe oder ins Zip deines Mods: Spieler installieren CDAL einmal für alle ihre Mods.

## Schritt 6. Im Spiel testen

1. Stell sicher, dass die alte, nicht portierte Version nicht in `bin64` liegt.
2. Öffne das **Live-Log** in Studio (von Prüfen aus), oder nach dem Spielen `bin64\CDAL\hooks.log`, oder führe `tools\cdal-studio.exe hooks --owner "Your Mod"` aus.
3. Starte das Spiel, lade einen Spielstand und nutze jede Funktion einmal.
4. Im Log hat jeder deiner Hooks eine `hook`-Zeile mit `owner=<your mod's name>` ①, und keine `refused`-Zeile ② nennt deinen Mod. Eine Ablehnung sagt, warum: eine ID ohne Adresse auf dieser Spielversion oder ein Konflikt, der den anderen Mod nennt.

   ![Das Live-Log folgt hooks.log: Hooks mit ihren Besitzern und Ketten](../img/porting/studio-livelog.png)

5. Das eigene Log deines Mods (`<YourMod>.asi.cdal.log` bei einem von Studio eingerichteten Port) beginnt mit `CDAL <game version>`. Eine „off“-Zeile ist nur für eine Funktion normal, die auf eine neue ID wartet.
6. Wenn ein anderer Mod dieselbe Funktion hookt wie deiner, starte beide. `hooks.log` zeigt sie in einer Kette, etwa `chain: Other Mod(0) > Your Mod(0)`.
7. Wenn du auf ein Problem stößt oder Feedback möchtest, poste `CDAL\hooks.log` und das Log deines Mods in #porting-help auf Discord.

Wenn das Spiel abstürzt, häng `bin64\CDAL\crash-<date>-<time>-<number>.txt` an deinen Bericht an ([REPORTING.md](../REPORTING.md)).

## Schritt 7. Veröffentlichen

1. **Liefere nur deinen Mod** (`.asi` und, falls vorhanden, seine Einstellungsdatei), nie `cdal.dll` oder den Ordner `CDAL\`.
2. **Sag, welches CDAL er braucht**: Setz die Zeile aus Schritt 4 in deine Beschreibung und dein Changelog ([What to ship](../MOD_AUTHORS.md#what-to-ship) ohne Studio).
3. **Auf Nexus Mods** füg CDAL als Voraussetzung der neuen Datei hinzu ([On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)).
4. Wenn eine Funktion auf eine neue ID wartet, sag, welche CDAL-Daten sie braucht.
5. Verschieb deine letzte Datei ohne CDAL nach **Old versions**.

## Schritt 8. Anmelden

Die Anmeldung bringt deinen Mod auf die Statusübersicht, damit alle sehen, ob er nach jedem Spielupdate noch funktioniert. Klick in Studio auf **Anmelden**, prüf die Namen ① ② und füg den Code, den es kopiert ③, ins Discord-Formular ein. Ohne Studio ist es ein Befehl. [Einen Mod anmelden](ENROLL.md) hat beides.

![Anmelden: die aus dem Quellcode gelesenen Funktionen, ihr Status im aktuellen Spiel und der Button zum Anmeldeformular](../img/porting/studio-enroll.png)

## Nach einem Spielupdate

Du tust nichts, außer dein Mod hat ein eigenes Adresspaket oder nutzt Code, den das Spiel gelöscht hat. Spieler starten `Update CDAL.cmd`, sobald die neuen Daten da sind. [Was passiert, wenn das Spiel aktualisiert wird](GAME_UPDATES.md) deckt jeden Fall ab.

## Hilfe bekommen

- **Fragen zum Portieren:** #porting-help auf Discord, mit deinem Scan oder Studios Liste unter Prüfen und `CDAL\hooks.log`.
- **ID-Anfragen:** #porting-help mit dem Tag ID request, oder das Formular **Request an ID** auf GitHub.
- **Für dich portieren lassen:** das Formular **Port my mod** ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)).
- **Etwas ist kaputt:** `Collect report.cmd` in `bin64\CDAL` ([REPORTING.md](../REPORTING.md)); für Studio **Einstellungen**, **Fehlerbericht erstellen** ([STUDIO.md](../STUDIO.md#when-something-goes-wrong)).

Weiter geht's: [MOD_AUTHORS.md](../MOD_AUTHORS.md) erklärt die Regeln und den Hook-Manager, [STUDIO.md](../STUDIO.md) jede Ansicht von Studio und [docs/agents/API.md](../../agents/API.md) jede Funktion.
