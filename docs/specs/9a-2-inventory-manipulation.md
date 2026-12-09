# Spec — Manipulation de l'inventaire (9a-2)
Item TODO : 9a, passe 2/2 | Branche : feature/input-contexts | Statut : validée par Timéo (2026-12-09)

## Objectif
Manipuler l'inventaire « à la Minecraft ». Décisions de Timéo (`Mapping_Controls.md` §11), mot pour mot : « Touches 1 à 9 en gameplay (emplacement actif de la barre) ; en inventaire, 1 à 9 échangent le slot survolé avec la barre. » ; « A jette 1 objet de la pile survolée, Ctrl + A toute la pile » ; « Maj + clic (transfert **inventaire ↔ barre seulement**, pas de conteneur dans le jeu) » ; « Clic droit sur une pile : prend la **moitié arrondie au supérieur** dans une pile au curseur (sans maintenir). Clic droit sur un slot (vide ou même type) : y dépose **1** par clic. Clic droit hors de l'inventaire : **jette 1** par clic. Clic gauche sur un slot avec la pile au curseur : fusion si même type, le reste demeure au curseur. **Fermeture de l'écran : la pile au curseur retourne à son slot d'origine** » ; drops : « apparaître **immédiatement**, devant le joueur (pas sous ses pieds), avec l'impulsion dirigée selon `GetActorEyesViewPoint()` ». **Dépend du 9a-1** : `UInputContextStack`, contexte `InventoryTab`, `TabContexts` de l'écran, `IA_Escape`.

## Comportement
- **Logique d'inventaire en C++, dans un nouveau `UInventoryCursorSubsystem`** (`UWorldSubsystem`, `BlueprintType`, `Inventory/`). Il tient le survol (`Container`, `Index`), la pile au curseur (`FHotbarSlot` + slot d'origine) et les opérations ci-dessous ; il ne spawne rien : il diffuse `OnItemThrown(Type, Amount)`.
- **Extension de `UHotbarSubsystem`** (opérations sur les deux conteneurs, en s'appuyant sur `UBaseInventorySubsystem`) : `TryTakeFromSlot`, `TryPutIntoSlot`, `TryQuickMove`, `SetActiveSlot`.
- **1 à 9 en gameplay** : `IA_HotbarSlot` dans `IMC_Gameplay`, le Character appelle `UHotbarSubsystem::SetActiveSlot`. **1 à 9 en inventaire** : `IA_HotbarSwap` dans `IMC_InventoryTab`, liée par le contrôleur (qui possède l'UI), vers `SwapHoveredWithHotbar`. Choix technique : un `UInputAction` Axis1D par famille, valeur = numéro (modificateur `Scalar` par touche) ; repli 9 actions si le moteur ne le permet pas.
- **Échange 1-9** : même règle que le glisser (`TryTransfer`, fusion si même type) ; si le slot survolé est vide, l'objet de la barre N vient s'y poser ; survol absent ou même slot : rien.
- **A / Ctrl + A** : `IA_DropOne` (A) et `IA_DropStack` (Ctrl + A, trigger de chord) dans `IMC_InventoryTab`, liées par le contrôleur vers `DropHovered(bool bWholeStack)`. **Décision de Timéo** : Ctrl tenu, « A » seul ne doit **pas** partir. L'implémenteur vérifie d'abord dans le code moteur local le mécanisme (ex. trigger bloqueur de chord) ; critère testable sur la configuration des triggers, puis test humain.
- **Maj + clic gauche** (`UItemSlotWidget`, `FPointerEvent::IsShiftDown`) : `TryQuickMove(Container, Index)` vers l'autre conteneur, sans démarrer de glisser. Remplit d'abord les piles du même type non pleines (ordre d'index), puis les slots vides ; déplace le maximum, le reste demeure.
- **Clic droit** (`UItemSlotWidget`, bouton droit) : `RightClickSlot`. Curseur vide : prend `ceil(n/2)`. Curseur plein : dépose 1 (slot vide ou même type avec place), sinon refus. **Clic gauche avec pile au curseur** : `LeftClickSlot`. **Clic droit hors slot** (`UInventoryScreenWidget`, bouton droit, écran visible) : `ThrowOneFromCursor`.
- **Pile au curseur ignore** 1 à 9, A et Ctrl + A (confirmé par Timéo).
- **Retour à la fermeture** : `UInventoryScreenWidget::SetVisibility` (Collapsed/Hidden) appelle `ReturnCursorStack` et efface le survol. Ordre : slot d'origine (fusion ou vide), puis `TryAddPlayerResource`, puis `OnItemThrown`. Aucune sauvegarde n'est possible écran ouvert (§11) : la pile n'est pas sauvegardée. **Garde `UWorld::bIsTearingDown`** (`CLAUDE.md` §8) : pendant le démontage du monde, aucun jet ni spawn.
- **Visuel de la pile au curseur** (ajout validé en réponse à Timéo) : le glisser de l'item 8 ne suffit pas, son visuel n'existe que bouton enfoncé. `UInventoryScreenWidget` crée un `UItemDragVisualWidget` (même classe que le glisser, réglage `CursorVisualClass`), le positionne sur le curseur à chaque tick et ne l'affiche que si la pile est non vide. **Non hit-testable** (sinon il intercepte les clics sous le curseur). Création par un point protégé virtuel (`CreateWidget` renvoie `nullptr` en test, `CLAUDE.md` §8). Style : item 19.
- **Jet** : `ASpooky_SporesCharacter` s'abonne à `OnItemThrown` (BeginPlay/EndPlay, modèle FOV) et appelle `AResourceDrop::SpawnDropAt`. Un drop = une pile entière. Choix technique : drop immédiat plutôt que file d'attente (raisons au §11) ; repli de Timéo si l'impulsion ne s'exerce pas à la reprise de la pause.
- Un jet est **refusé sans rien retirer** si `OnItemThrown` n'a aucun écouteur (aucune perte d'objet sans pawn).
- **Télécommande** : unique, non divisible ni jetable ; clic droit, A, Ctrl + A refusés ; Maj + clic vers l'inventaire refusé (règle de `TryTransfer`).

## Critères d'acceptation
- [ ] `SetActiveSlot(i)` : sélection + un seul `OnActiveSlotChanged` ; index invalide ou déjà actif : `false`, rien diffusé.
- [ ] `TryQuickMove` : 40 graines (pile max 64) vers une barre contenant 30 graines → la pile de 30 monte à 64 et les 6 restantes vont au premier slot vide ; barre pleine : `false`, rien ne change ; Remote vers l'inventaire : refusé.
- [ ] `RightClickSlot` curseur vide : pile de 5 → curseur 3, slot 2 ; pile de 1 → curseur 1, slot vide ; slot vide ou Remote : refus.
- [ ] `RightClickSlot` curseur plein : +1 sur slot vide ou même type ; type différent ou pile pleine : refus, rien ne change.
- [ ] `LeftClickSlot` : slot vide → toute la pile ; même type → fusion jusqu'au max, reste au curseur ; type différent → échange (le contenu du slot passe au curseur).
- [ ] `ReturnCursorStack` après un enchaînement de clics : la somme (inventaire + barre + curseur + jetés) par type est conservée ; la pile retourne au slot d'origine quand il peut l'accueillir, sinon au premier slot libre ; curseur vide ensuite.
- [ ] `DropHovered(false/true)` : retire 1 / toute la pile du slot survolé et diffuse `OnItemThrown(Type, Amount)` ; ignoré curseur plein ; refusé sans écouteur, survol vide ou Remote.
- [ ] `ThrowOneFromCursor` retire 1 du curseur et diffuse ; curseur vide : rien.
- [ ] `SwapHoveredWithHotbar(n)` : échange / fusion / pose dans slot vide comme décrit ; ignoré curseur plein ; slot survolé = slot de la barre ciblé : rien.
- [ ] `SpawnDropAt` crée un drop du bon type, quantité et lieu ; `ComputeThrow` (statique du Character) place le point de départ à `DropForwardDistance` devant l'œil et l'impulsion le long du regard ; l'écran caché avec une pile au curseur la rend (test du widget).
- [ ] **Après revue** : (a) `SelectTab` écran visible avec une pile tenue : la pile retourne (`ReturnCursorStack`) et le survol est effacé avant le changement d'onglet, donc un clic droit hors slot dans l'onglet Serviteurs ne jette rien ; (b) Maj + clic gauche avec une pile tenue : c'est `LeftClickSlot` qui agit, jamais `TryQuickMove` ; (c) un Character sans `DropClass` valide au `BeginPlay` ne produit qu'un log de niveau Warning (jamais Error : un log Error fait échouer les Automation Specs qui spawnent un Character sans `DropClass`).
- [ ] Visuel du curseur : pile non vide → visible, type et quantité exacts, non hit-testable ; vide ou écran fermé → masqué. `ReturnCursorStack` pendant le démontage du monde : rien n'est spawné, pas d'`ensure`.

## API exposée
- `UInventoryCursorSubsystem` (toutes `UFUNCTION(BlueprintCallable, Category = "Inventory")`, `bool` = l'opération a eu lieu) : `SetHoveredSlot(EItemContainer, int32)`, `ClearHoveredSlot(EItemContainer, int32)` (sans effet si autre slot survolé), `RightClickSlot`, `LeftClickSlot`, `ThrowOneFromCursor`, `DropHovered(bool)`, `SwapHoveredWithHotbar(int32 HotbarIndex)`, `void ReturnCursorStack()`, `BlueprintPure GetCursorStack() const` (`FHotbarSlot`), `FOnItemThrown OnItemThrown` (`BlueprintAssignable`, dynamique : `EResourceType Type, int32 Amount`).
- `UHotbarSubsystem` : `bool TryTakeFromSlot(EItemContainer, int32, int32 Amount, FHotbarSlot& OutTaken)`, `bool TryPutIntoSlot(EItemContainer, int32, EResourceType, int32 Amount, int32& OutRemainder)`, `bool TryQuickMove(EItemContainer, int32)`, `bool SetActiveSlot(int32)`.
- Contrôleur : `UFUNCTION(BlueprintPure, Category = "UI") UInventoryCursorSubsystem* GetInventoryCursor() const` ; `HotbarSwapAction`, `DropOneAction`, `DropStackAction` (`EditAnywhere`). Character : `HotbarSlotAction`, `TSubclassOf<AResourceDrop> DropClass`, `virtual void DoSelectHotbarSlotNumber(int32)` (`BlueprintCallable`), `static ComputeThrow(...)`. `AResourceDrop::SpawnDropAt(UWorld*, TSubclassOf<AResourceDrop>, EResourceType, int32, const FVector& Location, const FVector& Impulse)` statique.
- `UItemSlotWidget` : surcharges `NativeOnMouseEnter/Leave`, `NativeOnMouseButtonDown` (droit, Maj). `UInventoryScreenWidget::NativeOnMouseButtonDown` (clic droit hors slot).

## Valeurs réglables
`DropForwardDistance` : 100 cm ; `DropThrowStrength` : 300 (sur le Character ; placeholders, à régler au game feeling, le §11 ne fixe pas de valeur).

## Cas limites
- Clavier AZERTY : la rangée de chiffres donne `& é " ' ( - è _ ç` sans Maj ; je n'ai pas vérifié quelle `FKey` Unreal envoie (voir question). Test humain obligatoire.
- Clic droit « hors de l'inventaire » : exige que la racine ou le fond de `WBP_InventoryScreen` soit hit-testable ; sinon le clic ne remonte pas. Test humain.
- Drop jeté vers le joueur : le délai de ramassage (0,5 s) ne court qu'après la pause (timers figés) ; le drop peut être repris au retour. Comportement voulu.
- Impulsion appliquée pendant la pause : non vérifié (§11), à contrôler en PIE.
- Pile au curseur et type différent au clic droit : refus (le §11 ne précise que « vide ou même type »).

## Périmètre de fichiers
- **Créer** : `Inventory/InventoryCursorSubsystem.h/.cpp`, `Tests/InventoryCursorSpec.cpp`, `Tests/InventoryCursorWidgetSpec.cpp`.
- **Modifier (C++)** : `Inventory/HotbarSubsystem.h/.cpp`, `Resources/ResourceDrop.h/.cpp`, `Core/Character/Spooky_SporesCharacter.h/.cpp`, `Core/Controller/Spooky_SporesPlayerController.h/.cpp`, `UI/ItemSlotWidget.h/.cpp`, `UI/InventoryScreenWidget.h/.cpp`, `Tests/HotbarSpec.cpp` (`SetActiveSlot`, quick move), `Tests/HotbarUITestHelpers.h`.
- **Content** : `IA_HotbarSlot`, `IA_HotbarSwap`, `IA_DropOne`, `IA_DropStack`, `IA_ModifierCtrl` (chord), `IMC_InventoryTab` (relié à la définition `InventoryTab`), `IMC_Gameplay` (1 à 9), `BP_FirstPersonCharacter` (`HotbarSlotAction`, `DropClass`), `BP_FirstPersonPlayerController` (3 actions), `WBP_InventorySlot` et `WBP_InventoryScreen` (hit-test, enfants non focusables).
- **Points chauds** : `EResourceType`, `*.Build.cs`, `Default*.ini` : aucun. Fin de branche (`consistency-keeper`) : `documentation-technique.md` (§4, §15), `README.md`, `TODO.md`, `docs/DETTE_TECHNIQUE.md`.

## Hors périmètre
- Conteneurs externes, remappage (4b), glisser-déposer du menu des serviteurs, sauvegarde de la pile au curseur, icônes d'objets, refonte visuelle (item 19).
- Automatisable : toutes les opérations (sous-systèmes, `ComputeThrow`, `SpawnDropAt`, retour à la fermeture). **Test humain** : clics Slate réels (Maj, droit, hors slot), A / Ctrl + A, touches 1-9 sur AZERTY, impulsion pendant la pause, aspect de la pile au curseur.

## Décisions de Timéo (2026-12-09) sur les règles que le §11 laissait ouvertes
Toutes validées : (1) 1-9, A, Ctrl + A ignorés pendant qu'on porte une pile ; (2) clic gauche, pile au curseur : slot vide → tout poser, autre type → échange (comme le glisser de l'item 8) ; (3) clic droit avec un type différent : refus ; (4) la télécommande ne se divise ni ne se jette ; (5) AZERTY : mapper la touche chiffre **et** la touche non shiftée (`Ampersand`, `E_AccentAigu`, `Quote`, `Apostrophe`, `LeftParantheses`, `Hyphen`, `E_AccentGrave`, `Underscore`, `C_Cedille`, présentes dans `InputCoreTypes.cpp`), à confirmer en PIE ; QWERTY reste au 4b.
