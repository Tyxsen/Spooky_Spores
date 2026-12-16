# Spec — Vue de gestion top-down (item 13)
Item TODO : 13 Vue de gestion top-down | Branche : feature/topdown-view | Statut : brouillon révisé 2 (défauts à valider en fin de fichier)

## Objectif
Le joueur bascule en vue de dessus sur la base, jeu en pause, **hors vague seulement** (`GDD.md` « Vue de gestion top-down »). Socle de la construction (item 14, traité à part) : cet item livre la **coquille** : entrée/sortie gardées, pause, transition caméra animée, caméra libre, marquage de la zone. Aucun bâtiment.

## Comportement
- **Touche B** (confirmée par Timéo) ouvre ; elle ferme aussi (et Échap). Écran exclusif : inventaire et paramètres ne s'ouvrent pas pendant la vue.
- **Entrée** : `TryOpenManagementView()`. Refus (faux + `OnManagementViewRefused`, sans texte ni son : décision Timéo) si `UWaveSpawnerSubsystem::IsWaveActive()`, ou sans pawn, ou sans `ABaseZone` (Warning). Sinon `OpenUI(ManagementViewId)`.
- **Critère « hors combat » partagé avec la sauvegarde** (demande de Timéo) : le corps de `USaveSlotsPanelWidget::IsWriteLocked()` devient `UWaveSpawnerSubsystem::IsWaveActive() const` (spawner enregistré ET `AEnemyWaveSpawner::IsWaveActive()`) ; le panneau le rappelle, comportement inchangé.
- **Pas de sortie forcée** : la pause gèle les timers, aucune vague ne démarre pendant la vue.
- **Entrée `ManagementView` de `UIEntries`** : `bPausesGame` vrai, `Context` = `DA_InputContext_ManagementView` (**nouveau, dédié, exclusif, bloquant, priorité 10**), `ToggleAction` = `IA_ToggleManagementView` (fermeture seule, mappée dans l'IMC du contexte) ; l'ouverture est `IA_OpenManagementView` dans `IMC_Gameplay` (`ToggleUI` ne contrôle pas la vague). Modèle : inventaire (E).
- **Contextes d'input** : l'IMC `IMC_ManagementView` porte ZQSD, molette, clic molette ; `IMC_Gameplay` est masqué (bloquant). **ZQSD n'est jamais dans `IMC_Common`.** `IMC_MouseLook` n'est pas géré par la pile (jamais retiré) : le regard reste donc actif mais Enhanced Input l'ignore en pause tant que `IA_Look`/`IA_MouseLook` n'ont pas `Trigger When Paused` (`EnhancedPlayerInput.cpp:699`) : **ne jamais le leur ajouter**. La rotation n'utilise donc pas le regard mais sa propre action.
- **Curseur et clic molette** : `ApplyModalState(true)` (existant) donne curseur visible + `FInputModeGameAndUI` (pas `UIOnly`) + capture `CaptureDuringMouseDown` (`PlayerController.cpp:6398`). Le delta souris n'est produit que **pendant une capture** (`SceneViewport.cpp:914-933`) : clic gauche ou droit capturent aussi, donc la rotation exige un **chord** : `IA_ManagementLook` (`Mouse2D`, `Trigger When Paused`) avec `ChordAction` = `IA_ManagementLookHold` (`MiddleMouseButton`, `Trigger When Paused`), dans le même IMC. La racine de `WBP_ManagementView` doit être `HitTestInvisible`, sinon l'UI avale clic molette et molette.
- **Curseur masqué pendant la capture** (vérifié : `PlayerController.cpp:6411`, `SceneViewport.cpp:756-780,935-941`) : avec `SetHideCursorDuringCapture(true)`, au clic le curseur est masqué, la souris passe en mouvement haute précision, et à chaque déplacement le curseur système est remis à sa position d'origine ; le delta brut continue donc sans fin (plus de butée au bord) et le curseur réapparaît à son point de départ au relâchement. Aujourd'hui `ApplyModalState` impose `false` : il lit désormais `IsUIOpen(ManagementViewId)` pour poser `true` **dans la vue seulement** (inventaire inchangé, ses clics ne masquent pas le curseur) ; il reste l'unique point qui pose le mode d'input (l'état est déjà ouvert quand il est appelé : à vérifier par un test). Contrepartie : tout clic (gauche aussi) masque le curseur pendant son appui : à revoir pour l'item 14.
- **Transition (lerp)** : le blend natif ne sert pas : en pause `UpdateCameraManager` n'est pas appelé (`LevelTick.cpp:1845`), la vue reste figée. Le contrôleur met donc `bShouldPerformFullTickWhenPaused = true` pendant la vue (membre protégé, modèle `DebugCameraController.cpp:50`) et `AManagementCamera` fait son propre blend, `bTickEvenWhenPaused` vrai, sur son `Tick(DeltaTime)` (un acteur « tick en pause » reçoit le delta du monde, `LevelTick.cpp:1784`).
- **Ordre** : *entrée* : `SetViewTarget(caméra)` **sans blend natif**, pause immédiate (existant), la caméra part de `GetActorEyesViewPoint` (pose et FOV courants) et glisse en `BlendTime` vers le point de vue de dessus (ease, rotation par quaternion : yaw et pitch interpolés avec la position et le FOV). *Sortie* : dépause immédiate (existant, `SetUIOpen`), la caméra glisse en `BlendTime` vers la pose **courante** des yeux du pawn (relue à chaque tick), puis le contrôleur remet le view target au pawn (`SetViewTarget`) et détruit la caméra. Pendant ces 0,6 s de sortie le joueur a déjà la main (choix : la sortie reste une voie unique `SetUIOpen`, sans état de pause différé). Entrée tant que la caméra glisse : `SetMoveAxis`, `LookInput`, `ZoomInput` ignorés. Réouverture pendant la sortie : la **même** caméra repart de sa pose.
- **Point de départ / cible** : XY des yeux du joueur ramenés dans l'AABB de la zone + `BoundsMargin` (joueur hors base), hauteur `StartHeight`, pitch `StartPitch` (-60), yaw = yaw des yeux (pas de rotation brutale, ZQSD cohérent avec ce que le joueur voit). `Height` = Z de la caméra moins Z de l'acteur `ABaseZone` (suppose la zone au niveau du sol, comme le marquage).
- **Caméra libre** (rotation sur place, sans orbite) : `SetMoveAxis(Axis)` (ZQSD ; état maintenu, le contrôleur le remet à zéro sur `Completed`/`Canceled`) appliqué **par le `Tick` de la caméra** : déplacement `MoveSpeed * DeltaTime` selon le **yaw courant** (X = avant/arrière, Y = droite/gauche), projeté à plat : la hauteur ne change jamais, quel que soit le pitch ; `Axis` borné à une norme de 1. `LookInput(MouseDelta)` : yaw += X × `RotationSpeed`, pitch += Y × `RotationSpeed` (souris à droite/en haut = yaw+/pitch+, comme le regard), pitch borné à `[MinPitch, MaxPitch]`, yaw sans borne. `ZoomInput(Axis)` (molette) : hauteur dans `[MinHeight, MaxHeight]`. Position bornée à l'AABB monde de `ZoneBox` + `BoundsMargin` (XY). `SetMoveAxis`, `LookInput` et `ZoomInput` sont ignorés pendant un blend.
- **Une seule source de temps** : le `DeltaTime` du `Tick` de la caméra sert au blend et à ZQSD (le contrôleur ne passe plus `FApp::GetDeltaTime()`). Vérifié : `UWorld::Tick` multiplie `DeltaSeconds` par `GetEffectiveTimeDilation()` avant la frame de pause (`LevelTick.cpp:1594`, `RunPauseFrame`). `USpellWheelComponent` rend le time dilation avant la pause (`SetUIOpen` ferme la roue) : dans la vue le facteur vaut 1 ; sinon blend et déplacement le suivraient ensemble (cohérent).
- **Clic gauche** : aucun rôle (sélection/déplacement d'objets = item 14, hors périmètre).
- **Marquage de la zone** : `ABaseZone` reçoit un `UStaticMeshComponent ZoneMarker` (plan `/Engine/BasicShapes/Plane` posé par `ConstructorHelpers`, enfant de `ZoneBox`, sans collision, sans ombre, échelle = emprise de la boîte, caché par défaut) ; `SetZoneMarkerVisible(bool)`. `AManagementCamera` l'affiche au début de l'entrée et le masque au début de la sortie (aucun matériau en C++ : aplat translucide unlit posé sur `BP_BaseZone`, `MarkerHeightOffset` pour éviter le z-fighting). Pas de contour dans cet item.
- **Rendu du joueur** (vérifié : `PrimitiveSceneProxy.cpp:1582-1590`, `LocalPlayer.cpp:874`) : `OwnerNoSee`/`OnlyOwnerSee` se jugent sur le view target. Le corps (`GetMesh()`, `OwnerNoSee`) devient **visible** et les bras (`FirstPersonMesh`, `OnlyOwnerSee`) **disparaissent** : exactement le rendu voulu, sans code. À contrôler en PIE (pose figée, ombres du chemin first person).
- Existant conservé : l'ouverture annule l'usage minuté et ferme la roue (`SetUIOpen`). `WBP_ManagementView` : widget minimal.
- Choix techniques : seam protégé virtuel `ApplyManagementViewTarget(AActor*)` (pas de `PlayerCameraManager` garanti en test) ; le contrôleur crée/pilote la caméra sur `OnUIOpenChanged` (une seule voie) ; la caméra signale sa fin de sortie par un delegate natif.

## Critères d'acceptation
- [ ] `UWaveSpawnerSubsystem::IsWaveActive()` : faux sans spawner / spawner arrêté / entre deux vagues, vrai pendant une vague ; `IsWriteLocked()` rend la même valeur dans ces 4 états.
- [ ] Hors vague : `TryOpenManagementView()` vrai, `IsUIOpen` vrai, `ApplyModalState(true)` une fois (vue déjà ouverte à cet instant), `bShouldPerformFullTickWhenPaused` vrai, une `AManagementCamera` (`IsTickableWhenPaused()` vrai) est le view target ; `OpenInventoryOnTab` renvoie faux.
- [ ] Pendant une vague, sans pawn ou sans zone : faux, vue fermée, aucune caméra, `ApplyModalState` non appelée ; pendant une vague `OnManagementViewRefused` diffusé une fois.
- [ ] Entrée : caméra initialement à la pose des yeux ; à `BlendTime/2` sa position est strictement entre départ et cible ; après `BlendTime` elle est à la cible (XY des yeux ramenés dans les bornes, hauteur `StartHeight`, pitch `StartPitch`, **yaw = yaw des yeux**), `SetMoveAxis`/`LookInput` ignorés avant la fin du blend.
- [ ] Sortie (`CloseUI`, `ToggleUI` ou `HandleEscapeInput`, Échap n'ouvre pas les paramètres) : `bShouldPerformFullTickWhenPaused` faux, caméra encore view target ; après `BlendTime` sa pose égale celle des yeux courants, view target = pawn, caméra détruite.
- [ ] Réouverture pendant la sortie : même instance de caméra, une seule vivante ; fermer puis rouvrir après la fin : pas d'état résiduel.
- [ ] Après le blend, yaw 90° : `SetMoveAxis((1,0))` + un Tick de `dt` déplace de `MoveSpeed*dt` le long du yaw, `(0,1)` vers la droite du yaw, hauteur constante aux pitchs `MinPitch` et `MaxPitch` ; au-delà de l'AABB + marge la position est ramenée dedans.
- [ ] `LookInput((10,0))` ajoute `10*RotationSpeed` au yaw, `LookInput((0,10))` au pitch ; le pitch est borné à `MinPitch` et `MaxPitch` aux deux extrémités, le yaw n'est pas borné.
- [ ] `ZoomInput` modifie la hauteur et la borne à `[MinHeight, MaxHeight]` aux deux extrémités.
- [ ] `ZoneMarker` est caché au `BeginPlay` ; visible à l'entrée, caché dès le début de la sortie (`IsZoneMarkerVisible()`).

## API exposée
- `UFUNCTION(BlueprintPure, Category = "Waves") bool UWaveSpawnerSubsystem::IsWaveActive() const;`
- `UFUNCTION(BlueprintCallable, Category = "UI") bool ASpooky_SporesPlayerController::TryOpenManagementView();` ; `DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnManagementViewRefused)` + `UPROPERTY(BlueprintAssignable) OnManagementViewRefused`.
- Contrôleur, `EditAnywhere`, `Category = "UI|Management"` : `FName ManagementViewId = "ManagementView"` ; `TSubclassOf<AManagementCamera> ManagementCameraClass` ; `TObjectPtr<UInputAction> OpenManagementViewAction, ManagementMoveAction, ManagementLookAction, ManagementZoomAction` (liées au `SetupInputComponent`).
- `AManagementCamera : ACameraActor` : `void SetMoveAxis(FVector2D Axis); void LookInput(FVector2D MouseDelta); void ZoomInput(float Axis); void BeginEnter(const FTransform& Target); void BeginExit(); bool IsBlending() const; float GetHeight() const;` + delegate natif `OnExitFinished`.
- `ABaseZone` : `UFUNCTION(BlueprintCallable) void SetZoneMarkerVisible(bool); UFUNCTION(BlueprintPure) bool IsZoneMarkerVisible() const;`

## Valeurs réglables
Sur `AManagementCamera` : `BlendTime` 0.6 s (placeholder) · `MoveSpeed` 1500 uu/s · `RotationSpeed` 0.15 °/pixel · `StartPitch` -60 · `MinPitch` -85 · `MaxPitch` -30 · `ZoomSpeed` 400 uu/cran · `MinHeight` 1200 · `MaxHeight` 4000 · `StartHeight` 2500 · `BoundsMargin` 300. Sur `ABaseZone` : `MarkerHeightOffset` 0. (Placeholders à régler en jeu.)

## Cas limites
- **Limite connue** : `IsWaveActive` ne couvre que les ennemis de vague (pas un ennemi isolé).
- Touche B tenue pendant la fermeture : pas de réouverture (`bIgnoreAllPressedKeysUntilRelease`, existant).
- Rechargement de niveau pendant la vue : monde détruit avec la caméra, aucune action.
- Remappage : seule B a une rangée de `DA_KeyBindingCatalog` ; ZQSD, molette et clic molette non remappables (dette à noter).
- Non automatisé (test humain) : delta souris reçu pendant le clic molette, curseur masqué puis restitué au relâchement (réglage ci-dessus), joueur visible à l'arrivée à -60°, FOV en first person, qualité du lerp, apparence du marquage.

## Périmètre de fichiers
- Créer : `Base/ManagementCamera.h/.cpp`, `Tests/ManagementViewSpec.cpp`. Assets : `IA_OpenManagementView`, `IA_ToggleManagementView`, `IA_ManagementMove`, `IA_ManagementLook`, `IA_ManagementLookHold`, `IA_ManagementZoom` (Trigger When Paused sur tous sauf l'ouverture), `IMC_ManagementView`, `DA_InputContext_ManagementView`, `WBP_ManagementView`, matériau translucide du marquage.
- Modifier : `Enemies/WaveSpawnerSubsystem.h/.cpp`, `Settings/SaveSlotsPanelWidget.cpp`, `Base/BaseZone.h/.cpp`, `Core/Controller/Spooky_SporesPlayerController.h/.cpp`, `Tests/PlayerUITestHelpers.h` (seam). Assets : `IMC_Gameplay` (B), `BP_FirstPersonPlayerController`, `BP_BaseZone` (matériau du marqueur), `DA_KeyBindingCatalog` (1 rangée).
- Points chauds : aucun `Build.cs`, `Default*.ini`, `.umap` ni `EResourceType` (`BP_BaseZone` est un asset, pas le `.umap`). Fin de branche : `TODO.md`, `documentation-technique.md` (sections 13, 15), `docs/DETTE_TECHNIQUE.md`.

## Hors périmètre
- Construction, grille, sélection/déplacement au clic gauche (item 14) ; assignation des tâches.
- Orbite autour d'un point, déplacement au bord d'écran, manette, contour de zone.
- Ambiance sonore, retour visuel/sonore du refus (la touche grisée viendra avec le HUD).

## Défauts à valider (décisions de l'orchestrateur, non de Timéo)
- **Bornes** : caméra libre confinée à la zone + marge → évite de se perdre, la construction n'a lieu que dans la base → d'accord ?
- **Rotation** : rotation sur place (caméra libre type éditeur), sans orbite autour d'un point → d'accord ?
- **Pitch** : libre mais borné à [-85°, -30°], pitch d'arrivée -60° → d'accord ?
- **Yaw** : yaw d'arrivée = yaw des yeux du joueur, yaw libre sans borne → d'accord ?
- **Marquage** : visible seulement pendant la vue → pas de décor permanent dans le niveau → d'accord ?
- **Risque** : `bShouldPerformFullTickWhenPaused` fait tourner `PlayerTick` en pause ; le pawn reste gelé mais à confirmer en PIE (point de test humain).
