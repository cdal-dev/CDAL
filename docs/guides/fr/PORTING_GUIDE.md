<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# Passer votre mod .asi sur CDAL, étape par étape

> Cette page a été traduite automatiquement. La [version anglaise](../PORTING_GUIDE.md) fait foi ; signalez une erreur dans #porting-help sur le Discord de CDAL. Les pages vers lesquelles elle renvoie sont en anglais, sauf celles marquées en français.

Ce guide fait passer un mod `.asi` de Crimson Desert de « il garde ses propres motifs d’octets et casse à chaque mise à jour du jeu » à « il est sur CDAL, testé, inscrit, et survit aux mises à jour du jeu ». Vous choisissez comment faire le portage lui-même ; les étapes avant et après sont les mêmes pour toutes les façons. Les plugins BSX et les scripts BSX Lua ont leurs propres guides ([BSX](../../../bsx/README.md), [BSX Lua](../../../bsx/lua/README.md)).

Les captures d’écran montrent CDAL Companion en mode simple, en anglais, pendant le portage d’un petit mod d’exemple appelé Lantern Tweaks. Les numéros orange d’une image renvoient à ceux du texte.

## Ce qui change pour vous

Aujourd’hui, votre mod trouve sans doute le code du jeu avec des motifs d’octets (`48 8B 05 ?? ?? ?? ??`) et le hooke avec MinHook, SafetyHook ou Detours. Quand le jeu est mis à jour, un motif ne correspond plus et vous publiez une nouvelle version.

Sur CDAL :

1. Chaque endroit de `CrimsonDesert.exe` que votre mod utilise a un **ID** permanent, comme `StatusComponent::ApplyStatDelta`. Votre mod demande l’ID à CDAL et reçoit l’adresse pour la version du jeu en cours.
2. Quand le jeu est mis à jour, les données de CDAL sont mises à jour une fois, et chaque mod qui utilise l’ID continue de fonctionner. **Vous ne recompilez ni ne republiez votre mod pour une mise à jour du jeu.**
3. Si CDAL ne trouve pas un ID, votre mod désactive seulement la fonction qui en a besoin, avec une ligne dans son journal. Rien ne plante.
4. Vos hooks passent par le gestionnaire de hooks partagé de CDAL, donc deux mods qui hookent la même fonction continuent tous les deux de fonctionner.

## Choisir comment porter

| Façon | Ce que vous faites | Choisissez-la si |
|---|---|---|
| **A. CDAL Companion** | Studio analyse le mod, installe CDAL dans une copie, vous donne le code à coller pour chaque hook, vérifie, compile et l’installe. | Vous voulez voir chaque changement et n’utilisez pas d’agent IA. Les captures suivent cette façon. |
| **B. Votre agent de code IA** | Claude Code, Codex, Cursor ou Copilot fait les changements de code, en suivant les règles de CDAL pour les agents. Vous répondez à ses questions et relisez. | Vous utilisez déjà un agent IA. |
| **C. À la main** | Vous suivez vous-même la procédure de portage et ses recettes. | Vous préférez ne pas installer Studio, ou la compilation est inhabituelle. |
| **D. Le mainteneur de CDAL** | Vous partagez la source ; le mainteneur porte, compile et teste. | Vous préférez ne pas le porter vous-même. |

Vous pouvez les combiner : par exemple, analyser avec Studio, laisser un agent porter, puis utiliser Vérifier et Compiler de Studio.

## Avant de commencer

Il vous faut :

1. **Le jeu, avec Ultimate ASI Loader et CDAL installés** ([Installer CDAL](QUICKSTART.md)).
2. **Le SDK CDAL** : `CDAL-SDK-<version>.zip` depuis les [versions](https://github.com/cdal-dev/CDAL/releases), décompressé dans son propre dossier hors du jeu, par exemple `C:\CDAL-SDK`, jamais dans `bin64`. Son dossier `tools` contient `cdal-studio.exe`, la ligne de commande de Studio ([STUDIO.md](../STUDIO.md#the-command-line)).
3. **La source de votre mod**, et Visual Studio 2022 ou ses Build Tools avec « Desktop development with C++ ». Vous n’avez que le `.asi` compilé ? Voir [Only have the .asi?](../STUDIO.md#only-have-the-asi).
4. **Pour la façon A (et B depuis Studio) : CDAL Companion** (appelé Studio plus bas), `CDAL-Companion-<version>-setup.exe` depuis la même page des versions ([Install](../STUDIO.md#install)).
5. **Pour la façon B : votre agent IA**, installé et connecté.

Sauvegardez votre source ou faites d’abord un commit. Studio travaille dans une copie, mais un agent ou vos propres modifications changent votre dossier.

## Étape 1. Analyser votre mod

L’analyse lit votre source, ne change rien, et cherche dans CDAL chaque adresse du jeu que votre mod utilise.

**Avec Studio :** lancez CDAL Companion et choisissez le dossier de votre mod sous **Le porter avec mon agent IA** ① (façon B) ou **Le porter moi-même, sans IA** ② (façon A), ou faites glisser le dossier sur la fenêtre. Si un encadré en haut dit qu’il faut corriger quelque chose sur ce PC, cliquez d’abord sur **Montrez-moi**.

![L’accueil de CDAL Companion en mode simple, avec les trois façons de passer sur CDAL](../img/porting/studio-home.png)

**Sans Studio :** lancez `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md` depuis le SDK, ou `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md` depuis son dossier `python`.

![La page Porter : 2 des 4 adresses sont dans CDAL, une a disparu du jeu, une n’est pas encore dans CDAL](../img/porting/studio-port.png)

Le résultat a quatre parties :

1. **Dans CDAL :** ① les adresses qui ont un ID CDAL. Elles se portent telles quelles.
2. **Pas encore dans CDAL :** ② le jeu a encore le code, mais CDAL n’a pas d’ID. L’étape 2 s’en occupe.
3. **Disparus du jeu :** ③ vos octets correspondent à du code que le jeu actuel n’a plus. Cette partie de votre mod ne fonctionne déjà plus, avec ou sans CDAL ; l’étape 3 montre quoi utiliser à la place.
4. **Appels de hook ou de patch :** ④ chaque appel MinHook, SafetyHook, Detours ou `VirtualProtect` qui passe aux hooks de CDAL.

Dans Studio, tapez aussi le nom de votre mod tel que les joueurs le connaissent ⑤. Il devient le propriétaire de chaque hook.

## Étape 2. Régler les adresses que CDAL n’a pas

| L’adresse est | Faites ceci |
|---|---|
| Quelque chose que d’autres mods pourraient aussi utiliser : une fonction connue, un singleton, un décalage de structure | **Demandez un ID CDAL** ([REQUEST_IDS.md](../REQUEST_IDS.md)). Dans Studio : **Trouver et demander des ID** sous **Pas encore dans CDAL**. |
| Quelque chose dont seul votre mod a besoin : l’instruction exacte que vous patchez, une longue liste d’endroits | **Mettez-la dans le pack d’adresses de votre mod** ([PACKS.md](../PACKS.md)). |

En attendant un ID, portez tout le reste. La fonction qui en a besoin reste désactivée avec une ligne de journal ; quand l’ID est ajouté, vous l’ajoutez à cette fonction ([Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)).

## Étape 3. Porter le code

Quelle que soit la façon choisie, le résultat suit les mêmes règles ([AGENTS.md](../../../AGENTS.md#the-rules) les donne avec leurs raisons) :

- `DllMain` vérifie seulement qu’il tourne dans `CrimsonDesert.exe` et démarre un thread. CDAL démarre dans ce thread.
- Chaque fonction appelle `require()` une fois, avec chaque ID qu’elle utilise. Quand cela échoue, seule cette fonction se désactive, avec une ligne de journal.
- Plus aucune adresse du jeu, RVA ni motif d’octets ne reste dans le code.
- Chaque hook et patch sur le code du jeu passe par les hooks de CDAL, avec le nom de votre mod comme propriétaire.
- La compilation définit `CDAL_SHARED`, lie `cdal.lib`, et ne fournit jamais `cdal.dll`.

### Façon A : avec CDAL Companion

Sur la page Porter, ouvrez **Sans agent** sous **Ensuite : le porter** et cliquez sur **L’installer pour moi**. Studio fait une copie, `<your folder>-cdal`, y installe le démarrage et la compilation de CDAL, et ouvre **Vérifier**. **Reste à porter** ① liste alors chaque endroit de votre code avec le code à coller ② ; enregistrez le fichier et l’élément se coche seul ③. [Next: port it](../STUDIO.md#next-port-it) donne tous les détails.

![Vérifier après L’installer pour moi : quatre endroits restent à porter, chacun avec le code à coller](../img/porting/studio-check-todo.png)

Nommez chaque fonction dans `cdal_port::require("Feature", …)` avec des mots que les joueurs connaissent, comme `"Half damage"` : le nom apparaît dans votre journal et sur le tableau d’état.

### Façon B : avec votre agent IA

Depuis Studio : sur la page Porter, ouvrez **Avec un agent IA** et cliquez sur le bouton de votre agent. Sans Studio : décompressez le SDK dans le dossier de votre mod sous `third_party/cdal-sdk/` et demandez à l’agent de porter le mod en suivant `third_party/cdal-sdk/AGENTS.md`. Vérifiez le tableau des fonctions et des ID qu’il montre avant qu’il change le code, et relisez le résultat comme toute pull request. [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent) donne la demande exacte.

Depuis Studio, Claude Code et Codex portent le mod dans leur propre fenêtre **CDAL port** : répondez à l’agent là-bas. Studio ne fait que surveiller ([Next: port it](../STUDIO.md#next-port-it)).

### Façon C : à la main

Suivez [PORTING.md](../../agents/PORTING.md), écrit à la fois pour les agents et les personnes : ajoutez le SDK à la compilation, déplacez le démarrage dans un thread, faites correspondre chaque adresse à un ID, un `require()` par fonction, et remplacez chaque hook, patch et recherche par sa recette. [examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp) et [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp) sont des mods complets dont vous pouvez vous inspirer.

### Façon D : le mainteneur de CDAL le porte

Dans Studio, cliquez sur **Ouvrir le formulaire** sous **Demander au mainteneur de CDAL de le porter**, ou utilisez le formulaire **Port my mod** sur GitHub, ou demandez sur Discord. Partagez la source ; vous la recevez testée, et rien n’est publié sans votre accord ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)). Continuez ensuite à l’[étape 6](#étape-6-le-tester-en-jeu).

## Étape 4. Vérifier le portage

**Avec Studio :** cliquez sur **Vérifier**. Il vérifie les règles de CDAL à chaque enregistrement, gardez-le donc ouvert à côté de votre éditeur. Corrigez chaque ligne rouge ; quand il affiche **Prêt à publier** ①, les règles de l’étape 3 sont respectées. **Pour la page et le README de votre mod** ② donne la ligne « Requires CDAL x.y » pour l’étape 7.

![Vérifier après le portage : plus rien à porter, toutes les vérifications passent, la ligne pour la page du mod, et le bouton Compiler](../img/porting/studio-check-done.png)

**Sans Studio :** lancez `tools\cdal-studio.exe check <your port>`. Avec un agent, demandez-lui de remplir la liste « Done means » d’[AGENTS.md](../../../AGENTS.md#done-means) et de lancer cette vérification.

## Étape 5. Le compiler et le mettre dans le jeu

**Avec Studio :** dans **Vérifier**, cliquez sur **Compiler** ③, puis **Le mettre dans le jeu** ④. Studio copie le mod dans `bin64` et déplace d’abord un ancien fichier du même nom dans `bin64\CDAL\backup\mods`. Retirez vous-même une ancienne version qui porte un autre nom de fichier.

**Sans Studio :** compilez comme d’habitude (Release, x64) et copiez le `.asi` dans `bin64`, ou lancez `tools\cdal-studio.exe build <your port> --install`.

Ne copiez jamais `cdal.dll` dans votre sortie ou dans le zip de votre mod : les joueurs installent CDAL une fois pour tous leurs mods.

## Étape 6. Le tester en jeu

1. Vérifiez que l’ancienne version non portée n’est pas dans `bin64`.
2. Ouvrez le **Journal en direct** dans Studio (depuis Vérifier), ou `bin64\CDAL\hooks.log` après avoir joué, ou lancez `tools\cdal-studio.exe hooks --owner "Your Mod"`.
3. Lancez le jeu, chargez une sauvegarde et utilisez chaque fonction une fois.
4. Dans le journal, chacun de vos hooks a une ligne `hook` avec `owner=<your mod's name>` ①, et aucune ligne `refused` ② ne nomme votre mod. Un refus dit pourquoi : un ID sans adresse sur cette version du jeu, ou un conflit qui nomme l’autre mod.

   ![Le journal en direct qui suit hooks.log : les hooks avec leurs propriétaires et leurs chaînes](../img/porting/studio-livelog.png)

5. Le journal de votre mod (`<YourMod>.asi.cdal.log` pour un portage installé par Studio) commence par `CDAL <game version>`. Une ligne « off » n’est normale que pour une fonction qui attend un nouvel ID.
6. Si un autre mod hooke la même fonction que le vôtre, lancez les deux. `hooks.log` les montre dans une seule chaîne, comme `chain: Other Mod(0) > Your Mod(0)`.
7. Si vous rencontrez un blocage ou voulez un retour, postez `CDAL\hooks.log` et le journal de votre mod dans #porting-help sur Discord.

Si le jeu plante, joignez `bin64\CDAL\crash-<date>-<time>-<number>.txt` à votre rapport ([REPORTING.md](../REPORTING.md)).

## Étape 7. Le publier

1. **Ne publiez que votre mod** (`.asi`, et son fichier de réglages s’il en a un), jamais `cdal.dll` ni le dossier `CDAL\`.
2. **Dites de quel CDAL il a besoin** : mettez la ligne de l’étape 4 dans votre description et votre changelog ([What to ship](../MOD_AUTHORS.md#what-to-ship) sans Studio).
3. **Sur Nexus Mods**, ajoutez CDAL comme prérequis du nouveau fichier ([On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)).
4. Si une fonction attend un nouvel ID, dites de quelles données CDAL elle a besoin.
5. Déplacez votre dernier fichier sans CDAL dans **Old versions**.

## Étape 8. L’inscrire

L’inscription met votre mod sur le tableau d’état des mods, pour que tout le monde voie s’il fonctionne encore après chaque mise à jour du jeu. Dans Studio, cliquez sur **Inscrire**, vérifiez les noms ① ②, et collez le code qu’il copie ③ dans le formulaire Discord. Sans Studio, c’est une seule commande. [Inscrire un mod](ENROLL.md) donne les deux.

![Inscrire : les fonctions lues dans la source, leur état sur le jeu actuel, et le bouton du formulaire d’inscription](../img/porting/studio-enroll.png)

## Après une mise à jour du jeu

Vous n’avez rien à faire, sauf si votre mod a son propre pack d’adresses ou utilise du code que le jeu a supprimé. Les joueurs lancent `Update CDAL.cmd` quand les nouvelles données sont sorties. [Ce qui se passe quand le jeu est mis à jour](GAME_UPDATES.md) couvre chaque cas.

## Obtenir de l’aide

- **Questions de portage :** #porting-help sur Discord, avec votre analyse ou la liste de Vérifier dans Studio, et `CDAL\hooks.log`.
- **Demandes d’ID :** #porting-help avec le tag ID request, ou le formulaire **Request an ID** sur GitHub.
- **Le faire porter pour vous :** le formulaire **Port my mod** ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)).
- **Quelque chose a cassé :** `Collect report.cmd` dans `bin64\CDAL` ([REPORTING.md](../REPORTING.md)) ; pour Studio, **Paramètres**, **Faire un rapport de bug** ([STUDIO.md](../STUDIO.md#when-something-goes-wrong)).

Pour aller plus loin : [MOD_AUTHORS.md](../MOD_AUTHORS.md) explique les règles et le gestionnaire de hooks, [STUDIO.md](../STUDIO.md) chaque écran de Studio, et [docs/agents/API.md](../../agents/API.md) chaque fonction.
