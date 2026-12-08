# Spec — Barre de raccourcis + glisser-déposer (item 8)
Item TODO : 8 | Branche : feature/hotbar-drag-drop | Statut : validée par Timéo (2026-12-08) | Découpage : 8a logique + ramassage + sauvegarde, 8b UI, 8c molette (8c après 8a : `Spooky_SporesCharacter.cpp` commun)

## Objectif
Donner au joueur une barre de 9 emplacements (4ᵉ barre, `GDD.md` « Inventaire partagé ») que le serviteur ne voit pas : il y met à l'abri ce qu'il ne veut pas lui laisser. Dépend de 7a/7b (`UBaseInventorySubsystem`, écran à onglets) ; prépare les items 9, 10, 15.

## Décisions de Timéo (mot pour mot)
- « L'item dans l'inventaire sera au slot 9 par défaut, pourra être déplacé dans la barre des raccourcis mais jamais jeter ou mis dans l'inventaire »
- « je suis d'accord pour que le joueur puisse encore utiliser les graines de sa barre de raccourcis pour les planter par exemple, ça change juste pour le serviteur »
- « Le serviteur peut se servir dans l'inventaire partagé mais il n'a pas accès aux items dans la barre de raccourcis du joueur donc le joueur aura juste à drag and drop depuis l'inventaire les objets qu'il souhaite sécuriser du serviteur »
- « l'ui de l'inventaire est clairement à refaire mais c'est pas pour maintenant » : grille inchangée, provisoire.
- « la barre des raccourcis doit se voir depuis l'hud, comme dans minecraft » (2026-12-08)
- Q1 : « Je veux qu'on puisse se déplacer avec la molette dans l'inventaire comme dans Minecraft et dès maintenant. »
- Q2 : « Ok ça me va qu'elle soit juste présente et déplaçable dans cette item et activable dans le prochain. »
- Q3 : « (a) Un drop ramassé va dans le slot de l'inventaire (et la barre de raccourcis comprise) du même type que lui et qui est pas encore plein. Une fois qu'il n'y en a plus et qu'ils sont tous pleins, il va d'abord dans le premier slot vide de la barre de raccourcis puis du haut gauche au bas droit de l'inventaire. | (b) Quand on déplace un stack vers un autre stack du même type, ça fusionne et laisse le reste de ce qui n'a pas pu être fusionné dans le drag and drop du joueur. | (c) Oui je suis d'accord. »
- Q4 : « Oui exactement. » (refus silencieux, la télécommande retourne à sa place)
- Q5 : « WBP_ResourceCounter ne sera plus là dans la release final du jeu. Ce sera une mini apparition sur le côté lorsque le joueur ou le serviteur ramassera un objet. Mais à ne pas gérer maintenant. »
- Q6 : « Si le joueur fait clic gauche, ça fusionne mais si le joueur fait clic droit, ça échange les deux stacks entre celui qu'il drag and drop et celui sur lequel il pointe. Mais pour l'instant ne pas mettre clic droit, ce sera au prochain item. »

## Comportement
- **8a** : `UHotbarSubsystem` (`UWorldSubsystem`, `BlueprintType`, `Inventory/`) = 9 `FHotbarSlot`, conteneur distinct des 27 slots ; l'inventaire ne le connaît pas (`InitializeDependency`). Choix technique : sous-système de monde (survit au pawn, testable sans pawn, modèle de l'inventaire).
- Nouvelle partie : `Remote` à l'emplacement 9 (index 8), 8 vides. Invariant : **exactement un `Remote`**, jamais dans l'inventaire. `EHotbarItemKind {Empty, Resource, Remote}` (pas un `EResourceType`).
- `TryTransfer` (clic gauche seul), stack entier, 4 combinaisons de conteneurs (inventaire ↔ barre, inventaire → inventaire, barre → barre) : cible vide = déplacement ; même type = fusion, le reste demeure à la source ; cible pleine de même type = refus ; **type différent = ÉCHANGE** des deux stacks (décision de Timéo du 2026-12-08, voir « Compléments 8b ») : chaque emplacement ne porte qu'un stack, l'échange est donc toujours faisable. Le `Remote` : déplaçable vers un emplacement **vide** de la barre, ou échangeable avec un stack de la **barre** (le stack va à l'ancien emplacement du `Remote`) ; jamais vers l'inventaire (un échange `Remote` ↔ stack d'inventaire est refusé), jamais cible de fusion. Atomique : aucun état partiel, aucun signal sur un refus.
- **Ramassage du joueur** (vérifié dans `AResourceDrop::TryCollect` : seul un pawn contrôlé par le joueur ramasse, via `TryAddResource`) : nouveau `TryAddPlayerResource`, tout ou rien sur les deux conteneurs, ordre : stacks non pleins du même type (**barre d'abord, puis inventaire**, par index : ma proposition, Timéo n'a pas précisé), puis premier emplacement vide de la barre (jamais celui du `Remote`), puis emplacements vides de l'inventaire du haut gauche au bas droit. Un rendement supérieur au stack max se répartit sur plusieurs stacks : chaque nouveau stack va au premier emplacement vide de la barre (hors `Remote`), puis, la barre pleine, aux vides de l'inventaire (choix technique de l'orchestrateur : Timéo n'a pas précisé ce cas). Tout plein : le drop reste au sol (comportement actuel), et réessaie sur `OnResourceChanged` **et** `OnHotbarChanged` (une dépense de la barre libère de la place).
- **Serviteur** : ne passe jamais par `AResourceDrop` (crédit direct `TryAddResources`, `TryPlant(Inventaire)`) : ces chemins ne changent pas et ne voient que l'inventaire.
- **Stock joueur** = barre + inventaire, **barre d'abord**, dépense atomique : plantation (`AFieldPlot::OnInteract`), chaudron (`ACauldron::OnInteract`, `CanAfford`), Necrospore (`DoPlaceServant`).
- Sauvegarde : participant `Hotbar` v1, `Slots:[{Slot,Kind,Type,Amount}]` (non vides). `ReadSave` valide tout avant de modifier (refus, jamais de clamp) : `Slot` hors 0..8 ou doublon, `Kind`/`Type` inconnu, `Amount` hors `1..GetStackMax`, zéro ou deux `Remote`, `Slots` absent, non liste ou > 64 entrées. Section absente : défauts. L'emplacement actif n'est pas sauvegardé (état d'UI, remis à l'index 0 ; `ReadSave` le remet à 0 après validation).
- **8c** : `ActiveSlot` (0..8, défaut 0) dans `UHotbarSubsystem`. Le Character arbitre : `SelectHotbarAction` (IA Axis1D) → `DoSelectHotbarSlot(float)` → `StepActiveSlot(signe)`. Ni E, ni clic, ni `Trigger When Paused` : aucune sélection pendant l'écran Tab (jeu en pause). Vérifié : aucun `Wheel` dans `Source/` ; `MouseWheelAxis` n'est que dans `DefaultInput.ini` (`AxisConfig` du template) et aucune chaîne `MouseWheel` dans `Content/Spooky_Spores/Core/Input/` (grep, à confirmer dans l'éditeur). Contexte touché : `IMC_Default` ; l'item 9 le refondra.
- **8b** : `UHotbarWidget` (`Abstract`, `IPlayerUIWidget`) lit `GetHotbar()` du contrôleur, événement `OnHotbarRefreshRequested` à chaque changement de contenu **ou d'emplacement actif** (surbrillance lue par le Blueprint) ; entrée `Hotbar` de `UIEntries` (`ZOrder` 0, `bOpenAtStart`, sans pause ni `ToggleAction`) ; même classe en rangée `HotbarRow` (`BindWidgetOptional`) de `UInventoryScreenWidget`, car l'écran couvre le HUD et sert de cible de dépôt.
- Cellule `UItemSlotWidget` (`Abstract`, parent de `WBP_InventorySlot`) : glisser au clic gauche → `UItemDragDropOperation` (conteneur + index, pas la quantité : lue au dépôt) ; dépôt = `TryTransfer`. Cellules non focusables (piège Tab, `CLAUDE.md` section 8).
- Menu des serviteurs : glisser un serviteur sur une catégorie ou « non affecté » = `SelectServant` puis `AssignSelectedServant` (`UDragDropOperation::Payload` = le serviteur ; Blueprint seul, API C++ inchangée).

## Critères d'acceptation
- [ ] Nouvelle partie : 9 emplacements, `Remote` à l'index 8, 8 vides, emplacement actif 0.
- [ ] Cible vide, pour chacune des 4 combinaisons de conteneurs : le stack entier passe, totaux par type conservés, un seul `OnHotbarChanged` / `OnResourceChanged` par élément touché, rien sur un refus.
- [ ] Même type : fusion jusqu'à `GetStackMax`, le reste demeure à la source ; cible pleine de même type : refus ; type différent : échange des deux stacks (4 combinaisons de conteneurs), totaux par type conservés, état final visible à chaque signal.
- [ ] `Remote` : accepté sur un emplacement vide de la barre, ou échangé avec un stack de la barre ; refusé vers l'inventaire (y compris échange avec un stack d'inventaire), comme cible de fusion ; index invalide, source vide ou source = cible refusés ; exactement un `Remote` après toute suite de transferts.
- [ ] Ramassage joueur : l'ordre (stacks non pleins barre puis inventaire, premier vide de la barre hors `Remote`, puis inventaire par index) est observable sur un état où chaque étape est distincte.
- [ ] Tout plein ou rendement trop gros : aucun changement ni signal (atomique sur deux conteneurs) ; le drop attendant est ramassé après une dépense qui ne touche que la barre.
- [ ] Serviteur : un crédit direct (`TryAddResources`) et `TryPlant(Inventaire)` ne touchent jamais la barre (graines de la barre invisibles, faux sans modification) ; `TrySpendPlayerResource` dépense barre puis inventaire, tout ou rien ; plantation, chaudron et `DoPlaceServant` du joueur l'utilisent.
- [ ] Sauvegarde : écrire puis relire restitue la barre, `Remote` compris ; chaque cas de refus rend faux et laisse la barre intacte ; l'emplacement actif n'est pas écrit.
- [ ] `StepActiveSlot(±1)` reste dans 0..8 (bouclage 1 ↔ 9, voir Décisions), émet `OnActiveSlotChanged` une fois ; `DoSelectHotbarSlot` agit sur le signe de la valeur, 0 ne fait rien.
- [ ] (8b) Un `UItemDragDropOperation` déposé sur une cellule appelle `TryTransfer` avec les bons conteneurs et index, une autre opération est ignorée ; `UHotbarWidget` émet son refresh à chaque signal (sans barre : sans erreur) ; Specs existantes des serviteurs et de l'écran inventaire vertes.

## API exposée
- `UENUM EItemContainer { Inventory, Hotbar }` ; `USTRUCT FHotbarSlot { EHotbarItemKind Kind = Empty; EResourceType Type = Seed; int32 Amount = 0; }`.
- `UHotbarSubsystem` : `UFUNCTION(BlueprintPure) int32 GetSlotCount() const` ; `UFUNCTION(BlueprintCallable, BlueprintPure = false) bool GetSlotAt(int32, FHotbarSlot& Out) const` (faux, sortie intacte, si index invalide) ; `UFUNCTION(BlueprintCallable) bool TryTransfer(EItemContainer From, int32 FromIndex, EItemContainer To, int32 ToIndex)` ; `bool TryAddPlayerResource(EResourceType, int32)` ; `UFUNCTION(BlueprintPure) int32 GetPlayerResourceCount(EResourceType) const` ; `UFUNCTION(BlueprintCallable) bool TrySpendPlayerResource(EResourceType, int32)` ; `UFUNCTION(BlueprintPure) int32 GetActiveSlot() const` ; `UFUNCTION(BlueprintCallable) void StepActiveSlot(int32 Direction)` ; `UPROPERTY(BlueprintAssignable) FOnHotbarSlotChanged OnHotbarChanged(int32 SlotIndex)` ; `FOnActiveHotbarSlotChanged OnActiveSlotChanged(int32 NewIndex)` ; `ISaveParticipant` (clé `Hotbar`).
- `UBaseInventorySubsystem::TryAddToSlot(int32 SlotIndex, EResourceType, int32 Amount)` (tout ou rien dans ce slot : vide ou même type avec place) ; l'implémenteur peut y exposer les deux étapes de `FitInto` (même type, puis vide) pour le ramassage.
- `ASpooky_SporesPlayerController::GetHotbar()` (`BlueprintPure`, `UI`) ; `ASpooky_SporesCharacter` : `UInputAction* SelectHotbarAction` (`EditAnywhere`, `Input`), `virtual void DoSelectHotbarSlot(float AxisValue)` (`Triggered`) ; `UItemDragDropOperation : UDragDropOperation { EItemContainer Container; int32 Index; }`.

## Valeurs réglables
Aucune : 9 emplacements et `Remote` au 9ᵉ viennent du GDD ; stacks = ceux de l'inventaire (une seule source). Sens de la molette (haut = emplacement précédent, comme Minecraft) : à régler par modificateur sur la mapping, à vérifier en PIE.

## Cas limites
- Un grand nombre de Specs existantes supposent que « inventaire plein » laisse le drop au sol (`ResourceDropLifetimeSpec`, `SaveDemoParticipantsSpec`, scénarios serviteur) : la barre vide du monde de test accepte désormais ces drops, il faut remplir la barre dans ces tests.
- Un échec de ramassage ne diffuse rien ; le drop s'abonne aux deux signaux (garde `bIsCollecting` à étendre à `OnHotbarChanged`).
- Fermer l'écran (Tab) pendant un glisser ANNULE le glisser, l'objet reste à sa place (exigence de Timéo, voir « Compléments 8b »).
- Une sauvegarde sans section `Hotbar` (antérieure à l'item 8) rend la barre par défaut ; la conservation des totaux avec l'inventaire n'est pas vérifiée au chargement. `USaveSubsystem` ne rappelle pas `ReadSave` pour une section absente : la barre garde son état courant (défauts après un rechargement de niveau, qui recrée le sous-système).
- Rechargement de niveau : `UHotbarWidget` passe par `InitializeForPlayer` (garde de démontage) ; pas de création de cellules hors de ce chemin.

## Périmètre de fichiers
- **8a, à créer** : `Inventory/HotbarSubsystem.{h,cpp}`, `Tests/HotbarSpec.cpp`. **À modifier** : `Inventory/BaseInventorySubsystem.{h,cpp}`, `Resources/ResourceDrop.{h,cpp}`, `Resources/FieldPlot.{h,cpp}` (helper privé de démarrage de la pousse, partagé par `OnInteract` et `TryPlant`), `Resources/Cauldron.{h,cpp}`, `Core/Character/Spooky_SporesCharacter.cpp`, Specs existantes de drops et de serviteurs à ajuster (voir ci-dessus).
- **8b, à créer** : `UI/HotbarWidget.{h,cpp}`, `UI/ItemSlotWidget.{h,cpp}`, `UI/ItemDragDropOperation.{h,cpp}`, `UI/ItemDragVisualWidget.{h,cpp}` (compléments), `Tests/HotbarUISpec.cpp`. **À modifier** : `UI/InventoryScreenWidget.{h,cpp}`, `Core/Controller/Spooky_SporesPlayerController.{h,cpp}`.
- **8c, à modifier** : `Core/Character/Spooky_SporesCharacter.{h,cpp}`, `Tests/HotbarSpec.cpp` (critère molette). **Assets** : `IA_SelectHotbarSlot` (nouveau), `IMC_Default` (mapping `MouseWheelAxis`), `BP_FirstPersonCharacter` (champ `SelectHotbarAction`).
- **Blueprints 8b** : `WBP_Hotbar` (nouveau), `WBP_InventorySlot` (reparentage, étape humaine probable), `WBP_InventoryGrid`, `WBP_InventoryScreen`, `WBP_ServantTaskMenu`, `BP_FirstPersonPlayerController` (entrée `Hotbar`).
- **Points chauds** : aucun par le code (`EResourceType`, `Build.cs`, `Default*.ini`, `.umap` intacts). Fin de branche, `consistency-keeper` : `documentation-technique.md` sections 4, 15, 17 ; `TODO.md` (« barre de raccourcis » de « Reste à couvrir », limite « Inventaire »).

## Hors périmètre
- Clic droit (rôle à redéfinir : l'échange se fait maintenant au dépôt) et activation de l'emplacement actif (télécommande comprise) : item 9.
- `WBP_ResourceCounter` inchangé ; à terme remplacé par une mini apparition latérale au ramassage (joueur ou serviteur), pas maintenant.
- Sortie du chaudron (`CollectOutput`) et récolte directe d'un champ (`AFieldPlot::Harvest`, refusée si l'inventaire est plein même quand la barre a de la place) : restent sur l'inventaire seul ; Timéo : « ok ça me va de refaire ça à l'item 15 » ; à noter pour la session de l'item 15.
- Roue de sorts (item 10), refonte visuelle de la grille, jeter un objet, moitié de stack, Maj-clic.

## Décisions de validation (2026-12-08)
- Molette : bouclage 1 ↔ 9, un cran = un emplacement, haut = précédent, sélection du HUD en jeu seulement. Timéo : « exactement ce que je veux ».
- Ramassage : ordre de la règle Q3 confirmé. Timéo : « Oui je confirme comme ça mais je pense que plus tard j'accepterai que le serviteur prenne dans la barre de raccourcis. » (évolution future, pas dans l'item 8)

## Compléments 8b (retours de Timéo, 2026-12-08, avant le test en éditeur)
- « Quand je drag and drop, il faut que ce qu'il y a dans la cellule suive ma souris, pour l'instant si il y a pas encore d'icone c'est pas grave mais le compte doit suivre aussi. »
- « Par contre si j'essaie de drag and drop une cellule vide, rien ne se passe, normal il y a rien dedans. Je ne dois pas déplacer la cellule en elle même mais plutôt son intérieur. »
- « quand je ferme l'écran tab pendant un glisser déposer, le drag and drop s'annule et l'objet retourne à sa place. »
- Comportement : `UItemDragVisualWidget` (`UCLASS(Abstract)`, parent d'un `WBP_ItemDragVisual`) reçoit via un événement Blueprint `SetDraggedContent(EResourceType Type, int32 Amount, bool bIsRemote)` le contenu de la cellule au début du glisser ; la cellule porte `TSubclassOf<UItemDragVisualWidget> DragVisualClass` (`EditAnywhere`), crée le widget avec le joueur propriétaire comme owner et le pose en `DefaultDragVisual` de l'opération. La cellule d'origine ne bouge pas. Sans classe renseignée : pas de visuel, pas d'erreur.
- Cellule vide (inventaire ou barre) : aucun glisser, aucune opération créée.
- Annulation : fermer l'écran inventaire (Tab) pendant un glisser annule l'opération (API Slate d'annulation à vérifier dans le code moteur UE 5.8, au chemin de fermeture de l'écran : `UInventoryScreenWidget` / PlayerController). Rien n'est déplacé tant qu'il n'y a pas de dépôt (la quantité est lue au dépôt), donc l'objet « retourne à sa place ».
- Critères : cellule vide = pas d'opération ; cellule occupée = opération avec le bon conteneur/index ET visuel reçoit type et quantité ; fermer l'écran pendant un glisser annule (testable seulement ce que Slate permet en test ; sinon PIE).
- Échange (2026-12-08). Timéo : « Oui j'aimerais que quand je drop un slot sur un autre, ça l'échange ». Remplace le refus « type différent » de Q6 : clic gauche uniquement, l'échange a lieu au dépôt (comme Minecraft), fusion inchangée pour le même type. Règles de la télécommande décidées par l'orchestrateur et confirmées par Timéo (« Oui ») : échangeable avec un stack de la barre, jamais vers l'inventaire.
