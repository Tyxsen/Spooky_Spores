# Checklist d'intégration éditeur — item 7b (UI inventaire, télécommande)
Branche : `feature/inventory-ui` | 5 étapes [MCP] (2, 3, 5, 8, 11), 7 [HUMAIN]. Aucun C++ à modifier. Éditeur lu en lecture seule le 2026-12-02.

## Pré-requis
- Branche `feature/inventory-ui`, C++ compilé : classes `InventoryGridWidget`, `InventoryScreenWidget`, `InventoryRemote` visibles dans l'éditeur (`/Script/Spooky_Spores.<Nom>`), Automation Specs vertes.
- Existants (lus) : `WBP_ServantTaskMenu` (parent `ServantTaskMenuWidget`, racine `CanvasPanel_20`, `Border_0` plein écran), `WBP_ResourceEntry` (modèle : `LabelText` + `CountText`), `BP_FirstPersonPlayerController`, `IA_ToggleServantMenu` (référencée par le contrôleur et `IMC_Default`). Absents : `WBP_InventoryGrid`, `WBP_InventoryScreen`, `BP_InventoryRemote`, `IA_ToggleInventory`. Dossiers `UI/Widgets` et `Placeables/Interactables` existent.
- Décisions de Timéo (à respecter, non modifiables ici) : Tab : « Je propose de garder tab à la place de J au lieu de le supprimer dans ce cas. Mais l'idée de changer d'onglet avec la souris est bien. » Pause : « en fait les deux seront en pause, c'est plus simple. » Refus de récolte : silencieux, rien à faire. Télécommande : « Dans la cabane à côté du coeur du joueur. »

## Étapes
1. **[HUMAIN]** Content Browser, `/Game/Spooky_Spores/Core/Input/Actions/` : renommer `IA_ToggleServantMenu` en `IA_ToggleInventory`, puis *Fix Up Redirectors* (suppression de redirecteur : jamais par MCP ; `asset.rename` existe mais n'est pas dans le périmètre de `bp-integrator`). Ouvrir l'asset : `Trigger When Paused` coché (réglage non lisible avec les capacités de lecture autorisées : relecture humaine). Ouvrir `IMC_Default` : Tab toujours mappée sur l'action.
   Vérif : `asset.query_asset` exists `IA_ToggleInventory` vrai, ancien chemin faux ; `asset.inspect_asset` referencers = `BP_FirstPersonPlayerController` et `IMC_Default`.
2. **[MCP]** Créer `/Game/Spooky_Spores/UI/Widgets/WBP_InventorySlot` (parent `UserWidget`). **Écart à la spec** (fichiers listés : grille, écran, télécommande) : une cellule réutilisable évite 27 variables nommées. Structure : `SizeBox` 80x80 > `Border` > `VerticalBox` avec `LabelText` et `CountText` (`TextBlock`, variables, texte vide, police/couleur copiées de `WBP_ResourceEntry`).
   Vérif : `get_widget_info` : `LabelText` et `CountText` présents, `isVariable` vrai, texte vide.
3. **[MCP]** Créer `/Game/Spooky_Spores/UI/Widgets/WBP_InventoryGrid`, parent `/Script/Spooky_Spores.InventoryGridWidget`. Structure : `Border` > `UniformGridPanel` nommé `CellGrid` (variable, vide). `SlotsPerRow` = 9 (`set_default`).
   Vérif : `parentClass` = `InventoryGridWidget`, `SlotsPerRow` = 9, `CellGrid` présent.
4. **[MCP, essai]** (Timéo, sortie du mode humain : « Tu ne peux pas directement faire cette partie toi même ? J'ai déjà un peu commencé mais je pense être perdu » ; il a enregistré et fermé les onglets de `WBP_InventoryGrid` et `WBP_InventorySlot`). Lire d'abord l'état existant (Timéo a commencé), compléter sans refaire. (a) `WBP_InventorySlot` : fonction `ShowSlot(Type: EResourceType, Amount: int)` : `Branch` sur `Amount > 0` ; Faux : rien (les cellules sont recréées à chaque refresh, donc déjà vides) ; Vrai : `CountText.SetText(Amount)` et `Switch on EResourceType` (pas de `==` numérique) vers `LabelText.SetText` : Seed « Graine », Wheat « Blé », Wood « Bois », Stone « Pierre », Potion « Potion », Bone « Os », Necrospore « Nécrospore » (reprendre les libellés de `WBP_ResourceCounter` si différents). (b) `WBP_InventoryGrid`, event `OnInventoryRefreshRequested` : `Clear Children` de `CellGrid` ; `For Loop` 0 à `GetSlotCount` - 1 ; `GetSlotAt(i)` ; `Create Widget WBP_InventorySlot` ; `ShowSlot(Type, Amount)` sur la cellule créée ; `Add Child to Uniform Grid` avec ligne = `i / SlotsPerRow`, colonne = `i % SlotsPerRow`. Aucune recherche dans le monde. `SlotsPerRow` lu depuis la variable, pas de 9 en dur. Aucun nœud latent. Si la création de nœuds n'est pas possible par MCP : s'arrêter et le dire (repli : Timéo, étape [HUMAIN]).
   Vérif : `blueprint.inspect_graph` : un seul appel à `GetSlotAt`, aucun `Get Actor Of Class` ni `Get Subsystem`.
5. **[MCP]** Créer `/Game/Spooky_Spores/UI/Widgets/WBP_InventoryScreen`, parent `/Script/Spooky_Spores.InventoryScreenWidget`. Structure : `CanvasPanel` > `Border` plein écran > `VerticalBox` : (a) `HorizontalBox` avec deux `Button` `InventoryTabButton` (texte « Inventaire ») et `ServantsTabButton` (texte « Serviteurs »), variables ; (b) `WidgetSwitcher` `PageSwitcher` (variable, Fill) avec page 0 = `WBP_InventoryGrid` **nommé `InventoryTab`**, page 1 = `WBP_ServantTaskMenu` **nommé `ServantsTab`** (non modifié). Ordre des pages = ordre de `EInventoryTab`.
   Vérif : `get_widget_info` : noms exacts `InventoryTab` (classe `WBP_InventoryGrid_C`) et `ServantsTab` (`WBP_ServantTaskMenu_C`) ; un nom ou un type différent casse le `BindWidgetOptional` (compilation du widget en erreur).
6. **[HUMAIN]** Graphe de `WBP_InventoryScreen` (mise en page seulement, tout appelle le C++) : `Event Construct` et `OnTabChanged` : `PageSwitcher.SetActiveWidgetIndex(GetSelectedTab)` (obligatoire dans `Construct` : aucun `OnTabChanged` n'est émis à la réouverture) ; `OnClicked` des deux boutons : `SelectTab(Inventory)` / `SelectTab(Servants)` (clic = binding UMG, donc humain).
   Vérif : `inspect_graph` : seuls `SelectTab`, `GetSelectedTab`, `SetActiveWidgetIndex` ; compilation sans erreur.
7. **[HUMAIN]** `BP_FirstPersonPlayerController` > `UIEntries` : **remplacer** l'entrée `ServantMenu` (aujourd'hui `WBP_ServantTaskMenu`, ZOrder 11, pause, `IA_ToggleServantMenu`) par `Id` = `Inventory`, `WidgetClass` = `WBP_InventoryScreen`, `ZOrder` 11, `bOpenAtStart` faux, `bPausesGame` vrai, `ToggleAction` = `IA_ToggleInventory`. Autres entrées inchangées (`ResourceCounter`, `StaminaBar`, `CauldronProgress` ouverts au départ ; `ControlsPanel` 10 ; `Settings` 12). Modifier un tableau de structs par `set_default` n'est pas confirmé : humain.
   Vérif : `get_blueprint` `info=property` `UIEntries` : 6 entrées, plus aucune `ServantMenu`, `IA_ToggleInventory` utilisée une seule fois.
8. **[MCP]** Créer `/Game/Spooky_Spores/Placeables/Interactables/BP_InventoryRemote`, parent `/Script/Spooky_Spores.InventoryRemote`. `ScreenId` = `Inventory` (défaut C++, ne pas le changer).
   Vérif : `parentClass`, `ScreenId` = `Inventory`.
9. **[HUMAIN]** Ouvrir `BP_InventoryRemote` : composant `Mesh` > `Static Mesh`. Aucun mesh n'est prévu par la spec : sans mesh pas de collision, donc le trace ne voit pas l'objet. Proposition : `/Engine/BasicShapes/Cube` à l'échelle ~(0.3, 0.2, 0.05) en attendant l'asset final. Ne pas ajouter `Health`, ni Grabbable.
   Vérif : `Mesh.StaticMesh` non nul.
10. **[HUMAIN]** Valider l'emplacement. Le « cœur du joueur » **n'existe pas** dans `Lvl_Principal` (recherches `coeur`, `core`, aucune classe) ; la cabane est le dossier `House` (28 cubes, intérieur x -250..350, y -1165..-695, sol ~z 780, `BP_Cauldron` en (-150,-1080,780)). Proposition à valider par Timéo : (150, -1100, ~795) près du fond, à ajuster pour poser l'objet sur le sol.
11. **[MCP]** Après validation de 10 : placer `BP_InventoryRemote` à la position validée, rotation (0,0,0), dossier de niveau `House`.
    Vérif : `control_actor.get_components` sur l'instance : racine `Mesh`, collision type d'objet `Interactable`, `QueryAndPhysics` (le profil C++ s'appelle `PhysicsGrabbable`, `PhysicsInteractable` n'est qu'une redirection : relire le résultat, pas le nom), pas de `UHealthComponent`.
12. **[HUMAIN]** Enregistrer les assets et `Lvl_Principal` (un seul auteur à la fois).

## Compilation et rechargement
Avant l'intégration : fermer l'éditeur, régénérer les fichiers de projet si besoin, Rebuild complet dans Rider (nouveaux `UCLASS`), rouvrir l'éditeur sur `feature/inventory-ui`, relancer les Automation Specs.

## Scénario de test humain (PIE, `Lvl_Principal`)
1. Tab ouvre l'écran (jeu en pause, curseur visible, onglet Inventaire) ; Tab le ferme et relance le jeu.
2. Cliquer l'onglet Serviteurs : la page change ; rouvrir (Tab) : l'onglet est conservé et la page correspond.
3. Fermé, récolter/ramasser : à l'ouverture, la grille (27 cellules, 3 lignes de 9) montre les ajouts ; un slot libéré s'affiche vide.
4. Onglet Serviteurs : assigner un serviteur, l'assignation fonctionne comme avant.
5. E sur la télécommande ouvre l'écran ; E écran ouvert ne le ferme pas (Tab le ferme).
6. Les soldats ne ciblent pas la télécommande (aucun dégât).
7. Impactés : HUD des ressources (`ResourceCounter`) à jour ; O (paramètres) et Entrée (contrôles) s'ouvrent/ferment ; Tab n'ouvre plus l'ancien menu seul.

## Points chauds
`Lvl_Principal.umap` (étape 11, un seul auteur). `BP_FirstPersonPlayerController` et `IMC_Default` (binaire LFS, une branche à la fois). Pas de `.ini`, `Build.cs` ni `EResourceType`.
