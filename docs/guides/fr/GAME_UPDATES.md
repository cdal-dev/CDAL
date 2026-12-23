<!-- translated from GAME_UPDATES.md @ 9028d558 -->
# Ce qui se passe quand le jeu est mis à jour

> Cette page a été traduite automatiquement. La [version anglaise](../GAME_UPDATES.md) fait foi ; signalez une erreur dans #help sur le Discord de CDAL.

En bref : **les joueurs mettent à jour les données de CDAL, et les auteurs de mods sur CDAL n’ont rien à faire.**

Les mods demandent à CDAL des ID permanents comme `WorldSystem::sInstance`. Une seule mise à jour des données peut rétablir des fonctions dans de nombreux mods. Certains correctifs arrivent plus tard.

## Pour les joueurs

1. Installez CDAL une fois : [Install CDAL](../QUICKSTART.md#install-cdal) (en anglais ; [la partie joueurs en français](QUICKSTART.md)). Vous ne le réinstallez pas pour chaque mod.
2. Quand le jeu est mis à jour, vos mods sur CDAL continuent de tourner. Juste après la mise à jour, quelques fonctions peuvent se désactiver d’elles-mêmes jusqu’à ce que CDAL ait des données pour la nouvelle version du jeu. Le reste de chaque mod continue de fonctionner.
3. Fermez le jeu et double-cliquez sur `Update CDAL.cmd` dans `bin64\CDAL`. Il télécharge les données pour votre version du jeu et les installe ([les détails](../QUICKSTART.md#after-a-game-patch)).
4. Si le [message](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet) indique que la vérification ou la publication est en cours, que la vérification du téléchargement a échoué ou que l’état est inconnu, réessayez plus tard. Les sorties sont annoncées sur Discord dans `#updates`.
5. C’est tout. Vous ne réinstallez pas CDAL, et vous ne mettez pas vos mods à jour.

Pour sauter l’étape 3, double-cliquez une fois sur `Keep CDAL updated.cmd` dans `bin64\CDAL`. CDAL vérifie alors toutes les deux heures et installe les données de lui-même quand elles sortent, avec une notification Windows ([mises à jour automatiques](../QUICKSTART.md#automatic-updates)).

Les données de CDAL couvrent la version du jeu la plus récente et les deux précédentes. Sur une version plus ancienne, vos mods tournent quand même : CDAL trouve les adresses par analyse, ce qui est plus lent au premier démarrage et peut désactiver quelques fonctions de plus. Mettez le jeu à jour pour retrouver des données exactes. Si vous restez sur une version plus ancienne, la publication [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) contient des données exactes pour elle. À partir de CDAL 0.11, `Update CDAL.cmd` les installe tout seul, et CDAL Companion peut ajouter les données de n'importe quelle version dans **Paramètres**.

Vous n’installez une version plus récente de CDAL que quand la page d’un mod le demande, par exemple « Requires CDAL 0.7 ». Quand il y en a une, `Update CDAL.cmd` demande s’il faut l’installer, et ne l’installe que si vous tapez `Y` ([comment](../QUICKSTART.md#installing-a-newer-cdal-release)).

Pour savoir si un mod fonctionne sur la nouvelle version du jeu, ouvrez [CDAL & BSX Hub](https://cdal-dev.github.io/status/), regardez le tableau d’état des mods dans #mod-status sur le serveur Discord de CDAL, ou [mods.md](../../reference/mods.md).

Le Hub affiche séparément l’état des téléchargements et la compatibilité de chaque fonction. Consultez l’onglet **Enrolled Mods** pour la compatibilité.

## À quoi s’attendre le jour du patch

Les mises à jour du jour du patch privilégient la sécurité à la vitesse et arrivent donc souvent par étapes :

1. **Première mise à jour des données.** CDAL retrouve automatiquement les ID. Le Hub affiche les données comme disponibles une fois que CDAL a vérifié le téléchargement du ZIP destiné aux joueurs et celui du catalogue de Studio.
2. **Les ID en quarantaine (`none`) prennent plus de temps :** lorsqu’un patch réécrit une fonction, décale des structures, modifie les conventions d’appel ou change le code protégé, les ID cassés restent en quarantaine (`none`) au lieu d’être devinés. Cela évite les plantages et la corruption de sauvegardes en ne désactivant que la fonction touchée.
3. **Mises à jour de suivi et vérifications BSX :** les ID restants reviennent dans des mises à jour de suivi au fur et à mesure que les mainteneurs et contributeurs les vérifient, et les événements BSX restent désactivés tant qu’ils n’ont pas été vérifiés sur la nouvelle version. Relancez `Update CDAL.cmd` (ou laissez `Keep CDAL updated.cmd` vérifier automatiquement) lors de ces sorties.
4. **ID retirés :** plus rarement, le jeu supprime ou réaffecte complètement un site (`changed meaning`). CDAL retire alors cet ID et indique son remplaçant.

Vous voulez aider à accélérer le jour du patch ? Consultez [Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day) (en anglais).

## Pour les auteurs de mods

### Ce que vous faites : rien

Si votre mod obtient ses adresses du jeu par des ID CDAL :

1. Vous ne recompilez pas votre mod, n’envoyez pas de nouveau fichier et ne changez pas de code. Ses ID restent les mêmes ; seules les adresses derrière eux changent, et elles viennent des données de CDAL.
2. Juste après la mise à jour, CDAL retrouve de lui-même la plupart des adresses en cherchant dans le jeu le motif d’octets de chaque ID. Ce qu’il ne trouve pas encore désactive seulement la fonction qui en a besoin, et le journal de votre mod dit pourquoi.
3. Les joueurs installent les données vérifiées avec `Update CDAL.cmd`. Une fonction peut être rétablie dès que CDAL trouve tous les ID requis et que les éventuelles vérifications de BSX ont réussi.
4. Le tableau d’état indique la compatibilité des mods [inscrits](ENROLL.md). Si vous avez fourni votre identifiant Discord, le bot vous mentionne lorsque l’état de votre mod change.

L’inscription ne change pas le fonctionnement de votre mod. Elle ajoute seulement le tableau d’état, la ligne dans [mods.md](../../reference/mods.md) et la mention. Un mod sur CDAL qui n’est pas inscrit continue de fonctionner après les mises à jour de la même façon.

### Quand vous avez quelque chose à faire

| Cas | Ce que vous faites |
|---|---|
| Votre mod a son propre [pack d’adresses](../PACKS.md) (des adresses pour lesquelles CDAL n’a pas d’ID) | Lancez l’outil de pack sur la nouvelle version du jeu et publiez les nouveaux fichiers du pack : [PACKS.md, étape 6](../PACKS.md#6-after-every-game-update). D’ici là, CDAL analyse les adresses de votre pack au démarrage du jeu, donc la plupart de vos fonctions continuent de marcher. |
| Le jeu a supprimé le code qu’une fonction utilise | C’est rare. CDAL retire cet ID, le tableau d’état montre la fonction désactivée, et la description de l’ID nomme ce qui le remplace. Changez le code de cette fonction pour utiliser le remplaçant. L’étape Vérifier de CDAL Companion montre le code à utiliser. |
| Votre mod modifie des fichiers de données du jeu, ou lit un champ de structure pour lequel CDAL n’a pas d’ID de décalage | CDAL ne couvre pas cela. Vérifiez-le vous-même après une mise à jour, comme avant. |
| Vous voulez utiliser quelque chose d’une version plus récente de CDAL | Relevez la ligne « Requires CDAL » sur la page de votre mod ([What to ship](../MOD_AUTHORS.md#what-to-ship)). |

### Pas encore sur CDAL ?

[Passer votre mod .asi sur CDAL, étape par étape](PORTING_GUIDE.md) vous guide. Il y a trois façons d’y arriver :

- **Le porter avec votre agent IA :** [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent), ou [CDAL Companion](../STUDIO.md), qui prépare tout et démarre l’agent pour vous.
- **Demander au mainteneur de le porter pour vous :** [We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you).
- **Le porter vous-même :** [docs/agents/PORTING.md](../../agents/PORTING.md) a chaque étape, et CDAL Companion fait l’installation pour vous.

Puis [inscrivez-le](ENROLL.md).
