# Spec — UI de sélection de recettes du chaudron
Item TODO : 15 (tranche 15a) | Branche : feature/cauldron-recipe-ui | Statut : brouillon

## Objectif
Rebrancher le chaudron (inutilisable depuis le 9b) : clic droit sur lui ouvre un menu qui liste les recettes avec leurs ingrédients (requis vs stock du joueur) ; le joueur choisit celle qu'il brasse (GDD : « préparer une potion au chaudron »). Remplace la règle provisoire « première recette payable ».

## Comportement
- Entrée : `ACauldron::OnSecondaryInteract` (le Character arbitre déjà : clic droit, objet actif sans usage ou mains vides, cf. télécommande). Aucun changement du Character ni du contrôleur.
- Par état : `Idle` = prépare le menu puis `OpenUI(RecipeMenuId)`, renvoie `true` si l'écran s'est ouvert ; `Ready` = `CollectOutput` (collecte actuelle inchangée, reste `Ready` si ça ne rentre pas), renvoie `true` si collecté ; `Brewing` = `false`, rien. Clic gauche inchangé (`Ignored`).
- Le chaudron donne la cible au widget : `Controller->GetUIWidget(RecipeMenuId)` → cast `UCauldronRecipeMenuWidget` → `SetCauldron(this)` **avant** `OpenUI` (la liste est donc recalculée à chaque ouverture ; le jeu est en pause menu ouvert, le stock ne bouge pas).
- `OnInteract_Implementation` ne démarre plus rien : `Ready` → collecte, sinon rien. `TryStartBrewing` et `FindFirstAffordableRecipe` sont supprimées.
- `TryStartRecipe(int32)` : refuse hors `Idle`, indice invalide ou recette sans ingrédient ; vérifie **tous** les types (`GetPlayerResourceCount`) puis `TrySpendPlayerResource` par type (atomique, chemin unique de CLAUDE.md section 4) ; puis mêmes effets qu'aujourd'hui (`ActiveRecipeIndex`, `Brewing`, timer, durée 0 = `Ready`). `RecipeIndex` sauvegardé : format et version inchangés.
- `MakeRecipeViews()` : une `FCauldronRecipeView` par recette valide, dans l'ordre du tableau, `RecipeIndex` = indice d'origine ; recette sans ingrédient omise ; `bAffordable` = tous `Owned >= Required`.
- Widget `UCauldronRecipeMenuWidget` (`Abstract`, parent de `WBP_CauldronRecipeMenu`, `IPlayerUIWidget`) : toute la logique en C++, le BP fait la mise en page. `SetCauldron` appelle l'événement BP `OnRecipesRefreshed(Views)` ; le BP crée une ligne par recette, grisée si `!bAffordable`, avec des `WBP_CostLine` (réutilisés, `FCostLine`) pour les ingrédients. Clic sur une ligne → `ChooseRecipe(RecipeIndex)` ; si `true`, le widget ferme son entrée (`CloseUI(MenuEntryId)`).
- Choix techniques : widget dans `UIEntries` de `BP_FirstPersonPlayerController`, `Id` `CauldronRecipes`, `ZOrder` 13 (> `BuildBar` 11, piège clics), `bPausesGame` vrai (curseur + clics), `Context` = nouveau `DA_InputContext_CauldronMenu` (`bExclusiveScreen` vrai, `Mappings` vide, `bBlocksLowerContexts` vrai) : Échap le ferme sans aucun code, sans `ToggleAction`. Boutons `Is Focusable` décoché. Point de substitution de création de widget : le `CreateUIWidget` existant du contrôleur (le widget ne crée aucun widget enfant en C++). `FCostLine` vient de `Building/BuildingSubsystem.h` (couplage assumé : une struct de données, évite un doublon).

## Critères d'acceptation
- [ ] `TryStartRecipe(1)` sur [A, B] toutes deux payables : état `Brewing`, `GetActiveRecipeIndex()==1`, seuls les ingrédients de B sont débités (A intacts).
- [ ] Recette payable avec un type suffisant et un insuffisant : `false`, état `Idle`, **aucun** stock modifié (atomicité).
- [ ] Ingrédient réparti barre + inventaire (ex. 2 + 1 pour 3) : accepté, le stock total tombe à 0.
- [ ] `TryStartRecipe` renvoie `false` sans rien changer pour : indice -1, indice `Num()`, recette sans ingrédient, chaudron `Brewing`, chaudron `Ready`.
- [ ] `MakeRecipeViews` : `Required`/`Owned` égaux au stock barre + inventaire, ordre et `RecipeIndex` conservés, recette sans ingrédient absente, `bAffordable` faux dès qu'un `Owned < Required`.
- [ ] `OnSecondaryInteract` sur `Idle` avec l'entrée enregistrée : renvoie `true`, `IsUIOpen(RecipeMenuId)`, `GetCauldron()` du widget = ce chaudron ; sans entrée ou écran exclusif déjà ouvert : `false`.
- [ ] `OnSecondaryInteract` sur `Brewing` : `false`, UI fermée, état inchangé ; sur `Ready` avec place : `true`, état `Idle`, sortie ajoutée à l'inventaire ; sans place : `false`, reste `Ready`.
- [ ] `ChooseRecipe(i)` payable : chaudron `Brewing` avec la recette `i` et `IsUIOpen` faux ; non payable : `false`, état `Idle`, menu toujours ouvert ; chaudron détruit (pointeur faible) : `false`.
- [ ] Aller-retour de sauvegarde après `TryStartRecipe(1)` : `WriteSave` puis `ReadSave` sur un chaudron neuf restituent `Brewing`, `RecipeIndex` 1, temps restant, sans dépense ni remboursement.
- [ ] `OnInteract` sur `Idle` ne démarre aucun brassage ; sur `Ready` collecte.

## API exposée
```cpp
// Cauldron.h (ajouts, public)
USTRUCT(BlueprintType) struct FCauldronRecipeView {
  UPROPERTY(BlueprintReadOnly) int32 RecipeIndex = INDEX_NONE;
  UPROPERTY(BlueprintReadOnly) EResourceType OutputType = EResourceType::Potion;
  UPROPERTY(BlueprintReadOnly) int32 OutputAmount = 1;
  UPROPERTY(BlueprintReadOnly) float BrewDuration = 0.f;
  UPROPERTY(BlueprintReadOnly) TArray<FCostLine> Ingredients;   // Type, Required, Owned
  UPROPERTY(BlueprintReadOnly) bool bAffordable = false; };
UFUNCTION(BlueprintPure, Category="Cauldron") TArray<FCauldronRecipeView> MakeRecipeViews() const;
UFUNCTION(BlueprintCallable, Category="Cauldron") bool TryStartRecipe(int32 RecipeIndex);
virtual bool OnSecondaryInteract_Implementation(AActor* InteractingActor) override;
UPROPERTY(EditAnywhere, Category="Cauldron|UI") FName RecipeMenuId = "CauldronRecipes";
// Resources/CauldronRecipeMenuWidget.h : UCLASS(Abstract), UUserWidget + IPlayerUIWidget
UFUNCTION(BlueprintCallable, Category="Cauldron|Menu") void SetCauldron(ACauldron* InCauldron);  // pointeur faible, rafraîchit
UFUNCTION(BlueprintCallable, Category="Cauldron|Menu") bool ChooseRecipe(int32 RecipeIndex);
UFUNCTION(BlueprintPure, Category="Cauldron|Menu") ACauldron* GetCauldron() const;
UFUNCTION(BlueprintImplementableEvent, Category="Cauldron|Menu") void OnRecipesRefreshed(const TArray<FCauldronRecipeView>& Views);
UPROPERTY(EditDefaultsOnly, Category="Cauldron|Menu") FName MenuEntryId = "CauldronRecipes";
```

## Valeurs réglables
`RecipeMenuId` / `MenuEntryId` : `CauldronRecipes` (doivent coïncider avec l'`Id` de l'entrée). `ZOrder` : 13. Recettes : inchangées (`Recipes` de chaque instance).

## Cas limites
- Une instance placée dans le niveau garde ses `Recipes` éditées à la main : vérifier l'instance de `Lvl_Principal`, pas seulement `BP_Cauldron`.
- Un seul chaudron par menu à la fois : `SetCauldron` écrase la cible précédente.
- Sortie qui ne rentre pas à la collecte : le brassage a déjà consommé les ingrédients (comportement actuel, conservé).
- Recette sans ingrédient : jamais listée ni lançable (erreur de configuration).

## Périmètre de fichiers
Créer : `Resources/CauldronRecipeMenuWidget.h/.cpp` ; `Tests/CauldronRecipeSpec.cpp` (logique + ouverture, avec le rig de `PlayerUITestHelpers.h`) ; `Tests/CauldronRecipeMenuSpec.cpp` (widget, via `FScopedAllowAbstractClassAllocation`) ; assets `WBP_CauldronRecipeMenu`, `DA_InputContext_CauldronMenu`.
Modifier : `Resources/Cauldron.h/.cpp` ; `Tests/SaveFieldsCauldronSpec.cpp` et `Tests/HotbarSpec.cpp` (démarrent le brassage par `OnInteract` : migrer vers `TryStartRecipe`, à vérifier par grep) ; `BP_FirstPersonPlayerController` (entrée `UIEntries`) ; `BP_Cauldron` (aucune valeur à changer).
Points chauds : `documentation-technique.md` (section 6 + UI, par `consistency-keeper` en fin de branche), `docs/DETTE_TECHNIQUE.md` (entrée « sélection de recette », chaudron débranché). Pas de `.umap`, pas de `Build.cs` (`UMG` déjà là via les autres widgets), pas d'`EResourceType`.

## Hors périmètre
Effets des bâtiments, graine rendue, construction de chaudrons, `WBP_CauldronProgress` multi-chaudrons ; annulation d'un brassage ; icônes et art définitifs ; rafraîchissement en direct pendant le menu ; remappage de touche (aucune touche créée).

## Tests humains (PIE)
Clic droit mains vides et avec objet sans usage ouvre le menu, avec la télécommande en main c'est l'inventaire ; mise en page, ligne grisée, quantités ; clic sur une recette lance le bon brassage et `CauldronProgress` suit ; Échap ferme ; curseur visible, jeu en pause, clics reçus (ZOrder) ; collecte au clic droit sur `Ready`.

## Questions
- Clic droit sur un chaudron `Brewing` : rien ne se passe → je propose de laisser ainsi (pas de menu consultatif) → qu'en penses-tu ?
- Clic droit sur `Ready` : collecte directe, sans menu → je propose d'appliquer ceci (collecte actuelle conservée) → qu'en penses-tu ?
