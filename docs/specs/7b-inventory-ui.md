# Spec — UI de l'inventaire partagé (item 7b)
Item TODO : 7b | Branche : feature/inventory-ui | Statut : brouillon révisé (décisions de Timéo intégrées)

## Objectif
Donner au joueur une vue des 27 slots de l'inventaire partagé, un écran à onglets « inventaire » / « gestion des serviteurs » et un objet « télécommande » posé dans la cabane, qui ouvre cet écran (GDD « Inventaire partagé »). Dépend de l'item 7a (fait).
Timéo : « Ce qui concerne l'ui de l'inventaire et des onglets "inventaires" et "gestion des serviteurs" sera refait dans l'item 7b ». « pour ouvrir l'inventaire, il s'agit d'un item spécifique qui est dans la barre de raccourcis type "commande de remote" pour pouvoir y accéder à distance. Mais on peut également interagir avec depuis l'item sur la map. Cet item ne pourra jamais être détruit par les ennemis par contrario au cœur du joueur qui fait perdre la partie. »

## Décisions de Timéo
- Touche : « Je propose de garder tab à la place de J au lieu de le supprimer dans ce cas. Mais l'idée de changer d'onglet avec la souris est bien. » (J est abandonnée.)
- Pause : « en fait les deux seront en pause, c'est plus simple. »
- Retour de refus de récolte : « Non rien du tout, il y en a pas besoin, ça reste silencieux. » Le refus silencieux est un choix assumé, rien à implémenter.

## Comportement
- **Un seul écran** : entrée `Inventory` de `UIEntries` (`WBP_InventoryScreen`, `ZOrder` 11, `bPausesGame` vrai, fermée au départ), qui remplace l'entrée `ServantMenu`. `ToggleAction` = `IA_ToggleInventory` : l'asset `IA_ToggleServantMenu` **renommé** (Tab déjà assignée dans `IMC_Default`, aucune nouvelle touche). Tab ouvre et ferme. `ApplyModalState` et `FUIWidgetEntry` : **inchangés**, le contrôleur n'est pas modifié.
- **Onglets** : `UInventoryScreenWidget` (C++) porte l'onglet courant ; le BP ne fait que la mise en page (WidgetSwitcher + boutons cliqués à la souris qui appellent `SelectTab`). L'onglet courant est conservé entre deux ouvertures. Onglet serviteurs = `WBP_ServantTaskMenu` existant, **inchangé**, imbriqué.
- **Dépendances reçues** : le contrôleur n'appelle `InitializeForPlayer` que sur le widget racine, l'écran le **transmet** donc à ses deux onglets (`BindWidgetOptional`). Rien n'est cherché dans le monde.
- **Grille** : `UInventoryGridWidget` lit l'inventaire par `GetBaseInventory()` du contrôleur et se rafraîchit à chaque `OnResourceChanged` (même fermée). Les 27 slots seuls (barre de raccourcis : item 8). Un slot `Amount == 0` est vide (son `Type` est sans sens). Choix technique : événement BIE `OnInventoryRefreshRequested`, pas de logique dans le BP.
- **Télécommande** : `AInventoryRemote`, acteur sans état qui ne connaît ni l'inventaire ni les onglets. `UStaticMeshComponent` en racine (`SetRootComponent`), `IInteractable` seulement, preset `PhysicsInteractable`. `OnInteract` retrouve le `ASpooky_SporesPlayerController` du pawn interagissant et appelle `OpenUI(ScreenId)` : **`OpenUI`, pas `ToggleUI`** (E sur l'objet écran ouvert ne le ferme pas, on ferme avec Tab). Ni `IDestructible`, ni `IGrabbable`, ni `UHealthComponent` : les soldats ne ciblent que les `IDestructible`. Posée dans la cabane de `Lvl_Principal`.
- **Un écran, des déclencheurs** : l'écran appartient au contrôleur ; la télécommande posée et le futur item de barre (items 8-9) sont deux déclencheurs du même `OpenUI("Inventory")`. Aucune notion d'« item de barre » n'est modélisée ici.

## Critères d'acceptation
- [ ] Après `InitializeForPlayer`, `GetSlotCount()` de la grille = celui de l'inventaire (27) et `GetSlotAt(i)` égale le slot `i` du sous-système pour tout `i`, y compris après des ajouts.
- [ ] `OnInventoryRefreshRequested` part une fois à l'initialisation puis une fois par `OnResourceChanged` ; aucun refresh sur un ajout refusé ; deux `InitializeForPlayer` successifs (dont `Pawn = nullptr`) ne doublent pas les refresh.
- [ ] Sans inventaire (contrôleur hors monde ou d'un autre type) : `GetSlotCount()` = 0, `GetSlotAt` renvoie faux, pas de crash ; index -1 et `GetSlotCount()` renvoient faux.
- [ ] Une grille détruite (`NativeDestruct`) ne reçoit plus d'événements ; reconstruite, elle se relie.
- [ ] L'écran démarre sur `Inventory` ; `SelectTab(Servants)` émet `OnTabChanged(Servants)` une fois, un second appel identique n'émet rien.
- [ ] `InitializeForPlayer` de l'écran atteint les deux onglets : la grille reçoit l'inventaire et `GetServantSubsystem()` du menu serviteurs est non nul.
- [ ] `OnInteract` de la télécommande avec le Character d'un joueur : `IsUIOpen(ScreenId)` vrai ; un second `OnInteract` écran ouvert le laisse ouvert ; avec `nullptr` ou un acteur sans contrôleur joueur : rien ne s'ouvre, pas de crash.
- [ ] `AInventoryRemote` : `Implements<UDestructible>()` faux, pas de `UHealthComponent`, `Implements<UGrabbable>()` faux, preset `PhysicsInteractable`, `GetRootComponent()` est son mesh.

## API exposée
```cpp
// UI/InventoryGridWidget.h : UCLASS(Abstract), UUserWidget + IPlayerUIWidget
UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Inventory|UI") bool GetSlotAt(int32 Index, FInventorySlot& OutSlot) const;
UFUNCTION(BlueprintPure, Category = "Inventory|UI") int32 GetSlotCount() const;
UFUNCTION(BlueprintPure, Category = "Inventory|UI") UBaseInventorySubsystem* GetInventory() const;
UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI") void OnInventoryRefreshRequested();
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|UI") int32 SlotsPerRow = 9;

// UI/InventoryScreenWidget.h : UCLASS(Abstract), UUserWidget + IPlayerUIWidget
UENUM(BlueprintType) enum class EInventoryTab : uint8 { Inventory, Servants };
UFUNCTION(BlueprintCallable, Category = "Inventory|UI") void SelectTab(EInventoryTab Tab);
UFUNCTION(BlueprintPure, Category = "Inventory|UI") EInventoryTab GetSelectedTab() const;
UFUNCTION(BlueprintImplementableEvent, Category = "Inventory|UI") void OnTabChanged(EInventoryTab NewTab);
UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UInventoryGridWidget> InventoryTab;
UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UServantTaskMenuWidget> ServantsTab;

// Inventory/InventoryRemote.h : AInventoryRemote : AActor, IInteractable
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Remote") FName ScreenId = "Inventory";
UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Remote") TObjectPtr<UStaticMeshComponent> Mesh;
```

## Valeurs réglables
`SlotsPerRow` : 9 · `ScreenId` : `Inventory` · `ZOrder` de l'écran : 11 · touche : Tab (inchangée).

## Cas limites
- Pawn remplacé (`OnPossess`) : l'inventaire vient du contrôleur, la grille reste liée (un seul refresh par ajout).
- Inventaire modifié écran fermé (serviteurs, drops) : la grille est déjà à jour à l'ouverture.
- `OnResourceChanged` d'un type qui libère un slot : `Amount == 0` doit s'afficher vide.

## Périmètre de fichiers
- **Créer (C++)** : `UI/InventoryGridWidget.h/.cpp`, `UI/InventoryScreenWidget.h/.cpp`, `Inventory/InventoryRemote.h/.cpp`, `Tests/InventoryUISpec.cpp`. **Rien à modifier** dans le C++ existant (ni `Resources/`, ni `BaseInventorySubsystem`, ni le contrôleur). Nouveaux `UCLASS`/`UFUNCTION` : Rebuild complet, éditeur fermé.
- **Content (`bp-integration-planner` puis `bp-integrator`)** : créer `WBP_InventoryGrid`, `WBP_InventoryScreen` (imbrique `WBP_ServantTaskMenu`), `BP_InventoryRemote` ; **renommer** `IA_ToggleServantMenu` en `IA_ToggleInventory` (Content Browser, puis *Fix Up Redirectors*) ; modifier `BP_FirstPersonPlayerController` (entrée `ServantMenu` remplacée par `Inventory`).
- **Points chauds** : `Lvl_Principal.umap` (télécommande posée dans la cabane) ; `TODO.md` et `documentation-technique.md` en fin de branche (`consistency-keeper`). Pas de `EResourceType`, `Build.cs` ni `.ini`.
- **À noter en fin de branche (`TODO.md`)** : dette « pause de l'écran à rediscuter au game feeling » (l'inventaire est conçu « à distance ») ; la limite « refus silencieux, retour visuel prévu à 7b » devient un choix assumé (Timéo).

## Hors périmètre
- Usage de la télécommande depuis la barre de raccourcis, slot 9, barre de 9 slots, glisser-déposer (items 8-9) ; touche « utiliser » (conflit du clic droit, item 9).
- Déplacement, tri ou jet des piles ; infobulles ; icônes finales.
- Retour visuel d'un refus de récolte (décidé : aucun) ; noyau du joueur et défaite.
- Refonte des touches (item 9) ; sauvegarde.

## Questions à Timéo
Aucune : les trois points du cadrage sont tranchés (section « Décisions de Timéo »).
