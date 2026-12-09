# TODO — Spooky_Spores

Seul le reste à faire figure ici : la file des tâches, dans l'ordre. Le déjà fait est dans `git log` et `documentation-technique.md`. Pas de découpage par semaines : on déroule la file (règles : `CLAUDE.md` section 9). Release GitHub à chaque étape significative (`v0.2`, `v0.3`...).

**Dette technique, limites connues, tests non automatisés, cadre de la sauvegarde, idées : `docs/DETTE_TECHNIQUE.md`** (fichier à part, consulté à la demande).

## Sommaire

- [Prochaine session](#prochaine-session)
- [File d'attente](#file-dattente)
- [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md) : Sauvegarde, Dette technique, À finaliser avant la sortie du jeu, Limites connues, Plus tard

## Prochaine session

- **Dernier item fait** : item 9a (pile de contextes d'input branchée sur `UIEntries`, Échap ouvre le menu des paramètres et ferme l'écran ouvert, fin des touches O et Entrée et du panneau de contrôles, touches 1 à 9, manipulation de l'inventaire à la Minecraft : pile au curseur, A / Ctrl + A, Maj + clic, jet d'objets). Automation Specs vertes (734 lancées par Timéo), test PIE par Timéo le 2026-12-09 : *« Tout fonctionne à merveille. Je suis très content. »*. Avant lui : item 8 (barre de raccourcis de 9 emplacements, glisser-déposer, molette, test PIE du 2026-12-08). Les items précédents (3b, 2.2c, 6, 4a, 7a, 7b, 5b-1, 5b-2) sont validés et fusionnés : dates et détails dans `git log` et dans « Tests non automatisés » de `docs/DETTE_TECHNIQUE.md`.
- **Prochaine tâche** : **à confirmer avec Timéo**. L'ordre de lecture de la file donne l'item 9b (objets équipables, qui active l'emplacement actif de la barre et la télécommande ; décisions finales dans `docs/Mapping_Controls.md` section 11) ; Timéo a en plus demandé une refonte visuelle du menu des paramètres et de l'écran de sauvegarde (item 19, brief : `docs/design/menu-sauvegarde/BRIEF_ADAPTATION.md`, session dédiée après la fusion de 5b-2). Les deux restent à ordonner avec lui. File réordonnée le 2026-11-25 selon les dépendances (6 avant tout nouveau menu, 7 avant 8 et 15, 9 avant la roue de sorts, sauvegarde après stabilisation de l'état).
- **Action de Timéo en attente** (si pas déjà faite) : après la correction d'`AStoryTrigger` (`bTriggerOnce` ne bloquait plus rien quand il est décoché, et tout bloquait quand il est coché), recocher *Trigger Once* sur l'instance placée de `BP_StoryTrigger_Entrance` dans `Lvl_Principal` (ou *Reset to Default*) ; décochée, le texte de la cabane se rejoue à chaque entrée. `Lvl_Principal.umap` est un point chaud, à modifier à la main sur une branche à la fois.
- **Rappels** :
  - la dette « Avant toute Release » (`docs/DETTE_TECHNIQUE.md`, section Dette technique) ;
  - points chauds à ne pas modifier en parallèle : `EResourceType`, `*.Build.cs`, `Default*.ini`, `TODO.md`, `docs/DETTE_TECHNIQUE.md`, `CLAUDE.md`, `documentation-technique.md`, `Lvl_Principal.umap` (`CLAUDE.md` section 10) ;
  - plugins d'outillage (EngineWire, pont MCP) : compilés sur une seule machine, **l'autre reste à faire** (procédure : `CLAUDE.md` section 7).

## File d'attente

Dans l'ordre de lecture. Les numéros sont des identifiants stables (cités ailleurs : « item 6 », « items 7-8 »...) : les items faits sont retirés sans renuméroter. **L'ordre de lecture fait foi, pas l'ordre des numéros** (file réordonnée le 2026-11-25 ; les suffixes `a`/`b` scindent un item sans le renuméroter). La colonne « Dépend de » est déduite des phrases de chaque item.

| N° | Item | Dépend de | Notes |
|---|---|---|---|
| 9b | Objets équipables + contrôles contextuels (E = inventaire, clic gauche / clic droit) | 9a (fait) | Voir le détail ci-dessous |
| 4b | Remappage des touches (Enhanced Input, Player Mappable Keys) | 9b | **Après le 9b** : remapper avant la refonte des contextes serait du travail jeté. S'ajoute comme un réglage du menu des paramètres, onglet « Contrôles » (`documentation-technique.md` section 16). Contraintes laissées par le 9a : un chiffre est mappé sur **deux** touches physiques (chiffre et touche AZERTY non shiftée), à remapper ensemble ; `IA_HotbarSlot` et `IA_HotbarSwap` sont des Axis1D dont le numéro est porté par le modificateur `Scalar` de chaque mapping ; Ctrl + A est un chord d'action sur `IA_ModifierCtrl` ; `IA_Escape` est dans `IMC_Common`, hors pile ; les clics et Maj + clic sont lus par les widgets, non remappables |
| 10 | Roue de sorts (clic droit maintenu) + mana généralisé | 9b | 4 emplacements, recharge ~5 s. S'ajoute comme contexte d'input (`UInputContextDefinition` + entrée) sans toucher à la pile. À revoir ici : `IMC_MouseLook` n'est pas géré par la pile (`MobileExcludedMappingContexts`, toujours actif). Le clic droit en inventaire est lu par les widgets, sans conflit avec la roue |
| 11 | Sorts 2 et 3 | — | |
| 12 | Sort 4 | — | |
| 18 | Passe d'équilibrage | Dégâts du joueur | Placeholders du spawner de vagues et du combat (voir `docs/DETTE_TECHNIQUE.md`, « À régler »), une fois les dégâts du joueur en place |
| 13 | Vue de gestion top-down (pause à l'entrée) | 14 (indissociable) | Réutiliser `bPausesGame` / `ApplyModalState` du PlayerController (item 6) |
| 14 | Construction façon city-builder | 13 (indissociable) | Voir le détail ci-dessous |
| 15 | Construction ↔ ressources | 14 | Voir le détail ci-dessous |
| 16 | Zone de fin | — | Voir le détail ci-dessous |
| 17 | Victoire + clôture narrative | 16 | À l'entrée de la zone de fin, choix terminer / continuer ; cinématique à variantes selon le nombre de serviteurs (`GDD.md` section 2) |
| 19 | Refonte visuelle du menu des paramètres et de l'écran de sauvegarde | 5b-2 (fusionné) | Voir le détail ci-dessous |
| 20 | Un Blueprint ou static mesh par objet jeté | 9a (fait) | Voir le détail ci-dessous |

### Détail des items

**9b. Objets équipables + contrôles contextuels** (après le 9a). Décisions : `docs/Mapping_Controls.md` section 11.
- **E ouvre / ferme l'inventaire** (Échap ferme aussi) ; E « interagir » est **supprimé**. **Tab ouvre l'écran directement sur l'onglet Serviteurs** (remappable ensuite).
- **Clic gauche** : action contextuelle selon la cible visée (champ prêt : récolter ; vide : attaquer), arbitrée par le Character.
- **Clic droit** : utilise l'objet actif de la barre, spécifique à chaque objet, ou ne fait rien (bois, pierre). Graines : planter en visant un champ. Necrospore : poser un serviteur en visant le sol. Potion : la boire en ne visant rien d'interactif. Télécommande : en main, clic droit ouvre l'inventaire (utile loin de la base). **L est supprimé.**
- Venu de l'item 8 : l'emplacement actif de la barre (sélection à la molette) et la télécommande ne font encore rien quand on les sélectionne. Timéo : *« activable dans le prochain »* ; **c'est cet item qui les active** : le contexte « objet équipé » est poussé selon l'emplacement actif.
- **Chaudron et grab débranchés** jusqu'à leurs features (voir `docs/DETTE_TECHNIQUE.md`, « Architecture et drops »).
- À la fin de la branche : mettre à jour la table des contrôles du `README.md` (E, Tab, L, clic droit ; O et Entrée sont déjà retirés par le 9a) et le `documentation-technique.md`.

**14. Construction façon city-builder.** Grille, placement, rotation, déplacement, aperçu vert/rouge. Cases du chemin vers le village verrouillées en permanence (`GDD.md` section 3). Indissociable du 13. L'agrandissement de la base doit mettre à jour `BP_BaseZone`. Sauvegarde : le nom d'un acteur spawné n'est pas stable, donc les champs posés par la construction devront être des acteurs **dynamiques** (`RegisterDynamicActor`, modèle `AServant` / `AResourceDrop`) et non des acteurs placés (`SaveKeys::ForPlacedActor`) ; même chose pour les chaudrons construits (item 15).

**15. Construction ↔ ressources.** Coût, effets des bâtiments ; un champ détruit redonne une graine, qui tombe au sol aux pieds du joueur si l'inventaire est plein (`GDD.md` section 1, règle décidée, pas encore implémentée) ; traiter l'affichage de progression de plusieurs chaudrons (`WBP_CauldronProgress`, voir `docs/DETTE_TECHNIQUE.md`).
- Venu du 9a : `AResourceDrop::SpawnDropAt` (drop d'une pile entière avec une impulsion, sans le saut aléatoire) existe déjà : la graine rendue aux pieds du joueur doit le réutiliser plutôt que recréer un spawn. Différence : « aux pieds » (point de départ et impulsion nulle ou verticale) au lieu de devant le joueur.
- Venu de l'item 8 : la sortie du chaudron (`ACauldron::CollectOutput`) et la récolte directe d'un champ (`AFieldPlot::Harvest`, refusée si l'inventaire est plein même quand la barre a de la place) restent sur l'inventaire seul ; seuls la dépense (plantation, chaudron, Necrospore) et le ramassage des drops passent par la barre. Timéo : *« Oui ok ça me va de refaire ça à l'item 15 »* et *« faudra juste que tu le notes pour la session qui fera l'item 15 »*.

**16. Zone de fin.** Trigger box le long du chemin, accessible après un seuil de vagues survécues (à fixer par playtest) **et** accès garanti quand `AEnemyWaveSpawner::OnAllWavesCleared` est émis (20 vagues tuées par défaut, village vide : le joueur a gagné par défaut, même sans la puissance nécessaire, `GDD.md` section 4), indicateur visuel (`GDD.md` section 2).

**19. Refonte visuelle du menu des paramètres et de l'écran de sauvegarde.** Adaptation de la maquette dark fantasy de Timéo. **Le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes) occupe toute la fenêtre.** Session dédiée, après la fusion de 5b-2, branche `feature/ui-save-menu` depuis `dev` (touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu` : pas de deux branches sur les mêmes `.uasset`). Brief complet et références : `docs/design/menu-sauvegarde/` (`BRIEF_ADAPTATION.md`). Place dans l'ordre de lecture : à proposer à Timéo (objectif de fond secondaire après la boucle principale, `CLAUDE.md` section 9).
- Venu du 9a, à conserver dans la refonte : `TabContexts` et `CursorVisualClass` de `WBP_InventoryScreen` ; la racine ou le fond de l'écran hit-testable (le clic droit hors slot en dépend) ; `WBP_InventorySlot` sans `Button` ni enfant focusable ; le style de la pile au curseur (`WBP_ItemDragVisual`) est renvoyé à cet item. Échap n'a pas de binding manette alors que la maquette demande « retour pour fermer » à la manette (`SPEC_menu_sauvegarde_UE5.md`) : à traiter ici ou au 4b.

**20. Un Blueprint ou static mesh par objet jeté.** Le jet depuis l'inventaire utilise un seul `DropClass` sur `BP_FirstPersonCharacter` (`BP_Drop_Seed`, placeholder accepté) : tous les types jetés ont donc le mesh de la graine. Timéo : *« Oui à la fin faudrait un blueprint ou static mesh par objet comme ça quand je le jette c'est bon. »* À faire : un mesh par type (`EResourceType`), y compris ceux qui n'ont aujourd'hui aucun Blueprint de drop (Bone, Potion, Necrospore) ; le `DropClass` unique du Character devient une table type → classe, ou le mesh se règle d'après le type. Place : en fin de file, avec les passes de visuel.
