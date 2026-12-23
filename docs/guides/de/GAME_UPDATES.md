<!-- translated from GAME_UPDATES.md @ 9028d558 -->
# Was passiert, wenn das Spiel aktualisiert wird

> Diese Seite wurde automatisch übersetzt. Maßgeblich ist die [englische Fassung](../GAME_UPDATES.md); melde Fehler in #help auf dem CDAL-Discord.

Kurz gesagt: **Spieler aktualisieren CDALs Daten, und Mod-Autoren auf CDAL tun nichts.**

Mods fragen CDAL nach festen IDs wie `WorldSystem::sInstance`. Ein einziges Datenupdate kann Funktionen in vielen Mods gleichzeitig wiederherstellen. Manche Korrekturen folgen später.

## Für Spieler

1. Installier CDAL einmal: [Install CDAL](../QUICKSTART.md#install-cdal) (auf Englisch; [der Teil für Spieler auf Deutsch](QUICKSTART.md)). Du installierst es nicht für jeden Mod neu.
2. Wenn das Spiel aktualisiert wird, laufen deine Mods auf CDAL weiter. Direkt nach dem Update schalten sich vielleicht ein paar Funktionen ab, bis CDAL Daten für die neue Spielversion hat. Der Rest jedes Mods funktioniert weiter.
3. Schließ das Spiel und doppelklick auf `Update CDAL.cmd` in `bin64\CDAL`. Es lädt die Daten für deine Spielversion herunter und installiert sie ([die Details](../QUICKSTART.md#after-a-game-patch)).
4. Wenn die [Meldung](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet) eine laufende Prüfung oder Veröffentlichung, eine fehlgeschlagene Downloadprüfung oder einen unbekannten Status anzeigt, versuch es später noch einmal. Neue Veröffentlichungen werden auf Discord in `#updates` angekündigt.
5. Das ist alles. Du installierst CDAL nicht neu und aktualisierst deine Mods nicht.

Um Schritt 3 zu überspringen, doppelklick einmal auf `Keep CDAL updated.cmd` in `bin64\CDAL`. CDAL prüft dann alle zwei Stunden und installiert die Daten selbst, sobald sie da sind, mit einer Windows-Benachrichtigung ([automatische Updates](../QUICKSTART.md#automatic-updates)).

CDALs Daten decken die neueste Spielversion und die zwei davor ab. Auf einer älteren Spielversion laufen deine Mods trotzdem: CDAL findet die Adressen per Scan, was beim ersten Start langsamer ist und ein paar Funktionen mehr abschalten kann. Aktualisier das Spiel, um wieder genaue Daten zu bekommen. Wenn du auf einer älteren Version bleibst, findest du genaue Daten dafür im Release [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions). Ab CDAL 0.11 installiert `Update CDAL.cmd` sie von selbst, und CDAL Companion kann unter **Einstellungen** Daten für jede Version hinzufügen.

Ein neueres CDAL-Release installierst du nur, wenn die Seite eines Mods danach fragt, zum Beispiel „Requires CDAL 0.7“. Wenn eines da ist, fragt `Update CDAL.cmd`, ob es installiert werden soll, und installiert es nur, wenn du `Y` eintippst ([wie](../QUICKSTART.md#installing-a-newer-cdal-release)).

Ob ein Mod auf der neuen Spielversion funktioniert, siehst du auf [CDAL & BSX Hub](https://cdal-dev.github.io/status/), in der Statusübersicht in #mod-status auf dem CDAL-Discord-Server oder in [mods.md](../../reference/mods.md).

Im Hub siehst du den Downloadstatus und unter **Enrolled Mods** die Kompatibilität der einzelnen Funktionen. Beide Angaben sind voneinander unabhängig.

## Was dich am Patch-Tag erwartet

Patch-Day-Updates setzen Sicherheit vor Tempo und erscheinen daher oft schrittweise:

1. **Erstes Datenupdate.** CDAL ordnet die IDs automatisch zu. Der Hub kennzeichnet die Daten als verfügbar, sobald CDAL die Downloads der ZIP-Datei für Spieler und des Studio-Katalogs geprüft hat.
2. **IDs in Quarantäne (`none`) dauern länger:** Wenn ein Patch eine Funktion umschreibt, Struktur-Layouts verschiebt, Aufrufkonventionen ändert oder geschützten Code verändert, bleiben betroffene IDs in Quarantäne (`none`), statt geraten zu werden. So stürzen Mods nicht ab und beschädigen keine Spielstände, sondern schalten nur die betroffene Funktion ab.
3. **Folgeupdates & BSX-Prüfungen:** Übrige IDs folgen in weiteren Datenupdates, sobald Maintainer und Mitwirkende sie geprüft haben, und BSX-Ereignisse bleiben gesperrt, bis sie auf dem neuen Build geprüft wurden. Starte danach `Update CDAL.cmd` erneut (oder lass `Keep CDAL updated.cmd` automatisch prüfen).
4. **Abgelöste IDs:** Selten entfernt oder verändert das Spiel eine Stelle grundlegend (`changed meaning`). CDAL zieht diese ID zurück und nennt den Ersatz.

Du möchtest am Patch-Tag mithelfen? Sieh dir [Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day) (auf Englisch) an.

## Für Mod-Autoren

### Was du tust: nichts

Wenn dein Mod seine Spieladressen aus CDAL-IDs bekommt:

1. Du baust deinen Mod nicht neu, lädst keine neue Datei hoch und änderst keinen Code. Seine IDs bleiben gleich; nur die Adressen dahinter ändern sich, und die kommen aus CDALs Daten.
2. Direkt nach dem Update findet CDAL die meisten Adressen selbst wieder, indem es das Spiel nach dem Bytemuster jeder ID durchsucht. Was es noch nicht findet, schaltet nur die Funktion ab, die es braucht, und das Log deines Mods sagt, warum.
3. Spieler installieren die geprüften Daten mit `Update CDAL.cmd`. Eine Funktion kann wieder laufen, sobald CDAL alle nötigen IDs findet und die erforderlichen BSX-Prüfungen bestanden sind.
4. Die Statusübersicht zeigt die Kompatibilität [angemeldeter](ENROLL.md) Mods. Wenn du deine Discord-Benutzer-ID angegeben hast, erwähnt dich der Bot, wenn sich der Status deines Mods ändert.

Die Anmeldung ändert nicht, wie dein Mod funktioniert. Sie fügt nur die Statusübersicht, die Zeile in [mods.md](../../reference/mods.md) und die Erwähnung hinzu. Ein Mod auf CDAL, der nicht angemeldet ist, funktioniert nach Updates genauso weiter.

### Wann du doch etwas tun musst

| Fall | Was du tust |
|---|---|
| Dein Mod hat ein eigenes [Adresspaket](../PACKS.md) (Adressen, für die CDAL keine ID hat) | Führ das Paket-Tool auf der neuen Spielversion aus und veröffentliche die neuen Paketdateien: [PACKS.md, Schritt 6](../PACKS.md#6-after-every-game-update). Bis dahin scannt CDAL die Adressen deines Pakets beim Spielstart, also funktionieren die meisten deiner Funktionen weiter. |
| Das Spiel hat den Code gelöscht, den eine Funktion nutzt | Das ist selten. CDAL löst diese ID ab, die Statusübersicht zeigt die Funktion als aus, und die Beschreibung der ID nennt den Ersatz. Stell den Code dieser Funktion auf den Ersatz um. Der Schritt Prüfen in CDAL Companion zeigt den Code dafür. |
| Dein Mod ändert Spieldatendateien oder liest ein Strukturfeld, für das CDAL keine Offset-ID hat | Das deckt CDAL nicht ab. Prüf es nach einem Spielupdate selbst, wie bisher. |
| Du willst etwas aus einem neueren CDAL-Release nutzen | Heb die Zeile „Requires CDAL“ auf deiner Mod-Seite an ([What to ship](../MOD_AUTHORS.md#what-to-ship)). |

### Noch nicht auf CDAL?

[Deinen .asi-Mod Schritt für Schritt auf CDAL bringen](PORTING_GUIDE.md) führt dich durch. Es gibt drei Wege dorthin:

- **Mit deinem KI-Agenten portieren:** [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent) oder [CDAL Companion](../STUDIO.md), das alles vorbereitet und den Agenten für dich startet.
- **Den Maintainer bitten, ihn für dich zu portieren:** [We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you).
- **Selbst portieren:** [docs/agents/PORTING.md](../../agents/PORTING.md) hat jeden Schritt, und CDAL Companion erledigt die Einrichtung für dich.

Dann [melde ihn an](ENROLL.md).
