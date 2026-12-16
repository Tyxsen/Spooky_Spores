# Spec — Vue de gestion top-down (item 13)
Item TODO : 13 Vue de gestion top-down | Branche : feature/topdown-view | Statut : brouillon (4 questions ouvertes, défauts proposés)

## Objectif
Le joueur bascule en vue de dessus sur la base, jeu en pause, **hors vague seulement** (`GDD.md` « Vue de gestion top-down ») : socle de la construction (item 14, traité à part par Timéo). Cet item livre la **coquille** : entrée/sortie gardées, pause, caméra de dessus déplaçable, aucun bâtiment.

## Comportement
- **Entrée** : `TryOpenManagementView()` (contrôleur). Refus si une vague est active (`UWaveSpawnerSubsystem::IsWaveActive()`) ; sans spawner ou entre deux vagues : permise. Sinon `OpenUI(ManagementViewId)`.
- **Critère « hors combat » partagé** (principe de la sauvegarde, demandé par Timéo) : `IsWriteLocked()` de `USaveSlotsPanelWidget` est extrait en `UWaveSpawnerSubsystem::IsWaveActive() const` (spawner enregistré ET `AEnemyWaveSpawner::IsWaveActive()`). Le panneau le rappelle, comportement inchangé (ses Specs servent de filet).
- **Pas de sortie forcée** : la pause gèle les timers, aucune vague ne peut démarrer pendant la vue.
- **Refus** : diffuse `OnManagementViewRefused` (delegate dynamique, retour minimal) ; aucun widget ni son dans cet item (voir Q4).
- **Une entrée de `UIEntries`** `ManagementView` : `bPausesGame` vrai, `Context` = `DA_InputContext_ManagementView` (exclusif, bloquant, priorité 10), `ToggleAction` = `IA_ToggleManagementView` (**fermeture seulement** : mappée dans l'IMC du contexte, donc inactive hors vue ; l'ouverture passe par `IA_OpenManagementView`, car `ToggleUI` ne contrôle pas la vague). Modèle exact : inventaire (E).
- **Fermeture** : même touche, ou Échap (écran exclusif fermé par `HandleEscapeInput`, existant). Écran exclusif : inventaire et paramètres ne s'ouvrent pas pendant la vue.
- **Caméra** : `AManagementCamera` (`Base/`, `ACameraActor`), créée à l'ouverture par le contrôleur (`ManagementCameraClass`, `EditAnywhere`, défaut la classe C++), détruite à la fermeture. Le contrôleur garde le pawn (pas de `Possess`, évite le churn `InitializeForPlayer`) et change le **view target** (`SetViewTarget`, sans blend) ; fermeture : view target = pawn.
- **Déplacement** : `AManagementCamera::MoveInput(FVector2D Input, float DeltaSeconds)` ; le contrôleur l'appelle depuis `IA_ManagementMove` (`Trigger When Paused`) avec le temps réel (`FApp::GetDeltaTime()`, à vérifier : `GetWorld()->GetDeltaSeconds()` est inutilisable en pause). Position bornée à l'AABB de `ABaseZone` + `BoundsMargin` (via `UBaseZoneSubsystem`, sans cache) ; sans zone : non borné.
- **Zoom** : `IA_ManagementZoom` (molette), `ZoomInput(float)` borne la hauteur à `[MinHeight, MaxHeight]`. Pas de rotation, orientation fixe (Q2).
- **Clic** : aucun rôle de clic dans la vue (item 14).
- Existant conservé : l'ouverture annule l'usage minuté et ferme la roue (`SetUIOpen`). `WBP_ManagementView` : widget minimal (texte), sans C++.
- Choix techniques : seam protégé virtuel `ApplyManagementViewTarget(bool)` (le monde de test n'a pas de `PlayerCameraManager` garanti, non vérifié) ; la caméra écoute `OnUIOpenChanged` du contrôleur (une seule voie de changement d'état, quel que soit l'appelant).

## Critères d'acceptation
- [ ] `UWaveSpawnerSubsystem::IsWaveActive()` : faux sans spawner, faux spawner arrêté ou entre deux vagues, vrai pendant une vague.
- [ ] `USaveSlotsPanelWidget::IsWriteLocked()` rend la même valeur que `IsWaveActive()` dans les 4 états ci-dessus (Specs de sauvegarde existantes toujours vertes).
- [ ] Hors vague (avec ou sans spawner, entre deux vagues) : `TryOpenManagementView()` vrai, `IsUIOpen(ManagementViewId)` vrai, `ApplyModalState(true)` appelée une fois.
- [ ] Pendant une vague : `TryOpenManagementView()` faux, vue fermée, `ApplyModalState` non appelée, `OnManagementViewRefused` diffusé une fois.
- [ ] À l'ouverture, le view target est une `AManagementCamera` placée à `StartHeight` au-dessus du point de départ (Q4), pitch -90 ; à la fermeture, view target = pawn et la caméra est détruite.
- [ ] `CloseUI`, `ToggleUI` et `HandleEscapeInput` ferment la vue et restaurent le view target ; Échap n'ouvre pas les paramètres.
- [ ] Pendant la vue, `OpenInventoryOnTab` renvoie faux (écran exclusif).
- [ ] `MoveInput((1,0), dt)` déplace la caméra de `MoveSpeed*dt` dans son plan (hauteur inchangée) ; au-delà de l'AABB de la zone + marge, la position est ramenée dedans.
- [ ] `ZoomInput` modifie la hauteur et la borne à `[MinHeight, MaxHeight]` aux deux extrémités.
- [ ] Après fermeture puis réouverture : même comportement (pas d'état résiduel, une seule caméra vivante).

## API exposée
- `UFUNCTION(BlueprintPure, Category = "Waves") bool UWaveSpawnerSubsystem::IsWaveActive() const;`
- `UFUNCTION(BlueprintCallable, Category = "UI") bool ASpooky_SporesPlayerController::TryOpenManagementView();`
- `UPROPERTY(EditAnywhere, Category = "UI|Management") FName ManagementViewId = "ManagementView";` ; `TSubclassOf<AManagementCamera> ManagementCameraClass` ; `TObjectPtr<UInputAction> OpenManagementViewAction, ManagementMoveAction, ManagementZoomAction` (liées au `SetupInputComponent`, comme `OpenInventoryAction`).
- `DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnManagementViewRefused)` ; `UPROPERTY(BlueprintAssignable) FOnManagementViewRefused OnManagementViewRefused;`
- `AManagementCamera` : `UFUNCTION(BlueprintCallable) void MoveInput(FVector2D Input, float DeltaSeconds); void ZoomInput(float Axis);` `float GetHeight() const;`

## Valeurs réglables
`MoveSpeed` 1500 uu/s · `ZoomSpeed` 400 uu/cran · `MinHeight` 1200 · `MaxHeight` 4000 · `StartHeight` 2500 · `BoundsMargin` 300 (placeholders à régler en jeu), sur `AManagementCamera`.

## Cas limites
- Pas de pawn ni de `ABaseZone` à l'ouverture : refus (faux) avec `Warning`, pas de caméra sans point de départ.
- Pawn remplacé pendant la vue (rechargement) : le monde est détruit, la caméra avec lui ; aucune action.
- **Limite connue** : `IsWaveActive` ne couvre que les ennemis de vagues (pas un ennemi isolé, ni un soldat resté après la vague : `bIsWaveInProgress` tombe quand ils sont tous morts).
- Touche d'ouverture tenue au moment de la fermeture : pas de réouverture (`bIgnoreAllPressedKeysUntilRelease`, existant).
- Remappage : seule l'ouverture/fermeture a une rangée de `DA_KeyBindingCatalog` ; déplacement et zoom **non remappables** (dette à noter, choix de scope).

## Périmètre de fichiers
- Créer : `Base/ManagementCamera.h/.cpp`, `Tests/ManagementViewSpec.cpp`. Assets : `IA_OpenManagementView`, `IA_ToggleManagementView`, `IA_ManagementMove`, `IA_ManagementZoom` (Trigger When Paused sur les trois dernières), `IMC_ManagementView`, `DA_InputContext_ManagementView`, `WBP_ManagementView`.
- Modifier : `Enemies/WaveSpawnerSubsystem.h/.cpp`, `Settings/SaveSlotsPanelWidget.cpp` (délègue), `Core/Controller/Spooky_SporesPlayerController.h/.cpp`, `Tests/PlayerUITestHelpers.h` (seam). Assets : `IMC_Gameplay` (ouverture), `BP_FirstPersonPlayerController` (entrée, actions), `DA_KeyBindingCatalog` (1 rangée, 2 cibles).
- Points chauds : aucun `Build.cs`, `Default*.ini`, `.umap` ni `EResourceType`. En fin de branche (consistency-keeper) : `TODO.md`, `documentation-technique.md` (sections 13, 15), `docs/DETTE_TECHNIQUE.md`.

## Hors périmètre
- Construction, grille, aperçu vert/rouge, chemin verrouillé (item 14) ; assignation des tâches.
- Rotation de la caméra, déplacement au bord d'écran, manette.
- Ambiance sonore, retour visuel/sonore du refus (Q4).
- Sauvegarde de l'état de la vue (rien à conserver).

## Questions pour Timéo
- **Q1 touche d'entrée** : Tab (serviteurs), E, Échap, `²` et 1-9 sont pris → **`B`** (« Base »). Je ne peux pas vérifier les touches de test posées dans les Blueprints (H, G) par `grep` : à confirmer ?
- **Q2 caméra** : → déplacement ZQSD/WASD (touches du déplacement joueur), zoom molette, **pas de rotation**, vue verticale fixe (pitch -90, simple pour la grille de l'item 14). La rotation est utile aux bâtiments, pas à la caméra. D'accord ?
- **Q3 Character pendant la vue** : → il reste visible tel quel (comme repère de position) ; le mesh première personne peut être invisible de dessus. Souhaites-tu un traitement (corps entier, silhouette) ou on traite à l'item 14 ?
- **Q4 point de départ et refus** : → départ au centre de `ABaseZone` (pas au-dessus du joueur, qui peut être hors base) ; refus = delegate seulement, sans message affiché (à câbler avec le HUD). Préfères-tu un texte à l'écran dès cet item (un widget en plus) ?
- **Risque de scope** : sans item 14, la vue n'est vérifiable que par la caméra et le garde-fou ; assumé par Timéo, mais le test humain sera limité.
