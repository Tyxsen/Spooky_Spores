# Spec — Vue de gestion top-down (item 13)
Item TODO : 13 Vue de gestion top-down | Branche : feature/topdown-view | Statut : brouillon révisé (défauts à valider en fin de fichier)

## Objectif
Le joueur bascule en vue de dessus sur la base, jeu en pause, **hors vague seulement** (`GDD.md` « Vue de gestion top-down »). Socle de la construction (item 14, traité à part) : cet item livre la **coquille** : entrée/sortie gardées, pause, transition caméra animée, caméra libre, marquage de la zone. Aucun bâtiment.

## Comportement
- **Touche B** (confirmée par Timéo) ouvre ; elle ferme aussi (et Échap). Écran exclusif : inventaire et paramètres ne s'ouvrent pas pendant la vue.
- **Entrée** : `TryOpenManagementView()`. Refus (faux + `OnManagementViewRefused`, sans texte ni son : décision Timéo) si `UWaveSpawnerSubsystem::IsWaveActive()`, ou sans pawn, ou sans `ABaseZone` (Warning). Sinon `OpenUI(ManagementViewId)`.
- **Critère « hors combat » partagé avec la sauvegarde** (demande de Timéo) : le corps de `USaveSlotsPanelWidget::IsWriteLocked()` devient `UWaveSpawnerSubsystem::IsWaveActive() const` (spawner enregistré ET `AEnemyWaveSpawner::IsWaveActive()`) ; le panneau le rappelle, comportement inchangé.
- **Pas de sortie forcée** : la pause gèle les timers, aucune vague ne démarre pendant la vue.
- **Entrée `ManagementView` de `UIEntries`** : `bPausesGame` vrai, `Context` = `DA_InputContext_ManagementView` (**nouveau, dédié, exclusif, bloquant, priorité 10**), `ToggleAction` = `IA_ToggleManagementView` (fermeture seule, mappée dans l'IMC du contexte) ; l'ouverture est `IA_OpenManagementView` dans `IMC_Gameplay` (`ToggleUI` ne contrôle pas la vague). Modèle : inventaire (E).
- **Contextes d'input** : l'IMC `IMC_ManagementView` porte ZQSD, molette, clic molette ; `IMC_Gameplay` est masqué (bloquant). **ZQSD n'est jamais dans `IMC_Common`.** `IMC_MouseLook` n'est pas géré par la pile (jamais retiré) : le regard reste donc actif mais Enhanced Input l'ignore en pause tant que `IA_Look`/`IA_MouseLook` n'ont pas `Trigger When Paused` (`EnhancedPlayerInput.cpp:699`) : **ne jamais le leur ajouter**. Le glisser n'utilise donc pas le regard mais sa propre action.
- **Curseur et clic molette** : `ApplyModalState(true)` (existant) donne curseur visible + `FInputModeGameAndUI` (pas `UIOnly`) + capture `CaptureDuringMouseDown` (`PlayerController.cpp:6398`). Le delta souris n'est produit que **pendant une capture** (`SceneViewport.cpp:914-933`) : clic gauche ou droit capturent aussi, donc le glisser exige un **chord** : `IA_ManagementPan` (`Mouse2D`, `Trigger When Paused`) avec `ChordAction` = `IA_ManagementPanHold` (`MiddleMouseButton`, `Trigger When Paused`), dans le même IMC. La racine de `WBP_ManagementView` doit être `HitTestInvisible`, sinon l'UI avale clic molette et molette.
- **Transition (lerp)** : le blend natif ne sert pas : en pause `UpdateCameraManager` n'est pas appelé (`LevelTick.cpp:1845`), la vue reste figée. Le contrôleur met donc `bShouldPerformFullTickWhenPaused = true` pendant la vue (membre protégé, modèle `DebugCameraController.cpp:50`) et `AManagementCamera` fait son propre blend, `bTickEvenWhenPaused` vrai, sur son `Tick(DeltaTime)` (un acteur « tick en pause » reçoit le delta du monde, `LevelTick.cpp:1784`).
- **Ordre** : *entrée* : `SetViewTarget(caméra)` **sans blend natif**, pause immédiate (existant), la caméra part de `GetActorEyesViewPoint` (pose et FOV courants) et glisse en `BlendTime` vers le point de vue de dessus (ease, rotation par quaternion). *Sortie* : dépause immédiate (existant, `SetUIOpen`), la caméra glisse en `BlendTime` vers la pose **courante** des yeux du pawn (relue à chaque tick), puis le contrôleur remet le view target au pawn (`SetViewTarget`) et détruit la caméra. Pendant ces 0,6 s de sortie le joueur a déjà la main (choix : la sortie reste une voie unique `SetUIOpen`, sans état de pause différé). Entrée tant que la caméra glisse : `MoveInput`, `PanInput`, `ZoomInput` ignorés. Réouverture pendant la sortie : la **même** caméra repart de sa pose.
- **Point de départ / cible** : XY des yeux du joueur ramenés dans l'AABB de la zone + `BoundsMargin` (joueur hors base), hauteur `StartHeight`, pitch -90, yaw 0. `Height` = Z de la caméra moins Z de l'acteur `ABaseZone` (suppose la zone posée au niveau du sol, comme le marquage).
- **Caméra libre** : `MoveInput(Axis, dt)` (ZQSD, `MoveSpeed`, dt = `FApp::GetDeltaTime()`, existe `App.h:587`), `PanInput(MouseDelta)` (déplace à l'opposé du glisser, `PanFactor` × `Height` par pixel), `ZoomInput(Axis)` (molette, hauteur dans `[MinHeight, MaxHeight]`). Position bornée à l'AABB monde de `ZoneBox` + `BoundsMargin` (XY).
- **Clic gauche** : aucun rôle (sélection/déplacement d'objets = item 14, hors périmètre).
- **Marquage de la zone** : `ABaseZone` reçoit un `UStaticMeshComponent ZoneMarker` (plan `/Engine/BasicShapes/Plane` posé par `ConstructorHelpers`, enfant de `ZoneBox`, sans collision, sans ombre, échelle = emprise de la boîte, caché par défaut) ; `SetZoneMarkerVisible(bool)`. `AManagementCamera` l'affiche au début de l'entrée et le masque au début de la sortie (aucun matériau en C++ : aplat translucide unlit posé sur `BP_BaseZone`, `MarkerHeightOffset` pour éviter le z-fighting). Pas de contour dans cet item.
- **Rendu du joueur** (vérifié : `PrimitiveSceneProxy.cpp:1582-1590`, `LocalPlayer.cpp:874`) : `OwnerNoSee`/`OnlyOwnerSee` se jugent sur le view target. Le corps (`GetMesh()`, `OwnerNoSee`) devient **visible** et les bras (`FirstPersonMesh`, `OnlyOwnerSee`) **disparaissent** : exactement le rendu voulu, sans code. À contrôler en PIE (pose figée, ombres du chemin first person).
- Existant conservé : l'ouverture annule l'usage minuté et ferme la roue (`SetUIOpen`). `WBP_ManagementView` : widget minimal.
- Choix techniques : seam protégé virtuel `ApplyManagementViewTarget(AActor*)` (pas de `PlayerCameraManager` garanti en test) ; le contrôleur crée/pilote la caméra sur `OnUIOpenChanged` (une seule voie) ; la caméra signale sa fin de sortie par un delegate natif.

## Critères d'acceptation
- [ ] `UWaveSpawnerSubsystem::IsWaveActive()` : faux sans spawner / spawner arrêté / entre deux vagues, vrai pendant une vague ; `IsWriteLocked()` rend la même valeur dans ces 4 états.
- [ ] Hors vague : `TryOpenManagementView()` vrai, `IsUIOpen` vrai, `ApplyModalState(true)` une fois, `bShouldPerformFullTickWhenPaused` vrai, une `AManagementCamera` est le view target.
- [ ] Pendant une vague, sans pawn ou sans zone : faux, vue fermée, aucune caméra, `ApplyModalState` non appelée ; pendant une vague `OnManagementViewRefused` diffusé une fois.
- [ ] Entrée : caméra initialement à la pose des yeux ; à `BlendTime/2` sa position est strictement entre départ et cible ; après `BlendTime` elle est à la cible (XY des yeux ramenés dans les bornes, hauteur `StartHeight`, pitch -90), `MoveInput` ignoré avant la fin du blend.
- [ ] Sortie (`CloseUI`, `ToggleUI` ou `HandleEscapeInput`, Échap n'ouvre pas les paramètres) : `bShouldPerformFullTickWhenPaused` faux, caméra encore view target ; après `BlendTime` sa pose égale celle des yeux courants, view target = pawn, caméra détruite.
- [ ] Réouverture pendant la sortie : même instance de caméra, une seule vivante ; fermer puis rouvrir après la fin : pas d'état résiduel.
- [ ] Pendant la vue `OpenInventoryOnTab` renvoie faux ; la caméra a `IsTickableWhenPaused()` vrai.
- [ ] Après le blend, `MoveInput((1,0), dt)` déplace de `MoveSpeed*dt` à hauteur constante ; `PanInput((10,0))` déplace de `10*PanFactor*Height` à l'opposé ; au-delà de l'AABB + marge la position est ramenée dedans.
- [ ] `ZoomInput` modifie la hauteur et la borne à `[MinHeight, MaxHeight]` aux deux extrémités.
- [ ] `ZoneMarker` est caché au `BeginPlay` ; visible à l'entrée, caché dès le début de la sortie (`IsZoneMarkerVisible()`).

## API exposée
- `UFUNCTION(BlueprintPure, Category = "Waves") bool UWaveSpawnerSubsystem::IsWaveActive() const;`
- `UFUNCTION(BlueprintCallable, Category = "UI") bool ASpooky_SporesPlayerController::TryOpenManagementView();` ; `DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnManagementViewRefused)` + `UPROPERTY(BlueprintAssignable) OnManagementViewRefused`.
- Contrôleur, `EditAnywhere`, `Category = "UI|Management"` : `FName ManagementViewId = "ManagementView"` ; `TSubclassOf<AManagementCamera> ManagementCameraClass` ; `TObjectPtr<UInputAction> OpenManagementViewAction, ManagementMoveAction, ManagementPanAction, ManagementZoomAction` (liées au `SetupInputComponent`).
- `AManagementCamera : ACameraActor` : `void MoveInput(FVector2D Axis, float DeltaSeconds); void PanInput(FVector2D MouseDelta); void ZoomInput(float Axis); void BeginEnter(const FTransform& Target); void BeginExit(); bool IsBlending() const; float GetHeight() const;` + delegate natif `OnExitFinished`.
- `ABaseZone` : `UFUNCTION(BlueprintCallable) void SetZoneMarkerVisible(bool); UFUNCTION(BlueprintPure) bool IsZoneMarkerVisible() const;`

## Valeurs réglables
Sur `AManagementCamera` : `BlendTime` 0.6 s (placeholder) · `MoveSpeed` 1500 uu/s · `PanFactor` 0.0015 · `ZoomSpeed` 400 uu/cran · `MinHeight` 1200 · `MaxHeight` 4000 · `StartHeight` 2500 · `BoundsMargin` 300. Sur `ABaseZone` : `MarkerHeightOffset` 0. (Placeholders à régler en jeu.)

## Cas limites
- **Limite connue** : `IsWaveActive` ne couvre que les ennemis de vague (pas un ennemi isolé).
- Touche B tenue pendant la fermeture : pas de réouverture (`bIgnoreAllPressedKeysUntilRelease`, existant).
- Rechargement de niveau pendant la vue : monde détruit avec la caméra, aucune action.
- Remappage : seule B a une rangée de `DA_KeyBindingCatalog` ; ZQSD, molette et clic molette non remappables (dette à noter).
- Non automatisé (test humain) : delta souris reçu pendant le clic molette, curseur qui dérive, FOV en first person, qualité du lerp, apparence du marquage.

## Périmètre de fichiers
- Créer : `Base/ManagementCamera.h/.cpp`, `Tests/ManagementViewSpec.cpp`. Assets : `IA_OpenManagementView`, `IA_ToggleManagementView`, `IA_ManagementMove`, `IA_ManagementPan`, `IA_ManagementPanHold`, `IA_ManagementZoom` (Trigger When Paused sur tous sauf l'ouverture), `IMC_ManagementView`, `DA_InputContext_ManagementView`, `WBP_ManagementView`, matériau translucide du marquage.
- Modifier : `Enemies/WaveSpawnerSubsystem.h/.cpp`, `Settings/SaveSlotsPanelWidget.cpp`, `Base/BaseZone.h/.cpp`, `Core/Controller/Spooky_SporesPlayerController.h/.cpp`, `Tests/PlayerUITestHelpers.h` (seam). Assets : `IMC_Gameplay` (B), `BP_FirstPersonPlayerController`, `BP_BaseZone` (matériau du marqueur), `DA_KeyBindingCatalog` (1 rangée).
- Points chauds : aucun `Build.cs`, `Default*.ini`, `.umap` ni `EResourceType` (`BP_BaseZone` est un asset, pas le `.umap`). Fin de branche : `TODO.md`, `documentation-technique.md` (sections 13, 15), `docs/DETTE_TECHNIQUE.md`.

## Hors périmètre
- Construction, grille, sélection/déplacement au clic gauche (item 14) ; assignation des tâches.
- Rotation de la caméra, déplacement au bord d'écran, manette, contour de zone.
- Ambiance sonore, retour visuel/sonore du refus (la touche grisée viendra avec le HUD).

## Défauts à valider (décisions de l'orchestrateur, non de Timéo)
- **Bornes** : caméra libre confinée à la zone + marge → évite de se perdre, la construction n'a lieu que dans la base → d'accord ?
- **Rotation** : pitch -90, yaw 0 (axes du monde) fixes, pas de rotation de la vue → simple pour la grille de l'item 14 → d'accord ?
- **Marquage** : visible seulement pendant la vue → pas de décor permanent dans le niveau → d'accord ?
- **Risque** : `bShouldPerformFullTickWhenPaused` fait tourner `PlayerTick` en pause ; le pawn reste gelé mais à confirmer en PIE (point de test humain).
