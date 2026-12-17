# TODO — Spooky_Spores

Seul le reste à faire figure ici : la file des tâches, dans l'ordre. Le déjà fait est dans `git log` et `documentation-technique.md`. Pas de découpage par semaines : on déroule la file (règles : `CLAUDE.md` section 9). Release GitHub à chaque étape significative (`v0.2`, `v0.3`...).

**Dette technique, limites connues, tests non automatisés, cadre de la sauvegarde, idées : `docs/DETTE_TECHNIQUE.md`** (fichier à part, consulté à la demande).

## Sommaire

- [Prochaine session](#prochaine-session)
- [File d'attente](#file-dattente) : [Détail des items](#détail-des-items)
- [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md) : Sauvegarde, Dette technique, À finaliser avant la sortie du jeu, Limites connues, Plus tard

## Prochaine session

- **Dernier item fait** : 14d (finition de la construction après le test PIE : HUD masqué pendant la vue de gestion (`HideWhileOpen`), pose sur le terrain réel (Z au maximum des 4 coins, refus `TooSteep`), bâtiment déplacé grisé, raison du refus et rappel de la touche de démolition dans la barre, bandeau de coût rafraîchi), après le 14 (construction façon city-builder : catalogue, grille, pose, déplacement gratuit, démolition remboursée si non touché, réparation proportionnelle, sauvegarde). Détail : `documentation-technique.md` sections 13, 15, 17, 19 et 21, et `git log`.
- **Prochaine tâche** : l'item **15** (la file ci-dessous)
- **Réglage utile (construction)** : l'entrée de la base est verrouillée sur un couloir de 600 uu autour de (240, 1334) (la spline du chemin ennemi qui entre dans la zone ; `PathLockHalfWidth` = 300 dans `DA_BuildingCatalog`), réglable en playtest sans code. `MaxGroundHeightDelta` (40) est une valeur provisoire à valider en jeu.
- **Rappel** : la dette « Avant toute Release » (`docs/DETTE_TECHNIQUE.md`, section Dette technique), qui inclut le repère de zone du sort de lumière et les touches de test H et G.

## File d'attente

Dans l'ordre de lecture. Les numéros sont des identifiants stables (cités ailleurs : « item 6 », « items 7-8 »...) : les items faits sont retirés sans renuméroter. **L'ordre de lecture fait foi, pas l'ordre des numéros** ; les suffixes `a` / `b` scindent un item sans le renuméroter. La colonne « Dépend de » est déduite des phrases de chaque item.

| N° | Item | Dépend de | Notes |
|---|---|---|---|
| 15 | Effets des bâtiments, graine rendue, `WBP_CauldronProgress` | 14 (fait) | Décision de Timéo en attente (champs et chaudrons ne sont pas des `ABuilding`), voir le détail ci-dessous |
| 16 | Zone de fin | — | Voir le détail ci-dessous |
| 17 | Victoire + clôture narrative | 16 | À l'entrée de la zone de fin, choix terminer / continuer ; cinématique à variantes selon le nombre de serviteurs (`GDD.md` section 2) |
| 18 | Passe d'équilibrage | Dégâts du joueur | Placeholders du spawner de vagues et du combat (voir `docs/DETTE_TECHNIQUE.md`, « À régler »), une fois les dégâts du joueur en place. Inclut les sorts : gel 30 mana et 3 s, feu 25 mana et 10 par tick pendant 5 s, lumière 20 mana, rayon 600 et aveuglement 5 s à 50 % de ratés, régénération 5/s, réserve 100 (environ 3 gels de suite) |
| 19 | Refonte visuelle du menu des paramètres et de l'écran de sauvegarde | 5b-2 (fusionné) | Voir le détail ci-dessous |
| 20 | Un Blueprint ou static mesh par objet jeté | 9a (fait) | Voir le détail ci-dessous |
| 21 | Agrandissement de la base par le joueur | 14 (fait) | À replanifier : place dans la file à décider par Timéo (2026-12-17). `ABaseZone::RefreshMarker()` est livrée mais jamais appelée hors test ; l'agrandissement doit mettre à jour `BP_BaseZone` (marqueur et bornes de la caméra) ; les bâtiments déjà posés ne sont pas migrés (grille dérivée de la boîte, coin min local) |

### Détail des items

**15. Effets des bâtiments, graine rendue, `WBP_CauldronProgress`.** Le coût et la dépense de construction sont **livrés par l'item 14** (`UBuildingSubsystem`, dépense atomique barre + inventaire). Reste : les effets des bâtiments ; un champ détruit redonne une graine, qui tombe au sol aux pieds du joueur si l'inventaire est plein (`GDD.md` section 1, règle décidée, pas encore implémentée) ; traiter l'affichage de progression de plusieurs chaudrons (`WBP_CauldronProgress`, voir `docs/DETTE_TECHNIQUE.md`).
- **Contrainte (décision de Timéo en attente)** : les champs (`AFieldPlot`) et les chaudrons (`ACauldron`) ne sont **pas** des `ABuilding`, donc le catalogue de l'item 14 (`FBuildingEntry::BuildingClass` est une `TSubclassOf<ABuilding>`) ne peut pas les poser tel quel. Pistes non tranchées : élargir la classe de base (une interface ou un parent commun), ou un autre mécanisme de pose. Un champ posé par la construction doit de plus être un acteur **dynamique** (`RegisterDynamicActor`, modèle `ABuilding` / `AServant`) et non un acteur placé (`SaveKeys::ForPlacedActor`) : le nom d'un acteur spawné n'est pas stable ; même chose pour les chaudrons construits.
- **Agrandissement de la base par le joueur : à replanifier (Timéo, 2026-12-17), voir l'item 21** (hors périmètre de l'item 14). `ABaseZone::RefreshMarker()` est livrée mais jamais appelée hors test ; la contrainte héritée du 13 reste ouverte : l'agrandissement de la base doit mettre à jour `BP_BaseZone` (marqueur et bornes de la caméra).
- **Limite d'`IsWaveActive`** (héritée du 13) : il ne couvre que les ennemis d'une vague. Un ennemi isolé hors vague n'empêche pas d'entrer dans la vue ; à reconsidérer si la construction doit être refusée dans ce cas.
- Venu du 9a : `AResourceDrop::SpawnDropAt` (drop d'une pile entière avec une impulsion, sans le saut aléatoire) existe déjà : la graine rendue aux pieds du joueur doit le réutiliser plutôt que recréer un spawn. Différence : « aux pieds » (point de départ et impulsion nulle ou verticale) au lieu de devant le joueur.
- Venu de l'item 8 : la sortie du chaudron (`ACauldron::CollectOutput`) et la récolte directe d'un champ (`AFieldPlot::Harvest` : les entrées sans `DropClass` sont refusées si l'inventaire est plein même quand la barre a de la place) restent sur l'inventaire seul ; la dépense du chaudron et le ramassage des drops passent par la barre. Depuis le 9b, la plantation et la Necrospore dépensent dans l'emplacement actif de la barre seul. Timéo : *« Oui ok ça me va de refaire ça à l'item 15 »* et *« faudra juste que tu le notes pour la session qui fera l'item 15 »*.

**16. Zone de fin.** Trigger box le long du chemin, accessible après un seuil de vagues survécues (à fixer par playtest) **et** accès garanti quand `AEnemyWaveSpawner::OnAllWavesCleared` est émis (20 vagues tuées par défaut, village vide : le joueur a gagné par défaut, même sans la puissance nécessaire, `GDD.md` section 4), indicateur visuel (`GDD.md` section 2).

**19. Refonte visuelle du menu des paramètres et de l'écran de sauvegarde.** Adaptation de la maquette dark fantasy de Timéo. **Le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes / Contrôles) occupe toute la fenêtre.** Session dédiée, branche `feature/ui-save-menu` depuis `dev` (touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu`, `WBP_ControlsPanel`, `WBP_KeyBindingRow` : pas de deux branches sur les mêmes `.uasset`). Brief complet et références : `docs/design/menu-sauvegarde/` (`BRIEF_ADAPTATION.md`). Place dans l'ordre de lecture : à proposer à Timéo (objectif de fond secondaire après la boucle principale, `CLAUDE.md` section 9).
- Venu du 9a, à conserver dans la refonte : `TabContexts` et `CursorVisualClass` de `WBP_InventoryScreen` ; la racine ou le fond de l'écran hit-testable (le clic droit hors slot en dépend) ; `WBP_InventorySlot` sans `Button` ni enfant focusable ; le style de la pile au curseur (`WBP_ItemDragVisual`) est renvoyé à cet item. Échap sans binding manette : `docs/DETTE_TECHNIQUE.md` (« Barre de raccourcis et UI »).
- Venu du 4b, à conserver dans la refonte : l'onglet Contrôles (`WBP_ControlsPanel`, `WBP_KeyBindingRow`, `ControlsTab` de `WBP_SettingsMenu`) ; ses boutons restent non focusables et le panneau focusable (capture clavier) ; traiter les débordements de texte vus en PIE (zones exactes non relevées). **Le menu a désormais trois onglets** (Réglages, Sauvegardes, Contrôles).

**20. Un Blueprint ou static mesh par objet jeté.** Le jet depuis l'inventaire utilise un seul `DropClass` sur `BP_FirstPersonCharacter` (`BP_Drop_Seed`, placeholder accepté) : tous les types jetés ont donc le mesh de la graine. Timéo : *« Oui à la fin faudrait un blueprint ou static mesh par objet comme ça quand je le jette c'est bon. »* À faire : un mesh par type (`EResourceType`), y compris ceux qui n'ont aujourd'hui aucun Blueprint de drop (Bone, Potion, Necrospore) ; le `DropClass` unique du Character devient une table type → classe, ou le mesh se règle d'après le type. Place : en fin de file, avec les passes de visuel.
