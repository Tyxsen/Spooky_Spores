# Nettoyage du graphe de WBP_ControlsPanel (lecture seule le 2026-12-17, éditeur sur Lvl_Principal)

Chantier sans rapport avec l'item 14d. Branche : toute branche propre ; ne pas mélanger au commit 14d.
Verdict : le graphe est déjà correct fonctionnellement. **Retouches mineures** (mise en page + commentaires,
étapes A1-A5, 100 % [MCP], zéro risque de comportement). L'extraction en fonctions (B1-B3) coûte une
suppression manuelle de ~40 nœuds pour un gain faible : **déconseillée**, à toi de trancher.

## 1. État des lieux (mesuré)
- Parent C++ `UControlsPanelWidget` : crée les rangées, relais des touches pendant la capture, fin de capture
  à la fermeture, `CanSave`/`SaveAndApply` côté sous-système. Le BP ne fait que la mise en page et l'affichage.
- Compilé sans erreur (`BS_UpToDate`). 0 variable, 0 fonction, 0 macro, **un seul EventGraph de 52 nœuds**.
  `unusedOnly` : 0 nœud orphelin. Aucun `Delay`. `WBP_SettingsMenu` (modèle) : même forme (EventGraph seul,
  27 nœuds, pas de fonction) mais rangé sur grille ; il n'est donc pas un modèle d'extraction en fonctions.
- 5 chaînes : `On Clicked (Btn_Save)` (3 nœuds), `On Clicked (Btn_ResetAll)` (1), `On Clicked (Btn_Qwerty)`
  (1), `Event OnRowsRebuilt` (6 : 2 `ClearChildren`, `For Each Loop`, `Branch`, 2 `AddChildToVerticalBox`),
  `Event OnStateRefreshed` (9 : `SetIsEnabled`, `SetText`, `Branch`, 2 `SetVisibility`, 4 `SetText`).
- Défauts concrets :
  - Chaînes courtes (max 9) : pas besoin de les découper. Le fil de `OnStateRefreshed` est horizontal (y=884,
    x 1910 -> 4038), mais l'événement est à (1568,1172), 288 px plus bas : fil qui remonte.
  - `OnRowsRebuilt` : événement (923,1664), `ClearChildren` (1430,1664)/(1734,1664), puis `For Each Loop` à
    (1430,1376) : le fil retourne **en arrière** (x 1734 -> 1430) et monte. `Get Box_Exploration` (1115,2184) et
    `Get Box_Inventory` (1430,1944) sont 300-500 px sous leur consommateur.
  - Nœuds de données de la boucle éparpillés loin du `Branch` (1734,1376) : `MakeLiteralText` (1606,420),
    `Equal Exactly (Text)` (1910,372), `GetRowSection` (1606,652), `GetRowId` (1302,1172). Ils côtoient la
    chaîne du bouton Save (`SaveAndApply` 1846,692 ; `Branch` 2150,692) : trois chaînes s'imbriquent en x 1100-2500.
  - `Get KeyBindingsSubsystem` (1246,884) alimente 8 consommateurs répartis sur y 652-1636 : fils longs croisés.
  - Les 3 `GetPendingKey` + `Get Key Display Name` + 3 `Format Text` (x 2800-3740, y 1096-1636) forment un
    nuage sous la chaîne principale.
  - **Aucune boîte de commentaire lisible** : `inspect_graph` ne liste pas les `K2Node_Comment` (filtre
    "Comment" : 0 résultat, y compris sur `WBP_SettingsMenu`). Je ne peux donc pas affirmer leur absence ;
    `nodeComment` vaut "" sur les 5 événements. editor-verifier doit confirmer par `screenshot` de l'éditeur ouvert.
- Règles de jeu dans le BP (à rapatrier en C++ si tu veux, hors périmètre ici) : routage Exploration/Inventaire
  par `Equal Exactly (Text)` sur `GetRowSection`, et ids de rangée en dur `DropOne`, `OpenInventory`,
  `OpenServants` dans les `GetPendingKey` (couplage au catalogue ; ids jamais renommés, donc stable).
- `WBP_ControlsPanel.uasset` est modifié non commité : binaire, je ne peux pas diffé. Rien d'inachevé relevé
  (compile, 0 orphelin, 0 lien vide sur les chaînes lues).

## 2. Plan (comportement strictement identique ; grille de 16 px, colonnes de ~300 px comme WBP_SettingsMenu)
Cible : un « couloir » par événement, nœud d'exécution en y du couloir, nœuds de données juste sous leur
consommateur, aucun fil vers l'arrière. Couloirs : Save y=0, ResetAll y=256, Qwerty y=384, OnRowsRebuilt
y=640, OnStateRefreshed y=1152. Événement à x=0, puis une colonne par nœud.
Rappel : `Get KeyBindingsSubsystem` ne se déplace pas avec un couloir ; le placer à x=-300, y=256 (un seul
nœud, fils longs mais lisibles). Ne rien supprimer, ne rien reconnecter.

**A. Retouches (recommandé)**
- A1 [MCP] Couloir Save (nœuds `D26D5ED0…`, `D1193CBE…`, `BADA2BB9…`, `448FAD94…`, `Get Txt_SaveReason`
  `EF67F8EC…`) -> y=0. Vérif : `inspect_graph` x croissant le long de l'exec, y de l'exec identique.
- A2 [MCP] Couloirs ResetAll (`38B90F7C…`, `7E20115E…`) et Qwerty (`32AD5268…`, `D090B2BB…`) -> y=256, 384.
- A3 [MCP] Couloir OnRowsRebuilt : `0CC16299…` -> `ClearChildren` x2 -> `For Each Loop` -> `Branch` ->
  2 `AddChild…` ; données (`GetRowId`, `GetRowSection`, `MakeLiteralText`, `Equal Exactly`, 2 `Get Box_*`) sous
  leur consommateur. Vérif : plus aucun lien dont l'x de destination < x de source sur l'exec.
- A4 [MCP] Couloir OnStateRefreshed : événement -> `SetIsEnabled` -> `SetText` -> `Branch` -> chaîne de 4 `SetText`
  sur la même ligne ; `SetVisibility` (else) sous `SetVisibility` (then) ; `Format Text`/`GetPendingKey`/
  `Get Key Display Name` sous leur `SetText`, sans chevauchement (écart >= 48 px).
- A5 [MCP] Cinq boîtes de commentaire (`blueprint.edit_graph`, nœud commentaire autour de chaque couloir) :
  "Save", "Reset all", "Qwerty layout", "Rebuild rows (sections)", "Refresh state (Save button, counter, hints)".
  Si la capacité ne sait pas poser un commentaire autour de nœuds existants : l'intégrateur le rapporte ; [HUMAIN] (C).

**B. Extraction en fonctions (déconseillée)**
- B1 [MCP] Fonction `PlaceRows(Rows)` : `ClearChildren` x2 puis boucle/Branch/AddChild ; B2 [MCP] `RefreshSaveButton`
  (`SetIsEnabled`, `SetText`, `Branch`, 2 `SetVisibility`) ; B3 [MCP] `RefreshLabels` (Counter, Refusal, DropStack,
  CloseScreen). Les événements appellent ces fonctions (`connect_pins` sur un exec déjà lié : remplacement non
  garanti, à tester). Alors [HUMAIN] B4 : supprimer les anciens nœuds, encore connectés entre eux (`delete_node` les
  refuse) : sélection en rectangle + Suppr, ~2 min par couloir. Aucun `Delay` : conforme aux fonctions.
- Format Text et boucle dans une fonction : légal. Mais aucun gain de comportement ni de test.

## 3. Risques et filet
- Mise en page seule (A) : aucun risque de logique ; les liens et la liaison des `Btn_*`/`Txt_*`/`Box_*`
  (widgets du BP, pas de `BindWidget` C++) ne sont pas touchés. Compiler le BP après (`BS_UpToDate`, 0 erreur).
- B : risque réel (événement `OnRowsRebuilt` appelé à chaque changement : une fonction mal liée = onglet vide).
- Specs : `ControlsPanelSpec` (8 `It`, `SpookySpores.KeyBindings.Panel`) couvre le **parent C++** (rangées, relais,
  fin de capture) ; **aucune Spec ne lit le graphe** (DETTE_TECHNIQUE l. 99). Une refonte BP n'est donc couverte
  par aucun test automatique : seul le PIE humain protège.
- Gain : A rend le graphe lisible pour ~10 min d'intégrateur ; B ajoute risque et travail humain pour peu de lisibilité.

## 4. Test PIE humain (onglet Contrôles)
Ouvrir Échap > Contrôles : les rangées Exploration et Inventaire apparaissent dans les bonnes boîtes (pas de
doublon après un 2e aller-retour d'onglet). Remapper une touche : compteur de changements en attente, bannière de
refus (touche interdite), conflit -> Save grisé + raison visible. Save valide -> raison masquée. Reset all, Qwerty.
Vérifier les libellés « jeter » et « fermer » (touches DropOne, OpenInventory, OpenServants) suivent un remappage.
