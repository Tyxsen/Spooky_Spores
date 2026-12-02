# Documentation technique — Spooky_Spores

Unreal Engine 5.8.3. Architecture **actuelle**, par système (pas d'historique). Règles et pièges : `CLAUDE.md`. 3C (contrôles, caméra, valeurs) : `README.md`. Intention de conception : `GDD.md`. Reste à faire : `TODO.md`.

---

## 1. Contexte

*Spooky_Spores* : bac à sable où le joueur, nécromancien dans une cabane aux abords d'une forêt et d'un village, manipule des objets (télékinésie), récolte, développe sa base et la défend contre le village voisin. Cartes : `Lvl_Principal` (par défaut), `Lvl_FirstPerson` (test).

---

## 2. Architecture globale

```
PlayerController (ASpooky_SporesPlayerController)  → possède toute l'UI (section 15)
Player (ASpooky_SporesCharacter)                    → aucun code d'UI ; lit USettingsSubsystem pour le FOV (section 16)
   ├── UInteractionComponent     → détecte ce que le joueur regarde
   ├── UGrabComponent            → manipule physiquement l'objet détecté
   ├── UStaminaComponent         → endurance (sprint)
   ├── UHealthComponent          → santé
   └── UManaComponent + USpellCastingComponent → sorts
UBaseInventorySubsystem (monde) → inventaire partagé du joueur et des serviteurs (section 4)
Objets interactifs (IGrabbable et/ou IInteractable) → Physique (Chaos) → Environnement
```

Aucun système ne connaît l'implémentation d'un autre. Quand deux composants doivent se coordonner (relâcher un objet avant d'interagir), le Character arbitre.

**Code** (`Source/Spooky_Spores/`), un dossier par domaine :
```
CollisionChannels.h   alias des canaux de collision custom
Core/        Character/ (Spooky_SporesCharacter, CameraManager), Controller/, GameMode/
Interaction/ Grabbable, Interactable, InteractionComponent, GrabComponent, PhysicsGrabbable
Narrative/   StoryTrigger
Resources/   ResourceTypes, ResourceDrop, HarvestableResource, Cauldron, FieldPlot, FieldPlotSubsystem
Inventory/   BaseInventorySubsystem (FInventorySlot, FOnResourceChanged), InventoryRemote
Movement/    StaminaComponent
Health/      HealthComponent
Spells/      ManaComponent, SpellCastingComponent
Enemies/     EnemySoldier, EnemyAIController, EnemyPathSpline, EnemyWaveSpawner, EnemyTargetSubsystem, EnemyRegistrySubsystem, Destructible
Servants/    Servant (santé, attaque), ServantAIController (errance, travail de champ, combat), ServantSubsystem, ServantTask, ServantTaskMenuWidget
Base/        BaseZone, BaseZoneSubsystem
Settings/    SettingsCatalog (FSettingDefinition, ESettingType), SettingsSubsystem, SettingsMenuWidget, SettingRowWidget (+ USettingFloatRowWidget)
UI/          PlayerUIWidget (interface IPlayerUIWidget), UIWidgetEntry (FUIWidgetEntry), InventoryScreenWidget (EInventoryTab), InventoryGridWidget
Tests/       Automation Specs (code de test du module, pas un domaine de gameplay) : un fichier par système, voir `Tests/`
```

**Content** (`Content/Spooky_Spores/`) : `Core/` (briques structurantes : Character, Controller, GameMode, Input), `Placeables/` (instances concrètes : Base, Interactables, Narrative, Destructibles, Resources, Servants), `UI/Widgets/`, `Characters/Mannequins/`, `Maps/`. Inspiré du [style guide d'Allar](https://github.com/Allar/ue5-style-guide).

![Organisation du Content Browser du projet](Documentation_Documents/Content_Browser_Organization.png)

---

## 3. Interaction et manipulation physique

| Classe | Rôle |
|---|---|
| `IGrabbable` | Objet saisissable ; `GetGrabbableComponent()` renvoie le `UPrimitiveComponent` à manipuler (`nullptr` par défaut) |
| `IInteractable` | Comportement générique sans manipulation ; `OnInteract(AActor* InteractingActor)` |
| `UInteractionComponent` | Détection (un trace par frame) |
| `UGrabComponent` | Grab, maintien, lancer via `UPhysicsHandleComponent` |
| `APhysicsGrabbable` | Objet physique concret (ex. `BP_Rock`) |

Un objet implémente l'une des interfaces, l'autre ou les deux (ségrégation des interfaces).

![Composants du character blueprint pour interagir et grab les objets](Documentation_Documents/Character_Blueprint_Components.png)

**Détection** : un unique `LineTraceSingleByObjectType` (canal `Interactable`) par frame, depuis la vraie caméra, à la plus grande des portées plutôt que deux traces (DRY, coût négligeable). Fonctions : `IsGrabbableTarget(OutComponent)` (`GrabRange` 400), `IsInteractableTarget()` (`InteractRange` 200), `IsAttackableTarget(OutTarget)` (`AttackRange` 200), `GetPlacementPoint` (section 12). Sans cible, `CurrentTargetDistance` vaut `TNumericLimits<float>::Max()` (pas 0) pour qu'une comparaison échoue naturellement ; la cible est un `TWeakObjectPtr<AActor>`.

![Debug Line du trace partant de la caméra jusqu'à l'objet détecté](Documentation_Documents/Videos/Detection_DebugLine.gif)

**Grab / Release / Launch** : `Grab()` maintient l'objet devant la caméra (`HoldDistance` 200) via `SetTargetLocationAndRotation` au tick, sans raideur ajoutée (impression de poids). `Release()` ne neutralise pas la vélocité (l'inertie de la caméra se transmet, c'est voulu). `Launch()` applique une impulsion en mode vélocité (`LaunchImpulseStrength` 1000, indépendante de la masse) dans le regard, puis relâche. Push a été fusionné dans Release. La masse reste au calcul automatique de Chaos.

**Touche E** (`DoInteractAction`) arbitre : objet tenu → le reposer ; sinon cible grabbable → saisir ; sinon interactable → `OnInteract`.

![Présentation du grab, release et launch d'un objet](Documentation_Documents/Videos/Push_Release_Launch.gif)

**Collision** : canal `Interactable` aliasé en `COLLISION_INTERACTABLE` (`CollisionChannels.h`) ; preset `PhysicsInteractable` (Query and Physics, requis pour le trace et la simulation). `ASpooky_SporesCharacter` override `GetActorEyesViewPoint()` pour renvoyer la vraie caméra (le défaut `Location + BaseEyeHeight` est faux avec un socket décalé) : tous les traces s'en servent.

---

## 4. Ressources

`EResourceType` (`Resources/ResourceTypes.h`) : `Seed`, `Wheat`, `Wood`, `Stone`, `Potion`, `Bone`, `Necrospore` (dans cet ordre). Un nouveau type s'ajoute **en fin** pour ne pas décaler les valeurs existantes ; il demande aussi une entrée dans `WBP_ResourceCounter`, et une entrée dans `StackMaxOverrides` (ci-dessous) si sa pile diffère du défaut.

**`UBaseInventorySubsystem`** (`Inventory/`, `UWorldSubsystem`, `BlueprintType`) : l'inventaire partagé de la base, un par monde, sans enregistrement (le sous-système EST l'inventaire). Le joueur et les serviteurs le lisent et le modifient « à distance » (le HUD le reçoit par `ASpooky_SporesPlayerController::GetBaseInventory`, `BlueprintPure`, `nullptr` hors monde).
- **Slots** : `TArray<FInventorySlot>` (`Type`, `Amount`) de taille fixe `SlotCount` (27 : 3 barres de 9), un slot = un type, `Amount` de 1 à la taille de pile du type (`Amount` 0 = vide). Pile : `DefaultStackMax` 64, `StackMaxOverrides` Potion 16 et Necrospore 5 (`UPROPERTY(Config)` avec défauts en C++, aucune édition d'ini ; valeurs placeholders, `TODO.md`). `Configure(...)` remplace ces réglages et vide l'inventaire (tests).
- **Ajout atomique** : `TryAddResource(Type, Amount)` remplit d'abord les piles non pleines du même type, puis les slots vides, dans l'ordre des index ; si la quantité entière ne rentre pas, rien n'est ajouté et rien n'est diffusé. `TryAddResources(TMap)` l'est sur l'ensemble des entrées (deux types peuvent se disputer le dernier slot vide) ; `CanFit(TMap)` répond sans rien changer. Montant `<= 0` refusé avec warning.
- **Dépense** : `TrySpendResource` retire sur plusieurs slots si besoin et libère les slots vidés ; refus total si le stock manque (sinon `TrySpendResource(Type, -5)` ajouterait 5). `TryRemoveFromSlot(Index, Amount, OutRemoved)` retire au plus le contenu d'un slot (prévu pour la barre de raccourcis, item 8 : faux et rien ne change si index invalide ou slot vide).
- **Lecture** : `GetResourceCount` (somme des slots du type), `GetStackMax`, `GetSlotCount`, `GetSlots`. La barre de raccourcis (4ᵉ barre de 9) sera un conteneur distinct, invisible du serviteur : seuls les 27 slots comptent aujourd'hui.
- **Délégué** : `FOnResourceChanged(Type, NewCount)` (modèle *push*), émis une fois par type touché après mise à jour complète des slots, jamais sur un échec.
- **Consommateurs** : `Resources/` (`AResourceDrop`, `AFieldPlot`, `ACauldron`), `Servants/` et `UI/` (`UInventoryGridWidget`, qui lit les slots) utilisent directement la classe, sans interface (une seule implémentation).

**`AHarvestableResource`** (`IInteractable`) : coupe sa collision, fait apparaître ses drops (`TArray<FResourceDropEntry>`, position aléatoire dans `DropSpawnRadius`), se détruit. S'il porte un `UHealthComponent`, la récolte au E est désactivée et le nœud se récolte à sa mort (`OnDeath`) : `BP_Harvestable_Wood` et `_Stone` le portent, `_Plant` non. Aucun code pour décider qu'un nœud est « vivant ».

**Tests de l'inventaire** : `BaseInventorySpec` (34 `It` : défauts et capacité, ajouts atomiques, dépenses et libération de slots, diffusion `OnResourceChanged`, `TryRemoveFromSlot`, ordre des slots et `Configure`, rendement et récolte du champ, récolte serviteur faute de place, drops refusés puis ramassés au contact, un pawn non joueur ne ramasse jamais, chaudron) ; `UInventoryTestListener` dans `InventoryTestListener.h` (écouteur d'un delegate dynamique, qui retient aussi l'état de l'inventaire au moment de la diffusion ; `UCLASS` compilée dans toutes les configurations, comme `UServantTaskTestListener`) ; 2 tests de `GetBaseInventory` dans `PlayerUIControllerSpec` (section 15). Les Specs du champ, du serviteur et des drops (`FieldPlotSpec`, `ServantHarvestWorldSpec`, `ServantReplantWorldSpec`, `ServantWakeWalkWorldSpec`, `ResourceDropLifetimeSpec`) lisent désormais l'inventaire du monde. Non automatisé (HUD à l'écran, overlap réel, pose réelle) : `TODO.md`, dette.

**Spawn différé** : `AResourceDrop::SpawnDrops` (statique, partagée par nœuds, champs et butin ennemi) utilise `SpawnActorDeferred` → `InitializeDrop(Type, Amount)` → `FinishSpawning`, car `SpawnActor` exécute `BeginPlay` et les overlaps avant de rendre la main (un drop était ramassé avant d'avoir ses données). `FResourceDropEntry` vit dans `ResourceTypes.h` (évite un include circulaire).

**`AResourceDrop`** : preset `ResourceDrop` (les drops s'ignorent entre eux). `BeginPlay` : saut initial (`VRandCone`, vélocité), puis `PickupDelay` pendant lequel les overlaps sont ignorés. Atterrissage (normale `Z >= MinGroundNormalZ` 0.7) : physique coupée, yaw conservé, position recalée via les `Bounds` du mesh (fonctionne sur pente). `TryCollect` renvoie un `bool` et n'accepte que le pawn d'un joueur (`IsPlayerControlled()` : ni un ennemi ni un serviteur) ; `bIsCollecting` (`TGuardValue`) empêche le double ramassage et la réentrée par le délégué de son propre crédit. Le crédit est atomique (`TryAddResource`) : si tout le drop ne rentre pas, il reste au sol sans crédit, et le joueur est mémorisé (`WaitingPawn`, faible) : tant qu'il chevauche le drop (`OnMeshEndOverlap` l'oublie à la sortie), chaque `OnResourceChanged` relance le ramassage, sans polling (abonnement levé par `StopWaitingForRoom`, aussi à l'`EndPlay`).
- **Durée de vie** : `DropLifetime` (300 s, `Resources|Lifetime`), appliquée par `SetLifeSpan` en fin de `BeginPlay`. `<= 0` : le drop ne disparaît jamais. L'expiration est un `Destroy` silencieux, sans crédit. Un ramassage avant l'expiration détruit le drop, ce qui annule le timer du moteur. Valable pour tous les chemins de `SpawnDrops` (nœuds, champs au joueur, butin ennemi) ; le serviteur ne fait apparaître aucun drop (section 6) ; un drop non ramassé expire à la fin de sa durée de vie. Les drops du joueur restent des drops au sol (Timéo : « Oui quand c'est le joueur je veux des drops quand même. »).

**UI** : `WBP_ResourceEntry` (une ressource, filtrée par `Equal (Enum)`) reçoit le `UBaseInventorySubsystem` (variable `Counter`, `InitializeEntry`) et s'abonne à `OnResourceChanged`. `WBP_ResourceCounter`, `WBP_StaminaBar` et `WBP_CauldronProgress` implémentent `IPlayerUIWidget` (`Initialize For Player`) : ils reçoivent leurs dépendances au lieu de les chercher dans le monde. `WBP_ResourceCounter` lit l'inventaire par `GetBaseInventory` sur le contrôleur reçu (il n'utilise plus le Pawn : l'inventaire survit au pawn) ; `WBP_StaminaBar` extrait son composant du Pawn ; le chaudron fait un `GetActorOfClass`, voir `TODO.md`. Voir section 15. L'UI de l'inventaire lui-même (grille des slots, écran à onglets, télécommande) : section 15.

---

## 5. Sprint et endurance

`UStaminaComponent` : l'endurance, indépendante de la vitesse (le Character arbitre). `TryStartSprint()` refuse si `CurrentStamina <= 0` ; le tick décrémente en sprint et régénère après `RegenDelay` (4 s). Le délégué `FOnSprintStateChanged` signale aussi l'arrêt **forcé** par épuisement.

La vitesse (`MaxWalkSpeed`) n'est modifiée qu'à un endroit, `HandleSprintStateChanged` (lié au délégué) : arrêt volontaire ou forcé, même chemin. Push pour l'état (discret), pull pour l'affichage : `WBP_StaminaBar` lit `GetStaminaRatio()` dans son `Event Tick` (un délégué par frame ne ferait que déplacer le tick).

---

## 6. Champs et chaudron

**`AFieldPlot`** (`IInteractable`, réutilisable) : états `Empty` → `Growing` → `Grown` pilotés par `OnInteract` (une touche contextuelle). Planter : `TryPlant(UBaseInventorySubsystem*)`, partagée par `OnInteract` (joueur, inventaire du monde) et le contrôleur du serviteur : `TrySpendResource(SeedCost)` puis un `SetTimer` unique de `GrowthDuration` (pas de tick : une échéance, pas une valeur continue) ; renvoie faux sans toucher état ni inventaire si le champ n'est pas `Empty`, si l'inventaire est nul ou si le stock manque. `IsReadyToPlant()` (vrai si `Empty`) et `GetSeedCost()` (pures) servent aux consommateurs. Deux chemins de récolte, un seul calcul des gains (`GetHarvestYield() const` : `Amount * SpawnCount` par type, d'après `HarvestDrops`, **entrées sans `DropClass` comprises**, lisible avant de récolter) : le joueur (`OnInteract`) fait apparaître les drops au sol (graines + `Wheat`) pour les entrées avec `DropClass`, et crédite directement celles sans `DropClass` ; ces dernières sont vérifiées (`CanFit`) avant tout drop ou changement d'état : si elles ne rentrent pas, la récolte est refusée, le champ reste `Grown`, rien n'est perdu. Le serviteur (`TryHarvestYield(OutYield)`, C++ seulement) reçoit les gains sans aucun drop, l'appelant décide où ils vont. Les deux remettent le champ à `Empty`. `IsReadyToHarvest()` (pure) est vrai si et seulement si l'état est `Grown`. `SetState` est le seul écrivain de `CurrentState` et notifie `UFieldPlotSubsystem::NotifyFieldChanged` à chaque changement (plantation, fin de croissance, récolte). `BeginPlay`/`EndPlay` enregistrent le champ auprès de `UFieldPlotSubsystem` (section 12). Piège : un `BP_FieldPlot` qui redéfinit `Event BeginPlay` ou `Event EndPlay` doit appeler le parent, sinon le champ ne s'enregistre pas (échec silencieux : aucun serviteur ne le voit).

**`ACauldron`** (`IInteractable`, réutilisable) : états `Idle` → `Brewing` → `Ready`, un seul point d'entrée `OnInteract`.
- **Recettes = données** : `TArray<FCauldronRecipe> Recipes` éditable (ingrédients `TMap<EResourceType,int32>`, `OutputType`, `OutputAmount`, `BrewDuration`). Ajouter une recette ne demande aucun C++.
- **Idle** : `FindFirstAffordableRecipe` prend la **première recette payable** dans l'ordre du tableau (simple, prévisible ; risque de lancer une recette non voulue tant qu'il n'y a pas d'UI de sélection). `CanAfford` (lit `GetResourceCount` de l'inventaire partagé du monde, pas du joueur qui interagit) puis dépense en deux passes (jamais de consommation partielle). Lance un `FTimerHandle`.
- **Brewing** : aucune action. **Ready** : `CollectOutput` crédite le résultat (`TryAddResource`, atomique) et revient à `Idle` ; si la sortie ne rentre pas, le chaudron **reste `Ready`**, rien n'est perdu (retour possible quand de la place se libère).
- `ActiveRecipeIndex` (`INDEX_NONE` si vide) mémorise la recette choisie : un pointeur dans le `TArray` pourrait être invalidé, une copie dupliquerait la donnée. Lectures protégées par `IsValidIndex`.
- **Garde-fous** : recette sans ingrédient ignorée (sinon résultat gratuit) ; `BrewDuration` nulle termine immédiatement (un `SetTimer` de durée 0 ne se déclenche jamais).
- `GetBrewProgress()` (pure) calcule un ratio depuis `GetTimeSeconds() - BrewStartTime` ; `WBP_CauldronProgress` l'interroge au tick (pull).
- **La sortie est créditée directement** dans l'inventaire partagé, sans drop physique.

**Recettes actuelles** : 1. 3 Bois + 1 Pierre + 2 Blé → 1 Potion. 2. Os + 1 Potion → 1 Necrospore (objet de résurrection, section 12).

**Debug** (par instance via `bShowDebug`) : sphère colorée selon l'état (gris/rouge/vert, aussi sur `AFieldPlot`) ; le chaudron affiche en plus recette et avancement (`DrawDebugString` durée `0`, `-1` s'accumulerait à chaque tick).

---

## 7. Narration

`AStoryTrigger` : `UBoxComponent` (preset `Trigger`), `StoryText` (`FText`) par instance, garde `bTriggerOnce`, `BlueprintImplementableEvent OnStoryTriggered()` : le C++ déclenche, le Blueprint décide. `BP_StoryTrigger_Entrance` (porte de la cabane) affiche `WBP_StoryText` (`ShowText(Message)` en Custom Event, car il utilise un `Delay`).

![Début d'un texte de narration](Documentation_Documents/Narrative_Text.png)

---

## 8. Chaos (fracture)

`GC_Mushroom` : Geometry Collection (Fracture Mode, Uniform Voronoi). `Damage Threshold` `5000 / 500 / 50` par niveau de hiérarchie (abaissé pour des impacts réalistes), `Enable Damage From Collision` activé. Il se fracture sous la chute ou sous un objet lancé par `Launch()`.

![Présentation du mode fracture sur des champignons](Documentation_Documents/Videos/Mushroom_Fracture.gif)

---

## 9. Santé et sorts

**`UHealthComponent`** : générique, s'abonne à `OnTakeAnyDamage` du propriétaire (déclenché par tout `ApplyDamage`). Délégués `OnHealthChanged` et `OnDeath` (une fois, à 0). Porté par le joueur, les nœuds destructibles, `AEnemySoldier` et `AServant` (`MaxHealth` 100 sur `BP_Servant`, placeholder).

**`UManaComponent`** : comme l'endurance, mais sans délai de recharge (la mana doit rester disponible). `TrySpendMana(Cost)` échoue sans effet de bord.

**`USpellCastingComponent`** : point d'entrée du clic gauche (`IA_CastSpell`) = lancer le sort équipé (aujourd'hui un seul : le coup de bâton). `TryCastSpell()` vérifie la mana, puis deux timers : `HitDelay` (0.2 s) → `ResolveHit()`, `SwingCooldown` (0.5 s) → `EndSwing()` (lève `bIsSwinging`, anti-spam). `ResolveHit()` réutilise `IsAttackableTarget` (pas de nouveau trace) puis `ApplyDamage` : aucun couplage direct avec la santé de la cible. **Hitscan** : un futur sort à distance passera par un projectile sans changer mana, dégâts ni santé. Le coût en mana du coup de bâton est `0` **par la donnée** (`SpellManaCost` : 20 par défaut dans le C++, réglé à 0 sur l'instance), pas par une branche de code.

---

## 10. Environnement

`Lvl_Principal` (`EditorStartupMap` / `GameDefaultMap`, `Config/DefaultEngine.ini`) : un **Landscape** en colline, cabane au sommet (vue dégagée sur le chemin du village, cf. *An Architectural Approach to Level Design*, C. Totten). Cabane en géométrie directe dans le niveau (unique), fenêtre, lumière intérieure. `BP_Fences` délimite le territoire (la zone de base l’englobe sans en dépendre, section 13). Placés : `BP_StoryTrigger_Entrance`, `BP_Cauldron`, plusieurs `BP_FieldPlot`, `BP_Rock`, trois `GC_Mushroom`. Scène volontairement sombre (Post Process, Exposure Compensation négative, Directional Light faible).

**Foliage Mode avec type Actor** (pas Static Mesh) pour disperser `BP_Harvestable_*` : nécessaire pour garder la logique par instance ; aucun gain de performance (chaque exemplaire reste un acteur), seul le confort de placement compte.

---

## 11. Ennemi (soldat)

`Enemies/` : `IDestructible` (expose le `UHealthComponent` d'une cible), `AEnemySoldier`, `AEnemyAIController`, `AEnemyPathSpline` (wrapper de `USplineComponent`), `AEnemyWaveSpawner`, `UEnemyTargetSubsystem` (réservations de cibles), `UEnemyRegistrySubsystem` (registre des soldats). Machine à deux états dans le `Tick` du contrôleur (`EEnemyState`) :
- **`Transit`** : suit la spline via un accumulateur `DistanceAlongSpline` (`MoveSpeed`) en visant un point en avance (`LookAheadDistance`, évite les à-coups). Passe en `Engage` au bout de la spline.
- **`Engage`** : `ChooseTarget` retient, parmi les acteurs implémentant `IDestructible` dont le `UHealthComponent` n'est pas mort (destructibles de la base **et** serviteurs : `AServant` implémente `IDestructible`), ceux dont l'origine est dans `ABaseZone` (via `UBaseZoneSubsystem`, recherché à chaque choix, jamais mis en cache) et qui ne sont pas exclus (voir ci-dessous), puis laisse `UEnemyTargetSubsystem::PickTarget` trancher. La cible est rechoisie dès qu'elle est morte ou détruite (le timer d'attaque est alors coupé). Le soldat se déplace (`MoveToLocation`) tant que la distance dépasse `AttackRange`, sinon attaque toutes les `AttackInterval`. Sans zone enregistrée ou sans destructible vivant dans la zone : le soldat reste immobile et un `UE_LOG(Error)` est émis une seule fois par soldat (aucun repli).

**Déplacement** : `Transit` reste en `AddMovementInput` le long de la spline (aucun NavMesh). `Engage` passe en `MoveToLocation` : `RequestMoveToTarget` (virtuelle protégée) projette d'abord la position de la cible sur le NavMesh avec une boîte explicite `TargetProjectionExtent` (300, 300, 750 ; `Default Query Extent` ne suffit pas près d'un obstacle, `CLAUDE.md` section 8), puis appelle `MoveToLocation` avec `bStopOnOverlap` (le rayon de capsule est ajouté par le moteur) et `ApproachAcceptanceRadius` (50), sans seconde projection. L'arrivée n'est pas celle du moteur : le `Tick` teste la portée en 2D (`IsInAttackRange`, voir plus bas) et coupe le déplacement (`StopMovement`) dès que le soldat est à portée. Si le soldat se retrouve hors de portée sans déplacement en cours (poussé par un autre), le `Tick` renvoie une demande vers la même cible, sans changer de cible ni de réservation. Un échec de déplacement (projection impossible, demande refusée, fin `Blocked`, ou fin hors de portée) exclut la cible pendant `UnreachableRetryDelay` (3 s) pour ce soldat (`ExcludedTargets`, heure du monde) et libère sa réservation ; le `Tick` suivant en choisit une autre. Jamais de repli en ligne droite : si toutes les cibles vivantes sont exclues, le soldat attend que les exclusions expirent et un `UE_LOG(Error)` distinct (une fois par soldat) est émis. `OnMoveCompleted` peut être appelé de façon synchrone par `MoveToLocation` : l'état (cible, réservation, drapeau `bIsMovingToTarget` « déplacement en cours ») est écrit avant l'appel, et `OnMoveCompleted` ignore toute fin tant que ce drapeau est faux. `AEnemySoldier` pose `bUseAccelerationForPaths = true` : sans cela l'Animation Blueprint ne voit aucune accélération et le soldat glisse sans cycle de marche. `bUseControllerRotationYaw` désactivé et `bOrientRotationToMovement` activé. Valeurs par défaut (`TargetProjectionExtent`, `UnreachableRetryDelay`, `ApproachAcceptanceRadius`) validées en PIE par Timéo.

**Cible mobile (un serviteur)** : une cible `APawn` bouge, une cible fixe non. Le suivi est limité à une demande de déplacement par `RepathInterval` (1 s, `LastMoveRequestTime`) : pendant un déplacement en cours, le `Tick` l'interrompt (`StopMovement`, drapeau `bIsMovingToTarget` baissé avant) puis le relance vers la même cible ; sans déplacement en cours, la nouvelle demande attend aussi l'intervalle (pas de demande à chaque tick). Un choix de cible neuve remet le compteur à zéro (demande immédiate). Une fin `Success` hors de portée sur un pawn n'est pas « inatteignable » (la cible a bougé : le `Tick` relance) ; sur une cible fixe elle l'est toujours ; un échec exclut la cible dans les deux cas.

**`UEnemyRegistrySubsystem`** : `UWorldSubsystem`, C++ seul. `AEnemySoldier::BeginPlay` enregistre, `EndPlay` retire (doublons et inconnus ignorés, `TWeakObjectPtr`, table non `UPROPERTY`). `GetLivingEnemies()` renvoie les soldats valides et non morts (`AEnemySoldier::IsDead`) : un soldat mort peut rester inscrit jusqu'à son `EndPlay`. Consommateur : le combat des serviteurs (section 12), qui évite ainsi un `TActorIterator`.

**Réservations (`UEnemyTargetSubsystem`)** : sous-système de monde, C++ seul. Une réservation (claim) par contrôleur de soldat, posée au choix de la cible (`SetClaim`, remplace la précédente). Règle de `PickTarget` : la cible qui a le moins de réservations gagne (une libre l'emporte donc toujours sur une occupée), à égalité la plus proche en 2D (`DistSquared2D`) ; la réservation du soldat qui choisit n'est pas comptée. « Tous réservés » est normal (le soldat rejoint la moins occupée, pas d'erreur), distinct de « aucun destructible vivant » (erreur). Libérations (`ReleaseClaim`) : changement de cible, cible morte ou détruite, cible inatteignable, `OnUnPossess` et `EndPlay` du contrôleur. Les pointeurs sont faibles (`TWeakObjectPtr`, table non `UPROPERTY`) : un soldat ou une cible détruits ne laissent aucune entrée comptée. `GetClaimCount` expose le compte (tests).

**Coup d'attaque** : `HandleAttackTimer` n'applique le coup (`AEnemySoldier::Attack`) que si le soldat est à portée au moment du coup ; hors de portée, le coup est sauté, le timer continue et les coups reprennent au retour à portée.

**Distance d'attaque** : `GetClosestPointOnCollision` (surface réelle de la cible) moins `GetScaledCapsuleRadius()`, en 2D (`Size2D`), comme le moteur mesure l'arrivée.

**Spline** : `PathSplineActor` (`EditInstanceOnly` sur un soldat posé à la main), lue dans `OnPossess` (remplace une recherche `TActorIterator`, fragile). Un soldat spawné la reçoit par `AEnemySoldier::SetPathSplineActor` (C++ seul), appelé entre `SpawnActorDeferred` et `FinishSpawning` : sans cela `OnPossess` (`AutoPossessAI`) la lirait vide.

**Mort** : `OnDeath` → `HandleDeath` → `AResourceDrop::SpawnDrops` (os, `EResourceType::Bone`), puis `Destroy()`.

**`AEnemyWaveSpawner`** (acteur placé, un par niveau, `BP_EnemyWaveSpawner` dans `Lvl_Principal`) :
- `Waves` : tableau de `FEnemyWaveEntry` (`EnemyClass`, `Count`), 20 entrées par défaut (placeholder de 3 soldats chacune) ; `PathSplineActor` (`EditInstanceOnly`) : les soldats apparaissent au point 0, orientés selon la tangente (pitch et roll à 0).
- Chaque soldat est créé en spawn différé (spline assignée avant `FinishSpawning`), un toutes les `SpawnStagger` (1,5 s ; le premier au démarrage de la vague).
- Suivi par `OnDestroyed` de chaque soldat spawné (mort ou destruction quelconque) ; les soldats posés à la main ne comptent pas.
- **Le chrono `WaveInterval` (180 s, placeholder) démarre quand tous les soldats de la vague sont morts et tous spawnés**, pas à intervalle fixe.
- `StartWaves()` lance la vague 0 tout de suite (ignoré si une séquence tourne ; erreur loguée et rien lancé si spline nulle ou `Waves` vide). `bAutoStart` (faux par défaut) arme un timer `FirstWaveDelay` (180 s, non validé) dans `BeginPlay`. `StopWaves()` annule les timers et délie les soldats vivants (ils restent en jeu) ; aucun événement après.
- Delegates : `OnWaveStarted(WaveIndex)`, `OnWaveCleared(WaveIndex)`, `OnAllWavesCleared` (après `OnWaveCleared` de la dernière vague : la séquence s'arrête, c'est la victoire par défaut du GDD, pas encore consommée). `GetWaveIndex()` : indice 0-based, -1 avant la première vague.
- Une entrée sans `EnemyClass` (erreur loguée) ou avec `Count <= 0` donne une vague vide qui se termine aussitôt ; la séquence continue.
- Pas de sous-système : aucun consommateur à servir. Aujourd'hui seule la touche de test `StartWaves` de `BP_FirstPersonCharacter` le déclenche (à supprimer, `TODO.md`).
- Tests : `EnemyWaveSpawnerSpec` (spawn, cadence, fin de vague, dernière vague, démarrage, arrêt, erreurs de configuration), `EnemyTargetingWorldSpec` (choix de cible dans la zone, retargeting, absence de cible) et `EnemyTargetReservationSpec` (registre et règle de `PickTarget`, choix avec réservations, libérations, demandes de déplacement, cible inatteignable, coups sautés hors de portée, défauts du soldat, suivi d'une cible serviteur mobile et throttle de repath) et `EnemyRegistrySpec` (`GetLivingEnemies`, enregistrement). Le déplacement réel n'est pas automatisable (pas de NavMesh dans les mondes de test) : la couture est `RequestMoveToTarget` (virtuelle protégée), remplacée dans `EnemyTestActors.h` par `ATestEnemyAIController` (enregistre les demandes, résultat configurable) et `ATestSyncBlockedEnemyAIController` (fin `Blocked` signalée de façon synchrone), portés par `ATestSeamEnemySoldier` et `ATestSyncBlockedEnemySoldier`. Le déplacement lui-même est testé à la main en PIE.

---

## 12. Serviteurs : pose, errance, affectation et travail de champ

`Servants/` : `AServant` (Character), `AServantAIController` (errance, travail de champ, combat), `UServantSubsystem` (tâches) et `UServantTaskMenuWidget` (menu) ; pas de classe commune avec `AEnemySoldier` (rôles différents, une seule implémentation ne justifie pas d'abstraction).

**Pose (touche L, `DoPlaceServant`)**, dans cet ordre : 1. `UInteractionComponent::GetPlacementPoint` (point au sol devant le joueur) ; 2. `TrySpendResource(Necrospore, 1)` sur `UBaseInventorySubsystem` (refus à 0) ; 3. spawn de `ServantClass` (`BP_Servant`). Une pose impossible ne coûte donc jamais de Necrospore.

- **Trace dédié, à la demande** : `LineTraceSingleByChannel` sur `ECC_Visibility` (le trace de détection ne voit pas le sol), uniquement à l'appui de la touche.
- **Surface** : refusée si rien dans `PlacementRange` (300) ou si la normale `Z < MinPlacementNormalZ` (0.7, soit la pente marchable par défaut, ~45°). Même règle que `MinGroundNormalZ` des drops. Limite connue : le dessus plat d'une pierre est accepté.
- **Position** : point remonté de la demi-hauteur de capsule (lue sur le CDO de `ServantClass`), serviteur tourné vers le joueur.
- **Spawn garanti** : `AdjustIfPossibleButAlwaysSpawn` (pas de remboursement à prévoir) ; un échec est tracé dans `LogSpooky_Spores`.
- **Stock** : la Necrospore est une ressource de l'inventaire partagé (pile de 5) ; `DoPlaceServant` lit le sous-système du monde, pas un composant du Character.

**Errance (`AServantAIController`)** : pas de `Tick`, pas de Behavior Tree. Un timer de décision et `OnMoveCompleted` (seul endroit qui planifie la suite d'un déplacement) pilotent le serviteur. **Règle d'errance (Timéo)** : l'assignation d'une tâche ne retire pas l'errance, qui reste l'état de fond ; le serviteur ne la quitte que s'il y a quelque chose à faire (champ à gérer, ennemi à tuer) et y revient quand il n'y a plus rien, même assigné. « Alors en soit l'assignation des tâches ne doit pas rééllement enlever l'état d'errance, il l'enlève seulement si il y a des fieldPlot à gérer dans la base ou si il y a des ennemis à tuer. Dans le cas où il y a plus de champ ou plus d'ennemis, le serviteur se remet dans un êtat d'errance même en étant assigné, dans l'attente de nouvelles choses à faire. »
- **Décision** (`MakeDecision`, règle pure `DecideNextAction`, `EServantWanderAction`) : `Wait` (pas de zone ou zone invalide, nouvel essai après `RetryDelay`), `Wander` (dans la zone : point tiré, projeté sur le NavMesh, pause de `MinWanderPause` à `MaxWanderPause` après l'arrivée), `Return` (hors zone : `MoveToLocation` vers un point de la zone), `Teleport`. La zone est relue via `UBaseZoneSubsystem` à chaque décision, sans cache.
- **Point de destination** : `GetRandomPointInZone` puis `ProjectPointToNavigation` (extension verticale = `GetZoneExtent().Z` + `ProjectionVerticalMargin`), au plus `MaxProjectionAttempts` essais ; un point projeté hors zone compte comme un échec.
- **Retour et téléportation** : tout retour raté (pas de point, `Failed`, `Aborted`, `Blocked`, arrêt sur le bord) incrémente `FailedReturnAttempts` ; un retour réussi le remet à 0. À `MaxFailedReturnAttempts` (3), `TeleportTo` dans la zone (le serviteur n'est ni laissé dehors ni la pose bloquée) ; un échec de téléportation est tracé.
- **Démarrage et arrêt** : `StartWandering` (remet le compteur à 0, sans effet si déjà en errance) et `StopWandering` (coupe le scan d'ennemis, libère la réservation de champ, coupe le combat et oublie l'ennemi inatteignable, arrête le déplacement, efface le timer ; un `OnMoveCompleted` tardif est ignoré). `StartWandering` arme aussi le timer de scan d'ennemis (voir Combat). `StartWandering` est lancé par `OnPossess`, `StopWandering` par `OnUnPossess` seulement. L'assignation d'une tâche n'appelle ni l'un ni l'autre : le contrôleur s'abonne à `OnAssignmentsChanged` (voir Récolte).
- **Possession** : `AutoPossessAI = PlacedInWorldOrSpawned` (le défaut `PlacedInWorld` ne possède pas un serviteur spawné par la pose).
- **Vitesse** : `WanderWalkSpeed` (275, sur le contrôleur) est appliquée à `MaxWalkSpeed` par `StartWandering`, errance et retour compris : la vitesse appartient au comportement, pas au défaut d'`AServant`.
- **Animation et rotation** : `bUseAccelerationForPaths = true` sur `AServant` (l'`ABP_Unarmed` calcule `Should Move` depuis `GetCurrentAcceleration` ; sans cela il glissait sans cycle de marche). `bUseControllerRotationYaw` désactivé, `bOrientRotationToMovement` activé.
- **Dépendances** : module `NavigationSystem` dans `Spooky_Spores.Build.cs`. `AcceptanceRadius` (50) n'inclut pas le rayon de capsule (`bStopOnOverlap` l'ajoute).
- **Limite** : le NavMesh de `Lvl_Principal` a été réduit à la base (volume resserré à la main) ; la récolte de champ en est un consommateur réel : un champ hors volume fait échouer la projection (`bSkipNextHarvest`, le serviteur erre), et la poursuite d'un ennemi hors volume échoue de même (l'ennemi est alors ignoré `FailedEnemyCooldown`, voir Combat) ; agrandir le `NavMeshBoundsVolume` si la défense doit couvrir plus que la base.

**Travail de champ (`AServantAIController`)** : l'errance reste l'état de fond ; récolter puis replanter n'est qu'une décision de plus.
- **Décision** : `EServantWanderAction::Harvest` puis `Plant` (ajoutées en fin). `MakeDecision` ne les tente que quand `DecideNextAction` a rendu `Wander` : elles ne remplacent jamais `Return`, `Teleport` ni `Wait`, et `DecideNextAction` est inchangée. `TryStartFieldWork` exige la tâche `FieldHarvest`, l'inventaire partagé et un champ éligible (dans `ABaseZone`, non réservé, le plus proche en 2D). **Priorité** : un `Grown` d'abord, seulement si **tout** son rendement (`GetHarvestYield`) rentre dans l'inventaire (`CanFit`) ; sinon un `Empty` si le stock disponible (`Seed` de l'inventaire moins `GetPromisedSeeds(ce serviteur)`) couvre son `SeedCost`. Rien d'éligible : `Wander`. La cible est `FieldTarget` ; `ReleaseFieldTarget` libère la réservation.
- **Récolter puis replanter sur place** : `ResolveHarvest` crédite le rendement (`HarvestAndDeposit`) puis, si `LastAction == Harvest`, tente `TryPlantOnField` sans déplacement, réservation conservée (crédit puis dépense : le reste des graines reste dans l'inventaire). Sans graines suffisantes, le champ reste `Empty`, la récolte est réussie. Succès : `HarvestNextDelay` ; échec : `bSkipNextHarvest` (la décision suivante ne tente pas de travail de champ, pause simple d'une décision ; Timéo : « on garde la pause simple et si un jour je trouve ça utile de passer à un autre je le ferai ») et `RetryDelay`.
- **`UFieldPlotSubsystem`** (`Resources/`, `UWorldSubsystem`, modèle `UBaseZoneSubsystem`) : registre alimenté par `AFieldPlot::BeginPlay`/`EndPlay` (`TWeakObjectPtr`, jamais `TActorIterator`) et réservation par le contrôleur. API : `GetUnreservedHarvestableFields`, `GetUnreservedPlantableFields` (`Empty` non réservés), `TryReserve`, `Release`, `IsReserved`, `GetPromisedSeeds(ExcludedReserver)` (somme des `SeedCost` des champs `Empty` réservés par un autre acteur : dérivée des réservations, aucun état à synchroniser ; empêche d'envoyer deux serviteurs pour une seule graine) et le delegate natif `FOnFieldChanged(AFieldPlot*, bool bRemoved)` (`UnregisterField` diffuse avec `bRemoved = true`). Un réservataire détruit libère le champ ; `Release` n'agit que pour le réservataire.
- **Déplacement** : si la distance 2D est `<= HarvestReach` + rayon de capsule, travail immédiat. Sinon projection NavMesh (`HarvestProjectionExtent`) puis `MoveToLocation` avec `bStopOnOverlap` et `bProjectDestinationToNavigation = false`. `OnMoveCompleted` reste le seul endroit qui planifie la suite.
- **Échecs** (projection impossible, `Aborted`, champ détruit ou plus dans l'état attendu, inventaire absent, rendement qui ne rentre plus au crédit, `TryPlant` faux) : réservation libérée, `bSkipNextHarvest`, `RetryDelay`.
- **Inventaire partagé** : `GetInventory()` renvoie le `UBaseInventorySubsystem` du monde (section 4). `HarvestAndDeposit` revérifie `CanFit(GetHarvestYield())` puis `TryHarvestYield` et `TryAddResources` (crédit atomique, aucun drop) : l'espace n'est pas réservé entre serviteurs, donc un second serviteur peut échouer ici (champ laissé `Grown`, chemin d'échec ci-dessous) ; `TryPlantOnField` plante avec les graines de l'inventaire. Le serviteur ne voit que les 27 slots (jamais la future barre de raccourcis du joueur).
- **Notification et réveil** : le contrôleur s'abonne à `OnFieldChanged` et à `OnResourceChanged` de l'inventaire (`OnPossess`/`OnUnPossess`) ; tout changement réveille (de la place libérée comme des graines ajoutées), sauf pendant sa propre action (`bIsResolving`). `WakeIfIdle` : serviteur `FieldHarvest` au repos (errance, pause entre deux décisions) : le timer de décision est avancé à `FRandRange(0, MaxWakeDelay)` s'il était plus tard (`MaxWakeDelay` 0.5 s, `Servant|Wake` ; la gigue étale la ruée). Pendant une **marche** (errance ou retour), le signal n'interrompt pas le déplacement : `bWakePending` est levé ; à l'arrivée, la pause suivante est remplacée par un délai aléatoire `<= MaxWakeDelay`, y compris après un échec de marche (il remplace alors `RetryDelay`). Le flag est remis à zéro par consommation à l'arrivée et par `StopWandering`. Le timer de décision reste un filet de sécurité (c'est le cycle d'errance lui-même).
- **Annulation** : `CancelFieldWork` libère la réservation, vide `bIsHarvesting`/`bIsPlanting`, remet `LastAction = Wander` (le réveil reste possible pendant le `RetryDelay`) et appelle `StopMovement` **en dernier** (callback `OnMoveCompleted` synchrone, `CLAUDE.md` section 8). Déclenchée quand le champ cible n'est plus dans l'état attendu (récolte : plus `Grown` ; plantation : plus `Empty`) ou est retiré, et par la dé-assignation (`OnServantAssignmentsChanged`, idempotent : il n'agit que si un travail est en cours et que la tâche n'est plus `FieldHarvest` ; un serviteur désenregistré compte comme `Unassigned`). Garde `bIsResolving` (`TGuardValue`, `Templates/UnrealTemplate.h`) : le serviteur ignore ses propres changements de champ pendant `ResolveHarvest`/`ResolvePlant`. Limite moteur : l'annulation n'est possible qu'avec un déplacement actif (`StopMovement`/`AbortMove`). `bSkipNextHarvest` couvre aussi la poursuite d'un ennemi (voir Combat) : la décision qui suit un échec ne tente ni champ ni combat.
- **Réglages** `Servant|Harvest` : `HarvestReach` 100, `HarvestProjectionExtent` 100 (à garder `<= HarvestReach`), `HarvestNextDelay` 0.5 ; `Servant|Wake` : `MaxWakeDelay` 0.5. Le contrôleur est la classe C++ utilisée directement, sans enfant Blueprint : ces valeurs ne sont pas éditables dans l'éditeur avant le jeu (créer un Blueprint enfant et le mettre dans l'`AI Controller Class` de `BP_Servant` pour les régler).

**Combat (`AServant`, `AServantAIController`)** : le serviteur assigné `AttackDefense` quitte l'errance seulement s'il y a un ennemi vivant à tuer, et y revient quand il n'y en a plus (règle d'errance ci-dessus).
- **Serviteur destructible** : `AServant` implémente `IDestructible` et porte un `UHealthComponent` ; à `OnDeath`, `Destroy()` sans drop (GDD : pas d'os à la mort d'un serviteur). `EndPlay` le retire du `UServantSubsystem` (assignation perdue), la dépossession libère sa réservation de champ. Les soldats le ciblent comme un destructible de la base (section 11). `Attack(Target)` tourne d'abord le yaw vers la cible (instantané, à chaque coup) puis `ApplyDamage` ; `AttackDamage` 15, `AttackRange` 100, `AttackInterval` 1.2 s sur `AServant` (placeholders).
- **Décision** : `EServantWanderAction::Attack` (ajoutée en fin). `MakeDecision` essaie le travail de champ puis le combat (`TryStartCombat`) seulement quand `DecideNextAction` a rendu `Wander` et que `bSkipNextHarvest` est faux ; chaque rôle est filtré par la tâche, un serviteur ne fait donc que l'un des deux. Règle de choix unique pour la décision et le scan (`FindNearestEnemyInZone`) : ennemi vivant de `UEnemyRegistrySubsystem` dont l'origine est dans la zone, hors ennemi en cooldown d'échec, le plus proche en 2D. Pas de réservation : plusieurs serviteurs peuvent viser le même ennemi.
- **Combat** : `BeginCombat` écrit l'état (cible, `bIsFighting`, `LastAction = Attack`, vitesse `CombatWalkSpeed` au lieu de `WanderWalkSpeed`) sans rien démarrer ; `RunCombat` arme `CombatTimer` (période `AttackInterval`) et exécute `CombatStep` tout de suite. `CombatStep` : fin du combat si l'ennemi est mort, détruit ou sorti de la zone (origine) ; à portée (`IsInAttackRange`, même mesure que le soldat : point le plus proche de la collision de la cible moins le rayon de capsule, en 2D) coupe la poursuite et frappe ; sinon lance la poursuite `RequestMoveToEnemy` (`MoveToActor`, `bStopOnOverlap`, arrêt à `AttackRange * AcceptanceRadiusFactor` = 0.5, donc toujours dans la portée de frappe). `RequestMoveToEnemy` est la couture de test (virtuelle protégée : pas de NavMesh dans les mondes de test).
- **Fin** : `EndCombat(bFailed)` écrit tout l'état avant `StopMovement` (callback synchrone, `CLAUDE.md` section 8), remet `WanderWalkSpeed`, puis programme la décision suivante en dernier (`CombatNextDelay` ; en cas d'échec `RetryDelay` et `bSkipNextHarvest`). Causes : ennemi mort ou sorti de la zone, dé-assignation (`OnServantAssignmentsChanged`), demande de poursuite refusée ou fin de déplacement en échec.
- **Ennemi inatteignable** : l'ennemi d'une poursuite en échec est mémorisé (`FailedEnemy`, un seul emplacement, avec son heure) et ignoré `FailedEnemyCooldown` (5 s) par le scan **et** par le choix normal (`bSkipNextHarvest` ne couvre qu'une décision, le scan l'ignore). `StopWandering` efface cette mémoire.
- **Réveil par scan** : `EnemyScanTimer` (répétitif, `EnemyScanInterval` 0.5 s) est armé par `StartWandering` pour toute l'errance. `ScanForEnemies` ne fait rien hors errance, pendant un combat ou un travail de champ, si `LastAction != Wander` (donc ni pendant un `Return`, un `Teleport` ni la pause d'après combat) ou sans tâche `AttackDefense` : il tourne donc toutes les 0,5 s même sans tâche d'attaque et ressort aussitôt. Avec un ennemi éligible, il écrit l'état de combat **avant** `StopMovement` (le callback synchrone ignore la marche annulée), efface la décision en attente, puis `RunCombat`.
- **Réglages** `Servant|Combat` : `CombatWalkSpeed` 400, `CombatNextDelay` 0.5, `EnemyScanInterval` 0.5, `FailedEnemyCooldown` 5.0 ; même limite que le travail de champ (contrôleur C++ sans enfant Blueprint, non éditables avant le jeu). `AttackDamage`, `AttackRange`, `AttackInterval` et la santé s'éditent sur `BP_Servant`. Placeholders à régler : `TODO.md`.

**Affectation des tâches (`UServantSubsystem`)** : `UWorldSubsystem`, source unique de la tâche de chaque serviteur ; `AServant` ne stocke rien, donc une tâche ne change jamais sans diffusion.
- **Registre** : `AServant::BeginPlay` enregistre, `EndPlay` retire (doublons et inconnus ignorés, `TWeakObjectPtr`, ordre d'enregistrement conservé). Chaque serviteur reçoit un numéro (« Serviteur N ») **jamais réutilisé** dans le monde, même après sa mort.
- **`EServantTask`** (`ServantTask.h`) : trois valeurs, dont `Unassigned` (valeur par défaut d'un serviteur enregistré).
- **`AssignTask`** renvoie `true` seulement si la tâche change. `OnAssignmentsChanged` est diffusé à chaque enregistrement, retrait ou changement effectif. L'assignation ne pilote pas le contrôleur : celui-ci s'abonne à `OnAssignmentsChanged` et relit la tâche à chaque décision. `FieldHarvest` (travail de champ) et `AttackDefense` (combat) ont un comportement ; `Unassigned` erre seulement.
- **Menu (`UServantTaskMenuWidget`, `Abstract`)** : implémente `IPlayerUIWidget`, c'est un onglet de l'écran inventaire (`UInventoryScreenWidget`, section 15), qui lui transmet `InitializeForPlayer` : il n'a plus d'entrée propre dans `UIEntries`. Toute la logique est en C++ (sélection par clic puis clic sur une colonne, `AssignSelectedServant`, reconstruction complète des deux colonnes via l'événement `OnMenuRefreshRequested`). `InitializeMenu` reçoit le registre (le widget ne le cherche pas) ; pointeurs faibles vers le registre et le serviteur sélectionné. `InitializeMenu` abonne le widget ; `NativeConstruct` le réabonne s'il est réajouté à l'écran, `NativeDestruct` le désabonne ; aucune reconstruction pendant la destruction du monde (garde sur le monde du subsystem).
- **Blueprints** : `WBP_ServantTaskMenu` (enfant, mise en page) et `WBP_ServantEntry` (un bouton par serviteur). La surbrillance passe par une fonction Blueprint unique par liste, `HighlightEntriesInList(List, Selection)`.

---

## 13. Zone de base

`Base/` : `ABaseZone` (acteur) + `UBaseZoneSubsystem` (registre). Répond à « ce point est-il dans la base ? » et « un point au hasard dans la base ». Consommateur : l'errance des serviteurs (`AServantAIController`). Consommateurs prévus : vue de gestion et construction.

- **Acteur dédié** : racine `UBoxComponent` (`ZoneBox`), pas un composant de `BP_Fences` (la zone doit survivre à un agrandissement). `BP_BaseZone` (`Placeables/Base/`, sans logique) est dans `Lvl_Principal.umap`, boîte calée à la main autour de la clôture.
- **Calcul en espace local** : point monde → local (`InverseTransformPosition`), comparé à `GetUnscaledBoxExtent` (l'échelle, même négative ou non uniforme, est dans la transformation). Le tirage est local puis retransformé en monde (densité uniforme, boîte tournée respectée). Rien n'est mémorisé : un `SetBoxExtent`, une échelle ou un déplacement comptent à l'appel suivant. Fonctions statiques publiques (`IsPointInOrientedBox`, `TryGetRandomPointInOrientedBox`, `IsOrientedBoxValid`), testables sans `UWorld`.
- **Hauteur** : `bIgnoreHeight` (défaut `true`) : seuls X et Y locaux sont testés et le tirage est au plan médian (Z local = 0), pas au sol (colline, boîte posée à la main). Tout point tiré satisfait `IsPointInZone`. Le consommateur qui projette sur le NavMesh utilise `GetZoneExtent().Z` comme extension verticale.
- **Zone invalide** : extension ou |échelle| `<= KINDA_SMALL_NUMBER` → `IsZoneValid`, `IsPointInZone` et `GetRandomPointInZone` renvoient faux (sortie `ZeroVector` à ne pas utiliser) ; avertissement unique par zone. Test explicite obligatoire : avec une échelle nulle, `InverseTransformPosition` ramène tout au centre, donc « dedans ». Point non fini (NaN, infini) = hors zone. Tolérance de bord 0,1 cm local.
- **Collision** : `NoCollision`, pas d'overlap, `SetCanEverAffectNavigation(false)` : invisible au trace, ne découpe pas le NavMesh. Ce n'est pas un trigger.
- **Retrouver la zone** : `UBaseZoneSubsystem` (`UWorldSubsystem`), registre à une entrée (`TWeakObjectPtr`) ; `BeginPlay`/`EndPlay` de `ABaseZone` s'enregistrent/se désenregistrent. Une seule zone par niveau : la seconde est ignorée avec un `Error` nommant les deux. Pas de référence `EditInstanceOnly` : serviteurs spawnés par le code et Character créé par un `PlayerStart` ne peuvent porter de référence de niveau. Les consommateurs appellent `GetWorld()->GetSubsystem<UBaseZoneSubsystem>()->GetBaseZone()` **à chaque décision, sans cache** (ordre des `BeginPlay` non garanti ; `nullptr` sans zone).
- **API Blueprint** : `IsPointInZone`, `IsZoneValid`, `GetZoneExtent` (pures, composantes positives) ; `GetRandomPointInZone(OutPoint)` en `BlueprintCallable` + `BlueprintPure = false` (sinon UHT la rend pure et un tirage donnerait deux points par décision) ; renvoie faux plutôt qu'un `(0,0,0)` muet.
- **Visibilité** : aucun `DrawDebug*` ni `Tick`. La boîte est visible en jeu car `Hidden In Game` est décoché sur `ZoneBox` de `BP_BaseZone` (réglage de dev à rétablir avant Release, `TODO.md`). Avec `NoCollision`, `show collision` ne la dessine pas.
- **Tests** : `Tests/` (géométrie sans monde, valeurs par défaut du CDO, comportement avec monde). Rider : clic droit sur `Tests/` > *Run Unit Tests*, ou panneau Automation, filtre `SpookySpores`.
- **Tests du travail de champ** : `FieldPlotSpec` (états, `TryPlant`, `TryHarvestYield`, chemin joueur inchangé, registre, réservation, `GetPromisedSeeds`, notification `OnFieldChanged`), `ServantHarvestWorldSpec` (contrôleur avec monde, récolte puis replantage), `ServantReplantWorldSpec` (plantation, priorité, stock, un seul serviteur envoyé, réveils champ et graines) et `ServantWakeWalkWorldSpec` (`bWakePending` pendant une marche) ; helpers dans `FieldPlotTestHelpers.h` (écriture des `UPROPERTY` privées par réflexion) et `ServantFieldTestHelpers.h`. **Limites** : `FTestWorldWrapper` n'a pas de NavMesh : seul le chemin « déjà à portée » réussit, le hors portée est testé en échec ; l'annulation en route (champ modifié, dé-assignation, `UnPossess`) et le flag pendant un travail de champ sont vérifiés en PIE (`TODO.md`, dette).
- **Tests du combat des serviteurs** : `ServantCombatWorldSpec` (serviteur destructible, ciblage par les soldats, décision, coups, ennemi tué, rôles, fin du combat, réveil par scan, orientation, ennemi inatteignable, cas limites) ; helpers dans `ServantCombatTestHelpers.h` (contrôleur de test qui enregistre les demandes de poursuite et peut échouer de façon synchrone, déplacement des personnages désactivé pour garder des distances exactes). **Limites** : sans NavMesh, la poursuite réelle (`MoveToActor`), le suivi d'un serviteur mobile par les soldats et la libération de la réservation d'un soldat à la mort d'un serviteur ne sont pas automatisés (PIE, `TODO.md`, dette).
- **Lancer les specs sans rendu** : le rendu GPU a planté deux fois pendant les specs en éditeur (`DXGI_ERROR_DRIVER_INTERNAL_ERROR`, sans lien avec le code des specs). En ligne de commande : `UnrealEditor-Cmd.exe <uproject> -ExecCmds="Automation RunTests SpookySpores; Quit" -nullrhi -unattended -nosplash -log`.
- **Tests des serviteurs** : `ServantSubsystemSpec` (registre, numéros, `AssignTask`, diffusions) et `ServantTaskMenuWidgetSpec` (logique seule, sans Slate ; widget instancié via `FScopedAllowAbstractClassAllocation` car la classe est `Abstract`). `UServantTaskTestListener` : écouteur d'un delegate dynamique, première `UCLASS` de `Tests/`, compilée dans toutes les configurations (UHT refuse une `UCLASS` sous `#if`), `Transient` et jamais utilisée par le jeu.

---

## 14. Outils de debug

- Trace de détection (`DrawDebugLine`) : non persistante, verte si cible, rouge sinon.
- Volume du `AStoryTrigger` : wireframe dans l'éditeur.
- Fracture Mode : `Show Bone Colors` pendant le développement.
- Sphères d'état des champs et du chaudron (section 6).
- `AEnemySoldier::DebugKill` (temporaire) : tue via `ApplyDamage` pour exercer toute la chaîne (santé → `OnDeath` → butin) ; touche de debug sur `BP_FirstPersonCharacter` ou bouton `CallInEditor`. À supprimer (`TODO.md`).
- Touche de test `StartWaves` sur `BP_FirstPersonCharacter` (temporaire) : appelle `AEnemyWaveSpawner::StartWaves` sur le spawner du niveau. À supprimer (`TODO.md`).

![Présentation des 3 types de debug actuel du projet](Documentation_Documents/Debug.png)

---

## 15. UI (propriétaire : PlayerController)

`UI/` : `IPlayerUIWidget` (`InitializeForPlayer(Controller, Pawn)`), `FUIWidgetEntry`. `ASpooky_SporesPlayerController` (`Core/Controller/`) crée, affiche et pilote tous les widgets ; le `Character` n'a plus aucun code d'UI. Le contrôleur survit au changement de pawn, contrairement au Character.

- **Données** : `TArray<FUIWidgetEntry> UIEntries` (`EditAnywhere`, sur `BP_FirstPersonPlayerController`). Une entrée : `Id` (clé unique ; vide ou doublon = entrée ignorée, erreur loguée), `WidgetClass`, `ZOrder`, `bOpenAtStart`, `bPausesGame`, `ToggleAction` (optionnelle). Ajouter une UI = ajouter une entrée, sans code. Règle : `ZOrder` des HUD inférieur à celui des menus.
- **API** : `OpenUI`, `CloseUI`, `ToggleUI`, `IsUIOpen`, `GetUIWidget` (Blueprint), délégué `OnUIOpenChanged(Id, bOpen)` à chaque changement réel. Un widget fermé est `Collapsed`, ouvert `Visible` (créé une fois, `AddToPlayerScreen`).
- **Modal** : si au moins une UI ouverte a `bPausesGame`, `ApplyModalState(true)` : `SetPause`, curseur visible, `FInputModeGameAndUI` + `SetHideCursorDuringCapture(false)` (pas `UIOnly`, qui ignorerait la touche de fermeture) ; à la dernière fermeture `FInputModeGameOnly`. Une `ToggleAction` d'une entrée pausante doit avoir `Trigger When Paused`, sinon l'UI ne se ferme plus. Pas de système de pause générique à part cela : la vue de gestion (`TODO.md` item 13) réutilise `bPausesGame` / `ApplyModalState`.
- **Pawn** : `InitializeForPlayer` est appelé à la création puis à chaque changement de pawn. `OnPossess` appelle `UnPossess` : un changement envoie donc `InitializeForPlayer(nullptr)` puis `InitializeForPlayer(nouveau pawn)`. Les widgets doivent être idempotents. `Bind Event` Blueprint est dédoublonné par le moteur (`AddUnique`) : pas d'`Unbind` nécessaire tant que l'objet écouté ne change pas (l'inventaire est un sous-système du monde : un seul objet). `GetBaseInventory()` (`BlueprintPure`, catégorie `UI`) donne aux widgets l'inventaire partagé du monde : ils le reçoivent du contrôleur, ils ne le cherchent pas.
- **Entrées actuelles** (valeurs posées sur `BP_FirstPersonPlayerController`) : `ResourceCounter`, `StaminaBar` et `CauldronProgress` : `ZOrder` 0, ouverts au démarrage ; `ControlsPanel` : `ZOrder` 10, `IA_ToggleControls` (Entrée), `bPausesGame` vrai, fermé au démarrage ; `Inventory` : `ZOrder` 11, `WBP_InventoryScreen`, `IA_ToggleInventory` (Tab), `bPausesGame` vrai, fermé au démarrage ; `Settings` : `ZOrder` 12, `WBP_SettingsMenu`, `IA_ToggleSettings` (O), `bPausesGame` vrai, fermé au démarrage (6 entrées au total). `IA_ToggleInventory` a `Trigger When Paused` (Tab ferme l'écran). L'Entrée met donc le jeu en pause. Les actions maintenues (sprint) reçoivent `Completed` à la première frame de pause (confirmé en PIE).
- **Tests** : `PlayerUIControllerSpec` (logique des entrées, ouverture, modal, pawn, `GetBaseInventory` : même instance que le sous-système du monde, écriture partagée, `nullptr` hors monde) ; les coutures `CreateUIWidget` et `ApplyModalState` (virtuelles protégées) sont surchargées par `ATestUIPlayerController`. `ResourceDropLifetimeSpec` : durée de vie des drops. Piège : `AddExpectedMessage` au niveau `Error` compte aussi les `Warning` (« Error level or higher »).

**Écran inventaire** (`UI/`, `Inventory/`) : une seule entrée `Inventory` de `UIEntries`, Tab ouvre et ferme ; deux onglets changés à la souris (Timéo : « Je propose de garder tab à la place de J au lieu de le supprimer dans ce cas. Mais l'idée de changer d'onglet avec la souris est bien. »).
- **`UInventoryScreenWidget`** (`Abstract`, parent de `WBP_InventoryScreen`, `IPlayerUIWidget`) : `InventoryTab` (`UInventoryGridWidget`) et `ServantsTab` (`UServantTaskMenuWidget`), `BindWidgetOptional` (un onglet absent est sauté, l'autre s'initialise). `InitializeForPlayer` les retransmet : le contrôleur n'initialise que la racine. `SelectTab(EInventoryTab)` ne diffuse `OnTabChanged` (événement Blueprint) que si l'onglet change réellement ; `GetSelectedTab` le relit. Le widget est créé une fois et garde l'onglet courant d'une ouverture à l'autre (`SelectedTab`, sans passer par `Construct`). Le Blueprint ne fait que la mise en page (`WidgetSwitcher` + deux boutons qui appellent `SelectTab`).
- **`BlueprintReadOnly` sur les onglets** : nécessaire, le compilateur de widgets ne crée pas de variable Blueprint quand la propriété native correspond (différence de style avec `SettingsMenuWidget`).
- **`UInventoryGridWidget`** (`Abstract`, parent de `WBP_InventoryGrid`, `IPlayerUIWidget`) : prend l'inventaire par `ASpooky_SporesPlayerController::GetBaseInventory` (pas depuis le pawn), s'abonne en `AddUniqueDynamic` à `OnResourceChanged` (idempotent : se désabonne de l'ancien inventaire d'abord ; `NativeConstruct` réabonne, `NativeDestruct` désabonne) et émet `OnInventoryRefreshRequested` à chaque changement, **même écran fermé**. L'événement part aussi sans inventaire (contrôleur d'un autre type, hors monde) : le Blueprint lit alors 0 slot et vide ses cellules. `GetSlotAt(Index, OutSlot)` (`BlueprintPure = false`) renvoie faux sans toucher `OutSlot` si l'index est invalide ; un slot libéré garde `Amount` 0 (son `Type` n'a pas de sens). `GetSlotCount`, `GetInventory`, `SlotsPerRow` (9, indication de mise en page).
- **Cellules** : `WBP_InventorySlot` (cellule réutilisable, hors spec) ; `WBP_InventoryGrid` crée une cellule par slot. La logique d'affichage des textes est dans le graphe de `WBP_InventoryGrid` (pas de fonction `ShowSlot`), dont un `Select` à 7 libellés de types. Aspect fonctionnel et provisoire (refonte à l'item 8, `TODO.md`).
- **`AInventoryRemote`** (`Inventory/`, `IInteractable`, `BP_InventoryRemote` dans `Placeables/Interactables/`) : sans état, ne connaît ni l'inventaire ni les onglets, seulement `ScreenId` (« Inventory ») ; `OnInteract` appelle `OpenUI` (pas `ToggleUI` : Tab ferme) sur le contrôleur du pawn qui interagit, sans effet sans contrôleur joueur du projet. Ni `IDestructible`, ni `IGrabbable`, ni santé : les ennemis ne la ciblent jamais (Timéo : « Cet item ne pourra jamais être détruit par les ennemis par contrario au cœur du joueur qui fait perdre la partie. »). Racine `Mesh` au profil `PhysicsInteractable`, requis pour le trace : dans `DefaultEngine.ini`, c'est une redirection vers `PhysicsGrabbable` et `GetCollisionProfileName()` renvoie le nom redirigé. Posée dans la cabane (Timéo : « Dans la cabane à côté du coeur du joueur. », « c'est très bien pour l'instant ») ; le noyau n'existe pas encore dans le code, à repositionner quand il existera. Mesh : cube provisoire.
- **Piège constaté** : un `Button` UMG focusable prend le focus clavier au clic et consomme Tab, l'écran ne se refermait plus ; *Is Focusable* est donc décoché sur les deux boutons d'onglet.
- **Pause** : l'écran met le jeu en pause (Timéo : « en fait les deux seront en pause, c'est plus simple. »).
- **Tests** : `InventoryUISpec` (21 `It` : grille 11, écran 5, télécommande 5) avec `InventoryUITestHelpers.h` (widgets de test qui comptent les événements Blueprint). Non automatisé (mise en page réelle, pause réelle, clic sur un onglet, Tab, placement de la télécommande et E sur elle) : `TODO.md`, dette.

---

## 16. Réglages (`Settings/`)

Un réglage = une valeur `float` bornée, déclarée une seule fois dans un catalogue ; le sous-système la stocke et la persiste, le menu et la persistance sont génériques.

- **Catalogue (`SettingsCatalog.h`)** : `FSettingDefinition` (`Id` (`FName`), `DisplayName`, `Type`, `Min`, `Max`, `Default`, `Step` ; 0 = continu). `ESettingType` n'a qu'une valeur, `Float` (toute valeur est stockée en `float` quel que soit le type ; un futur type s'ajoute en fin). `SettingsCatalog::GetDefinitions()` est le seul endroit où l'on déclare : aujourd'hui `FOV` (`SettingsCatalog::FOV`), 60 à 120, défaut 100, pas 1 (bornes placeholders, `TODO.md`).
- **`USettingsSubsystem`** (`UGameInstanceSubsystem` : vit autant que le processus, survit aux niveaux et aux pawns) : `GetFloat` (0 et warning si `Id` inconnu), `SetFloat` (borne à `[Min, Max]`, ne diffuse que si la valeur change réellement, n'écrit jamais sur le disque ; faux seulement pour un `Id` inconnu), `ResetToDefault`, `SaveSettings`, `GetDefinitions` (définitions valides seulement : `Id` vide, doublon, `Min >= Max` ou défaut hors bornes = définition ignorée, erreur loguée). Délégué `OnSettingChanged` de type `FOnSpookySettingChanged(FName Id, float Value)` (`FOnSettingChanged` existe déjà dans le moteur, `NumericTypeInterface.h`). `InitializeFromDefinitions` est la couture de test (catalogue et nom de fichier injectés).
- **Persistance** : fichier **texte** `Saved/Settings/Settings.txt`, une ligne `Id=Valeur` par réglage. Pas de `USaveGame` : `LoadGameFromSlot` sur un fichier corrompu fait asserter le moteur. Le fichier étant éditable à la main, le chargement est une frontière de confiance : fichier absent, illisible ou vide = défauts ; ligne sans valeur numérique, `NaN` ou infinie = défaut de ce réglage ; hors bornes = borné ; clé inconnue ignorée (les clés ne sont comparées que comme chaînes, sans casse, jamais converties en `FName`). Écriture au relâchement du slider (souris et manette) et à `Deinitialize` si une valeur a changé depuis le dernier chargement ou enregistrement.
- **Menu (`USettingsMenuWidget`, `Abstract`)** : implémente `IPlayerUIWidget`, créé et possédé par le `PlayerController` (entrée `Settings`, section 15). `InitializeForPlayer` prend le sous-système dans la `GameInstance` du contrôleur (le pawn est ignoré) puis reconstruit une ligne par définition valide dans `RowsContainer` (idempotent : on vide d'abord, en détachant les lignes). `RowClasses` (`TMap<ESettingType, TSubclassOf<USettingRowWidget>>`) donne la classe de ligne de chaque type ; un type sans classe saute seulement sa ligne (erreur loguée).
- **Ligne (`USettingRowWidget`, `USettingFloatRowWidget`, `Abstract`)** : `SetupRow` reçoit le sous-système et la définition (pointeur faible), s'abonne à `OnSettingChanged` (idempotent, réabonné par `NativeConstruct`, désabonné par `NativeDestruct` et `ReleaseRow`). La présentation `Float` (slider, nom, valeur) arrondit elle-même la valeur au pas déclaré, `Min + arrondi((v - Min) / Step) * Step` borné à `[Min, Max]`, parce que `SSlider` a `MouseUsesStep = false` par défaut (la souris ignorerait `StepSize`). Le texte n'a pas de décimales quand le pas est entier. Un pas qui ne divise pas la plage rend `Max` inatteignable (non spécifié, `TODO.md`).
- **Consommateur FOV** : `ASpooky_SporesCharacter` est le seul à écrire le FOV de la caméra (`SetFieldOfView`) : à `BeginPlay` (lit `GetFloat`, donc un pawn réapparu reprend la valeur) et à `OnSettingChanged` (abonné en `BeginPlay`, désabonné en `EndPlay`). `FirstPersonFieldOfView` (70, rendu des bras) reste fixe. Pas d'aperçu en pause : le jeu est figé, le nouveau FOV se voit à la reprise.
- **Ajouter un réglage** : une entrée dans `GetDefinitions()` + une ligne chez son consommateur (lire `GetFloat` au démarrage, écouter `OnSettingChanged`). Widget, sous-système et persistance ne changent pas. Un nouveau type de présentation = une valeur d'`ESettingType` + une classe de ligne + une entrée dans `RowClasses`.
- **Éditeur** : `WBP_SettingsMenu` (parent `USettingsMenuWidget` ; `Border` centré de 600 x 400 fixe, sans `ScrollBox`, contenant `RowsContainer`) et `WBP_SettingRow_Float` (`ValueText` de largeur minimale 64, aligné à droite pour que le slider ne bouge pas de 99 à 100). `IMC_Default` : touche **O** sur `IA_ToggleSettings`, sans trigger ni modificateur ; `IA_ToggleSettings` a `Trigger When Paused` (touche provisoire, `TODO.md` item 9).
- **Tests** : `SettingsSubsystemSpec` (31 : définitions, bornes, diffusion, persistance, chargement hostile) ; `SettingsWidgetSpec` (22 : ligne 13, menu 6, FOV du Character 3) ; helpers dans `SettingsTestHelpers.h` (ligne et menu concrets avec widgets UMG réels, `ATestSettingsCharacter` : sous-classe concrète du Character `abstract` pour pouvoir le spawner, `GameInstance` de test). Le sous-système est une `UGameInstanceSubsystem` (`ClassWithin = UGameInstance`) : son `Outer` doit être une `GameInstance`. Non automatisé (pause réelle, slider à l'écran, persistance entre deux lancements) : `TODO.md`.
