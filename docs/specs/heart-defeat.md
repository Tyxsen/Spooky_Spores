# Spec — Heart et défaite
Item TODO : Condition de défaite par destruction du Heart | Branche : feature/heart-defeat | Statut : brouillon (aucune décision ouverte)

## Objectif
Timéo : « Permettre au joueur de mourir en ajoutant son objet "Heart" en jeu, un simple cube destructible dans la cabane pour l'instant. »
Le Heart est le « noyau » du GDD (sections 1 et 2) : seule condition de défaite, le joueur reste invincible aux coups. Détruit, la run s'arrête : écran « Défaite », Rejouer ou Menu principal ; la sauvegarde `Auto` est supprimée dès la défaite. Dépend seulement du **nom** de la carte `Lvl_MainMenu` (spec `main-menu`).

## Comportement
- **`AHeart`, acteur à part, pas un `ABuilding`** (tranché). Gratuit avec `IDestructible` : les ennemis le ciblent sans toucher à `AEnemyAIController` (`TActorIterator<AActor>` + `IsAliveDestructible` + `BaseZone->IsPointInZone(origine)`). Gênant avec `ABuilding` : démolition et remboursement, déplacement et mode réparation (`TActorIterator<ABuilding>` de `BuildPlacementComponent`), `BuildingId`/catalogue, grille. Le Heart est donc **dans la zone de base** (test humain) ; il n'a aucune priorité sur les autres cibles (réservation « moins de claims, puis plus proche »).
- Racine `MeshComponent` (cube provisoire, pivot en bas, dans le Blueprint), preset `BlockAll` (pas `PhysicsGrabbable` : le trace du joueur ne le voit pas, ses sorts ne le blessent pas), `SetCanEverAffectNavigation(true)` comme `ABuilding`. `UHealthComponent` : `MaxHealth` 100 (défaut du composant, provisoire, `EditAnywhere` sur `BP_Heart`). Aucune régénération ni soin.
- **Mort** : `HandleDeath` (abonné à `OnDeath`) cache le mesh et coupe la collision (pas de `Destroy` : le niveau se recharge), puis appelle `UHeartSubsystem::NotifyHeartDestroyed(this)`.
- **`UHeartSubsystem`** (`UWorldSubsystem`, `BlueprintType`, modèle `UWaveSpawnerSubsystem`) : registre à une entrée (le premier gagne, un second = `Warning`, jamais `Error`), `OnHeartDestroyed` (delegate natif multicast, sans paramètre) diffusé **une seule fois** par monde (verrou `bDefeated`) et seulement pour le Heart enregistré. Le sous-système est recréé avec le monde : un nouveau niveau repart non vaincu.
- **Défaite côté UI** : le contrôleur s'abonne à `OnHeartDestroyed` (`BeginPlay`, désabonné à `EndPlay`) ; son handler fait **d'abord** `DeleteAutoSlot()` (ci-dessous), **puis** `OpenUI(DefeatScreenId)`. Entrée `Defeat` de `UIEntries` : `ZOrder` 20 (> `BuildBar` 11, > `Settings` 15), `bPausesGame` vrai (vague, ennemis, serviteurs et timers gelés par la pause existante), `bOpenAtStart` faux, sans `ToggleAction`, `Context` = `DA_InputContext_Defeat` (aucun IMC, priorité 10, bloquant, **exclusif** : le gameplay est masqué, seul le clic UI reste).
- **Échap** : `HandleEscapeInput` ne fait rien si `IsUIOpen(DefeatScreenId)` (sinon il fermerait l'écran exclusif, donc la pause, sur un monde sans Heart). Garde ajoutée à côté de celle de `IsEscapeGuardActive`.
- **Refus d'ouverture** (un autre écran exclusif ouvert la même frame) : le contrôleur retient l'**ouverture** et la réessaie à la prochaine fermeture d'écran (`OnUIOpenChanged(_, false)`) ; `Warning` loggué. Le réessai ne repasse pas par le handler : `Auto` n'est ni supprimé deux fois ni oublié.
- **`UDefeatScreenWidget`** (`Abstract`, parent de `WBP_DefeatScreen`, `IPlayerUIWidget` inutile) : deux fonctions `BlueprintCallable` branchées sur les boutons, qui **ne font que voyager** (`OpenLevelByName`, aucune suppression). Titre « Défaite » et libellés dans le Blueprint. `Replay` voyage vers le niveau courant (`GetCurrentLevelName(true)`) **sans** `RequestLoad` : le monde repart de ses valeurs par défaut. `ReturnToMainMenu` voyage vers `MainMenuLevelName`.
- **Suppression de `Auto`** (Timéo : « Je propose de supprimer la sauvegarde qu'il y a dans Auto pour que le joueur ne puisse pas la recharger et revenir à sa partie d'avant. »). Timéo, ensuite : « Pour la suppression de la sauvegarde auto, c'est pas possible de le faire quand le joueur est sur le menu de mort ? » Elle a donc lieu **à la défaite elle-même**, avant tout clic. `DeleteAutoSlot()` vit dans le **handler du contrôleur** (tranché : le sous-système diffuse une seule fois, donc exactement une exécution par défaite, que l'ouverture soit refusée puis réessayée ou non ; le widget serait créé après coup et `CreateWidget` est invérifiable en test ; `Save/` et `UHeartSubsystem` restent agnostiques du slot `Auto`). Si `DoesSlotExist(Auto)`, appelle `TryDeleteAutoSlot()` (virtuelle protégée, couture de test : `USaveSubsystem::Get(this)->DeleteSlot(SaveSlotNames::Auto)`). Échec ou sous-système absent : `Warning` (jamais `Error`), l'écran s'ouvre quand même ; slot absent : rien, sans log. **Seul `Auto` est supprimé** : `Manual1..3` ne sont jamais touchés. Conséquence documentée, non résolue : `main-menu` fait charger au Start Game la sauvegarde la plus récente ; après une défaite, un slot manuel peut donc encore être chargé depuis le menu (choix du joueur, pas un contournement).
- **Sauvegarde** : participant **placé**, clé `Heart.<nom>` (`SaveKeys::ForPlacedActor`), v1, `{Class, Health}` (ratio), enregistré au `BeginPlay`, retiré à l'`EndPlay` (modèle `ACauldron`). Un acteur placé reçoit `ReadSave` **après** son `BeginPlay` : pas de valeur `Restored*`, `SetHealthPercent` direct (ne diffuse jamais `OnDeath`). `ReadSave` valide tout avant d'agir : `Class` identique, `Health` dans `[UE_SMALL_NUMBER, 1]` (0 refusé : un Heart mort n'est jamais un état à restaurer), sinon refus loggué, jamais de clamp. Section absente = Heart pleine vie.

## Critères d'acceptation
- [ ] Un dégât non létal baisse le ratio de santé sans diffuser `OnHeartDestroyed` ni passer `IsDefeated()` à vrai ; un dégât létal diffuse exactement une fois et `IsDefeated()` devient vrai, les dégâts suivants ne rediffusent rien ; le Heart mort est caché, sans collision et n'est plus une cible valide (`IsAliveDestructible` faux).
- [ ] Un second `AHeart` enregistré est ignoré (`Warning`) : sa mort ne diffuse rien, celle du premier diffuse.
- [ ] Le Heart implémente `IDestructible` (composant de santé non nul) ; un soldat en `Engage`, dont le Heart est la seule cible vivante dans la zone, le choisit comme `CurrentTarget`.
- [ ] Un `SaveGame` puis `LoadGame` réel (`SaveSpec::FFixture`) restaure le ratio sauvegardé après des dégâts intermédiaires, sans `OnDeath` ni défaite ; ensuite un dégât létal déclenche encore la défaite, une seule fois.
- [ ] `ReadSave` refuse (retourne faux, santé inchangée) : `Health` 0, négatif, > 1, absent, `Class` d'un autre type.
- [ ] `OnHeartDestroyed` fait ouvrir `Defeat` (`IsUIOpen` vrai, jeu en pause via la couture `ApplyModalState`) ; une 2e diffusion ne rouvre rien ; Échap ne la ferme pas ; refusée puis un écran exclusif fermé : elle s'ouvre.
- [ ] Contrôleur de test, sous-système réel sur dossier temporaire (`SaveIsolationHelpers`), `Auto` et `Manual1` écrits : dès la diffusion de `OnHeartDestroyed`, avant tout bouton, `Auto` n'existe plus et `Manual1` existe, fichier inchangé ; un Heart seulement blessé ne supprime rien.
- [ ] Défaite dont l'ouverture est refusée puis réessayée : `TryDeleteAutoSlot` appelé exactement une fois au total ; une 2e diffusion ne le rappelle pas.
- [ ] `TryDeleteAutoSlot` forcé à faux : `Warning` loggué, `Defeat` s'ouvre quand même ; sans `Auto` existant, `TryDeleteAutoSlot` n'est pas appelé et rien n'est loggué.
- [ ] `Replay` appelle `OpenLevelByName` avec le nom du niveau courant, sans `HasPendingLoad` ; `ReturnToMainMenu` avec `MainMenuLevelName` (`Lvl_MainMenu`, ou la valeur modifiée) ; ni l'un ni l'autre ne touche `Auto` (le recréer avant le clic : il existe encore après).

## API exposée
```cpp
DECLARE_MULTICAST_DELEGATE(FOnHeartDestroyed);
UCLASS(BlueprintType) class UHeartSubsystem : public UWorldSubsystem {
  UFUNCTION(BlueprintPure, Category="Heart") bool IsDefeated() const;
  UFUNCTION(BlueprintPure, Category="Heart") AHeart* GetHeart() const;   // nullptr si aucun
  void RegisterHeart(AHeart*); void UnregisterHeart(AHeart*);           // AHeart::BeginPlay/EndPlay
  void NotifyHeartDestroyed(AHeart*);                                    // AHeart seulement
  FOnHeartDestroyed OnHeartDestroyed; };
class AHeart : AActor, IDestructible, ISaveParticipant  // GetHealthComponent_Implementation, GetSaveKey/Version/WriteSave/ReadSave
UCLASS(Abstract) class UDefeatScreenWidget : UUserWidget {
  UFUNCTION(BlueprintCallable, Category="Defeat") void Replay();         // OpenLevelByName(niveau courant)
  UFUNCTION(BlueprintCallable, Category="Defeat") void ReturnToMainMenu(); // OpenLevelByName(MainMenuLevelName)
  // protégée virtuelle (couture de test) : void OpenLevelByName(FName);
  UPROPERTY(EditAnywhere, Category="Defeat") FName MainMenuLevelName = "Lvl_MainMenu"; };
// Contrôleur : UPROPERTY(EditAnywhere, Category="UI") FName DefeatScreenId = "Defeat";
//   protégée virtuelle (couture de test) : bool TryDeleteAutoSlot();
```

## Valeurs réglables
`MaxHealth` (Heart) : 100, provisoire. `DefeatScreenId` : `Defeat`. `MainMenuLevelName` : `Lvl_MainMenu`. `ZOrder` de l'entrée : 20.

## Cas limites
- Autosave écrite la frame même de la défaite : la pause gèle `SetTimerForNextTick`, donc normalement jamais ; si elle l'était, le ratio 0 serait refusé à la lecture (Heart pleine vie, `Warning`). Noté en dette.
- Heart hors `BaseZone` : jamais ciblé, défaite impossible, sans erreur (`UE_LOG` `Warning` au `BeginPlay` si la zone existe et ne le contient pas).
- Chargement d'une sauvegarde pendant une vague : le Heart revient à son ratio sauvegardé, `bDefeated` reste faux (monde recréé).
- Nom d'acteur placé = clé de sauvegarde : renommer ou supprimer le Heart orpheline l'entrée (même limite que `AStoryTrigger`).

## Périmètre de fichiers
- **Créer** : `Source/Spooky_Spores/Heart/Heart.h/.cpp`, `HeartSubsystem.h/.cpp` (nouveau domaine) ; `UI/DefeatScreenWidget.h/.cpp` ; `Tests/HeartSpec.cpp` (sous-système, santé, ciblage, sauvegarde), `Tests/HeartDefeatUISpec.cpp` (contrôleur et widget), `Tests/HeartTestHelpers.h`.
- **Modifier** : `Core/Controller/Spooky_SporesPlayerController.h/.cpp` (abonnement, `DefeatScreenId`, suppression d'`Auto`, garde Échap, réessai).
- **Contenu (bp-integrator)** : `Placeables/Destructibles/BP_Heart`, `UI/Widgets/WBP_DefeatScreen`, `Core/Input/Contexts/DA_InputContext_Defeat`, entrée `Defeat` sur `BP_FirstPersonPlayerController`.
- **Points chauds** : `Lvl_Principal.umap` (placement du Heart dans la cabane, à sérialiser), `TODO.md`, `documentation-technique.md` (sections 9, 15, 17), `docs/DETTE_TECHNIQUE.md` (consistency-keeper en fin de branche). Ni `EResourceType`, ni `*.Build.cs`, ni `Default*.ini`. Vérifié : le C++ n'a aucun module nouveau (UMG déjà présent).
- Branches parallèles : ne pas toucher `WBP_SettingsMenu` ni `Lvl_Principal.umap` avec `main-menu` en même temps.

## Test humain (non automatisable)
Placement du Heart dans la cabane **et dans la zone de base** ; des soldats le ciblent bien en vague ; un sort ne le blesse pas ; l'écran « Défaite » apparaît au premier plan, curseur visible, jeu figé, Échap sans effet ; `Auto.json` disparaît du disque dès l'apparition de l'écran (vérifier aussi en fermant la fenêtre), `Manual*` intacts ; Rejouer relance une run neuve ; Menu principal ouvre `Lvl_MainMenu` ; aspect du bouton et du cube.

## Hors périmètre
- Visuel final du Heart, effet de destruction, son. Récompenses de méta-progression (GDD section 1). Victoire.
- Mort du joueur par ses PV (la dette « vivant à 0 PV » reste ouverte) ; soin ou réparation du Heart ; priorité de ciblage du Heart.
- Le menu principal lui-même (spec `main-menu`) ; déplacement de `BP_InventoryRemote`.
