# Dette technique, limites et idées — Spooky_Spores

Tout ce qui n'est **pas** dans la file d'attente de `TODO.md` : cadre de la sauvegarde, dette technique, tests non automatisés, limites acceptées, idées. Consulté **à la demande** (chercher par nom de classe ou de système avec `grep`), pas lu en entier à chaque tâche.

**Où ranger une information** : une tâche planifiée, avec un ordre et un livrable (un item), va dans `TODO.md`. Un défaut connu, un réglage différé, une limite acceptée, un test manuel à rejouer, une idée non décidée vont ici. Point chaud (`CLAUDE.md` section 10) : un seul chantier à la fois modifie ce fichier.

## Sommaire

- [Sauvegarde](#sauvegarde)
- [Dette technique](#dette-technique) : [Avant toute Release](#avant-toute-release) · [À régler](#à-régler) · [Ennemis](#ennemis-à-traiter-à-part) · [Barre de raccourcis et UI](#barre-de-raccourcis-et-ui) · [Tests non automatisés](#tests-non-automatisés) · [Architecture et drops](#architecture-et-drops) · [Objets utilisables et clics](#objets-utilisables-et-clics-item-9b) · [Sorts, mana, effets d'état et roue](#sorts-mana-effets-détat-et-roue-items-10-11-et-12) · [Remappage des touches](#remappage-des-touches-item-4b) · [Refactors et nettoyage](#refactors-et-nettoyage)
- [À finaliser avant la sortie du jeu](#à-finaliser-avant-la-sortie-du-jeu)
- [Limites connues](#limites-connues)
- [Plus tard](#plus-tard)

## Sauvegarde

Cadre : `documentation-technique.md` section 17. Contraintes de conception (décidées avec Timéo) : cadre modulaire, chaque système déclare ce qu'il sauvegarde sans modifier le cœur ; cœur réutilisable dans un autre projet (dossier `Save/` sans include d'un autre domaine du jeu, pas de plugin pour l'instant) ; la spec traite l'identité stable des acteurs du niveau (`Lvl_Principal` sans One File Per Actor), la recréation des acteurs spawnés (drops, serviteurs) et l'ordre de chargement entre participants.

**Déjà livré** :
- cœur (`Save/`), inventaire partagé, `bHasTriggered` des `AStoryTrigger`, drops au sol ;
- onglet Sauvegardes du menu des paramètres (3 slots manuels + `Auto`, verrou des écritures en vague, confirmations Écraser / Supprimer / Charger), autosave de fin de vague ;
- la barre de raccourcis (participant `Hotbar` version 2, 9 emplacements télécommande et bâton compris, l'emplacement actif n'est pas sauvegardé ; une sauvegarde en version 1 est refusée, sans migration : *« on s'en fiche des sauvegardes pour l'instant »*) ;
- **un participant par système déjà fait** : joueur (position, rotation, santé, endurance, mana, temps de jeu), serviteurs (position, santé, tâche, numéro, compteur de numéros), vagues (index, reste du chrono), champs et chaudron (état, temps restant), nœuds récoltés, objets saisissables ;
- l'entête d'un slot affiche la vague (« Terminées : »), les serviteurs et le temps de jeu (métadonnées `Wave`, `Servants`, `PlayTime`).

Détail : `documentation-technique.md` section 17.

**Reste à couvrir** (chaque mécanique à venir livre son participant dans sa propre branche) : potions, état de la base, bâtiments, sorts (la sélection de sort n'est pas sauvegardée : retour à « aucun » à chaque chargement, voulu ; la mana l'est, par ratio). Un slot ne restitue que les systèmes qui ont un participant. Contrat commun : un timer s'enregistre par son temps restant (`GetTimerRemaining`) et se recrée au chargement ; les données lues sont validées avant toute modification (`GameSave/SaveValidation.h`). Voir aussi « À finaliser avant la sortie du jeu » et « Limites connues ».

## Dette technique

### Avant toute Release

- [ ] **[Avant Release]** Supprimer `AEnemySoldier::DebugKill` et sa touche dans `BP_FirstPersonCharacter`, ainsi que la touche de test `StartWaves` (même Blueprint ; touches de test **H** = `StartWaves` et **G** = `DebugKill`, utilisées pour tester le sort de lumière sur `Lvl_Principal`) ; supprimer le nœud de test `Try Add Resource` (Necrospore, `Amount` ≤ 5 : taille de stack) appelé sur `UBaseInventorySubsystem` dans le `BeginPlay` de `BP_FirstPersonCharacter` ; remettre `Hidden In Game` à `true` sur `ZoneBox` de `BP_BaseZone`
- [ ] **[Avant Release]** Retirer le repère de test des sorts : `SpellDebug::DrawMarker` (`Spells/SpellDebug.h/.cpp`) et la CVar `Spooky.SpellDebug`, ses appels dans `USpellCastingComponent::ResolveHit` (cible touchée et coup dans le vide) et dans `ResolveAreaHit` (sphère de la zone du sort de lumière), `LastCastDebugColor` du composant, `USpellDefinition::DebugColor` (et sa valeur dans `DA_Spell_Freeze`, `DA_Spell_Fire` et `DA_Spell_Light`), et les tests liés (`FSpellDebugMarkerSpec` et l'include `Spells/SpellDebug.h` dans `SpellEffectSpec.cpp`). **`UInteractionComponent::GetAttackImpactPoint` reste** (usage futur : effet d'impact), avec son test
- [ ] **[Avant Release]** `BP_FirstPersonCharacter` : son Event Graph appelle `GetAllActorsOfClass` sur `BP_EnemySoldier`, probablement du debug (signalé à l'intégration de l'item 11, jamais vérifié) : à examiner, puis retirer si c'est du debug
- [ ] **[Avant Release]** Retirer le don de 2 potions au démarrage, ajouté par Timéo dans `BP_FirstPersonCharacter` pour tester la boisson (nœuds de debug dans le Blueprint, non relus par l'agent de documentation)

### À régler

Valeurs et réglages.

- [ ] Placeholders du spawner de vagues à régler (instance dans `Lvl_Principal`) : `Count` des 20 entrées de `Waves` (3 chacune aujourd'hui) ; `FirstWaveDelay` 180 s non validé ; `WaveInterval` 180 s à réécrire au game feeling. **`WaveInterval` vaut 10 s sur l'instance du niveau (valeur de test, le défaut C++ est 180)** : à rétablir avant de juger le rythme
- [ ] Placeholders du combat des serviteurs à régler au game feeling : `AttackDamage` 15, `AttackRange` 100, `AttackInterval` 1.2 s, `MaxHealth` 100 de `BP_Servant` (instance de `UHealthComponent`) ; `CombatWalkSpeed` 400, `CombatNextDelay` 0.5 s, `EnemyScanInterval` 0.5 s, `FailedEnemyCooldown` 5.0 s (`AServantAIController`) ; `RepathInterval` 1.0 s (`AEnemyAIController`, suivi d'une cible mobile). Le rayon d'arrêt `AttackRange * 0.5` (constante `AcceptanceRadiusFactor`) a été jugé bon par Timéo en PIE
- [ ] Bornes du FOV 60-120 (`SettingsCatalog`) et défaut 100 : placeholders, le GDD n'en fixe pas ; Timéo les a acceptées en spec ; à valider au game feeling
- [ ] Inventaire partagé : 27 slots (3 barres de 9) et tailles de stack (64 par défaut, Potion 16, Necrospore 5) = placeholders (`UBaseInventorySubsystem`, `UPROPERTY(Config)` : `SlotCount`, `DefaultStackMax`, `StackMaxOverrides`), à valider au game feeling. Timéo a décidé le principe (3 barres de 9 + la barre de raccourcis) et *« Stack par défaut : 64 / Stack potion : 16 / Stack necrospore : 5 »*
- [ ] Objets utilisables (item 9b) : `PotionHealAmount` 30 et `DrinkDuration` 10 s (`BP_ItemUse_DrinkPotion`) sont des valeurs de départ, à régler au game feeling avec la passe potion (section « Objets utilisables et clics ») ; `SpellManaCost` vaut 0 (attaque de base gratuite, décision de Timéo) ; le coût des sorts est dans leur `USpellDefinition` (`ManaCost` : 30 pour le gel, 25 pour le feu, 20 pour la lumière)
- [ ] Mana et sorts (items 10 et 11) : réserve 100, régénération 5/s (`UManaComponent`), `SpellDamage` 10 de l'attaque de base = valeurs de départ, à régler au game feeling (la roue : `WheelTimeDilation` 0.6 et `CursorSensitivity` 0.07, réglés par Timéo sur le composant `SpellWheel` de `BP_FirstPersonCharacter` ; `DeadZone` 0.25 au défaut C++)
- [ ] Gel et feu (item 11), placeholders à régler à l'item 18 : `DA_Spell_Freeze` 30 mana, `DA_Effect_Freeze` 3 s ; `DA_Spell_Fire` 25 mana, `DA_Effect_Burn` 5 s, 10 par tick toutes les secondes (50 au total) ; avec réserve 100 et régénération 5/s, environ 3 gels de suite. Pas d'immunité après le dégel (décision de Timéo : le coût en mana est le seul frein), à reconsidérer si le gel enchaîné rend les soldats triviaux
- [ ] Lumière (item 12), placeholders à régler à l'item 18 : `DA_Spell_Light` 20 mana (décision de Timéo : *« j'aurais juste mis 20 de mana pour commencer »*), `Damage` 0, `AreaRadius` 600 ; `DA_Effect_Blind` 5 s, `MissChance` 0.5 ; opacité de `M_StatusTint` 0.35 et couleurs des trois teintes (jaune (1, 0.85, 0.2), bleu (0.2, 0.5, 1), rouge (1, 0.15, 0.1)). Le rayon de 600 est mesuré acteur à acteur, jamais validé en PIE
- [ ] Jet d'objet depuis l'inventaire (`ASpooky_SporesCharacter`) : `DropForwardDistance` 100 cm et `DropThrowStrength` 300 = placeholders, à régler au game feeling (aucune valeur n'a été fixée à la conception)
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
- [ ] `BP_FirstPersonCharacter` : la variable `ServantTaskMenu` ressemble à des restes d'avant le déplacement de l'UI vers le contrôleur ; à examiner.
- [ ] **[Décidé : on garde]** Couplage `UInventoryScreenWidget` → `ASpooky_SporesPlayerController` concret : l'écran garde un `TWeakObjectPtr<ASpooky_SporesPlayerController>` (pile de contextes, curseur d'inventaire) et `UItemSlotWidget` fait un `Cast` de son `OwningPlayer`, ce qui s'écarte du principe « les widgets reçoivent leurs dépendances » (`CLAUDE.md` section 4). Conséquence : les Specs ont besoin d'un contrôleur de test dérivé du contrôleur concret (`ATestCursorController`). Piste de sortie : recevoir la pile et le curseur par `InitializeForPlayer`, ou une interface. Timéo a décidé de garder le couplage.
- [ ] `UHotbarSubsystem::ReadContainerSlot` est public (elle servait de privée) pour le sous-système du curseur : C++ seul, non `UFUNCTION`, sans test direct (couverte à travers `TryTakeFromSlot` etc.) ; elle recoupe en partie `GetSlotAt`.
- [ ] `UInventoryCursorSubsystem::ReturnCursorStack` sans écouteur de `OnItemThrown` (Character sans `DropClass`) et sans place : la pile reste au curseur plutôt que d'être perdue, invisible écran fermé, et réapparaît à la réouverture (supposé : un widget fermé n'est pas tické). Cas qui ne doit pas arriver tant que le Character a une `DropClass`.
- [ ] Échap (`IA_Escape`) n'a aucun binding manette ; la maquette du menu demande « retour pour fermer » à la manette (`docs/design/menu-sauvegarde/SPEC_menu_sauvegarde_UE5.md`). À traiter avec l'item 19 (le 4b est livré : la manette est hors périmètre, voir « Remappage des touches »).
- [ ] Jet d'objet face à un mur : aucune détection, le drop tombe dans le mur. Timéo : *« Face à un mur je propose que l'objet tombe juste dans le mur, à la limite je le ferai rebondir plus tard pour du game feeling mais c'est tout. »*
- [ ] Un seul `DropClass` (`BP_Drop_Seed`) pour tous les types jetés depuis l'inventaire (placeholder accepté par Timéo) : voir l'item 20 de `TODO.md`.
- [ ] `scripts/run-tests.ps1` ne compile pas : il lance le dernier binaire construit (« Development Editor build up to date » est un prérequis non vérifié). Après un changement de C++ non compilé, il teste l'ancien code. Le script pourrait avertir quand des sources sont plus récentes que le binaire.

### Tests non automatisés

À rejouer à la main si le code concerné change. Une ligne par zone. « Trous » = ce qui n'a **jamais** été vérifié, ni par une Spec ni à la main.

| Zone | Non automatisé | À rejouer si ces classes changent | Dernier test manuel (par Timéo, en PIE) |
|---|---|---|---|
| Barre de raccourcis en jeu réel | Le glisser Slate réel (clic gauche qui démarre le glisser, `NativeOnMouseButtonDown`), l'annulation du glisser à la fermeture de l'écran (E, Tab ou Échap) (la Spec ne vérifie que `SetVisibility` sans glisser en cours), la surbrillance et la mise en page du HUD, le sens de la molette | `ASpooky_SporesPlayerController`, `UInventoryScreenWidget`, `UItemSlotWidget`, `IMC_Gameplay` | 2026-12-08 (*« ça fonctionne très bien »*) |
| Récolte et plantation des serviteurs | Pas de NavMesh dans `FTestWorldWrapper` : la récolte et la plantation hors portée, l'annulation en route (champ récolté, planté ou détruit, dé-assignation, `UnPossess` pendant le trajet) et le flag `bWakePending` levé pendant un travail de champ n'ont pas de test automatique | Le contrôleur | récolte : 2026-11-13 ; plantation, annulations et flag : date non renseignée |
| Déplacement réel des ennemis | Pas de NavMesh dans les mondes de test. Testé à la main : contournement d'obstacle, répartition sur plusieurs destructibles, reprise d'une cible dont le soldat est mort, destructible détruit puis repli sur un autre, pas de cible hors zone, animation de marche sans glissement, transit et drops inchangés, fin de vague après la mort des soldats.<br>**Trou** : un soldat poussé hors de portée par un autre (relance du déplacement, coups sautés hors de portée), couvert seulement par des Automation Specs avec couture sans NavMesh (C11, C13) | Le contrôleur ennemi ou le spawner | 2026-11-23 |
| Combat réel des serviteurs | Pas de NavMesh dans les mondes de test. Testé à la main dans le scénario global (combat de base, ciblage des serviteurs par les soldats, mort d'un serviteur sans os, récolte, mécaniques impactées), puis re-testé après deux retours (orientation vers l'ennemi, réveil par le scan) : poursuite réelle `MoveToActor` et suivi d'un serviteur mobile par les soldats (`RepathInterval` réel), réservation de champ libérée à la mort d'un serviteur en route, `IsHarvesting` conservé quand un `FieldHarvest` est frappé.<br>**Trou** : la libération de la réservation (claim) d'un soldat sur un serviteur quand celui-ci meurt (ni Spec, ni vu isolément) | `AServantAIController`, `AEnemyAIController`, `AServant` | 2026-11-24 |
| UI du PlayerController | `CreateWidget` + `AddToPlayerScreen` réels, pause réelle (`IsGamePaused`) et `FInputMode*`, bascule `Visible`/`Collapsed` à l'écran, `WBP` branchés sur le pawn, E, Tab et Échap (ouverture / fermeture de l'écran à onglets, voir « Écran inventaire »), curseur ; timer de `SetLifeSpan` des drops pendant la pause | `ASpooky_SporesPlayerController`, `UIEntries` | 2026-11-25 |
| Contextes d'input et manipulation de l'inventaire en jeu réel | Routage réel des touches (Échap ouvre / ferme, un appui = une action ; E et Tab ; molette), O et Entrée sans effet, effet de `bIgnoreAllPressedKeysUntilRelease`, rechargement d'un niveau avec Settings ouvert ; clics Slate réels (droit sur pile, sur slot, hors slot, gauche avec pile, Maj + clic) ; touches 1 à 9 sur AZERTY (chiffre et touche non shiftée) en gameplay et dans l'inventaire ; A / Ctrl + A (les triggers vivent dans les assets Content : un test C++ ne peut pas les lire ; « A seul ne part pas Ctrl tenu » testé en PIE, l'ordre « A tenu puis Ctrl » non testé) ; position et aspect du visuel de la pile au curseur ; fermeture de l'écran avec une pile en main ; jet d'un objet (impulsion dans le regard, effet pendant la pause, reprise du drop au retour) | `UInputContextStack`, `ASpooky_SporesPlayerController`, `UInventoryCursorSubsystem`, `UItemSlotWidget`, `UInventoryScreenWidget`, `ASpooky_SporesCharacter`, `AResourceDrop`, `IMC_Gameplay`, `IMC_Common`, `IMC_InventoryScreen`, `IMC_InventoryTab` | 2026-12-09 (*« Tout fonctionne à merveille. Je suis très content. »*, détail du scénario non renseigné) |
| Menu des paramètres à l'écran | Pause réelle à l'ouverture, `CreateWidget` + `AddToPlayerScreen` réels, slider à l'écran et à la souris (crans de 1 et texte fixe de 99 à 100), FOV visible à la reprise, persistance réelle entre deux lancements, entrée de `UIEntries` | `USettingsSubsystem`, `USettingsMenuWidget`, la ligne (`USettingFloatRowWidget`), le FOV du Character, `UIEntries` | 2026-11-26 |
| Inventaire partagé en jeu réel | HUD branché sur le sous-système (les 6 lignes suivent les totaux), ramassage réel d'un drop refusé faute de place puis repris quand de la place se libère (overlap réel, `EnablePickup` / `PickupDelay`), `DoPlaceServant` (Necrospore à 0 refusée, à 1 consommée), serviteur qui ne récolte pas faute de place pour tout le rendement puis récolte après libération, chaudron qui reste `Ready` quand la sortie ne rentre pas, plantation (joueur et serviteur) | `UBaseInventorySubsystem`, `AResourceDrop`, `AFieldPlot`, `AServantAIController`, `ACauldron`, `GetBaseInventory` | 2026-12-02 |
| Écran inventaire en jeu réel | `WBP_InventoryScreen`, `WBP_InventoryGrid`, `WBP_InventorySlot`, `BP_InventoryRemote`. `CreateWidget` + `AddToPlayerScreen` réels de `WBP_InventoryScreen` (il faut un `LocalPlayer` et un viewport) : mise en page, `WidgetSwitcher` et cellules Blueprint qui réagissent à `OnInventoryRefreshRequested` ; pause réelle à l'ouverture (le monde de test n'a pas de GameMode, la Spec du contrôleur enregistre seulement `ApplyModalState`) ; clic souris sur un bouton d'onglet qui appelle `SelectTab`, et touches E et Tab qui ouvrent l'écran sur l'onglet voulu puis le ferment (Enhanced Input : `IA_OpenInventory` et `IA_OpenServants` dans `IMC_Gameplay`, `IA_ToggleInventory` dans `IMC_InventoryScreen`) ; placement de `BP_InventoryRemote` dans la cabane de `Lvl_Principal`, et le clic droit dessus avec le vrai Character et le vrai trace d'interaction (`OnSecondaryInteract`). Le Character réel est `UCLASS(Abstract)` : `ADefaultPawn` le remplace dans les Specs (seul son contrôleur compte) | `UInventoryScreenWidget`, `UInventoryGridWidget`, `AInventoryRemote`, `ASpooky_SporesPlayerController`, `UIEntries` | 2026-12-02 |
| Objets utilisables et clics en jeu réel (9b) | Routage réel des deux clics (Enhanced Input) et de E / Tab ; durée réelle de la boisson (10 s), caméra libre et déplacement / saut bloqués à l'écran, reprise après chaque fin ou annulation ; interruptions réelles (molette, touches 1 à 9, ouverture d'un écran, clic gauche qui agit) ; ouverture de la télécommande en main et posée ; rechargement d'une sauvegarde pendant une boisson. **Contrôle des assets** (aucune Spec ne les lit) : mappings d'`IMC_Gameplay` (E, Tab, clic gauche, clic droit : une seule action chacun, anciens mappings retirés) et d'`IMC_InventoryScreen` (E et Tab sur `IA_ToggleInventory`), `DA_ItemUseCatalog` (Seed, Necrospore, Potion, `RemoteUse` ; ni Wheat, Wood, Stone, Bone), `BP_ItemUse_PlaceServant.ServantClass`, valeurs de `BP_FirstPersonCharacter` (`PrimaryAction`, `UseActiveItemAction`, `ItemUseCatalog`, pas de surcharge de `SpellManaCost`) et du contrôleur (`OpenInventoryAction`, `OpenServantsAction`), `DropClass` des `HarvestDrops` de `BP_FieldPlot` (vérifiés à l'intégration) | `ASpooky_SporesCharacter`, `ASpooky_SporesPlayerController`, `UTimedUseComponent`, `UItemUseCatalog`, `UItemUse*Behavior`, `AInventoryRemote`, `AFieldPlot`, `IMC_Gameplay`, `IMC_InventoryScreen` | 2026-12-10 (*« Tout fonctionne très bien »*, détail du scénario non renseigné) |
| Roue des sorts, bâton et mana en jeu réel (10) | Routage réel d'Enhanced Input pour le clic droit (`Started`, `Completed`, `Canceled` de `IA_UseActiveItem`) ; sens du curseur ; rendu de `WBP_SpellWheel` et de `WBP_ManaBar` ; ressenti du ralenti (`WheelTimeDilation` 0.6) ; rechargement d'un niveau roue ouverte. **Contrôle des assets** (aucune Spec ne les lit) : `StaffUse` de `DA_ItemUseCatalog`, `SpellSlots` de `BP_FirstPersonCharacter`, entrées `ManaBar` et `SpellWheel` de `UIEntries`, `WheelTimeDilation` et `CursorSensitivity` du composant `SpellWheel` | `USpellWheelComponent`, `UUseStaffBehavior`, `ASpooky_SporesCharacter` (`DoAim`, `DoUseActiveItem*`, `DoPrimaryAction`), `ASpooky_SporesPlayerController` (`SetUIOpen`), `USpellWheelWidget`, `UManaBarWidget`, `UHotbarSubsystem`, `IMC_Gameplay`, `IMC_MouseLook` | 2026-12-11 (validé à la main par Timéo, détail du scénario non renseigné) |
| Gel et feu en jeu réel (11) | Déplacement NavMesh réel d'un soldat gelé puis dégelé (le monde de test n'a pas de NavMesh, la couture de déplacement est simulée), pose de repos de l'Anim Blueprint, sphère du repère de test, ressenti des durées (3 s, 5 s) et de la mana (3 gels de suite), sélection des sorts dans la roue (secteurs des emplacements 2 et 3). **Contrôle des assets** (testés par `FSpellEffectAssetsSpec` pour les valeurs, pas pour leur câblage) : `SpellSlots` de `BP_FirstPersonCharacter` (= (vide, Gel, Feu, vide) à l'item 11, (vide, Gel, Feu, Lumière) depuis l'item 12), `DisplayName` des quatre DataAssets, type d'objet de la capsule de `BP_EnemySoldier` (`Interactable`, lu à l'intégration) | `UStatusEffectComponent`, `UStatusEffectDefinition`, `USpellCastingComponent`, `AEnemyAIController` (`Tick`, `HandleAttackTimer`), `AEnemySoldier`, `UInteractionComponent`, `DA_Spell_*`, `DA_Effect_*` | 2026-12-14 (*« Tout fonctionne »* en PIE, détail du scénario non renseigné) |
| Lumière, aveuglement et teinte en jeu réel (12) | Rendu réel de la teinte (overlay translucide, tout le mesh du soldat, arme attachée éventuelle), sphère du repère de zone, ressenti de la portée de 600 (distance acteur à acteur, pas la surface de la capsule) et du pourcentage de ratés, gel / feu / lumière sur un gelé en vrai PIE, sélection de la lumière dans la roue.<br>**Limites des Specs** : le test de la boucle létale de zone ne détecte pas la mutation « `return` au lieu de `continue` » (un soldat tué reste valide jusqu'au tick suivant) ; la distinction 2D / 3D de la zone n'est pas couverte ; `EndPlay` ne restaure pas l'overlay (propriétaire détruit, non testé). **Contrôle des assets** (valeurs lues par les 4 Specs « Item 12 » de `SpellEffectSpec`, câblage non relu) : `TintMaterial` de `StatusEffectComponent` sur `BP_EnemySoldier`, `SpellSlots[3]` de `BP_FirstPersonCharacter`, `DisplayName` « Lumière » et « Aveuglement » | `USpellCastingComponent` (`ResolveAreaHit`), `UStatusEffectComponent` (`UpdateTint`, `GetAttackMissChance`), `UStatusEffectDefinition`, `AEnemyAIController` (`HandleAttackTimer`, `RollAttackMiss`), `AEnemySoldier`, `M_StatusTint`, `DA_Spell_Light`, `DA_Effect_*`, `BP_EnemySoldier` | 2026-12-15, sur `Lvl_Principal` (touche H pour lancer les vagues) : Timéo a constaté que les soldats aveuglés mettent plus de temps à détruire un même objet que les autres, et que la teinte est visuelle (*« c'est très bien et c'est visuel »*) ; il a demandé la clôture. **Validé globalement par Timéo (« tout fonctionne » style), détail non renseigné** : la distance de 600, le pourcentage de ratés ressenti, le rendu de la teinte sur toute la surface du mesh, le gel, le feu et la lumière sur un gelé, les mécaniques impactées (gel et feu à cible unique, attaque de base sans bâton, mana et roue). Un premier essai montrait des soldats « tout noir » : voir le piège de shaders dans « Sorts, mana, effets d'état et roue » |
| Remappage des touches en jeu réel (4b) | Rendu de `WBP_ControlsPanel` et `WBP_KeyBindingRow` (aucune Spec ne lit les widgets Blueprint) ; `ResolveIMC` appelé par `ApplyMappingContext` du contrôleur (les Specs du contrôleur surchargent `ApplyMappingContext` ; `KeyBindingsSpec` appelle `ResolveIMC` directement) ; ordre réel Slate / Enhanced Input de l'appui sur Échap pendant une capture (la garde est testée en nombre de frames, pas dans le moteur) ; chord Ctrl + touche sur des IMC **copiés** (le moteur injecte le `ChordBlocker` dans le même IMC : à jouer en PIE après un remappage de `DropOne`) ; le `Scalar` des chiffres de la barre n'est pas lisible par le MCP (relu à la main) ; rechargement d'un niveau pendant une capture. Le contenu de `DA_KeyBindingCatalog` n'est vérifié par aucune Spec (asset) : `editor-verifier` et `Warning` « Key binding row » au démarrage | `UKeyBindingsSubsystem`, `UKeyBindingCatalog`, `UControlsPanelWidget`, `UKeyBindingRowWidget`, `ASpooky_SporesPlayerController` (`ApplyMappingContext`, `HandleEscapeInput`), `IMC_Gameplay`, `IMC_InventoryScreen`, `IMC_InventoryTab`, `DA_KeyBindingCatalog` | 2026-12-10 (Timéo : tout fonctionne, seuls de petits débordements de texte dans l'UI sont acceptés ; détail du scénario non renseigné) |
| Sauvegarde réelle (monde et éditeur réels) | Les Specs enregistrent à la main les trois sous-systèmes participants (registre des serviteurs, inventaire, nœuds récoltés : le monde de test crée sa `GameInstance` après `InitWorld`, donc leur enregistrement `Initialize` / `Deinitialize` n'est prouvé qu'en PIE), n'ont pas de vrai rechargement de niveau (la couture `ExecuteLoad` est remplacée), pas d'overlap physique, pas de `WBP_SaveSlotRow` à l'écran. Le temps monde figé en pause est établi par le code moteur (`LevelTick.cpp` : `TimeSeconds` et `TimerManager` n'avancent pas si `bIsPaused`), pas par une Spec.<br>**Trous** : noms des acteurs placés (nœuds, saisissables, serviteurs posés à la main compris) après redémarrage de l'éditeur et en build packagé (identiques entre l'éditeur et le PIE : vérifié le 2026-12-03 pour `BP_FieldPlot` `_C_0` à `_C_5`, `BP_Cauldron` `_C_2`, `BP_StoryTrigger_Entrance` `_C_1`) ; scénario exact d'un drop qui attend le joueur (inventaire plein) puis chargement, sans doublon (le test de sonde prouve l'ordre de `LoadGame`, pas le scénario réel) ; un saisissable déplacé puis rechargé et un objet tenu relâché à la sauvegarde en jeu réel (aucun `BP_Rock` n'est placé dans `Lvl_Principal`, voir Limites connues) | `Save/`, `GameSave/`, `USaveSlotsPanelWidget`, `USettingsMenuWidget`, `UBaseInventorySubsystem`, `AResourceDrop`, `AStoryTrigger`, `AEnemyWaveSpawner`, `ASpooky_SporesPlayerController`, `ASpooky_SporesCharacter`, `UHealthComponent`, `UStaminaComponent`, `UManaComponent`, `AServant`, `UServantSubsystem`, `AFieldPlot`, `ACauldron`, `AHarvestableResource`, `UHarvestedNodesSubsystem`, `APhysicsGrabbable` | Feature et mécaniques impactées : 5b-1 le 2026-12-06, puis 5b-2 le 2026-12-07 (*« Tout fonctionne très bien, j'ai rien à dire »*, détail du scénario non renseigné) |

### Architecture et drops

- [ ] **[Débranché au 9b]** Chaudron et grab n'ont plus aucune touche : Timéo accepte qu'ils soient inutilisables jusqu'à leurs features (chaudron : menu au clic droit sur lui à mains vides ou avec un objet sans usage ; grab : sort du bâton, aucun item de `TODO.md` ne le porte aujourd'hui). Le code (`DoInteractAction`, `DoLaunchObjects`, `DoPlaceServant`, `ACauldron::OnInteract`, `AFieldPlot::OnInteract`) et les Input Actions (`IA_Interact`, `IA_PlaceServant`, `IA_CastSpell`, `IA_LaunchObjects`, assignées dans `BP_FirstPersonCharacter`) sont **conservés**, sans mapping : à ne pas ajouter au catalogue de remappage (`DA_KeyBindingCatalog`, 4b livré) sans décision : elles n'ont aucun mapping. **Conséquence : la boucle principale est cassée à l'étape potion** (plus de potion ni de Necrospore par le chaudron en jeu) ; à rétablir avec le menu du chaudron, et à signaler pour le test du 3C (contrôles du `README.md`).
- [ ] `WBP_CauldronProgress` trouve le chaudron par `GetActorOfClass` (un seul chaudron supporté). Timéo : *« à voir comment est géré l'affichage plus tard, ce sera à noter pour l'item 15 quand je pourrais construire des chaudrons via la gestion de la base. Pour l'instant on fait l'option A »*

### Objets utilisables et clics (item 9b)

Cadre : `documentation-technique.md` section 18. Chaudron et grab débranchés : voir « Architecture et drops ».

- [ ] **[Passe prévue en fin de gameplay]** « Vraie passe potion » : Timéo : « Alors une potion servira pour créer une necrospore ou tout autre potion plus tard dans le jeu oui. Maintenant je propose de laisser comme on a fait pour cette session mais de faire une vraie passe dessus vers la fin de l'implémentation du gameplay. Le joueur peut se soigner n'importe quand. Le noyau est le coeur du joueur, c'est juste pour que ce soit plus simple à comprendre que je dis ça. » (« noyau » = « cœur du joueur »). Aujourd'hui la potion soigne le joueur (30 pv, 10 s).
- [ ] `UUseDrinkPotionBehavior::FindHealTarget` renvoie le `UHealthComponent` du joueur : à redéfinir quand le cœur du joueur existera (la potion le soignera). Les dégâts reçus pendant la boisson ne l'interrompent pas (décision de Timéo : seulement un signe visuel, à brancher avec le cœur).
- [ ] Boisson sans animation : `OnTimedUseStarted` / `OnTimedUseFinished` de `UTimedUseComponent` sont prêts pour une animation (assets), rien n'y est branché.
- [ ] Santé pleine contrôlée **au clic seulement** : si la santé passe à pleine pendant la boisson (autre source de soin), la potion est quand même dépensée à la fin et `Heal` renvoie 0.
- [ ] `AInventoryRemote` garde `ScreenId` et `OnInteract` (`OpenUI(ScreenId)`) que le clic droit n'utilise plus (`OnSecondaryInteract` passe par `OpenInventoryOnTab`) : deux identifiants d'écran (`ScreenId` de la télécommande, `InventoryScreenId` du contrôleur) à unifier, ou `OnInteract` à retirer.
- [ ] Doublon `ServantClass` : `ASpooky_SporesCharacter` (utilisée par `DoPlaceServant`, sans touche) et `BP_ItemUse_PlaceServant` (utilisée par le clic droit). À retirer du Character quand `DoPlaceServant` sera supprimé ou réattribué.

### Sorts, mana, effets d'état et roue (items 10, 11 et 12)

Cadre : `documentation-technique.md` sections 9 et 20.

- [ ] Effets d'état (`UStatusEffectComponent`) : durée et ticks au temps du composant, donc allongés par le ralenti global de la roue des sorts (accepté, comme la mana) ; aucun son ni VFX de gel, de feu ou d'aveuglement, seule la teinte du soldat (item 12) en est le signe visuel (le soldat gelé reprend la pose de repos de l'Anim Blueprint) ; seul `AEnemySoldier` porte le composant (ni joueur, ni serviteur, ni destructible : un sort sur un destructible dépense la mana sans effet).
- [ ] La roue n'a **aucune gestion du stick de la manette** : le curseur est alimenté par `DoAim` à chaque frame, sans traitement dédié, et il dépend du framerate (deltas bruts, sans `DeltaTime`, par choix pour la souris). Manette hors périmètre (Timéo : *« si un jour je veux adapter le jeu pour manette pourquoi pas mais là non c'est pas le but. »*).
- [ ] Le time dilation **global** a un propriétaire unique, `USpellWheelComponent` (valeur mémorisée à l'ouverture, rendue à la fermeture). Un futur sort ou effet qui le modifie entrera en conflit : il faudra un arbitre (pile de demandes) avant d'en ajouter un deuxième. La mana régénère elle aussi au temps ralenti (le ralenti est global et non compensé).
- [ ] `USpellWheelComponent::Open()` ne vérifie pas que le bâton est en main : seule `UUseStaffBehavior` (via `UItemUseCatalog`) protège l'ouverture. Un futur appelant direct de `Open()` contournerait la règle « roue seulement avec le bâton » ; la fermeture, elle, suit la barre (`HandleHotbarChanged`).
- [ ] `IA_CastSpell` est liée dans le Character (`CastSpellAction`, `Started` → `DoCastSpell`) mais mappée dans **aucun** IMC : `DoCastSpell` n'est appelée que par `DoPrimaryAction`. À retirer ou à mapper si un jour un lancer sans cible dédié est voulu (et alors une rangée de `DA_KeyBindingCatalog`).
- [ ] Le widget `WBP_SpellWheel` est mis en `Visible` par le contrôleur (comme toute entrée ouverte de `UIEntries`) ; sa racine est `HitTestInvisible`, ce qui évite qu'il intercepte les clics : vérifié sans gêne au clic en PIE. À rejouer si la racine du Blueprint change.
- [ ] **[Piège, item 12]** Tant que les shaders d'un nouveau matériau d'overlay (`M_StatusTint`) ne sont pas compilés, le moteur dessine la surface en noir en PIE : attendre la fin de la compilation avant de juger le rendu. Timéo a vu des soldats « tout noir » au premier essai et pense à une application du matériau non terminée ; **non prouvé**. Si cela se reproduit une fois les shaders compilés, rouvrir : ce serait un vrai défaut du matériau ou de l'overlay.
- [ ] Teinte (`UStatusEffectComponent::UpdateTint`), limites acceptées : un cadavre persistant tué par `Damage` reçoit encore l'effet et donc la teinte (`Damage` vaut 0 pour la lumière, sans conséquence aujourd'hui) ; le `Warning` « no mesh or no TintMaterial » est reloggé à chaque pose ou fin d'effet sur un propriétaire mal configuré ; la restauration réécrit l'overlay par défaut de l'asset du mesh en override (rendu identique ; `SKM_Manny_Simple` n'en a pas) ; la teinte est un overlay posé sur `GetMesh()` : un mesh attaché (arme) n'est pas teinté.
- [ ] **[Proposition en attente de décision de Timéo]** Texte pour `CLAUDE.md` section 4, non appliqué : « Un sort de zone cible les soldats par `UEnemyRegistrySubsystem` (jamais un trace ni un `TActorIterator`) ; `Spells/` dépend donc de `Enemies/` pour cela, et l'effet reste posé par `UStatusEffectComponent` sans que le composant de sorts connaisse l'effet. » Elle consigne la dépendance `Spells/` → `Enemies/` introduite par `ResolveAreaHit`.
- [ ] **[À commiter séparément (chore)]** Le changement de `.claude/hooks/guard_unreal.py` et de `.claude/hooks/test_guard_unreal.py` (consentement pour `asset.duplicate` et trois capacités matériau) est présent dans l'arbre de travail mais **hors périmètre de la branche `feature/spell-light`**. `Config/DefaultEngine.ini` (profil `Trigger`) est aussi modifié sans lien avec l'item 12 : à vérifier avec Timéo.
- [ ] Un tick de monde est plafonné à `MaxUndilatedFrameTime` = 0.4 s (`Engine/Config/BaseGame.ini`) : tout test qui avance le temps le fait par pas de 0.05 s, un gros `DeltaTime` unique ne ferait avancer que 0.4 s (cause de la correction des pas de temps de `SpellManaSpec`).

### Remappage des touches (item 4b)

Cadre : `documentation-technique.md` section 19.

- [ ] `KeyBindingsEscapeGuardFrames` = 1 (`KeyBindingsSubsystem.cpp`) : nombre de frames après une capture pendant lesquelles Échap ne ferme pas le menu (Slate et Enhanced Input peuvent traiter le même appui dans un ordre ou l'autre). Timéo a validé le comportement en PIE (détail du scénario non renseigné) ; à surveiller si Échap ferme le menu juste après une capture (monter la valeur) ou reste muet trop longtemps (la baisser).
- [ ] Hypothèse non vérifiée : le conflit `Masked` (deux IMC différents du même groupe, ex. `DropOne` sur E avec `OpenInventory`) suppose que le mapping de l'IMC prioritaire a `bConsumeInput` vrai (défaut du moteur) : une seule des deux actions fonctionne. Non relu dans les assets : si une action était en `bConsumeInput` faux, les deux fonctionneraient et le message « une seule des deux fonctionnera » serait faux.
- [ ] `DefaultMappingContexts` (`IMC_Common`, Échap) et `IMC_MouseLook` ne passent **pas** par `ResolveIMC` : ils ne sont jamais remappés. Voulu (Échap, regard non remappables), mais tout mapping de gameplay qui s'y glisserait échapperait au système.
- [ ] Le catalogue est rempli **à la main** (`DA_KeyBindingCatalog`, 29 rangées) : un nouveau binding de gameplay dans un IMC exige une rangée, sinon il n'est pas remappable, sans erreur. Une rangée dont l'(action, touche par défaut) n'existe plus dans l'IMC est ignorée avec un `Warning` (« Key binding row ... ignored »). Les ids de rangée (`Jump`, `OpenInventory`, `HotbarSlotN`, `DropOne`...) sont écrits dans `KeyBindings.txt` : les renommer perd les remappages des joueurs (jamais une erreur, retour au défaut).
- [ ] `IA_Jump` garde son mapping manette dans `IMC_Gameplay` alors que le reste de la manette (stick de `IA_Move`, regard de `IA_Look`) a été retiré avec les flèches : incohérence sans effet aujourd'hui, à trancher si la manette est un jour adaptée (Timéo : *« si un jour je veux adapter le jeu pour manette pourquoi pas mais là non c'est pas le but. »*).
- [ ] Les touches latérales de la souris (`ThumbMouseButton`, `ThumbMouseButton2`) sont captables mais n'ont jamais de défaut ; `bAllowMouse` est vrai pour la section Exploration, faux pour Inventaire (choix technique, non une décision de gameplay de Timéo ; les clics de l'UI de l'inventaire sont de toute façon lus par les widgets). À rouvrir si la souris doit être permise dans l'inventaire.
- [ ] Débordements de texte de l'UI Contrôles vus en PIE (zones exactes non relevées) : acceptés par Timéo, **à traiter avec l'item 19** (`TODO.md`).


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
- Soldat gelé en l'air : `StopMovementImmediately` (appelé à chaque tick pendant le gel) annule aussi la vitesse verticale (cosmétique, non observé).
- Depuis l'item 11, la capsule d'`AEnemySoldier` est de type `Interactable` (visible du trace de visée, sinon aucun sort ne l'atteint) : un soldat peut masquer une ressource ou un objet interactif placé derrière lui. Accepté par Timéo à la revue de l'item 11.
- Les effets d'état ne sont pas sauvegardés (les soldats ne le sont pas, la sauvegarde est verrouillée en vague, effets de 5 s au plus).
- Cibles des soldats aujourd'hui : les destructibles de la base **et** les serviteurs (`AServant` est un `IDestructible`) dont l'origine est dans la zone de base ; côté destructibles, ce sont les `BP_Harvestable_Stone_Destructible` (Timéo en a ajouté dans `Lvl_Principal` pour le test de 3b ; les `GC_Mushroom` ne sont pas des cibles ; le cœur du joueur n'existe pas encore).

### Inventaire

- Un refus faute de place est silencieux côté joueur (drops qui restent au sol, champ qui reste mûr, chaudron qui reste `Ready`) : choix assumé de Timéo (*« Non rien du tout, il y en a pas besoin, ça reste silencieux. »*).
- Les 27 slots seuls comptent pour `GetResourceCount`, `WBP_ResourceCounter` et le serviteur : la barre de raccourcis (9 emplacements, `UHotbarSubsystem`) est invisible d'eux ; le stock du joueur (`GetPlayerResourceCount`) = barre + inventaire pour le chaudron et le ramassage des drops. **Depuis le 9b, planter et poser une Necrospore exigent l'objet dans l'emplacement actif de la barre** (`TrySpendActiveItem`) : des graines ou des Necrospores restées dans l'inventaire ne s'utilisent pas.
- La sortie du chaudron et la récolte directe d'un champ ne passent pas par la barre, voir l'item 15.
- Refuser un dépôt (cible pleine du même type, télécommande vers l'inventaire) est silencieux, l'objet reste à sa place. Même règle pour un clic droit ou gauche refusé avec la pile au curseur, un jet refusé (aucun écouteur) et A / Ctrl + A sur un slot vide.
- La pile au curseur n'est jamais sauvegardée (aucune sauvegarde possible écran ouvert) ; un rechargement de niveau pendant qu'elle est tenue l'oublie (rien n'est jeté ni spawné pendant le démontage du monde).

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
- Onglet Contrôles : non remappables par décision de Timéo : Échap (réservé au menu), molette (barre), regard (*« Non on ne remappe pas effectivement. »*), manette et tactile (refusés à la capture). Touches refusées à la capture : Échap, `Tilde` (`²`, console), manette, tactile, axes. Les modifications non sauvegardées sont abandonnées à la fermeture du menu (décision de Timéo).

## Plus tard

Visuel, son, idées.

- **Polish visuel de la roue des sorts** : panneaux en losange façon Hogwarts Legacy, centre, animations d'ouverture et de sélection (aujourd'hui une mise en page provisoire de `WBP_SpellWheel`). Pas d'échéance fixée ; à faire avec la passe de design du bloc 2 (le sort de lumière, 4e secteur, est livré)
- **Effet de disparition d'un drop expiré** (aujourd'hui `Destroy` silencieux)
- **Réglage du son** (volumes général/musique/effets, sorti de l'item 4 le 2026-11-25) : à ajouter comme entrée de `SettingsCatalog` quand le jeu aura des sons à régler ; un slider ne contrôlerait rien d'audible aujourd'hui
- **Télécommande de l'inventaire** : le cube provisoire de `BP_InventoryRemote` garde le matériau damier par défaut ; matériau et modèle à venir (Timéo : *« avant d'avoir un modèle »*). Sa position dans la cabane est à revoir quand le noyau existera
- **Visuel/son** : matériaux réels (champignon, drops, nœuds, `AFieldPlot`) · apparence de l'UI · son et effet au ramassage · rotation/flottement des drops · redressement doux · particules d'impact et tremblement de l'objet frappé · Niagara des sorts · plus de fragments · remplacer le `DrawDebugLine` de `UInteractionComponent` par une surbrillance/réticule · habiller les abords hors zone jouable (`GDD.md` section 3)
- **Idées à rediscuter** : attraction des drops vers le joueur · fusion des drops identiques · repousse des arbres et pierres · sélection de recette au chaudron (dès 2 recettes ; à concevoir, le glisser-déposer d'items existe depuis l'item 8)
- **Idée à rediscuter, proposition de l'orchestrateur, NON décidée par Timéo** : porter le nom d'affichage des types de ressources dans `EResourceType` (`UMETA(DisplayName)` + une fonction `BlueprintPure` renvoyant un `FText`) au lieu de libellés écrits dans le graphe de la grille (`Select` dans `WBP_InventoryGrid`), de la barre (`WBP_Hotbar`), de l'image du glisser (`WBP_ItemDragVisual`) et dans `WBP_ResourceEntry`. À reconsidérer avec les infobulles (voir la dette DRY ci-dessus)
