# Spec — Menu principal
Item TODO : hors file (demande de Timéo, rendu) | Branche : feature/main-menu | Statut : brouillon (1 question ouverte, voir fin)

## Objectif
Premier écran du jeu : trois boutons **Start Game**, **Settings**, **Quit Game**, volontairement minimal et provisoire (« à modifier à l'avenir pour le rendre mieux »). Le build rendu démarre dessus au lieu de tomber dans la cabane. Aucune dépendance de mécanique ; réutilise le menu des paramètres existant.

## Comportement
- Nouvelle carte `Lvl_MainMenu` (pas de Level Blueprint), `GameDefaultMap` pointe dessus. `Lvl_Principal` n'est **pas** modifié.
- Technique : GameMode de la carte = `BP_MainMenuGameMode` (parent `AGameModeBase`, `DefaultPawnClass` = None, `PlayerControllerClass` = `BP_MainMenuPlayerController`), posé dans les World Settings de `Lvl_MainMenu`. Pas de pawn, pas de HUD de jeu.
- Technique : `AMainMenuPlayerController` hérite d'`ASpooky_SporesPlayerController` (abstract, comme lui) pour **réutiliser tel quel** `UIEntries`, la pile de contextes et `EscapeAction`. Le BP ne remplit que `UIEntries` : `MainMenu` (`WBP_MainMenu`, `bOpenAtStart`, sans `Context`, sans pause) et `Settings` (même `WBP_SettingsMenu`, `Context` et `ZOrder` copiés de `BP_FirstPersonPlayerController`, `bPausesGame` = false, `HideWhileOpen` = [MainMenu]). `GameplayContext` reste vide (sinon E, Tab, B ouvriraient l'inventaire et la vue de gestion sans pawn) ; `EscapeAction`, `DefaultMappingContexts` et `KeyBindingCatalog` copiés du contrôleur de jeu.
- Moins coûteux : réutiliser `USettingsMenuWidget` sans le modifier. Vérifié dans `SettingsMenuWidget.cpp` : `InitializeForPlayer` n'a besoin que de la `GameInstance` (le `Pawn` est transmis aux onglets, jamais lu ; `ControlsPanel` et `SaveSlotsPanel` ignorent le paramètre). Un second menu de paramètres coûterait plus et dériverait.
- **À adapter** : `ApplyModalState(false)` du parent passe en `FInputModeGameOnly` et cache le curseur ; fermer Settings (Échap) rendrait donc un menu sans souris. `AMainMenuPlayerController` surcharge `ApplyModalState` (seam existant) : curseur toujours visible, `FInputModeGameAndUI` (jamais `UIOnly`, cf. CLAUDE.md section 8), `SetHideCursorDuringCapture(false)`, jamais de `SetPause`. Et appelle `ApplyModalState(true)` à la fin de son `BeginPlay` (le menu n'est pas une entrée `bPausesGame`, le parent ne l'appellerait pas).
- **Start Game** (décision de Timéo : « si il y a pas de sauvegardes, ça en lance une nouvelle, si il y en a, on prend la plus récente ») : `FindMostRecentSlot` ; aucun slot utilisable → `TravelToLevel(GameLevelName)` (nouvelle partie) ; sinon `USaveSubsystem::RequestLoad(Slot, NAME_None)` puis `TravelToLevel(GameLevelName)`. Le nom de niveau explicite vient de la propriété `GameLevelName` (forme courte, comme `GetCurrentLevelName`), jamais du niveau courant ; la sauvegarde est appliquée après le `BeginPlay` de `Lvl_Principal` par le mécanisme existant (`ApplyPendingLoad`).
- **« Plus récente »** = plus grand `FSaveSlotHeader::SavedAtUtc` (`ReadSlotHeader`) parmi `SaveSlotNames::GetAllInOrder()` (Auto **inclus** : l'autosave de vague est souvent la progression la plus récente, l'exclure ferait perdre du jeu ; pas `ListSlots`, qui renverrait aussi un fichier déposé à la main). Égalité : le premier de `GetAllInOrder()`. Un slot dont `ReadSlotHeader` échoue (absent, corrompu, format plus récent) est **ignoré** avec un `Warning` du contrôleur, on essaie le suivant ; tous ignorés = nouvelle partie. Limite : un slot au fichier valide mais dont un `ReadSave` refuse une section se charge partiellement (comportement existant du chargement, rapport `Refused`), sans repli possible après le voyage.
- **Settings** = `OpenUI(SettingsId)`. **Quit Game** = `UKismetSystemLibrary::QuitGame` (`EQuitPreference::Quit`, sans ignorer la plateforme).
- Échap dans le menu : ouvre Settings, puis le ferme (`HandleEscapeInput` inchangé) ; `MainMenu` reste ouvert dessous.
- **Sauvegardes dans le menu** : l'onglet Sauvegardes du `WBP_SettingsMenu` partagé n'a aucun sens ici (sauvegarder écrirait un monde vide dans un slot ; charger rechargerait `Lvl_MainMenu`). `ASpooky_SporesPlayerController` gagne `virtual bool AreSaveSlotsAvailable() const` (true) ; `AMainMenuPlayerController` renvoie false ; `USaveSlotsPanelWidget::CheckAction` refuse alors Save et Load (le panneau tient déjà un `ASpooky_SporesPlayerController`, `OwnerController`) et `bCanSave` du slot est faux.
- Widget générique titre + boutons pour l'écran de défaite : **non prévu** (la mise en page est du BP, rien de gratuit côté C++). `heart-defeat` copiera `WBP_MainMenu` au besoin.

## Critères d'acceptation
- [ ] `GameDefaultMap` (`UGameMapsSettings`) désigne `Lvl_MainMenu`, et les packages `Lvl_MainMenu` et `Lvl_Principal` existent (`FPackageName::DoesPackageExist`).
- [ ] Sans aucun slot, `StartGame()` appelle `TravelToLevel(GameLevelName)` une fois et `HasPendingLoad()` reste faux.
- [ ] Avec des slots Auto, Manual1, Manual2 de dates contrôlées (distinguables par une valeur écrite par un participant de test), `StartGame()` appelle `TravelToLevel(GameLevelName)` une fois, `HasPendingLoad()` est vrai, et `ApplyPendingLoad()` restaure la valeur du slot le plus récent (échoue si l'on ignore la sauvegarde ou prend un slot plus ancien) ; testé avec l'Auto le plus récent puis avec un manuel le plus récent.
- [ ] Si le slot le plus récent est corrompu (fichier tronqué), `StartGame()` charge le suivant ; si tous le sont, nouvelle partie sans pending load ; jamais d'`Error` émis par le contrôleur (les `Error` de `ParseSaveFile` sont attendus par le test).
- [ ] `QuitGame()` appelle `ExecuteQuit` une fois et ne voyage pas.
- [ ] Après `BeginPlay`, `IsUIOpen(MainMenu)` est vrai (`bOpenAtStart`) et `IsUIOpen(Settings)` faux ; `OpenSettings()` ouvre l'entrée Settings : `IsUIOpen(Settings)` vrai, `IsUIHidden(MainMenu)` vrai, `IsUIOpen(MainMenu)` toujours vrai ; `CloseUI(Settings)` remet `IsUIHidden(MainMenu)` à faux.
- [ ] `HandleEscapeInput` : 1er appel ouvre Settings, 2e le ferme et laisse `MainMenu` ouvert.
- [ ] Le widget initialisé avec un contrôleur : `StartGame`, `OpenSettings`, `QuitGame` du widget déclenchent chacun l'action correspondante du contrôleur, une seule ; sans contrôleur (jamais initialisé) : aucun appel, aucun crash.
- [ ] `ApplyModalState(true)` et `(false)` du contrôleur de menu laissent le curseur affiché (`bShowMouseCursor`) et ne mettent pas en pause ; le contrôleur de jeu garde son comportement (curseur masqué en `false`), pour détecter une surcharge qui fuirait dans le parent.
- [ ] Avec `AreSaveSlotsAvailable()` faux, une action Save et une action Load sur un slot existant n'appellent ni `SaveGame` (fichier du slot inchangé) ni `ExecuteLoad` ; avec la valeur par défaut (true), les deux fonctionnent comme avant.

## API exposée
```cpp
// MainMenu/MainMenuPlayerController.h — UCLASS(abstract, config="Game"), parent ASpooky_SporesPlayerController
UFUNCTION(BlueprintCallable, Category = "MainMenu") void StartGame();      // reprend la sauvegarde la plus récente, sinon nouvelle partie
UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "MainMenu") bool FindMostRecentSlot(FString& OutSlot) const; // false = aucun slot utilisable
UFUNCTION(BlueprintCallable, Category = "MainMenu") bool OpenSettings();   // = OpenUI(SettingsId), false si refusé
UFUNCTION(BlueprintCallable, Category = "MainMenu") void QuitGame();
virtual bool AreSaveSlotsAvailable() const override;                       // false
protected: virtual void TravelToLevel(FName LevelName); virtual void ExecuteQuit(); // seams de test (OpenLevel / QuitGame)
UPROPERTY(EditAnywhere, Category = "MainMenu") FName GameLevelName = TEXT("Lvl_Principal");
UPROPERTY(EditAnywhere, Category = "MainMenu") FName SettingsId = TEXT("Settings");
// MainMenu/MainMenuWidget.h — UCLASS(Abstract), UUserWidget + IPlayerUIWidget
UFUNCTION(BlueprintCallable, Category = "MainMenu") void StartGame(); void OpenSettings(); void QuitGame(); // transmettent au contrôleur
UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> StartButton, SettingsButton, QuitButton; // OnClicked câblés en C++ (NativeOnInitialized)
// Spooky_SporesPlayerController.h : UFUNCTION(BlueprintPure, Category = "UI") virtual bool AreSaveSlotsAvailable() const; // true
```
Le widget garde un `TWeakObjectPtr<AMainMenuPlayerController>` reçu par `InitializeForPlayer` (idempotent).

## Valeurs réglables
`GameLevelName` : `Lvl_Principal` | `SettingsId` : `Settings` | `ZOrder` du menu : 5, de Settings : 15 (copié du jeu) | texte et visuels des boutons : dans `WBP_MainMenu`.

## Cas limites
- Clic sur un bouton focusable : il prend le focus clavier et consomme Échap (CLAUDE.md section 8) ; les 3 boutons ont *Is Focusable* décoché (test humain).
- `WBP_SettingsMenu` n'a peut-être pas de bouton de retour : on ferme alors par Échap seulement ; à constater en PIE, pas à corriger ici.
- Fermer Settings ne doit ni dépiler un contexte absent ni toucher `MainMenu` (pas de `Context` sur lui).
- Onglet Contrôles sans `GameplayContext` : doit s'afficher (lignes du catalogue) ; si vide, limite acceptée et notée dans `docs/DETTE_TECHNIQUE.md`.
- Clic rapide sur Start Game deux fois : le 2e `RequestLoad` pose le même slot, `OpenLevel` répété est inoffensif ; aucun garde ajouté.
- `ParseSaveFile` logue lui-même un `Error` pour un fichier refusé (code existant, non modifié) : visible dans le log d'un build, sans effet pour le joueur ; un test qui crée un slot corrompu déclare l'erreur attendue.

## Périmètre de fichiers
- **Créer** : `Source/Spooky_Spores/MainMenu/MainMenuPlayerController.h/.cpp`, `MainMenuWidget.h/.cpp` ; `Tests/MainMenuSpec.cpp` (seam `CreateUIWidget` : un `CreateWidget` renvoie `nullptr` en test, sous-classe de test qui renvoie un `UMainMenuWidget` de test, `TravelToLevel`/`ExecuteQuit` enregistrés) ; Content : `Maps/Lvl_MainMenu`, `Core/Controller/BP_MainMenuPlayerController`, `Core/GameMode/BP_MainMenuGameMode`, `UI/Widgets/WBP_MainMenu`.
- **Modifier** : `Core/Controller/Spooky_SporesPlayerController.h` (`AreSaveSlotsAvailable`), `Settings/SaveSlotsPanelWidget.cpp` (`CheckAction`, `bCanSave`) et son Spec existant (cas du dernier critère).
- **Points chauds** : `Config/DefaultEngine.ini` (`GameDefaultMap` ; `EditorStartupMap` et `GlobalDefaultGameMode` inchangés) ; `documentation-technique.md` et `TODO.md` (`consistency-keeper`, fin de branche). `Lvl_Principal.umap`, `EResourceType`, `*.Build.cs` : non touchés (UMG déjà lié).

## Hors périmètre
- Bouton « retour au menu principal » depuis le jeu, choix du slot ou « Nouvelle partie » explicite depuis le menu, habillage (fond, titre, musique, animations).
- Widget générique réutilisable pour l'écran de défaite (item voisin `heart-defeat`).
- Navigation manette / clavier du menu.

## Test humain (non automatisable)
Curseur visible dès l'ouverture, 3 boutons cliquables, Start sans sauvegarde charge `Lvl_Principal` neuf, Start avec une sauvegarde (créée en jeu) la restaure (inventaire, bâtiments) avec pawn et HUD, Quit ferme le build, Settings s'ouvre et se ferme (Échap) avec curseur conservé, onglets Réglages et Contrôles utilisables, Sauvegardes inertes, build packagé démarrant sur le menu.

## Question ouverte (Timéo)
Problème : dès qu'un slot existe, Start Game le reprend toujours, et l'onglet Sauvegardes est inerte dans le menu : le joueur n'a aucun moyen de recommencer à zéro ni de supprimer un slot depuis le menu → je propose de l'accepter pour le rendu (testeur extérieur : premier lancement = nouvelle partie) et d'ajouter plus tard un bouton « Nouvelle partie » → qu'en penses-tu ?
