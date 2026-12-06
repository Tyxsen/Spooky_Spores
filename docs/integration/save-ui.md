# Intégration éditeur — onglet Sauvegardes (item 5b-1, passe 2)
Branche : `feature/save-ui`. Écrit **sans lecture de l'éditeur** (`NOT_CONNECTED`) : l'état de `WBP_SettingsMenu` n'est pas relevé (étape 8 le relève d'abord).
10 étapes [MCP] (1 à 10), 2 [HUMAIN] (11, 12), puis le test PIE (13 à 17). Aucun C++ à créer. Rien à faire côté `AEnemyWaveSpawner` (enregistrement auto au `BeginPlay`) ni `UWaveAutosaveSubsystem`.
Logique en Blueprint : uniquement mise en page, textes de bandeau/dialogue, grisage lu dans `FSaveSlotView`. Aucune règle de jeu (verrou, confirmation, droits) : tout vient du C++.

## Pré-requis
- Branche `feature/save-ui`, éditeur rouvert après rebuild (section Compilation). Classes visibles : `USaveSlotsPanelWidget`, `USettingsMenuWidget` (avec `SavesTab`), `ESettingsTab`, `ESaveSlotAction`, `ESaveStatus`, `FSaveSlotView`, `AEnemyWaveSpawner` (`IsWaveActive`).
- Existants : `/Game/Spooky_Spores/UI/Widgets/WBP_SettingsMenu` (parent `USettingsMenuWidget`, contient `RowsContainer` et le `Border` 600x400), `WBP_SettingRow_Float`.
- Règle commune : **tous** les `Button` de ces trois widgets ont `Is Focusable` = faux (CLAUDE.md §8 : sinon le clic prend le focus et la touche O ne referme plus le menu).

## A. `WBP_SaveSlotRow` (une ligne ; 4 instances statiques dans le panneau)
1. [MCP] Créer `/Game/Spooky_Spores/UI/Widgets/WBP_SaveSlotRow`, parent `UserWidget`. Attendu : l'asset charge, parent `UserWidget`.
2. [MCP] Arbre : `HorizontalBox` racine contenant `Txt_Label` (TextBlock, remplissage 1), `Txt_Detail` (TextBlock, largeur min 220), `Btn_Load` (texte « Charger »), `Btn_Save` avec enfant `Txt_Save`, `Btn_Delete` (« Supprimer »). Ordre des boutons (décision du planificateur) : **Charger, Créer/Écraser, Supprimer** : l'action sûre à gauche, la destructive à l'extrémité, jamais collée à Charger. Boutons : `Is Focusable` faux, noms Is Variable cochés. Attendu : 3 boutons, aucun focusable.
3. [MCP] Variables : `Panel` (type objet `USaveSlotsPanelWidget`), `SlotName` (Name). Fonction `SetView(View : FSaveSlotView, OwnerPanel : USaveSlotsPanelWidget)` dans ce Blueprint :
   `Set Panel = OwnerPanel` ; `Break FSaveSlotView(View)` → `Set SlotName = SlotName`.
   `Txt_Label.SetText` = `Switch on Name(SlotName)` : `Auto` « Sauvegarde automatique » ; `Manual1/2/3` « Emplacement 1/2/3 ».
   `Txt_Detail.SetText` = Branch `bExists` faux → « Vide » ; sinon Branch `bHeaderReadable` faux → « Sauvegarde illisible » ; sinon `DateText`. Ne PAS afficher `WaveText/ServantsText/PlayTimeText` (spec : date seulement, vague masquée jusqu'à 5b-2).
   `Btn_Load.SetIsEnabled(bCanLoad)` ; `Btn_Save.SetIsEnabled(bCanSave)` ; `Btn_Delete.SetIsEnabled(bCanDelete)` ; `Txt_Save.SetText` = Select(`bExists`) « Écraser » / « Créer » ; `Btn_Save` et `Btn_Delete` `SetVisibility` = Select(`bIsAuto`) `Hidden` / `Visible` (Hidden, pas Collapsed : colonnes alignées).
   Attendu `inspect_graph` : fonction `SetView` avec ces 8 écritures ; ligne illisible = Charger grisé, Écraser et Supprimer actifs (câblage direct des booléens, sans combinaison).
4. [MCP] `EventGraph` de `WBP_SaveSlotRow` : `add_event` `OnClicked` pour chacun des 3 boutons :
   `OnClicked(Btn_Load)` → `Panel.RequestAction(Action=Load, SlotName=SlotName)` ; `OnClicked(Btn_Save)` → idem `Action=Save` ; `OnClicked(Btn_Delete)` → idem `Action=Delete`. Chaque appel précédé d'un `IsValid(Panel)`. Attendu : 3 chaînes `OnClicked → IsValid → RequestAction`.

## B. `WBP_SaveSlotsPanel`
5. [MCP] Créer `/Game/Spooky_Spores/UI/Widgets/WBP_SaveSlotsPanel`, parent **`USaveSlotsPanelWidget`** (classe `Abstract` : on l'hérite, pas d'instance seule). Attendu : parent relu par `get_blueprint_details`.
6. [MCP] Arbre : `Overlay` racine ; slot 0 = `VerticalBox` avec `Txt_Status` (TextBlock, `Collapsed`), `Txt_Locked` (« Sauvegarde impossible pendant une vague. », `Collapsed`), puis `Row_Auto`, `Row_Manual1`, `Row_Manual2`, `Row_Manual3` (instances de `WBP_SaveSlotRow`, Is Variable) ; slot 1 = `ConfirmOverlay` (Border sombre semi-transparent, remplit l'Overlay, `Collapsed`) contenant un `VerticalBox` centré : `Txt_Confirm` (TextBlock, retour à la ligne), `HorizontalBox` avec `Btn_Confirm` (« Confirmer ») et `Btn_Cancel` (« Annuler »), non focusables. Aucun nom BindWidget n'existe en C++ pour ce panneau : ces noms sont libres.
7. [MCP] `EventGraph` de `WBP_SaveSlotsPanel` (événements `protected` du C++, à ajouter par `add_event` avec le nom exact) :
   `Event OnSlotsRefreshed(Views)` → `Row_Auto.SetView(Views[0], self)`, `Row_Manual1.SetView(Views[1], self)`, `Row_Manual2` (`[2]`), `Row_Manual3` (`[3]`) (`Get (copy)`, ordre fixé par `SaveSlotNames::GetAllInOrder` : Auto, Manual1..3) → `ConfirmOverlay.SetVisibility(Collapsed)` → **`CancelPending`** → `Txt_Status.SetVisibility(Collapsed)` → `Txt_Locked.SetVisibility(Select(IsWriteLocked) Visible/Collapsed)`.
   (Pourquoi : une confirmation en attente survit à la fermeture/réouverture du menu ; `OnSlotsRefreshed` part à l'ouverture, au changement d'onglet et après chaque écriture. Sans effet de bord : `ConfirmPending` a déjà vidé l'attente avant son `Refresh`.)
   `Event OnConfirmationRequested(Action, SlotName)` → `Txt_Confirm.SetText` = `Switch on ESaveSlotAction(Action)` : `Load` → appel `GetLoadConfirmationText` (cible `USaveSlotsPanelWidget`, statique : ne PAS recopier la phrase) ; `Save` « Écraser cette sauvegarde ? L'ancienne sera perdue. » ; `Delete` « Supprimer cette sauvegarde ? Action définitive. » → `ConfirmOverlay.SetVisibility(Visible)`.
   `Event OnStatusChanged(Status, SlotName)` → `Txt_Status.SetText` = `Switch on ESaveStatus` : `Saved` « Sauvegardé. » ; `Deleted` « Supprimé. » ; `LoadRequested` « Chargement… » ; `Failed` « Échec de l'opération. » ; `LockedByWave` « Impossible pendant une vague. » → `Txt_Status.SetVisibility(Visible)`. (Dans C++, `Refresh` précède `OnStatusChanged` après Saved/Deleted : le bandeau n'est donc pas effacé.)
   `OnClicked(Btn_Confirm)` → `ConfirmOverlay.SetVisibility(Collapsed)` → `ConfirmPending`. `OnClicked(Btn_Cancel)` → `ConfirmOverlay.SetVisibility(Collapsed)` → `CancelPending`.
   Attendu `inspect_graph` : les 3 événements natifs + 2 `OnClicked` ; aucun `For Each Loop` (rangées statiques, évite le piège §8). `GetSlotViews` n'est PAS utilisable en Blueprint : les vues passent en paramètre de `OnSlotsRefreshed`.

## C. `WBP_SettingsMenu` (modification)
8. [MCP] Relever d'abord (`get_widget_info`) : hiérarchie, taille du `Border`, type de `RowsContainer`. Si `RowsContainer` ne peut pas être déplacé par MCP, le rapporter (repli humain : glisser dans le Designer).
9. [MCP] Nouvelle hiérarchie (ancrage centré conservé) : `Border` **agrandi à 900 x 640** (valeur de départ, à juger à l'œil) → `VerticalBox` : `HorizontalBox` avec `Btn_TabSettings` (« Réglages ») et `Btn_TabSaves` (« Sauvegardes ») ; `TabSwitcher` (WidgetSwitcher, `Active Widget Index` = 0, remplit) avec page 0 = `ScrollBox` `SettingsScroll` contenant **`RowsContainer`** (nom inchangé, requis par le C++) ; page 1 = `ScrollBox` `SavesScroll` contenant une instance de `WBP_SaveSlotsPanel` nommée exactement **`SavesTab`** (Is Variable coché : `BindWidgetOptional`). Boutons non focusables. Attendu : `SavesTab` et `RowsContainer` présents, pas de 600x400.
10. [MCP] `EventGraph` de `WBP_SettingsMenu` :
    `OnClicked(Btn_TabSettings)` → `SelectTab(Settings)` ; `OnClicked(Btn_TabSaves)` → `SelectTab(Saves)`.
    `Event OnTabChanged(NewTab)` → `TabSwitcher.SetActiveWidgetIndex(Select(NewTab) 0 / 1)` → `Btn_TabSettings.SetBackgroundColor(Select(NewTab==Settings) (1,1,1,1) / (0.5,0.5,0.5,1))` → idem `Btn_TabSaves` inversé.
    Attendu : 2 `OnClicked` + `OnTabChanged`. L'onglet actif initial (Réglages) est l'état par défaut du switcher : `OnTabChanged` ne part qu'au changement.

## Compilation et rechargement
[HUMAIN] 11. Avant : fermer l'éditeur, Rebuild complet dans Rider (nouveaux `UCLASS`/`USTRUCT`/`UENUM`), rouvrir sur `feature/save-ui`, lancer les Automation Specs. Après `bp-integrator` : compiler et sauvegarder les trois Blueprints (une erreur de compilation Blueprint n'apparaît qu'ici).
[HUMAIN] 12. Régler à l'œil : taille du `Border` (900 x 640), espacements, lisibilité de la rangée dans le `ScrollBox`, dialogue (centré sur les rangées seulement car dans le `ScrollBox`).

## Scénario de contrôle (`editor-verifier`)
`get_blueprint_details` : parents des 3 widgets ; `RowsContainer` et `SavesTab` présents, aucun `Button` focusable (`get_widget_info`) ; `BP_EnemyWaveSpawner` (`/Game/Spooky_Spores/Placeables/Enemies/`) : si son `Event BeginPlay` existe, il appelle le **parent** (sinon pas d'enregistrement, donc jamais de verrou) ; `inspect.find_by_class` `AEnemyWaveSpawner` dans `Lvl_Principal` : exactement 1 (2 = log d'erreur, la seconde ignorée) ; `read_log` sans erreur de widget.

## Scénario de test humain (PIE)
13. O ouvre le menu (pause) : onglet Réglages, FOV réglable, défilement. Clic « Sauvegardes » : 4 lignes, Auto sans Écraser/Supprimer, slots vides « Vide » avec Créer seul actif ; O referme toujours le menu après un clic d'onglet ou de bouton.
14. Créer Emplacement 1 : bandeau « Sauvegardé. », date locale correcte ; Écraser : dialogue, Annuler (rien ne change), puis Confirmer ; Supprimer : dialogue puis ligne « Vide ». Ouvrir le dialogue, fermer le menu (O), rouvrir : dialogue absent.
15. Pendant une vague : Créer/Écraser grisés, texte « impossible pendant une vague » visible ; Supprimer et Charger actifs. Fin de vague : `Auto` apparaît (date) à la réouverture.
16. Charger (Auto inclus) : phrase exacte « En chargeant cette sauvegarde vous perdrez votre progression non sauvegardée. », Confirmer : niveau rechargé, **sans pause**, jeu jouable. Fichier corrompu à la main : « Sauvegarde illisible », Charger grisé.
17. Impactées par le diff : touche O/pause après chargement, sliders de réglage, démarrage des vagues (premier soldat), inventaire (Tab) inchangé.
