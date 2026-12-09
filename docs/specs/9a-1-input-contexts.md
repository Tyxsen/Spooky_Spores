# Spec — Contextes d'input, écrans exclusifs et Échap (9a-1)
Item TODO : 9a, passe 1/2 | Branche : feature/input-contexts | Statut : validée par Timéo (2026-12-09)

## Objectif
Remplacer l'IMC unique par une pile de contextes (Gameplay, écrans, onglets) branchée sur `FUIWidgetEntry`. Décisions de Timéo (`Mapping_Controls.md` §11), mot pour mot : « Échap ouvre le menu des paramètres depuis le gameplay et ferme l'écran ouvert ; **fin de la touche O**. Un écran ne s'ouvre que si aucun autre écran n'est ouvert (un objet saisi ne compte pas, il reste tenu). » ; « **Fin du panneau de contrôles (Entrée)**, dès le 9a. Pas de remplaçant avant le 4b. » ; « **Ne change pas** : E (reste « interagir »), Tab (reste l'inventaire), clic gauche, clic droit en gameplay, L. » Dépend de l'item 8 (fait). Le 9a-2 s'appuie sur cette passe.

## Comportement
- **`UInputContextDefinition`** (`UDataAsset`, dossier `Input/`, nouveau domaine) : `Mappings` (IMC, peut être vide), `Priority` (commune à ses IMC), `bBlocksLowerContexts`, `bExclusiveScreen`. La pause reste sur `FUIWidgetEntry::bPausesGame` (déjà livré, non dupliqué).
- **`UInputContextStack`** (`UObject` créé et possédé par le contrôleur ; n'inclut rien de `Inventory/`, `Settings/`, `UI/`). Pile par ordre d'empilement. IMC actifs = du sommet vers le bas, jusqu'au premier contexte bloquant inclus. À chaque Push/Pop, un seul `OnActiveMappingsChanged(Removed, Added)` (delegate natif) si l'ensemble des (IMC, priorité) actifs change, sinon rien.
- Push d'un contexte nul ou déjà présent : refusé (`false`, warning). Pop le retire **où qu'il soit** (pas de dépendance à l'ordre d'appel). Choix technique : pile non-singleton, un `UObject` simple testable sans `LocalPlayer`.
- Le contrôleur applique le diff (retire puis ajoute) par `ApplyMappingContext(IMC, Priority, bAdd)`, virtuelle protégée = couture de test (modèle `ApplyModalState`). `FModifyContextOptions` par défaut : `bIgnoreAllPressedKeysUntilRelease` vaut true (vérifié dans `EnhancedInputSubsystemInterface.h`), donc l'appui de Tab ne referme pas ce qu'il ouvre. Effet de bord accepté : une direction tenue pendant le changement doit être relâchée puis ré-appuyée.
- **Branchement** : `FUIWidgetEntry::Context` (optionnel : un HUD n'en a pas). `SetUIOpen` : ouverture = Push puis visibilité ; fermeture = visibilité puis Pop. Le contexte `GameplayContext` (propriété du contrôleur) est poussé à `SetupInputComponent`, joueur local seulement, avant la création des widgets.
- **Écran exclusif** : `OpenUI` renvoie `false`, sans changement ni événement, si l'entrée a un `Context` exclusif et qu'un contexte exclusif est déjà dans la pile. Concerne Tab, Échap, `AInventoryRemote`. L'état du pawn (objet saisi) n'est jamais consulté.
- **Échap** : `IA_Escape` (`bTriggerWhenPaused`) dans `IMC_Common`, ajouté par `DefaultMappingContexts` (non géré par la pile, jamais retiré). `HandleEscapeInput` (protégée) : si une entrée à contexte exclusif est ouverte, `CloseUI` ; sinon `OpenUI(EscapeMenuId)`. Un appui = une seule action (jamais ferme puis rouvre).
- **Contextes livrés** : `Gameplay` (IMC_Gameplay, priorité 0, bloquant) ; `InventoryScreen` (IMC_InventoryScreen : Tab ferme, `IA_ToggleInventory` déjà `bTriggerWhenPaused` ; priorité 10, bloquant, exclusif) ; `Settings` (sans IMC, priorité 10, bloquant, exclusif) ; `InventoryTab` et `ServantsTab` (sans IMC, priorité 20, non bloquants, non exclusifs). `InventoryTab` reçoit son IMC au 9a-2 ; `ServantsTab` reste vide jusqu'à l'item 13.
- **Onglets** : `UInventoryScreenWidget::TabContexts` (`TMap<EInventoryTab, TObjectPtr<UInputContextDefinition>>`). Le widget garde le contrôleur (pointeur faible, reçu par `InitializeForPlayer`, idempotent). Passage `Visible` : Push du contexte de l'onglet courant ; `SelectTab` écran visible : Pop de l'ancien puis Push du nouveau ; passage `Collapsed`/`Hidden` : Pop. Écran fermé : aucun contexte d'onglet dans la pile.
- **O et Entrée** : `IA_ToggleSettings` et `IA_ToggleControls` ne sont plus mappées ; l'entrée `ControlsPanel` et le `ToggleAction` de l'entrée `Settings` sont retirés de `UIEntries`. La suppression des assets orphelins (`IA_ToggleSettings`, `IA_ToggleControls`, `WBP_ControlsPanel`) est une étape humaine (Content Browser, *Fix Up Redirectors*).
- `IMC_Default` devient `IMC_Gameplay` (renommage humain). La molette y reste (`IA_SelectHotbarSlot` sur `MouseWheelAxis`, `Negate`) ; `IMC_MouseLook` reste dans `MobileExcludedMappingContexts`, non géré (à revoir à l'item 10).

## Critères d'acceptation
- [ ] Push puis Pop : `IsActive`, `GetTop` et `GetDepth` suivent ; Push nul ou doublon refusé, état inchangé ; Pop d'un contexte absent : `false`.
- [ ] Contexte bloquant au-dessus : les IMC du dessous sont absents de `GetActiveMappings` ; non bloquant : union des deux ; Pop du bloquant : ils reviennent.
- [ ] `OnActiveMappingsChanged` part une fois par Push/Pop réel avec les listes `Removed`/`Added` exactes, et ne part pas si l'ensemble actif ne change pas (contexte sans IMC).
- [ ] Contrôleur : après `SetupInputComponent`, `GameplayContext` est dans la pile et `ApplyMappingContext(…, true)` a reçu ses IMC ; à l'ouverture d'un écran bloquant, les retraits précèdent les ajouts.
- [ ] `OpenUI` d'un écran exclusif alors qu'un autre est ouvert : `false`, `IsUIOpen` inchangé, pas d'`OnUIOpenChanged`, pile inchangée ; avec le premier fermé, le second s'ouvre. Une entrée sans `Context` (HUD, barre) s'ouvre toujours.
- [ ] `OpenUI` empile le `Context` de l'entrée, `CloseUI` le retire ; une entrée `bOpenAtStart` avec `Context` est empilée au démarrage.
- [ ] `HandleEscapeInput` : gameplay seul → `EscapeMenuId` ouvert ; écran exclusif ouvert → fermé, et aucun autre ouvert au même appel ; contexte non exclusif au sommet : Échap ne le ferme pas.
- [ ] `SelectTab` écran ouvert : Pop de l'ancien contexte d'onglet, Push du nouveau (pile = Gameplay, écran, onglet) ; écran fermé : jamais de contexte d'onglet.
- [ ] **Extensibilité** : dans la Spec, deux définitions créées sans modifier `Input/` (« roue » : non bloquante, non exclusive ; « gestion » : bloquante, exclusive) passent par `UInputContextStack` et par une `FUIWidgetEntry` : mêmes garanties que ci-dessus.

- [ ] **Robustesse (ajout après revue)** : (a) deux entrées partageant le même `Context` non exclusif : la fermeture de la 1re ne retire pas le contexte tant que la 2e est ouverte, et un Pop n'a lieu que pour une entrée dont le Push a réussi ; (b) `EscapeMenuId` désignant une entrée dont le `Context` n'est pas exclusif (ou sans `Context`) : Échap la ferme quand elle est ouverte, au lieu de rester sans effet ; (c) `SetVisibility` d'un `UInventoryScreenWidget` dans un monde en démontage (`UWorld::bIsTearingDown` forcé à true) : aucun Push ni Pop.

## API exposée
- `UInputContextDefinition` : `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input|Context")` sur `TArray<TObjectPtr<UInputMappingContext>> Mappings`, `int32 Priority = 0`, `bool bBlocksLowerContexts = true`, `bool bExclusiveScreen = false`.
- `UInputContextStack` : `bool PushContext(UInputContextDefinition*)`, `bool PopContext(UInputContextDefinition*)`, `bool IsActive(const UInputContextDefinition*) const`, `const UInputContextDefinition* GetTop() const`, `int32 GetDepth() const`, `bool HasExclusiveScreen() const`, `void GetActiveMappings(TArray<FActiveInputMapping>&) const` (`FActiveInputMapping { IMC, Priority }`), `FOnActiveMappingsChanged OnActiveMappingsChanged`.
- Contrôleur : `UFUNCTION(BlueprintPure, Category = "UI") UInputContextStack* GetInputContextStack() const`, `EscapeAction` (`UInputAction`), `EscapeMenuId`, `GameplayContext` (`EditAnywhere`), `virtual void ApplyMappingContext(...)`, `void HandleEscapeInput()` (protégées).
- `FUIWidgetEntry::Context` : `UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI") TObjectPtr<UInputContextDefinition>`.

## Valeurs réglables
`EscapeMenuId` : `Settings` ; priorités : Gameplay 0, écrans 10, onglets 20 (sur les DataAssets).

## Cas limites
- Chargement d'une sauvegarde depuis l'onglet Sauvegardes (Settings ouvert) : le niveau se recharge, le nouveau contrôleur crée une pile neuve (`AppliedInputContextData` vit dans le `PlayerInput` du contrôleur, `EnhancedInputSubsystemInterface.cpp`) ; Gameplay est poussé au démarrage. Test humain.
- Changement de pawn : sans effet sur la pile (possédée par le contrôleur).
- Une entrée pausante sans `Context` (non migrée) fonctionne comme avant, sans Push.
- Le contrôleur ne pousse aucun contexte pour un contrôleur non local.

## Périmètre de fichiers
- **Créer** : `Source/Spooky_Spores/Input/InputContextDefinition.h/.cpp`, `Input/InputContextStack.h/.cpp`, `Tests/InputContextStackSpec.cpp`, `Tests/InputContextControllerSpec.cpp`.
- **Modifier (C++)** : `UI/UIWidgetEntry.h`, `UI/InventoryScreenWidget.h/.cpp`, `Core/Controller/Spooky_SporesPlayerController.h/.cpp`, `Tests/PlayerUITestHelpers.h` (surcharge du seam), `Tests/PlayerUIControllerSpec.cpp` seulement si une assertion existante change.
- **Content** (`bp-integrator` ou humain) : 5 DataAssets `Core/Input/Contexts/`, `IMC_Common`, `IMC_InventoryScreen`, `IA_Escape`, renommage `IMC_Default` (humain), `BP_FirstPersonPlayerController` (entrées, `DefaultMappingContexts`, `GameplayContext`, `EscapeAction`), `WBP_InventoryScreen` (`TabContexts`).
- **Points chauds** : aucun dans le code. En fin de branche, `consistency-keeper` : `documentation-technique.md` (§15, §16, §« IMC_Default »), `README.md` (table des contrôles), `TODO.md`, `docs/DETTE_TECHNIQUE.md` (entrées citant `IMC_Default`). `Lvl_Principal.umap` non touché.

## Hors périmètre
- Touches 1 à 9, A, Ctrl + A, Maj + clic, pile au curseur (9a-2). Onglet « Contrôles », remappage (4b). Roue des sorts (10), vue de gestion (13). E et clic droit contextuels (9b).
- Automatisable : tout ce qui précède, via les coutures. **Test humain** : routage réel des touches (Échap, Tab, molette), O et Entrée sans effet, effet de `bIgnoreAllPressedKeysUntilRelease`, rechargement avec Settings ouvert.

## Décision : Échap en PIE
- **Problème** : en PIE, Échap arrête la session (`DebuggerCommands.cpp:358` : commande éditeur « Stop », chord par défaut `Escape`, traitée par `SGlobalPlayWorldActions::OnKeyDown`).
- **Décision de Timéo** : remapper « Stop » (Editor Preferences, Keyboard Shortcuts, catégorie « Play World ») sur `Maj + Échap`, pour tester directement en PIE et non en Standalone. Étape **humaine**, réglage local hors dépôt, à refaire sur les deux machines ; vérifier qu'aucun conflit n'apparaît dans le panneau.
