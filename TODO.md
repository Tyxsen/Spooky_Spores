# TODO — Spooky_Spores

Seul le reste à faire figure ici. Le déjà fait est dans `git log` et `documentation-technique.md`. Pas de découpage par semaines : on déroule la file (règles : `CLAUDE.md` section 9). Release GitHub à chaque étape significative (`v0.2`, `v0.3`...).

## Sommaire

- [Prochaine session](#prochaine-session)
- [File d'attente](#file-dattente)
- [Sauvegarde](#sauvegarde)
- [Dette technique](#dette-technique) : [Avant toute Release](#avant-toute-release) · [À régler](#à-régler) · [Ennemis](#ennemis-à-traiter-à-part) · [Barre de raccourcis et UI](#barre-de-raccourcis-et-ui) · [Tests non automatisés](#tests-non-automatisés) · [Architecture et drops](#architecture-et-drops) · [Refactors et nettoyage](#refactors-et-nettoyage)
- [À finaliser avant la sortie du jeu](#à-finaliser-avant-la-sortie-du-jeu)
- [Limites connues](#limites-connues)
- [Plus tard](#plus-tard)

## Prochaine session

- **Dernier item fait** : item 8 (barre de raccourcis de 9 emplacements avec la télécommande au 9ᵉ, stock du joueur = barre puis inventaire, glisser-déposer avec fusion et échange, sélection à la molette). Automation Specs vertes, test PIE par Timéo le 2026-12-08 : *« ça fonctionne très bien »*. Les items précédents (3b, 2.2c, 6, 4a, 7a, 7b, 5b-1, 5b-2) sont validés et fusionnés : dates et détails dans `git log` et dans « Tests non automatisés ».
- **Prochaine tâche** : **à confirmer avec Timéo**. L'ordre de lecture de la file donne l'item 9a (système de contextes d'input, décisions finales dans `docs/Mapping_Controls.md` section 11 ; le 9b, objets équipables, active ensuite l'emplacement actif de la barre et la télécommande) ; Timéo a en plus demandé une refonte visuelle du menu des paramètres et de l'écran de sauvegarde (item 19, brief : `docs/design/menu-sauvegarde/BRIEF_ADAPTATION.md`, session dédiée après la fusion de 5b-2). Les deux restent à ordonner avec lui. File réordonnée le 2026-11-25 selon les dépendances (6 avant tout nouveau menu, 7 avant 8 et 15, 9 avant la roue de sorts, sauvegarde après stabilisation de l'état).
- **Action de Timéo en attente** (si pas déjà faite) : après la correction d'`AStoryTrigger` (`bTriggerOnce` ne bloquait plus rien quand il est décoché, et tout bloquait quand il est coché), recocher *Trigger Once* sur l'instance placée de `BP_StoryTrigger_Entrance` dans `Lvl_Principal` (ou *Reset to Default*) ; décochée, le texte de la cabane se rejoue à chaque entrée. `Lvl_Principal.umap` est un point chaud, à modifier à la main sur une branche à la fois.
- **Rappels** :
  - la dette « Avant toute Release » (section Dette technique) ;
  - points chauds à ne pas modifier en parallèle : `EResourceType`, `*.Build.cs`, `Default*.ini`, `TODO.md`, `CLAUDE.md`, `documentation-technique.md`, `Lvl_Principal.umap` (`CLAUDE.md` section 10) ;
  - plugins d'outillage (EngineWire, pont MCP) : compilés sur une seule machine, **l'autre reste à faire** (procédure : `CLAUDE.md` section 7).

## File d'attente

Dans l'ordre de lecture. Les numéros sont des identifiants stables (cités ailleurs : « item 6 », « items 7-8 »...) : les items faits sont retirés sans renuméroter. **L'ordre de lecture fait foi, pas l'ordre des numéros** (file réordonnée le 2026-11-25 ; les suffixes `a`/`b` scindent un item sans le renuméroter). La colonne « Dépend de » est déduite des phrases de chaque item.

| N° | Item | Dépend de | Notes |
|---|---|---|---|
| 9a | Système de contextes d'input + Échap / fin de la touche O + manipulation de l'inventaire | 8 (fait) | Voir le détail ci-dessous |
| 9b | Objets équipables + contrôles contextuels (E = inventaire, clic gauche / clic droit) | 9a | Voir le détail ci-dessous |
| 4b | Remappage des touches (Enhanced Input, Player Mappable Keys) | 9b | **Après les items 9a et 9b** : remapper avant la refonte des contextes serait du travail jeté. S'ajoute comme un réglage du menu des paramètres, onglet « Contrôles » (`documentation-technique.md` section 16) |
| 10 | Roue de sorts (clic droit maintenu) + mana généralisé | 9b | 4 emplacements, recharge ~5 s. S'ajoute comme contexte d'input sans toucher au gestionnaire (critère d'extensibilité du 9a) |
| 11 | Sorts 2 et 3 | — | |
| 12 | Sort 4 | — | |
| 18 | Passe d'équilibrage | Dégâts du joueur | Placeholders du spawner de vagues et du combat (voir Dette technique, « À régler »), une fois les dégâts du joueur en place |
| 13 | Vue de gestion top-down (pause à l'entrée) | 14 (indissociable) | Réutiliser `bPausesGame` / `ApplyModalState` du PlayerController (item 6) |
| 14 | Construction façon city-builder | 13 (indissociable) | Voir le détail ci-dessous |
| 15 | Construction ↔ ressources | 14 | Voir le détail ci-dessous |
| 16 | Zone de fin | — | Voir le détail ci-dessous |
| 17 | Victoire + clôture narrative | 16 | À l'entrée de la zone de fin, choix terminer / continuer ; cinématique à variantes selon le nombre de serviteurs (`GDD.md` section 2) |
| 19 | Refonte visuelle du menu des paramètres et de l'écran de sauvegarde | 5b-2 (fusionné) | Voir le détail ci-dessous |

### Détail des items

**9a. Système de contextes d'input + manipulation de l'inventaire.** Refonte des entrées (Input Mapping Contexts). Décisions finales : `docs/Mapping_Controls.md` section 11, base de la spec (les sections 1 à 10 du document contiennent des positions dépassées). La manipulation de l'inventaire à la Minecraft a été fusionnée dans le 9a à la demande de Timéo ; si la spec dépasse 100 lignes (`CLAUDE.md` section 10), la coupe se fait entre « système de contextes + écrans + Échap » et « manipulation de l'inventaire », sans rediscuter.
- **Contextes** : fiches `UInputContextDefinition` et gestionnaire de pile, branchés sur `FUIWidgetEntry`. Contextes livrés : `Gameplay`, `InventoryScreen`, `InventoryTab`, `ServantsTab`, `Settings`. Critère d'extensibilité : la roue des sorts (item 10) et la vue de gestion (item 13) s'ajoutent sans toucher au gestionnaire.
- **Échap** ouvre le menu des paramètres depuis le gameplay et ferme l'écran ouvert : **fin de la touche O**. **Fin du panneau de contrôles (Entrée)**, sans remplaçant avant le 4b. Un écran ne s'ouvre que si aucun autre écran n'est ouvert (un objet saisi ne compte pas, il reste tenu).
- **Touches 1 à 9** : emplacement actif de la barre en gameplay ; en inventaire, échange du slot survolé avec la barre. **A** jette 1 objet de la pile survolée, **Ctrl + A** toute la pile (drop immédiat devant le joueur, impulsion selon `GetActorEyesViewPoint()`, à vérifier en PIE pendant la pause). **Maj + clic** : transfert inventaire ↔ barre seulement (pas de conteneur dans le jeu).
- **Pile au curseur** (clic droit sur une pile : moitié arrondie au supérieur ; clic droit sur un slot : dépose 1, hors de l'inventaire : jette 1 ; clic gauche sur un slot : fusion, le reste demeure au curseur ; à la fermeture de l'écran la pile retourne à son slot d'origine). Venu de l'item 8 : Timéo avait d'abord prévu le clic droit pour l'échange, puis *« Oui j'aimerais que quand je drop un slot sur un autre, ça l'échange »* (au dépôt, clic gauche) : **le rôle du clic droit dans l'inventaire est donc défini ici**.
- **Molette** : reprise dans l'IMC du gameplay (venu de l'item 8 : `IA_SelectHotbarSlot` sur `MouseWheelAxis`, modificateur `Negate`). `IMC_Default` devient `IMC_Gameplay` (renommage d'asset : *Fix Up Redirectors* depuis le Content Browser).
- **Ne change pas** : E (reste « interagir »), Tab (reste l'inventaire), clic gauche, clic droit en gameplay, L.
- **Clics non remappables** : clic gauche, clic droit et Maj + clic sont lus par les widgets (`FPointerEvent`). Le clavier (E, Tab, 1 à 9, A, Échap) passe par des Input Actions, remappables au 4b.
- **Piège de test** : en PIE, Échap arrête la session (`CLAUDE.md` section 6) ; solution à voir avec Timéo (il préfère rester en PIE).

**9b. Objets équipables + contrôles contextuels** (après le 9a). Décisions : `docs/Mapping_Controls.md` section 11.
- **E ouvre / ferme l'inventaire** (Échap ferme aussi) ; E « interagir » est **supprimé**. **Tab ouvre l'écran directement sur l'onglet Serviteurs** (remappable ensuite).
- **Clic gauche** : action contextuelle selon la cible visée (champ prêt : récolter ; vide : attaquer), arbitrée par le Character.
- **Clic droit** : utilise l'objet actif de la barre, spécifique à chaque objet, ou ne fait rien (bois, pierre). Graines : planter en visant un champ. Necrospore : poser un serviteur en visant le sol. Potion : la boire en ne visant rien d'interactif. Télécommande : en main, clic droit ouvre l'inventaire (utile loin de la base). **L est supprimé.**
- Venu de l'item 8 : l'emplacement actif de la barre (sélection à la molette) et la télécommande ne font encore rien quand on les sélectionne. Timéo : *« activable dans le prochain »* ; **c'est cet item qui les active** : le contexte « objet équipé » est poussé selon l'emplacement actif.
- **Chaudron et grab débranchés** jusqu'à leurs features (voir Dette technique, « Architecture et drops »).
- À la fin de la branche : mettre à jour la table des contrôles du `README.md` (O, Entrée, E, Tab, L, clic droit) et le `documentation-technique.md`.

**14. Construction façon city-builder.** Grille, placement, rotation, déplacement, aperçu vert/rouge. Cases du chemin vers le village verrouillées en permanence (`GDD.md` section 3). Indissociable du 13. L'agrandissement de la base doit mettre à jour `BP_BaseZone`. Sauvegarde : le nom d'un acteur spawné n'est pas stable, donc les champs posés par la construction devront être des acteurs **dynamiques** (`RegisterDynamicActor`, modèle `AServant` / `AResourceDrop`) et non des acteurs placés (`SaveKeys::ForPlacedActor`) ; même chose pour les chaudrons construits (item 15).

**15. Construction ↔ ressources.** Coût, effets des bâtiments ; un champ détruit redonne une graine, qui tombe au sol aux pieds du joueur si l'inventaire est plein (`GDD.md` section 1, règle décidée, pas encore implémentée) ; traiter l'affichage de progression de plusieurs chaudrons (`WBP_CauldronProgress`, voir Dette technique).
- Venu de l'item 8 : la sortie du chaudron (`ACauldron::CollectOutput`) et la récolte directe d'un champ (`AFieldPlot::Harvest`, refusée si l'inventaire est plein même quand la barre a de la place) restent sur l'inventaire seul ; seuls la dépense (plantation, chaudron, Necrospore) et le ramassage des drops passent par la barre. Timéo : *« Oui ok ça me va de refaire ça à l'item 15 »* et *« faudra juste que tu le notes pour la session qui fera l'item 15 »*.

**16. Zone de fin.** Trigger box le long du chemin, accessible après un seuil de vagues survécues (à fixer par playtest) **et** accès garanti quand `AEnemyWaveSpawner::OnAllWavesCleared` est émis (20 vagues tuées par défaut, village vide : le joueur a gagné par défaut, même sans la puissance nécessaire, `GDD.md` section 4), indicateur visuel (`GDD.md` section 2).

**19. Refonte visuelle du menu des paramètres et de l'écran de sauvegarde.** Adaptation de la maquette dark fantasy de Timéo. **Le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes) occupe toute la fenêtre.** Session dédiée, après la fusion de 5b-2, branche `feature/ui-save-menu` depuis `dev` (touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu` : pas de deux branches sur les mêmes `.uasset`). Brief complet et références : `docs/design/menu-sauvegarde/` (`BRIEF_ADAPTATION.md`). Place dans l'ordre de lecture : à proposer à Timéo (objectif de fond secondaire après la boucle principale, `CLAUDE.md` section 9).

## Sauvegarde

Cadre : `documentation-technique.md` section 17. Contraintes de conception (décidées avec Timéo) : cadre modulaire, chaque système déclare ce qu'il sauvegarde sans modifier le cœur ; cœur réutilisable dans un autre projet (dossier `Save/` sans include d'un autre domaine du jeu, pas de plugin pour l'instant) ; la spec traite l'identité stable des acteurs du niveau (`Lvl_Principal` sans One File Per Actor), la recréation des acteurs spawnés (drops, serviteurs) et l'ordre de chargement entre participants.

**Déjà livré** :
- cœur (`Save/`), inventaire partagé, `bHasTriggered` des `AStoryTrigger`, drops au sol ;
- onglet Sauvegardes du menu des paramètres (3 slots manuels + `Auto`, verrou des écritures en vague, confirmations Écraser / Supprimer / Charger), autosave de fin de vague ;
- la barre de raccourcis (participant `Hotbar`, 9 emplacements télécommande comprise, l'emplacement actif n'est pas sauvegardé) ;
- **un participant par système déjà fait** : joueur (position, rotation, santé, endurance, mana, temps de jeu), serviteurs (position, santé, tâche, numéro, compteur de numéros), vagues (index, reste du chrono), champs et chaudron (état, temps restant), nœuds récoltés, objets saisissables ;
- l'entête d'un slot affiche la vague (« Terminées : »), les serviteurs et le temps de jeu (métadonnées `Wave`, `Servants`, `PlayTime`).

Détail : `documentation-technique.md` section 17.

**Reste à couvrir** (chaque mécanique à venir livre son participant dans sa propre branche) : potions, état de la base, bâtiments, sorts. Un slot ne restitue que les systèmes qui ont un participant. Contrat commun : un timer s'enregistre par son temps restant (`GetTimerRemaining`) et se recrée au chargement ; les données lues sont validées avant toute modification (`GameSave/SaveValidation.h`). Voir aussi « À finaliser avant la sortie du jeu » et « Limites connues ».

## Dette technique

### Avant toute Release

- [ ] **[Avant Release]** Supprimer `AEnemySoldier::DebugKill` et sa touche dans `BP_FirstPersonCharacter`, ainsi que la touche de test `StartWaves` (même Blueprint) ; supprimer le nœud de test `Try Add Resource` (Necrospore, `Amount` ≤ 5 : taille de stack) appelé sur `UBaseInventorySubsystem` dans le `BeginPlay` de `BP_FirstPersonCharacter` ; remettre `Hidden In Game` à `true` sur `ZoneBox` de `BP_BaseZone`

### À régler

Valeurs et réglages.

- [ ] Placeholders du spawner de vagues à régler (instance dans `Lvl_Principal`) : `Count` des 20 entrées de `Waves` (3 chacune aujourd'hui) ; `FirstWaveDelay` 180 s non validé ; `WaveInterval` 180 s à réécrire au game feeling. **`WaveInterval` vaut 10 s sur l'instance du niveau (valeur de test, le défaut C++ est 180)** : à rétablir avant de juger le rythme
- [ ] Placeholders du combat des serviteurs à régler au game feeling : `AttackDamage` 15, `AttackRange` 100, `AttackInterval` 1.2 s, `MaxHealth` 100 de `BP_Servant` (instance de `UHealthComponent`) ; `CombatWalkSpeed` 400, `CombatNextDelay` 0.5 s, `EnemyScanInterval` 0.5 s, `FailedEnemyCooldown` 5.0 s (`AServantAIController`) ; `RepathInterval` 1.0 s (`AEnemyAIController`, suivi d'une cible mobile). Le rayon d'arrêt `AttackRange * 0.5` (constante `AcceptanceRadiusFactor`) a été jugé bon par Timéo en PIE
- [ ] Bornes du FOV 60-120 (`SettingsCatalog`) et défaut 100 : placeholders, le GDD n'en fixe pas ; Timéo les a acceptées en spec ; à valider au game feeling
- [ ] Inventaire partagé : 27 slots (3 barres de 9) et tailles de stack (64 par défaut, Potion 16, Necrospore 5) = placeholders (`UBaseInventorySubsystem`, `UPROPERTY(Config)` : `SlotCount`, `DefaultStackMax`, `StackMaxOverrides`), à valider au game feeling. Timéo a décidé le principe (3 barres de 9 + la barre de raccourcis) et *« Stack par défaut : 64 / Stack potion : 16 / Stack necrospore : 5 »*
- [ ] Pause de l'écran inventaire/serviteurs à rediscuter au game feeling : l'écran met le jeu en pause (`bPausesGame`), alors que l'inventaire est conçu « à distance ». Timéo : *« en fait les deux seront en pause, c'est plus simple. »*

### Ennemis (à traiter à part)

Pas un prérequis.

- [ ] À traiter à part, pas un prérequis (Timéo : *« ce sera à faire dans le prochain point »* ; la 2.2c ne l'a pas traité) : `AEnemyAIController::ChooseTarget` rappelle un `TActorIterator<AActor>` à chaque tick tant qu'aucune cible n'est disponible (coût soldats × acteurs ; remède possible : mémoriser l'heure du prochain essai ; à n'optimiser qu'après mesure)
- [ ] À traiter à part, pas un prérequis : `ExcludedTargets` (`AEnemyAIController`) n'est jamais purgé. Effet nul (la table disparaît avec le contrôleur), noté pour mémoire

### Barre de raccourcis et UI

Venu de l'item 8.

- [ ] **[Reporté]** Glisser-déposer du menu des serviteurs (Timéo : *« Ok on peut reporter »*). Aujourd'hui le menu reste en clic sur un serviteur puis clic sur une catégorie (item 7b), inchangé. Deux voies : en C++ testable (`NativeOnDrop` + zones `BindWidgetOptional`) ou en Blueprint à la passe de design du bloc 2. Ce qui est concret : la racine de `WBP_ServantEntry` est un `Button` qui consomme le clic ; les surcharges `OnMouseButtonDown` / `OnDragDetected` / `OnDrop` écrites par le MCP ne sont pas confirmées ; environ 35 nœuds Blueprint sans aucune Spec.
- [ ] **[Non décidé]** Évolution possible : le serviteur pourrait prendre dans la barre de raccourcis. Timéo : *« je pense que plus tard j'accepterai que le serviteur prenne dans la barre de raccourcis »*. Aujourd'hui il ne voit que l'inventaire (`GDD.md`, « Inventaire partagé »).
- [ ] `WBP_ResourceCounter` : Timéo : *« ne sera plus là dans la release final du jeu. Ce sera une mini apparition sur le côté lorsque le joueur ou le serviteur ramassera un objet »*. À ne pas gérer maintenant.
- [ ] Dette DRY : la table des 7 libellés de ressources est copiée dans 3 `Select` Blueprint (grille, barre, image du glisser) ; à rapatrier en C++ (voir aussi la proposition non décidée dans « Plus tard »).
- [ ] `UBaseInventorySubsystem::ReplaceSlot` est public, sans validation de `NewContent` (l'appelant garantit la taille de pile), n'est pas une `UFUNCTION` et n'a pas de test direct (couvert seulement à travers `TryTransfer`).
- [ ] `BP_FirstPersonCharacter` : les variables `ControlsPanelWidget` et `ServantTaskMenu` ressemblent à des restes d'avant le déplacement de l'UI vers le contrôleur ; à examiner.

### Tests non automatisés

À rejouer à la main si le code concerné change. Une ligne par zone. « Trous » = ce qui n'a **jamais** été vérifié, ni par une Spec ni à la main.

| Zone | Non automatisé | À rejouer si ces classes changent | Dernier test manuel (par Timéo, en PIE) |
|---|---|---|---|
| Barre de raccourcis en jeu réel | Le glisser Slate réel (clic gauche qui démarre le glisser, `NativeOnMouseButtonDown`), l'annulation du glisser à la fermeture de l'écran (Tab) (la Spec ne vérifie que `SetVisibility` sans glisser en cours), la surbrillance et la mise en page du HUD, le sens de la molette | `ASpooky_SporesPlayerController`, `UInventoryScreenWidget`, `UItemSlotWidget`, `IMC_Default` | 2026-12-08 (*« ça fonctionne très bien »*) |
| Récolte et plantation des serviteurs | Pas de NavMesh dans `FTestWorldWrapper` : la récolte et la plantation hors portée, l'annulation en route (champ récolté, planté ou détruit, dé-assignation, `UnPossess` pendant le trajet) et le flag `bWakePending` levé pendant un travail de champ n'ont pas de test automatique | Le contrôleur | récolte : 2026-11-13 ; plantation, annulations et flag : date non renseignée |
| Déplacement réel des ennemis | Pas de NavMesh dans les mondes de test. Testé à la main : contournement d'obstacle, répartition sur plusieurs destructibles, reprise d'une cible dont le soldat est mort, destructible détruit puis repli sur un autre, pas de cible hors zone, animation de marche sans glissement, transit et drops inchangés, fin de vague après la mort des soldats.<br>**Trou** : un soldat poussé hors de portée par un autre (relance du déplacement, coups sautés hors de portée), couvert seulement par des Automation Specs avec couture sans NavMesh (C11, C13) | Le contrôleur ennemi ou le spawner | 2026-11-23 |
| Combat réel des serviteurs | Pas de NavMesh dans les mondes de test. Testé à la main dans le scénario global (combat de base, ciblage des serviteurs par les soldats, mort d'un serviteur sans os, récolte, mécaniques impactées), puis re-testé après deux retours (orientation vers l'ennemi, réveil par le scan) : poursuite réelle `MoveToActor` et suivi d'un serviteur mobile par les soldats (`RepathInterval` réel), réservation de champ libérée à la mort d'un serviteur en route, `IsHarvesting` conservé quand un `FieldHarvest` est frappé.<br>**Trou** : la libération de la réservation (claim) d'un soldat sur un serviteur quand celui-ci meurt (ni Spec, ni vu isolément) | `AServantAIController`, `AEnemyAIController`, `AServant` | 2026-11-24 |
| UI du PlayerController | `CreateWidget` + `AddToPlayerScreen` réels, pause réelle (`IsGamePaused`) et `FInputMode*`, bascule `Visible`/`Collapsed` à l'écran, `WBP` branchés sur le pawn, Tab (ouvre désormais l'écran à onglets, voir « Écran inventaire »)/Entrée, curseur ; timer de `SetLifeSpan` des drops pendant la pause | `ASpooky_SporesPlayerController`, `UIEntries` | 2026-11-25 |
| Menu des paramètres à l'écran | Pause réelle à l'ouverture, `CreateWidget` + `AddToPlayerScreen` réels, slider à l'écran et à la souris (crans de 1 et texte fixe de 99 à 100), FOV visible à la reprise, persistance réelle entre deux lancements, entrée de `UIEntries` | `USettingsSubsystem`, `USettingsMenuWidget`, la ligne (`USettingFloatRowWidget`), le FOV du Character, `UIEntries` | 2026-11-26 |
| Inventaire partagé en jeu réel | HUD branché sur le sous-système (les 6 lignes suivent les totaux), ramassage réel d'un drop refusé faute de place puis repris quand de la place se libère (overlap réel, `EnablePickup` / `PickupDelay`), `DoPlaceServant` (Necrospore à 0 refusée, à 1 consommée), serviteur qui ne récolte pas faute de place pour tout le rendement puis récolte après libération, chaudron qui reste `Ready` quand la sortie ne rentre pas, plantation (joueur et serviteur) | `UBaseInventorySubsystem`, `AResourceDrop`, `AFieldPlot`, `AServantAIController`, `ACauldron`, `GetBaseInventory` | 2026-12-02 |
| Écran inventaire en jeu réel | `WBP_InventoryScreen`, `WBP_InventoryGrid`, `WBP_InventorySlot`, `BP_InventoryRemote`. `CreateWidget` + `AddToPlayerScreen` réels de `WBP_InventoryScreen` (il faut un `LocalPlayer` et un viewport) : mise en page, `WidgetSwitcher` et cellules Blueprint qui réagissent à `OnInventoryRefreshRequested` ; pause réelle à l'ouverture (le monde de test n'a pas de GameMode, la Spec du contrôleur enregistre seulement `ApplyModalState`) ; clic souris sur un bouton d'onglet qui appelle `SelectTab`, et touche Tab qui ouvre et ferme l'écran (Enhanced Input, `IA_ToggleInventory` dans `IMC_Default`) ; placement de `BP_InventoryRemote` dans la cabane de `Lvl_Principal`, et E dessus avec le vrai Character et le vrai trace d'interaction. Le Character réel est `UCLASS(Abstract)` : `ADefaultPawn` le remplace dans les Specs (seul son contrôleur compte) | `UInventoryScreenWidget`, `UInventoryGridWidget`, `AInventoryRemote`, `ASpooky_SporesPlayerController`, `UIEntries` | 2026-12-02 |
| Sauvegarde réelle (monde et éditeur réels) | Les Specs enregistrent à la main les trois sous-systèmes participants (registre des serviteurs, inventaire, nœuds récoltés : le monde de test crée sa `GameInstance` après `InitWorld`, donc leur enregistrement `Initialize` / `Deinitialize` n'est prouvé qu'en PIE), n'ont pas de vrai rechargement de niveau (la couture `ExecuteLoad` est remplacée), pas d'overlap physique, pas de `WBP_SaveSlotRow` à l'écran. Le temps monde figé en pause est établi par le code moteur (`LevelTick.cpp` : `TimeSeconds` et `TimerManager` n'avancent pas si `bIsPaused`), pas par une Spec.<br>**Trous** : noms des acteurs placés (nœuds, saisissables, serviteurs posés à la main compris) après redémarrage de l'éditeur et en build packagé (identiques entre l'éditeur et le PIE : vérifié le 2026-12-03 pour `BP_FieldPlot` `_C_0` à `_C_5`, `BP_Cauldron` `_C_2`, `BP_StoryTrigger_Entrance` `_C_1`) ; scénario exact d'un drop qui attend le joueur (inventaire plein) puis chargement, sans doublon (le test de sonde prouve l'ordre de `LoadGame`, pas le scénario réel) ; un saisissable déplacé puis rechargé et un objet tenu relâché à la sauvegarde en jeu réel (aucun `BP_Rock` n'est placé dans `Lvl_Principal`, voir Limites connues) | `Save/`, `GameSave/`, `USaveSlotsPanelWidget`, `USettingsMenuWidget`, `UBaseInventorySubsystem`, `AResourceDrop`, `AStoryTrigger`, `AEnemyWaveSpawner`, `ASpooky_SporesPlayerController`, `ASpooky_SporesCharacter`, `UHealthComponent`, `UStaminaComponent`, `UManaComponent`, `AServant`, `UServantSubsystem`, `AFieldPlot`, `ACauldron`, `AHarvestableResource`, `UHarvestedNodesSubsystem`, `APhysicsGrabbable` | Feature et mécaniques impactées : 5b-1 le 2026-12-06, puis 5b-2 le 2026-12-07 (*« Tout fonctionne très bien, j'ai rien à dire »*, détail du scénario non renseigné) |

### Architecture et drops

- [ ] **[Prévu au 9b]** Chaudron et grab seront débranchés des touches : Timéo accepte qu'ils soient inutilisables jusqu'à leurs features (chaudron : menu au clic droit sur lui à mains vides ou avec un objet sans usage ; grab : sort du bâton, items 10 à 12). Le code et les Input Actions sont **conservés** (aucune suppression), sans touche par défaut. À prévoir pour la boucle principale (potions) et pour le test du 3C.
- [ ] `WBP_CauldronProgress` trouve le chaudron par `GetActorOfClass` (un seul chaudron supporté). Timéo : *« à voir comment est géré l'affichage plus tard, ce sera à noter pour l'item 15 quand je pourrais construire des chaudrons via la gestion de la base. Pour l'instant on fait l'option A »*

### Refactors et nettoyage

- [ ] Sauvegarde, trois corrections optionnelles écartées de la relecture de la passe 1 (aucune bloquante) :
  - borner `Rotation` d'une entrée `Dynamic` (`RecreateDynamicActors`) ;
  - restreindre le préfixe de classe avant `TryLoadClass` (`/Script/Spooky_Spores.` et `/Game/`) ;
  - remplacer le joker de `IgnoreLogs()` (`AddExpectedMessage(".*", Warning, Contains, -1)`) qui subsiste dans `SaveDemoParticipantsSpec`, `SaveSubsystemSpec` et les six Specs de 5b-2 (`SavePlayerSpec`, `SaveServantsSpec`, `SaveWavesSpec`, `SaveFieldsCauldronSpec`, `SaveWorldObjectsSpec`, `SaveHeaderAutoSpec`) par des motifs précis (il masque aussi les Error).
  - Test de bout en bout de la duplication d'un drop en attente : jugé infaisable dans le harnais (pas d'overlap physique), voir la ligne « Sauvegarde réelle » de « Tests non automatisés ».
- [ ] Sauvegarde : deux jeux de Specs redondants à élaguer une fois les Specs vertes : `SaveSlotsWidgetSpec` et `WaveAutosaveSpec` (écrits par l'implémenteur) contre `SaveUiAcceptanceSpec` (écrit par le QA indépendant). Les doublons exacts sont listés dans le rapport du relecteur ; en attendant, double maintenance. Décision d'élaguer prise après les Specs vertes, à exécuter (garder la version la plus rigoureuse, vérifier par mutation que la couverture ne baisse pas)
- [ ] Sauvegarde : mise en page provisoire de `WBP_SettingsMenu` (onglets), `WBP_SaveSlotsPanel` et `WBP_SaveSlotRow`. Timéo : *« c'est pas encore au top mais c'est pas grave je remodifierai ça pendant la passe de design partout dans le jeu au bloc 2 »*
- [ ] `EnemyWaveSpawnerSpec` : les noms de tests contiennent des virgules, ce qui casse les relances par nom depuis Rider (`-ExecCmds` coupe sur la virgule, `CLAUDE.md` section 8) ; à renommer
- [ ] `UInventoryGridWidget::HandleResourceChanged` émet `OnInventoryRefreshRequested` à chaque signal d'inventaire (le Blueprint recrée alors les cases) : risque hypothétique du même `ensure` de démontage que celui corrigé dans `ASpooky_SporesPlayerController::InitializeWidgetsForPawn` si l'inventaire émet pendant la destruction du monde. Non constaté ; à vérifier si l'`ensure` revient au rechargement d'un niveau
- [ ] `UServantTaskTestListener` (`Tests/`) est compilée dans toutes les configurations (UHT refuse une `UCLASS` sous `#if`) : à revoir si un module de test séparé voit le jour
- [ ] Factoriser le calcul de la cible dans `UGrabComponent` (`GetGrabTargetTransform`)
- [ ] `TObjectPtr` dans `Interaction/`, `Core/Character/` et `Core/Controller/` (`Spooky_SporesPlayerController.h` mélange pointeurs bruts hérités du template, `DefaultMappingContexts`, et `TObjectPtr`) (par domaine, voir `CLAUDE.md` section 3)
- [ ] Nettoyer les assets inutilisés du template (animations `Pistol`...) : branche `chore/`, via le Content Browser
- [ ] `CLAUDE.md` : préciser quels projets doivent être rendus en anglais (CDC pas encore communiqués)

## À finaliser avant la sortie du jeu

Hors périmètre de 5b-2 (Timéo : *« ça peut être fait plus tard c'est pas obligatoire dans l'instant »*), mais voulus dans le jeu final (Timéo : *« dans le jeu final je le voudrais »*).

- [ ] Sauvegarde : santé des nœuds entamés mais vivants (bois, pierre : nœuds qui portent un `UHealthComponent`). Aujourd'hui seule la liste des nœuds retirés est sauvegardée : un nœud entamé revient en pleine santé
- [ ] Sauvegarde : état complet du chaudron. Ingrédients utilisés par recette, et comportement si la configuration des recettes a changé depuis la sauvegarde (aujourd'hui : section refusée, ingrédients perdus). À traiter avec l'item 15 (plusieurs chaudrons)
- [ ] Mort du joueur : l'état « vivant à 0 PV » est restauré tel quel, sans `OnDeath` (`UHealthComponent::SetHealthPercent` ne diffuse jamais `OnDeath` et ne touche pas `bIsDead`). Aucun item de mort du joueur n'existe encore (le `GDD.md` ne connaît que la défaite par destruction du noyau) : à traiter avec elle. Timéo : *« Oui tu peux l'ajouter pour quand je ferai cette partie. »*

## Limites connues

Acceptées.

### Serviteurs

- L'espace de l'inventaire n'est pas réservé entre serviteurs : deux serviteurs dont chaque rendement rentre seul mais pas à deux, le second échoue au crédit (champ intact) et réessaie après `RetryDelay`.
- Annulation d'un travail de champ seulement possible avec un déplacement actif (comportement moteur `StopMovement`/`AbortMove`).
- La pause après un `Return` réussi avec `bWakePending` levé n'est pas testée en Spec.
- Les serviteurs sont devenus des cibles des soldats (ils meurent sans rendre d'os, `GDD.md` section 2).
- La mémoire d'ennemi inatteignable ne retient qu'un seul ennemi (`FailedEnemy`) : deux ennemis inatteignables en même temps font alterner le serviteur entre eux (cas d'un NavMesh mal posé).
- Le scan d'ennemis tourne toutes les 0,5 s pendant toute l'errance, même sans tâche d'attaque (le callback ressort aussitôt).
- L'orientation vers l'ennemi est instantanée, sans lissage.

### Interaction et physique

- Push fusionné dans le grab.
- Un objet tenu peut traverser un obstacle fin si le joueur bouge vite.
- Redressement d'un drop instantané.
- Drop non aligné sur une pente.
- Champignon fracturé en 2 morceaux seulement.
- Couleurs des morceaux visibles uniquement dans l'éditeur.

### Ennemis

- Un soldat sans destructible vivant dans la base reste immobile et la vague ne se termine jamais (un seul `UE_LOG(Error)`, pas de filet de chrono : proposition rejetée par Timéo).
- Si toutes les cibles sont inatteignables (NavMesh mal posé), le soldat attend indéfiniment (un seul `UE_LOG(Error)` distinct).
- Pas d'évitement entre soldats : la réservation réduit l'empilement sans l'annuler (cas tous réservés).
- `DistanceAlongSpline` avance au temps et non à la position réelle du soldat (pré-existant).
- Cibles des soldats aujourd'hui : les destructibles de la base **et** les serviteurs (`AServant` est un `IDestructible`) dont l'origine est dans la zone de base ; côté destructibles, ce sont les `BP_Harvestable_Stone_Destructible` (Timéo en a ajouté dans `Lvl_Principal` pour le test de 3b ; les `GC_Mushroom` ne sont pas des cibles ; le cœur du joueur n'existe pas encore).

### Inventaire

- Un refus faute de place est silencieux côté joueur (drops qui restent au sol, champ qui reste mûr, chaudron qui reste `Ready`) : choix assumé de Timéo (*« Non rien du tout, il y en a pas besoin, ça reste silencieux. »*).
- Les 27 slots seuls comptent pour `GetResourceCount`, `WBP_ResourceCounter` et le serviteur : la barre de raccourcis (9 emplacements, `UHotbarSubsystem`) est invisible d'eux ; le stock du joueur (`GetPlayerResourceCount`) = barre + inventaire pour la plantation, le chaudron, la Necrospore et le ramassage des drops.
- La sortie du chaudron et la récolte directe d'un champ ne passent pas par la barre, voir l'item 15.
- Refuser un dépôt (cible pleine du même type, télécommande vers l'inventaire) est silencieux, l'objet reste à sa place.

### Sauvegarde

**Cœur**
- L'imbrication JSON profonde n'est pas plafonnée (la destruction d'un fichier imbriqué sur des centaines de milliers de niveaux n'est pas vérifiée ; fichier local, risque accepté).
- Sauvegarder avant que tous les participants soient enregistrés efface leurs sections.
- Un seul niveau persistant, pas d'`int64`.
- `PrepareForSave` a ses effets de bord même si l'écriture échoue ensuite (un objet tenu est relâché sans fichier écrit).
- Un slot (`Auto` compris) ne restitue que les systèmes qui ont un participant : potions, base, bâtiments et sorts viendront avec leur mécanique.
- Un échec d'autosave est seulement loggé (`Warning`), aucun retour à l'écran.
- `UWaveAutosaveSubsystem::ConnectToRegistry` est une API publique « test seam ».
- La lecture d'un fichier corrompu logue 4 `Error` par `Refresh` du panneau (bruit : piste, mettre en cache la lecture d'entête pendant un `Refresh`).

**Joueur**
- Le sprint n'est pas repris, l'endurance restaurée recharge tout de suite (le délai de recharge n'est pas sauvegardé).
- Temps de jeu = temps monde seulement (pause exclue, Timéo : *« Pas de soucis. »*).
- Santé 0 restaurée sans `OnDeath` (voir « À finaliser avant la sortie du jeu »).
- L'autosave de fin de vague relâche l'objet tenu (`PrepareForSave`), comme une sauvegarde manuelle (Timéo : *« c'est okay pour moi que l'autosave relache l'objet du joueur »*).

**Serviteurs**
- Le travail en cours n'est pas repris (le serviteur erre puis redécide) et les réservations de champ ne sont pas sauvegardées.
- Un serviteur posé à la main dans le niveau est détruit puis recréé par le chargement, et s'il est mort avant la sauvegarde il ne revient pas.

**Vagues**
- Les soldats ne sont jamais sauvegardés.
- Une vague en cours à l'écriture (possible par l'API seulement, l'interface et l'autosave l'excluent) est écrite comme « en attente avant cette même vague » avec un `WaveInterval` plein.
- Une vague interrompue par `StopWaves` est comptée comme terminée par la métadonnée `Wave` (et ne se rejoue pas au chargement).
- `LoadGame` direct sur un monde vivant (hors rechargement) laisse les soldats présents, le chemin réel (`RequestLoad`) recharge le niveau.

**Drops, nœuds et objets**
- Un drop restauré dont la sauvegarde n'avait pas de durée de vie restante n'expire jamais, même si `DropLifetime` a été remis à une valeur positive depuis.
- Un nœud entamé mais vivant revient en pleine santé (voir « À finaliser avant la sortie du jeu »).
- Les champignons `GC_Mushroom` ne sont pas sauvegardés.
- L'écriture de `HarvestedNodes` n'est pas plafonnée à 4096 alors que la lecture refuse au-delà, avec un log (décision technique : tronquer ferait réapparaître des nœuds récoltés sans erreur ; cas irréaliste aujourd'hui).
- Un objet saisissable en l'air ou lancé revient à sa pose sans vitesse et retombe.
- Aucun `BP_Rock` n'est placé dans `Lvl_Principal` : « objet déplacé qui revient » et « objet tenu relâché » ne sont couverts que par les Specs (à rejouer à la main si un saisissable est placé).

**Chaudron**
- Les ingrédients ne sont pas sauvegardés ; si la recette ou la durée ne correspond plus à la configuration, la section est refusée et les ingrédients sont perdus (risque accepté).

### Menu des paramètres

- Pas d'aperçu du FOV en pause (visible à la reprise, choix accepté par Timéo).
- Un pas qui ne divise pas la plage rend `Max` inatteignable (non spécifié).
- Largeur minimale 64 du texte de valeur à élargir pour un texte plus long.

## Plus tard

Visuel, son, idées.

- **Effet de disparition d'un drop expiré** (aujourd'hui `Destroy` silencieux)
- **Réglage du son** (volumes général/musique/effets, sorti de l'item 4 le 2026-11-25) : à ajouter comme entrée de `SettingsCatalog` quand le jeu aura des sons à régler ; un slider ne contrôlerait rien d'audible aujourd'hui
- **Télécommande de l'inventaire** : le cube provisoire de `BP_InventoryRemote` garde le matériau damier par défaut ; matériau et modèle à venir (Timéo : *« avant d'avoir un modèle »*). Sa position dans la cabane est à revoir quand le noyau existera
- **Visuel/son** : matériaux réels (champignon, drops, nœuds, `AFieldPlot`) · apparence de l'UI · son et effet au ramassage · rotation/flottement des drops · redressement doux · particules d'impact et tremblement de l'objet frappé · Niagara des sorts · plus de fragments · remplacer le `DrawDebugLine` de `UInteractionComponent` par une surbrillance/réticule · habiller les abords hors zone jouable (`GDD.md` section 3)
- **Idées à rediscuter** : attraction des drops vers le joueur · fusion des drops identiques · repousse des arbres et pierres · sélection de recette au chaudron (dès 2 recettes ; à concevoir, le glisser-déposer d'items existe depuis l'item 8)
- **Idée à rediscuter, proposition de l'orchestrateur, NON décidée par Timéo** : porter le nom d'affichage des types de ressources dans `EResourceType` (`UMETA(DisplayName)` + une fonction `BlueprintPure` renvoyant un `FText`) au lieu de libellés écrits dans le graphe de la grille (`Select` dans `WBP_InventoryGrid`), de la barre (`WBP_Hotbar`), de l'image du glisser (`WBP_ItemDragVisual`) et dans `WBP_ResourceEntry`. À reconsidérer avec les infobulles (voir la dette DRY ci-dessus)
