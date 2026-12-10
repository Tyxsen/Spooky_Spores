# TODO — Spooky_Spores

Seul le reste à faire figure ici : la file des tâches, dans l'ordre. Le déjà fait est dans `git log` et `documentation-technique.md`. Pas de découpage par semaines : on déroule la file (règles : `CLAUDE.md` section 9). Release GitHub à chaque étape significative (`v0.2`, `v0.3`...).

**Dette technique, limites connues, tests non automatisés, cadre de la sauvegarde, idées : `docs/DETTE_TECHNIQUE.md`** (fichier à part, consulté à la demande).

## Sommaire

- [Prochaine session](#prochaine-session)
- [File d'attente](#file-dattente) : [Détail des items](#détail-des-items)
- [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md) : Sauvegarde, Dette technique, À finaliser avant la sortie du jeu, Limites connues, Plus tard

## Prochaine session

- **Dernier item fait** : 9b (objets utilisables : clic gauche contextuel, clic droit sur l'objet actif, E et Tab ouvrent l'inventaire, boisson minutée). Détail : `git log` et `documentation-technique.md` section 18.
- **Prochaine tâche** : **à confirmer avec Timéo**. Ordre de lecture : item 4b. L'item 19 (refonte visuelle du menu des paramètres et de l'écran de sauvegarde) est à ordonner avec lui.
- **Rappels** :
  - la dette « Avant toute Release » (`docs/DETTE_TECHNIQUE.md`, section Dette technique) ;
  - plugins d'outillage (EngineWire, pont MCP) : compilés sur une seule machine, **l'autre reste à faire** (procédure : `CLAUDE.md` section 7).

## File d'attente

Dans l'ordre de lecture. Les numéros sont des identifiants stables (cités ailleurs : « item 6 », « items 7-8 »...) : les items faits sont retirés sans renuméroter. **L'ordre de lecture fait foi, pas l'ordre des numéros** ; les suffixes `a` / `b` scindent un item sans le renuméroter. La colonne « Dépend de » est déduite des phrases de chaque item.

| N° | Item | Dépend de | Notes |
|---|---|---|---|
| 4b | Remappage des touches (Enhanced Input, Player Mappable Keys) | 9b (fait) | Onglet « Contrôles » du menu des paramètres. Voir le détail ci-dessous |
| 10 | Roue de sorts (clic droit maintenu avec le bâton en main) + mana généralisé | 9b (fait) | 4 emplacements, recharge ~5 s. Voir le détail ci-dessous |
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

**4b. Remappage des touches.** S'ajoute comme un réglage du menu des paramètres, onglet « Contrôles » (`documentation-technique.md` section 16). Contraintes laissées par les items 9a et 9b :
- un chiffre de la barre est mappé sur **deux** touches physiques (chiffre et touche AZERTY non shiftée), à remapper ensemble ; `IA_HotbarSlot` et `IA_HotbarSwap` sont des Axis1D dont le numéro est porté par le modificateur `Scalar` de chaque mapping ; Ctrl + A est un chord d'action sur `IA_ModifierCtrl` ;
- remappables : `IA_PrimaryAction`, `IA_UseActiveItem`, `IA_OpenInventory`, `IA_OpenServants` ; `IA_ToggleInventory` (fermeture de l'écran) est mappée sur E **et** Tab dans `IMC_InventoryScreen`, donc à relier aux deux actions d'ouverture ;
- `IA_Interact`, `IA_PlaceServant`, `IA_CastSpell`, `IA_LaunchObjects` sont conservées **sans touche** (chaudron et grab débranchés, `docs/DETTE_TECHNIQUE.md`) : ne pas les exposer au remappage sans décision ;
- `IA_Escape` est dans `IMC_Common`, hors pile ; les clics et Maj + clic de l'UI sont lus par les widgets, non remappables.

**10. Roue de sorts + mana généralisé.** Décision de Timéo : « La roue ne s'ouvrira qu'avec le baton en main, c'est à dire que quand le joueur fera un clic droit avec le baton en main ça fera son "action" et ça ouvrira la roue des sorts. » puis « en fait en réalité il doit maintenir le clic droit mais seulement avec le baton en main, parce que le relachement du clic droit servira à sélectionner le sort sur lequel il est, dans le cas où il vise un sort et pas du rien évidemment. »
- Le bâton est un objet de la barre : son usage (clic droit maintenu) ouvre la roue, relâcher valide le sort visé ; il passe par un `UItemUseBehavior` et une entrée de `UItemUseCatalog` (`documentation-technique.md` section 18). Sans bâton en main, le clic droit garde son rôle d'objet actif. Pas de contexte « objet équipé » (abandonné, `docs/Mapping_Controls.md` section 11).
- À spécifier : le clic droit n'est lié qu'en `Started` aujourd'hui, le maintien et le relâchement sont à ajouter ; la sélection du secteur remplace le regard, donc voir si la roue exige un contexte d'input (`UInputContextDefinition` + entrée, sans toucher à la pile). `IMC_MouseLook` n'est pas géré par la pile (`MobileExcludedMappingContexts`, toujours actif). Le clic droit en inventaire est lu par les widgets, sans conflit avec la roue.
- `SpellManaCost` vaut 0 (attaque de base gratuite) : à régler pour les vrais sorts.

**14. Construction façon city-builder.** Grille, placement, rotation, déplacement, aperçu vert/rouge. Cases du chemin vers le village verrouillées en permanence (`GDD.md` section 3). Indissociable du 13. L'agrandissement de la base doit mettre à jour `BP_BaseZone`. Sauvegarde : le nom d'un acteur spawné n'est pas stable, donc les champs posés par la construction devront être des acteurs **dynamiques** (`RegisterDynamicActor`, modèle `AServant` / `AResourceDrop`) et non des acteurs placés (`SaveKeys::ForPlacedActor`) ; même chose pour les chaudrons construits (item 15).

**15. Construction ↔ ressources.** Coût, effets des bâtiments ; un champ détruit redonne une graine, qui tombe au sol aux pieds du joueur si l'inventaire est plein (`GDD.md` section 1, règle décidée, pas encore implémentée) ; traiter l'affichage de progression de plusieurs chaudrons (`WBP_CauldronProgress`, voir `docs/DETTE_TECHNIQUE.md`).
- Venu du 9a : `AResourceDrop::SpawnDropAt` (drop d'une pile entière avec une impulsion, sans le saut aléatoire) existe déjà : la graine rendue aux pieds du joueur doit le réutiliser plutôt que recréer un spawn. Différence : « aux pieds » (point de départ et impulsion nulle ou verticale) au lieu de devant le joueur.
- Venu de l'item 8 : la sortie du chaudron (`ACauldron::CollectOutput`) et la récolte directe d'un champ (`AFieldPlot::Harvest` : les entrées sans `DropClass` sont refusées si l'inventaire est plein même quand la barre a de la place) restent sur l'inventaire seul ; la dépense du chaudron et le ramassage des drops passent par la barre. Depuis le 9b, la plantation et la Necrospore dépensent dans l'emplacement actif de la barre seul. Timéo : *« Oui ok ça me va de refaire ça à l'item 15 »* et *« faudra juste que tu le notes pour la session qui fera l'item 15 »*.

**16. Zone de fin.** Trigger box le long du chemin, accessible après un seuil de vagues survécues (à fixer par playtest) **et** accès garanti quand `AEnemyWaveSpawner::OnAllWavesCleared` est émis (20 vagues tuées par défaut, village vide : le joueur a gagné par défaut, même sans la puissance nécessaire, `GDD.md` section 4), indicateur visuel (`GDD.md` section 2).

**19. Refonte visuelle du menu des paramètres et de l'écran de sauvegarde.** Adaptation de la maquette dark fantasy de Timéo. **Le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes) occupe toute la fenêtre.** Session dédiée, branche `feature/ui-save-menu` depuis `dev` (touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu` : pas de deux branches sur les mêmes `.uasset`). Brief complet et références : `docs/design/menu-sauvegarde/` (`BRIEF_ADAPTATION.md`). Place dans l'ordre de lecture : à proposer à Timéo (objectif de fond secondaire après la boucle principale, `CLAUDE.md` section 9).
- Venu du 9a, à conserver dans la refonte : `TabContexts` et `CursorVisualClass` de `WBP_InventoryScreen` ; la racine ou le fond de l'écran hit-testable (le clic droit hors slot en dépend) ; `WBP_InventorySlot` sans `Button` ni enfant focusable ; le style de la pile au curseur (`WBP_ItemDragVisual`) est renvoyé à cet item. Échap sans binding manette : `docs/DETTE_TECHNIQUE.md` (« Barre de raccourcis et UI »).

**20. Un Blueprint ou static mesh par objet jeté.** Le jet depuis l'inventaire utilise un seul `DropClass` sur `BP_FirstPersonCharacter` (`BP_Drop_Seed`, placeholder accepté) : tous les types jetés ont donc le mesh de la graine. Timéo : *« Oui à la fin faudrait un blueprint ou static mesh par objet comme ça quand je le jette c'est bon. »* À faire : un mesh par type (`EResourceType`), y compris ceux qui n'ont aujourd'hui aucun Blueprint de drop (Bone, Potion, Necrospore) ; le `DropClass` unique du Character devient une table type → classe, ou le mesh se règle d'après le type. Place : en fin de file, avec les passes de visuel.
