# Spec — Construction façon city-builder (barre de construction)
Item TODO : 14 | Branche : feature/construction-bar | Statut : brouillon (2 questions ouvertes) | Livraison en 2 passes : 14a (noyau C++ sans UI) puis 14b (mode de pose, barre, entrées)

## Objectif
Dans la vue de gestion (item 13), le joueur choisit dans une barre dédiée un bâtiment préfabriqué (mur, champ...), le pose sur une grille dans `ABaseZone`, avec son coût en ressources. Les bâtiments sont destructibles : les ennemis les ciblent pendant les vagues (`GDD.md` section 1). Catalogue data-driven : un nouveau bâtiment = une entrée, sans code. Effets des bâtiments, graine rendue, `WBP_CauldronProgress` : item 15.

## Comportement
- **Catalogue** `UBuildingCatalog` (`UDataAsset`, modèle `UItemUseCatalog`) : `FBuildingEntry { Id, DisplayName, Icon, TSubclassOf<ABuilding>, Cost (TMap<EResourceType,int32>), FootprintCells (1x1 par défaut) }`. Barre séparée de la hotbar d'inventaire (un bâtiment n'est pas un objet possédé).
- **Grille** (maths pures, `BuildGrid`) : cases carrées dans le repère local de la boîte de `ABaseZone` (zone tournée respectée), origine au coin min local. Un bâtiment occupe ses cases ; rotation par quarts de tour (R), l'empreinte X/Y s'échange à 90/270. L'occupation se déduit des bâtiments enregistrés (pas d'état dupliqué).
- **Validité** d'une pose = toutes les cases : centre dans la zone (`IsPointInZone`), non verrouillée, non occupée. Case verrouillée = centre à moins de `PathLockHalfWidth` (2D) d'un `AEnemyPathSpline` (union de tous, sans ordre : `TActorIterator` OK pour une union ; calcul à l'ouverture de la vue). Raisons : `EBuildRefusal { None, OutOfZone, OnLockedPath, Occupied, NotEnoughResources }`. Aperçu vert si `None`, rouge si l'une des trois premières ; le manque de ressources ne change pas l'aperçu (slot grisé, bordure rouge, quantité manquante en rouge, bâtiment sélectionnable, pose refusée).
- **Machine à états** (`UBuildPlacementComponent`, créé au constructeur du contrôleur, tick même en pause, actif seulement pendant la vue ; le contrôleur lui transmet les entrées, aucun composant n'en appelle un autre) : *Browsing* (barre visible) → clic gauche sur un slot (widget) → *Placing* (barre masquée, bandeau « Clic gauche : poser · R : tourner · Clic droit : annuler » avec coûts, aperçu suit le curseur) → clic gauche = pose si valide → `bStayInPlacementAfterPlace` (Q1) ; clic droit = annule, barre réaffichée. Fermer la vue pendant *Placing* annule. Curseur → plan horizontal à la hauteur de `ABaseZone` (même hypothèse « sol plat » que la caméra), snappé à la grille.
- **Aperçu** : instance de `ABuilding` en mode aperçu (sans collision, sans santé, non enregistrée, non sauvegardée) avec `SetOverlayMaterial` vert/rouge (`UMeshComponent`, vérifié en 5.8).
- **Dépense** : lit `UHotbarSubsystem::GetPlayerResourceCount` (barre + inventaire), vérifie **tous** les types avant de retirer, puis `TrySpendPlayerResource` par type : atomique (types distincts, pas de contention de slots).
- **Bâtiment** `ABuilding` : `AActor` + `IDestructible` + `ISaveParticipant` dynamique (modèle `AServant`), `UHealthComponent`, mesh statique réglé par Blueprint, preset de collision `BlockAll`, `CanEverAffectNavigation(true)`. `bTouched` passe à vrai à la première baisse de santé. Mort = `Destroy()`, aucun remboursement.
- **Remboursement** (décision de Timéo) : démolition ou déplacement par le joueur d'un bâtiment non touché = coût total rendu (`TryAddPlayerResource`, sinon drop aux pieds du joueur via `AResourceDrop::SpawnDropAt`, classe `RefundDropClass`). Touché = rien rendu. Déplacement = rembourse (si non touché) puis dépense à la confirmation : net 0 si non touché ; touché, il se repaie et revient à pleine santé (Q2).
- **Gestes** (hors barre, état *Browsing*) : clic gauche sur un bâtiment = le reprendre pour le déplacer (*Placing* avec aperçu ; clic droit = il reste à sa pose d'origine) ; touche Suppr sur le bâtiment survolé = démolir (Q2).
- **Curseur** (changement du comportement livré à l'item 13) : `ApplyModalState` ne passe plus `SetHideCursorDuringCapture(true)`. Le curseur n'est masqué que pendant le clic molette : `ManagementLookHoldAction` (`IA_ManagementLookHold`, déjà dans l'IMC) `Started` → masque, `Completed`/`Canceled`/fermeture de la vue → rétablit, via une couture protégée virtuelle `ApplyCursorCaptureHide(bool)`. **Non vérifié** : le moteur lit ce réglage au début de la capture, donc le 1er instant du clic molette peut être trop tardif ; test PIE humain, repli à discuter avec Timéo si la rotation bute au bord de l'écran.
- **Zone** : `ABaseZone::RefreshMarker()` (public) refait l'échelle du marqueur d'après la boîte courante ; à appeler après tout agrandissement (contrainte héritée du 13). La grille lit la zone à chaque requête.
- **NavMesh** : `DefaultEngine.ini` n'a aucun réglage de génération ; défaut moteur = Static ; l'acteur `RecastNavMesh` de `Lvl_Principal` **non vérifié** (éditeur fermé). Avec Static, un mur posé ne modifie pas le NavMesh : un ennemi dont le chemin est coupé bute physiquement dessus. Parade minimale : `Runtime Generation = Dynamic` sur le `RecastNavMesh` du niveau (étape d'intégration, point chaud `.umap`) ; `EnemyAIController` a déjà un repli quand une cible est injoignable. À confirmer en PIE (Q3).
- **Sauvegarde** : `ABuilding` écrit `{BuildingId, Health (ratio), Touched}` (position et rotation dans l'enveloppe), `ReadSave` valide tout (ratio `[0,1]`, `Touched` booléen, `BuildingId` non vide) avant d'agir, pose des valeurs `Restored*` appliquées après `Super::BeginPlay()`. Pas de sous-système de bâtiment sauvegardé : l'occupation se reconstruit à l'enregistrement de chaque bâtiment.
- **Ennemis** : `Implements<UDestructible>` + `GetHealthComponent` non nul suffit (vérifié dans `EnemyAIController.cpp` : candidats, `EnemyTargetSubsystem` par nombre de réservations puis distance 2D). Entrée dans la vue déjà gardée par `IsWaveActive` ; aucune vague ne démarre pendant la pause (section 13).
- **Bindings** : 4 Input Actions dans l'IMC de gestion (`Trigger When Paused`) : `IA_BuildConfirm` (clic gauche), `IA_BuildCancel` (clic droit), `IA_BuildRotate` (R), `IA_BuildDemolish` (Suppr) + 4 rangées de `DA_KeyBindingCatalog`, ajoutées **après** les mappings ; jamais `²`. Le clic sur un slot est lu par le widget (`Handled`, comme l'inventaire) pour ne pas déclencher aussi la pose.

## Critères d'acceptation
- [ ] `BuildGrid` : un point monde donne la bonne case pour une zone tournée de 30° ; l'empreinte 2x1 devient 1x2 après un quart de tour.
- [ ] `CanPlace` renvoie `OutOfZone`, `OnLockedPath`, `Occupied` selon le cas ; une case à `PathLockHalfWidth - 1` du spline est refusée, à `+1` acceptée ; déplacer un bâtiment sur ses propres cases n'est pas `Occupied`.
- [ ] `TryPlace` coût 5 bois avec 3 en barre et 2 en inventaire : réussit et vide les deux ; avec bois suffisant mais pierre manquante : rien n'est dépensé, aucun acteur.
- [ ] `GetBarViews` : un slot abordable n'a aucun manque ; sinon `MissingCost` liste la quantité manquante par type et le slot reste sélectionnable ; `TryPlace` renvoie `NotEnoughResources`.
- [ ] États : sélection d'un slot = *Placing* et barre masquée ; clic gauche valide = pose ; clic droit = retour *Browsing* sans dépense ; fermeture de la vue en *Placing* annule ; reprise d'un bâtiment puis clic droit le laisse intact.
- [ ] Démolition ou déplacement d'un bâtiment non touché rend le coût total ; touché, rien ; mort par dégâts, rien et les cases sont libérées.
- [ ] `ABuilding` : `Implements<UDestructible>`, santé non nulle ; une première baisse de santé met `bTouched` à vrai.
- [ ] Aller-retour de sauvegarde (acteur recréé) : classe, pose, santé et `bTouched` restitués, cases réoccupées ; `ReadSave` refuse un ratio hors `[0,1]` sans rien modifier.
- [ ] Curseur : `LookHold` `Started` appelle `ApplyCursorCaptureHide(true)`, `Completed`/`Canceled`/fermeture appellent `false` ; un clic gauche ne l'appelle jamais ; `ApplyModalState` ne masque plus à l'ouverture.
- [ ] `RefreshMarker` après `SetBoxExtent` met l'échelle du marqueur à la nouvelle taille ; la grille accepte une case de la nouvelle étendue.

## API exposée
- `UBuildingCatalog::FindEntry(FName Id) const` ; `GetEntries() const -> const TArray<FBuildingEntry>&`.
- `UBuildingSubsystem` (`UWorldSubsystem`, `BlueprintType`) : `Configure(const UBuildingCatalog*)` ; `UFUNCTION(BlueprintPure) EBuildRefusal CanPlace(FName Id, FTransform Pose, ABuilding* Ignored = nullptr) const` ; `ABuilding* TryPlace(FName Id, FTransform Pose, EBuildRefusal& OutRefusal)` ; `bool TryRelocate(ABuilding*, FTransform)` ; `bool TryDemolish(ABuilding*)` ; `TMap<EResourceType,int32> GetMissing(const TMap<EResourceType,int32>& Cost) const` ; `TArray<FBuildingSlotView> GetBarViews() const` (logique de la barre, testable sans Slate) ; `RegisterBuilding/UnregisterBuilding` ; `OnBuildingsChanged` (delegate).
- `ABuilding` : `GetBuildingId()`, `IsTouched()`, `SetPreviewState(bool bValid)`, `IsPreview()` ; `GetHealthComponent_Implementation() const override`.
- `UBuildPlacementComponent` : `EBuildMode GetMode()`, `SelectEntry(FName)`, `HandleConfirm()`, `HandleCancel()`, `HandleRotate()`, `HandleDemolish()`, `OnModeChanged` (delegate dynamique, lu par la barre), virtuelle protégée `GetCursorRay(FVector&, FVector&)` (couture de test).
- `UBuildBarWidget` (`IPlayerUIWidget`, `UCLASS(Abstract)`) : `BlueprintImplementableEvent OnBarRefreshed(const TArray<FBuildingSlotView>&)` (rappelé à chaque `OnResourceChanged` / `OnHotbarChanged`) ; `FBuildingSlotView { Id, Name, Icon, TArray<FCostLine> (Type, Required, Owned), bAffordable }` ; clic sur un slot -> `SelectEntry`.

## Valeurs réglables
`CellSize` : 100 uu (catalogue) | `PathLockHalfWidth` : 300 uu (catalogue, provisoire) | `bStayInPlacementAfterPlace` : true (composant) | `RefundDropClass` : `BP_ResourceDrop` (composant) | `GhostValidMaterial` / `GhostInvalidMaterial` : sur le contrôleur.

## Cas limites
- Bâtiment touché puis déplacé : se repaie ; si le joueur ne peut plus payer, le déplacement est refusé et le bâtiment reste.
- Le joueur ou un serviteur se trouve sur les cases : non vérifié (pawn poussé par la collision) ; décor (arbre, rocher) sur les cases : non vérifié non plus.
- Un bâtiment détruit pendant qu'il est repris pour déplacement : n'arrive pas (jeu en pause, pas de vague).
- Inventaire plein au remboursement : le reste tombe aux pieds du joueur, jamais perdu.
- `BuildingId` d'une sauvegarde absent du catalogue : bâtiment restauré, remboursement 0 et `Warning` (jamais `Error`).

## Périmètre de fichiers
**14a (noyau)** — créer `Source/Spooky_Spores/Building/` : `BuildingCatalog.h/.cpp`, `BuildGrid.h/.cpp`, `Building.h/.cpp`, `BuildingSubsystem.h/.cpp` ; modifier `Base/BaseZone.h/.cpp` (`RefreshMarker`) ; tests `Tests/BuildGridSpec.cpp`, `BuildingSubsystemSpec.cpp`, `SaveBuildingSpec.cpp`, ajout dans `BaseZoneWorldSpec.cpp`. Aucun point chaud (`Build.cs` inchangé : `NavigationSystem`, `Slate*`, `UMG` déjà là).
**14b (mode, barre, entrées)** — créer `Building/BuildPlacementComponent.h/.cpp`, `UI/BuildBarWidget.h/.cpp`, `Tests/BuildPlacementSpec.cpp`, `BuildBarWidgetSpec.cpp` ; modifier `Core/Controller/Spooky_SporesPlayerController.h/.cpp` (composant, 5 actions, `ApplyCursorCaptureHide`), `Tests/ManagementViewSpec.cpp` (assertion de masquage du curseur), le fichier des ids de rangées de `KeyBindings/`.
**Intégration (après arrêt 2)** : `DA_BuildingCatalog`, `BP_Building_Wall` (+ champ placeholder), `WBP_BuildBar`, `WBP_ManagementView`, `BP_PlayerController` (propriétés), IA_Build*, IMC de gestion, `DA_KeyBindingCatalog` ; **points chauds** : `Lvl_Principal.umap` (RecastNavMesh Dynamic), puis `documentation-technique.md`, `TODO.md`, `docs/DETTE_TECHNIQUE.md` (`consistency-keeper`, fin de branche).

## Hors périmètre
- Effets des bâtiments, graine rendue au champ détruit, `WBP_CauldronProgress` (item 15).
- Collision avec décor, joueur et serviteurs à la pose ; agrandissement de la base par le joueur (seul `RefreshMarker` est livré).
- Sons, textes d'erreur, animations de construction, pavé de grille dessiné au sol.
- Réparation des bâtiments touchés.

## Questions ouvertes pour Timéo
- **Q1** Après une pose, tu as décrit « clic gauche pour poser, clic droit pour annuler et réafficher la barre » → mais on ne sait pas si la barre revient aussitôt après une pose → je propose de rester en *Placing* (poser plusieurs murs à la suite, comme un city-builder) tant que les ressources suffisent, puis retour à la barre quand elles manquent ; réglable (`bStayInPlacementAfterPlace`) → qu'en penses-tu ?
- **Q2** Déplacer et démolir n'ont pas de geste décidé, et le déplacement d'un bâtiment déjà touché n'est pas tranché → je propose : clic gauche sur un bâtiment (barre visible) pour le déplacer, Suppr pour démolir ; un bâtiment touché qu'on déplace se repaie (il revient à pleine santé, donc un déplacement répare au prix du coût complet) → qu'en penses-tu ?
- **Q3** Un mur doit-il bloquer physiquement les ennemis ? Sans NavMesh dynamique ils butent dessus sans le contourner → je propose `Runtime Generation = Dynamic` sur le NavMesh du niveau (les ennemis contournent, ou attaquent le mur s'ils n'ont aucun autre chemin) ; sinon les murs ne bloqueraient pas du tout → qu'en penses-tu ?
