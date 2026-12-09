# TODO — Spooky_Spores

Seul le reste à faire figure ici : la file des tâches, dans l'ordre. Le déjà fait est dans `git log` et `documentation-technique.md`. Pas de découpage par semaines : on déroule la file (règles : `CLAUDE.md` section 9). Release GitHub à chaque étape significative (`v0.2`, `v0.3`...).

**Dette technique, limites connues, tests non automatisés, cadre de la sauvegarde, idées : `docs/DETTE_TECHNIQUE.md`** (fichier à part, consulté à la demande).

## Sommaire

- [Prochaine session](#prochaine-session)
- [File d'attente](#file-dattente)
- [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md) : Sauvegarde, Dette technique, À finaliser avant la sortie du jeu, Limites connues, Plus tard

## Prochaine session

- **Dernier item fait** : item 8 (barre de raccourcis de 9 emplacements avec la télécommande au 9ᵉ, stock du joueur = barre puis inventaire, glisser-déposer avec fusion et échange, sélection à la molette). Automation Specs vertes, test PIE par Timéo le 2026-12-08 : *« ça fonctionne très bien »*. Les items précédents (3b, 2.2c, 6, 4a, 7a, 7b, 5b-1, 5b-2) sont validés et fusionnés : dates et détails dans `git log` et dans « Tests non automatisés » de `docs/DETTE_TECHNIQUE.md`.
- **Prochaine tâche** : **à confirmer avec Timéo**. L'ordre de lecture de la file donne l'item 9a (système de contextes d'input, décisions finales dans `docs/Mapping_Controls.md` section 11 ; le 9b, objets équipables, active ensuite l'emplacement actif de la barre et la télécommande) ; Timéo a en plus demandé une refonte visuelle du menu des paramètres et de l'écran de sauvegarde (item 19, brief : `docs/design/menu-sauvegarde/BRIEF_ADAPTATION.md`, session dédiée après la fusion de 5b-2). Les deux restent à ordonner avec lui. File réordonnée le 2026-11-25 selon les dépendances (6 avant tout nouveau menu, 7 avant 8 et 15, 9 avant la roue de sorts, sauvegarde après stabilisation de l'état).
- **Action de Timéo en attente** (si pas déjà faite) : après la correction d'`AStoryTrigger` (`bTriggerOnce` ne bloquait plus rien quand il est décoché, et tout bloquait quand il est coché), recocher *Trigger Once* sur l'instance placée de `BP_StoryTrigger_Entrance` dans `Lvl_Principal` (ou *Reset to Default*) ; décochée, le texte de la cabane se rejoue à chaque entrée. `Lvl_Principal.umap` est un point chaud, à modifier à la main sur une branche à la fois.
- **Rappels** :
  - la dette « Avant toute Release » (`docs/DETTE_TECHNIQUE.md`, section Dette technique) ;
  - points chauds à ne pas modifier en parallèle : `EResourceType`, `*.Build.cs`, `Default*.ini`, `TODO.md`, `docs/DETTE_TECHNIQUE.md`, `CLAUDE.md`, `documentation-technique.md`, `Lvl_Principal.umap` (`CLAUDE.md` section 10) ;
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
| 18 | Passe d'équilibrage | Dégâts du joueur | Placeholders du spawner de vagues et du combat (voir `docs/DETTE_TECHNIQUE.md`, « À régler »), une fois les dégâts du joueur en place |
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
- **Chaudron et grab débranchés** jusqu'à leurs features (voir `docs/DETTE_TECHNIQUE.md`, « Architecture et drops »).
- À la fin de la branche : mettre à jour la table des contrôles du `README.md` (O, Entrée, E, Tab, L, clic droit) et le `documentation-technique.md`.

**14. Construction façon city-builder.** Grille, placement, rotation, déplacement, aperçu vert/rouge. Cases du chemin vers le village verrouillées en permanence (`GDD.md` section 3). Indissociable du 13. L'agrandissement de la base doit mettre à jour `BP_BaseZone`. Sauvegarde : le nom d'un acteur spawné n'est pas stable, donc les champs posés par la construction devront être des acteurs **dynamiques** (`RegisterDynamicActor`, modèle `AServant` / `AResourceDrop`) et non des acteurs placés (`SaveKeys::ForPlacedActor`) ; même chose pour les chaudrons construits (item 15).

**15. Construction ↔ ressources.** Coût, effets des bâtiments ; un champ détruit redonne une graine, qui tombe au sol aux pieds du joueur si l'inventaire est plein (`GDD.md` section 1, règle décidée, pas encore implémentée) ; traiter l'affichage de progression de plusieurs chaudrons (`WBP_CauldronProgress`, voir `docs/DETTE_TECHNIQUE.md`).
- Venu de l'item 8 : la sortie du chaudron (`ACauldron::CollectOutput`) et la récolte directe d'un champ (`AFieldPlot::Harvest`, refusée si l'inventaire est plein même quand la barre a de la place) restent sur l'inventaire seul ; seuls la dépense (plantation, chaudron, Necrospore) et le ramassage des drops passent par la barre. Timéo : *« Oui ok ça me va de refaire ça à l'item 15 »* et *« faudra juste que tu le notes pour la session qui fera l'item 15 »*.

**16. Zone de fin.** Trigger box le long du chemin, accessible après un seuil de vagues survécues (à fixer par playtest) **et** accès garanti quand `AEnemyWaveSpawner::OnAllWavesCleared` est émis (20 vagues tuées par défaut, village vide : le joueur a gagné par défaut, même sans la puissance nécessaire, `GDD.md` section 4), indicateur visuel (`GDD.md` section 2).

**19. Refonte visuelle du menu des paramètres et de l'écran de sauvegarde.** Adaptation de la maquette dark fantasy de Timéo. **Le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes) occupe toute la fenêtre.** Session dédiée, après la fusion de 5b-2, branche `feature/ui-save-menu` depuis `dev` (touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu` : pas de deux branches sur les mêmes `.uasset`). Brief complet et références : `docs/design/menu-sauvegarde/` (`BRIEF_ADAPTATION.md`). Place dans l'ordre de lecture : à proposer à Timéo (objectif de fond secondaire après la boucle principale, `CLAUDE.md` section 9).
