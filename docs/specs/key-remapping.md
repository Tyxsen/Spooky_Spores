# Spec — Remappage des touches (item 4b)
Item TODO : 4b, remappage des touches | Branche : feature/key-remapping | Statut : validé par Timéo, sous réserve de ces modifications

## Objectif
Le joueur change ses touches dans un onglet « Contrôles » des paramètres, les valide d'un bouton fixe, et un avertissement signale deux actions sur la même touche (`docs/Mapping_Controls.md` sections 3 et 12). Dépend des items 9a et 9b (faits : IMC, pile de contextes, Échap).

## Décisions de Timéo (mot pour mot)
- « quand le joueur met deux fois la même touche et que ça coincide, dans le sens ou c'est dans le même contexte, ça met un petit attention. »
- « un bouton sauvegarder en haut à droite de la nouvelle section de remapping, qu'on verra tout le temps qui permet d'actualiser les touches. »
- « au niveau de l'ui, j'aimerais donc un truc à la minecraft avec les différents contextes et touche des contextes. » ; maquette : « je valide complémentent l'artefact que tu m'as proposé ».
- Conflit (remplace « c'est ok d'avoir juste un warning ») : « pour des imc identiques, on ne puisse pas sauvegarder, par contre sur des imc différents juste un warning. »
- Échap, molette, regard : « Non on ne remappe pas effectivement. » ; QWERTY : « Ok. » ; manette : « Oui non, si un jour je veux adapter le jeu pour manette pourquoi pas mais là non c'est pas le but. »
- Souris : « Je propose de pouvoir capter les touches en plus des souris, les touches sur le côté. Ne pas les mettre par défaut mais pouvoir les capter. »
- Échap pendant la capture : « Oui il faut faire en sorte que ça ne ferme pas le menu. » ; non sauvegardé : « Oui on les abandonne si il ferme le menu sans sauvegarder. »
- Périmètre : « toutes les touches que le joueur va utiliser pour jouer et qui sont dans les input mapping context, doivent être remappables [...] que ce qu'il y a dans les input mapping context. » ; Ctrl + A : « Oui je suis d'accord. » ; persistance : « Pas de soucis. »

## Comportement
- **Lignes** (une `FKeyBindingRow`, défauts relus dans les IMC par l'intégrateur) : *Exploration* (`IMC_Gameplay`) : Avancer, Reculer, Gauche, Droite (`IA_Move`, Z S Q D), Sauter (`IA_Jump`), Courir (`IA_Sprint`), Action principale (`IA_PrimaryAction`, clic gauche), Utiliser l'objet (`IA_UseActiveItem`, clic droit), Ouvrir l'inventaire (`IA_OpenInventory`, E), Ouvrir les serviteurs (`IA_OpenServants`, Tab), Barre 1 à 9 (`IA_HotbarSlot`). *Inventaire* (`IMC_InventoryTab` + `IMC_InventoryScreen`) : Jeter 1 objet (`IA_DropOne`, A), Échanger avec la barre 1 à 9 (`IA_HotbarSwap`).
- **Lignes liées non éditables** (texte dérivé) : « Jeter toute la pile » = Ctrl figé + touche de Jeter 1 (`IA_DropStack` suit A, `IA_ModifierCtrl` intact) ; « Fermer l'écran » = touches d'ouverture (`IA_ToggleInventory` suit E et Tab). Un chiffre de la barre = une case ; capturer une touche K la met sur le mapping du chiffre, la touche AZERTY liée passe à `EKeys::Invalid` (inerte) ; « Par défaut » restaure les deux.
- **Pas d'`UEnhancedInputUserSettings`** : exigerait un `PlayerMappableKeySettings` sur ~50 mappings (5 IMC à éditer), persiste en `USaveGame` sur un slot imposé chargé par `LoadGameFromSlot` sans validation possible (`EnhancedInputUserSettings.cpp:667`, `LoadOrCreateSettings` statique non surchargeable : piège de `CLAUDE.md` section 8), et capture, conflits, abandon restent à écrire. Réglages moteur et `Default*.ini` non touchés.
- **Application par copies transitoires** : `ResolveIMC(Source)` renvoie une copie `DuplicateObject` (modificateurs et triggers copiés) de l'IMC, créée une fois, dont seules les `Key` des mappings ciblés (Action + touche par défaut) sont changées ; l'asset n'est jamais modifié (sinon l'éditeur le salit en PIE). Le contrôleur appelle `ResolveIMC` dans `ApplyMappingContext` (la couture de test reste intacte) ; un IMC sans ligne (`IMC_Common`, `IMC_MouseLook`) est rendu tel quel.
- **Persistance** : `Saved/Settings/KeyBindings.txt`, une ligne `Id=NomDeTouche` par ligne **différente du défaut** (un défaut modifié plus tard dans l'IMC reste donc pris en compte). Même modèle que `Settings.txt` (section 16). Ce n'est pas un `ISaveParticipant` : une préférence de la machine, qu'un chargement de partie ne doit pas écraser. Chargement = frontière de confiance : nom comparé en chaîne contre `EKeys::GetAllKeys` (jamais converti en `FName`), touche refusée par `IsKeyAccepted`, `Id` en double ou valeur vide = **la ligne revient au défaut**, jamais de borne ; les autres lignes restent lues ; `Warning`, jamais `Error`. **Conflit `SameIMC` dans le fichier** (état que l'UI ne peut plus produire) : toutes les lignes impliquées reviennent au défaut, quel que soit l'ordre des lignes ; la passe est répétée jusqu'à stabilité (une ligne revenue au défaut peut en heurter une autre), ce qui termine si les défauts du catalogue sont sans conflit (vérifié à l'initialisation, `Warning`). Un conflit `Masked` est chargé tel quel.
- **Touche acceptée** : `IsValid`, numérique, ni manette, ni tactile, ni `Escape`, ni `Tilde` (console `²`, `DefaultInput.ini`). Souris : liste blanche `LeftMouseButton`, `RightMouseButton`, `MiddleMouseButton`, `ThumbMouseButton`, `ThumbMouseButton2` (noms vérifiés, `InputCoreTypes.cpp:30-32` ; les boutons latéraux ne sont jamais un défaut) ; la molette porte aussi le drapeau souris, d'où la liste blanche. `bAllowMouse` : vrai sur toutes les lignes d'Exploration, faux sur celles d'Inventaire (les clics de l'inventaire sont lus par les widgets : Jeter 1 sur clic gauche partirait à chaque clic de slot). Choix technique de l'agent.
- **Capture** (`BeginCapture`) : le panneau prend le focus clavier et renvoie `Handled` pour toute touche. Échap annule sans rien changer ; une touche refusée garde la capture et expose la raison ; un bouton de souris non permis est ignoré. La capture démarre au `OnClicked` du bouton (relâchement) : le clic de lancement n'est jamais capturé. Boutons de ligne non focusables (piège Tab, `CLAUDE.md` section 8).
- **Échap** : le contrôleur ignore `HandleEscapeInput` tant que `IsEscapeGuardActive()` (capture en cours ou terminée il y a au plus `EscapeGuardFrames` frames), car Slate et Enhanced Input peuvent traiter la même touche dans l'ordre inverse.
- **Conflit** (`SameIMC` : sauvegarde refusée ; `Masked` : avertissement seul, sauvegarde permise) : deux lignes distinctes dont une touche effective (liées comprises) coïncide dans le même `ConflictGroup`. Vérifié dans `EnhancedInputSubsystemInterface.cpp:964-1091` : même IMC = les deux actions se déclenchent ensemble ; IMC différents de même groupe (`IMC_InventoryTab` au-dessus de `IMC_InventoryScreen`) = l'action de l'IMC de moindre priorité est masquée (sous réserve que `bConsumeInput` soit resté à `true`), p. ex. Jeter 1 sur E empêche E de fermer l'écran. Le message le dit : `SameIMC` « Même touche que « X » : sauvegarde impossible tant que les deux actions la partagent » ; `Masked` « ... une seule des deux fonctionnera ». `CanSave` est faux tant qu'un conflit `SameIMC` existe : le Blueprint grise le bouton et affiche la raison. Groupes différents : aucun avertissement.
- **Sauvegarder = appliquer + écrire** (seulement si `CanSave`), le reste est en attente (« pending »). Fermer le menu (`OnUIOpenChanged`), détruire le panneau (rechargement de niveau) ou changer d'onglet : `CancelCapture` ; fermer ou détruire : en plus `DiscardPending`. Le Blueprint affiche le compteur (« N modifications · M en conflit ») et le bouton fixe en haut à droite, hors du défilement.
- Pied de page : « Tout réinitialiser » (pending = défauts) et « Disposition QWERTY (WASD) » (pending : Avancer W, Gauche A, Reculer S, Droite D ; 4 lignes, aucun code moteur).

## Critères d'acceptation
- [ ] Après `TrySetPendingKey(Jump, F)` puis `SaveAndApply`, la copie de `IMC_Gameplay` mappe `IA_Jump` sur F, le mapping manette de `IA_Jump`, le `Scalar` des chiffres et le `Swizzle` de `IA_Move` sont intacts, et l'IMC source garde sa touche d'origine ; avant `SaveAndApply`, la copie a encore le défaut.
- [ ] Après `SaveAndApply`, le fichier contient exactement les lignes `Id=Touche` des lignes modifiées ; ré-initialiser depuis ce fichier redonne les mêmes `GetCommittedKey` ; remettre une ligne au défaut retire sa ligne du fichier.
- [ ] Un fichier hostile (touche inconnue, `Escape`, `Tilde`, souris sur une ligne sans `bAllowMouse`, valeur vide, `Id` en double, octets aléatoires, ligne de 100 000 caractères) ne lève ni assertion ni `Error` : seules les lignes fautives reviennent au défaut, les autres sont appliquées. Un fichier avec deux lignes en conflit `SameIMC` remet les deux au défaut, quel que soit leur ordre dans le fichier ; un conflit `Masked` est chargé tel quel.
- [ ] `TrySetPendingKey` refuse `Escape`, `Tilde`, une touche de manette, `MouseX`, la molette, et tout bouton de souris sur une ligne d'Inventaire (pending inchangé, raison non vide) ; il accepte clic gauche, droit, milieu, `ThumbMouseButton` et `ThumbMouseButton2` sur une ligne d'Exploration ; seuls clic gauche et clic droit sont des défauts.
- [ ] Même touche sur deux lignes du même IMC : `GetConflicts` renvoie l'autre ligne des deux côtés avec le genre `SameIMC`, `CanSave` est faux avec une raison non vide, `SaveAndApply` renvoie faux, n'écrit aucun fichier et ne change pas la copie d'IMC ; résoudre le conflit rend `CanSave` vrai. Groupes différents, ou deux cibles de la même ligne (chiffre et touche liée, Jeter 1 et Jeter la pile) : aucun conflit.
- [ ] Jeter 1 sur la touche d'ouverture de l'inventaire (IMC différents, même groupe) : `GetConflicts` renvoie le genre `Masked` des deux côtés, `CanSave` reste vrai, `SaveAndApply` renvoie vrai, écrit le fichier et garde les deux touches ; `GetConflictCount` compte les lignes en conflit des deux genres.
- [ ] Jeter 1 sur K : `IA_DropOne` et le mapping A de `IA_DropStack` passent sur K, le chord `IA_ModifierCtrl` reste ; Ouvrir l'inventaire sur K déplace le mapping E de `IA_ToggleInventory` sans toucher son mapping Tab ; un chiffre de la barre sur K met sa touche AZERTY liée à `Invalid` ; `ResetRowToDefault` restaure tout.
- [ ] `ApplyQwertyLayout` met en pending exactement Avancer W, Gauche A, Reculer S, Droite D sans toucher aucune autre ligne ; `ResetAllToDefault` remet toutes les lignes au défaut en pending seulement (fichier et copie d'IMC ne bougent qu'à `SaveAndApply`).
- [ ] `GetPendingChangeCount` compte les lignes différentes de la valeur sauvegardée (remettre la valeur sauvegardée le fait retomber à 0) ; `DiscardPending`, la fermeture du menu et la destruction du panneau restaurent les touches sauvegardées et terminent la capture ; la copie d'IMC ne bouge pas.
- [ ] Échap pendant une capture : capture terminée, aucune touche changée, et `HandleEscapeInput` appelé dans la même frame ne ferme pas les Paramètres ; après `EscapeGuardFrames` frames, il les ferme.

Non automatisable (test humain, à lister dans la dette) : routage réel des touches remappées en PIE et en jeu, focus clavier de la capture et Échap réel (Slate puis Enhanced Input), mise en page, bordure ambre, bouton fixe, rechargement de niveau pendant une capture.

## API exposée
```cpp
USTRUCT() struct FKeyBindingTarget { TObjectPtr<UInputMappingContext> IMC; TObjectPtr<UInputAction> Action; FKey DefaultKey; FName ConflictGroup; }; // EditAnywhere
USTRUCT() struct FKeyBindingRow { FName Id; FText DisplayName; FText Section; bool bAllowMouse = false; TArray<FKeyBindingTarget> Targets; TArray<FKeyBindingTarget> LinkedTargets; };
UCLASS(BlueprintType) class UKeyBindingCatalog : public UDataAsset { UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FKeyBindingRow> Rows; };
enum class EKeyConflictKind : uint8 { SameIMC, Masked };  USTRUCT(BlueprintType) struct FKeyBindingConflict { FName OtherRowId; EKeyConflictKind Kind; };
UCLASS(BlueprintType) class UKeyBindingsSubsystem : public UGameInstanceSubsystem {   // dossier KeyBindings/
  void InitializeFromCatalog(const UKeyBindingCatalog* Catalog, const FString& SlotName); // couture de test ; SetCatalog = Initialize + « KeyBindings »
  UFUNCTION(BlueprintPure) FKey GetDefaultKey/GetCommittedKey/GetPendingKey(FName RowId) const;
  UFUNCTION(BlueprintCallable) bool TrySetPendingKey(FName RowId, FKey Key, FText& OutRefusal);
  UFUNCTION(BlueprintCallable) void ResetRowToDefault(FName RowId); void ResetAllToDefault(); void ApplyQwertyLayout(); void DiscardPending();
  UFUNCTION(BlueprintPure) bool CanSave(FText& OutReason) const;   // faux tant qu'un conflit SameIMC existe (le Blueprint grise le bouton)
  UFUNCTION(BlueprintCallable) bool SaveAndApply(FText& OutReason);   // faux (rien écrit, rien appliqué) si !CanSave ou si l'écriture échoue
  UFUNCTION(BlueprintPure) int32 GetPendingChangeCount() const; int32 GetConflictCount() const; bool IsRowModified(FName) const;
  UFUNCTION(BlueprintPure) TArray<FKeyBindingConflict> GetConflicts(FName RowId) const; FText GetConflictMessage(const FKeyBindingConflict&) const;
  UFUNCTION(BlueprintCallable) bool BeginCapture(FName RowId); void CancelCapture(); bool HandleCaptureKey(FKey Key, FText& OutRefusal);
  UFUNCTION(BlueprintPure) bool IsCapturing() const; bool IsEscapeGuardActive() const;
  UInputMappingContext* ResolveIMC(const UInputMappingContext* Source);   // C++ seul
  DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnKeyBindingsChanged) OnBindingsChanged;  // pending, capture ou conflit modifié
  FSimpleMulticastDelegate OnBindingsApplied;  // le contrôleur appelle RequestRebuildControlMappings
};
```
`UControlsPanelWidget` (`Settings/`, `Abstract`, `IPlayerUIWidget`, modèle de `USaveSlotsPanelWidget`) : `RowClass`, `CreateRowWidget` (virtuelle protégée : `CreateWidget` est nul en test), événement `OnRowsRebuilt`, `NativeOnPreviewKeyDown` / `NativeOnPreviewMouseButtonDown` qui relaient à `HandleCaptureKey` pendant une capture. `UKeyBindingRowWidget` (`Abstract`) : `Setup(RowId)`, `OnRowRefreshed`. `ASpooky_SporesPlayerController` : `KeyBindingCatalog` (`EditAnywhere`).

## Valeurs réglables
`EscapeGuardFrames` : 1 (constante C++) ; `SlotName` : « KeyBindings » ; touches refusées : `Escape`, `Tilde` (constantes C++, pas réglables).

## Cas limites
- La copie est créée avant l'ouverture des Paramètres et ses `Key` ne sont changées qu'à `SaveAndApply`, IMC remappables inactifs (Settings exclusif et bloquant) ; `OnBindingsApplied` demande tout de même un rebuild.
- Une ligne dont aucun mapping (Action + touche par défaut) n'existe dans son IMC : ligne ignorée avec un `Warning` à l'initialisation, pas de crash.
- Fichier édité à la main avec un conflit `SameIMC` (l'UI ne sait plus le produire) : toutes les lignes impliquées reviennent au défaut, `Warning`, indépendant de l'ordre, passe répétée jusqu'à stabilité ; plutôt que « la première gagne », qui dépendrait de l'ordre du fichier. Un `Masked` est chargé tel quel.
- Rechargement de niveau pendant une capture ou des modifications : le sous-système (GameInstance) survit, le panneau meurt avec le monde : `NativeDestruct` annule capture et pending.
- `ResolveIMC` appelé avant le catalogue : rend la source ; un catalogue posé après coup ne remplace pas les IMC déjà actifs (le contrôleur le pose avant de pousser `Gameplay`, dans `SetupInputComponent`).

## Périmètre de fichiers
À créer : `Source/Spooky_Spores/KeyBindings/KeyBindingCatalog.h/.cpp`, `KeyBindingsSubsystem.h/.cpp` ; `Settings/ControlsPanelWidget.h/.cpp`, `KeyBindingRowWidget.h/.cpp` ; `Tests/KeyBindingsSpec.cpp`, `ControlsPanelSpec.cpp`, `KeyBindingsTestHelpers.h`.
À modifier : `Settings/SettingsMenuWidget.h/.cpp` (`ESettingsTab::Controls` en fin, `ControlsTab`, `CancelCapture` au changement d'onglet) ; `Core/Controller/Spooky_SporesPlayerController.h/.cpp` (catalogue, `ResolveIMC` dans `ApplyMappingContext`, garde d'Échap, abonnement `OnBindingsApplied`).
Assets (`bp-integrator`, une branche à la fois) : `DA_KeyBindingCatalog` (~29 lignes, à peupler), `WBP_ControlsPanel`, `WBP_KeyBindingRow`, `WBP_SettingsMenu` (3e onglet), `BP_FirstPersonPlayerController`. IMC et IA non modifiés.
Points chauds : aucun touché dans le code (`Spooky_Spores.Build.cs` : Slate, SlateCore, InputCore, EnhancedInput déjà présents ; pas de `Default*.ini`). Fin de branche, `consistency-keeper` : `TODO.md`, `documentation-technique.md` (sections 15-16), `README.md` (contrôles), `docs/DETTE_TECHNIQUE.md` ; `CLAUDE.md` section 6 (ligne « Remappage... item 4b ») à proposer à Timéo.

## Hors périmètre
- Manette, clics et Maj + clic de l'UI, molette, regard, Échap ; actions sans touche (`IA_Interact`, `IA_PlaceServant`, `IA_CastSpell`, `IA_LaunchObjects`) et futures (roue des sorts).
- Profils multiples, export, remappage hors du menu, « position physique » des touches.
- Refonte visuelle du menu (item 19).
