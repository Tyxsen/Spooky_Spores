# Brief de passation : refonte visuelle du menu des paramètres et de l'écran de sauvegarde

Destinataire : la session (et les agents) qui adaptera la maquette de Timéo à Spooky_Spores. Ce document est autonome : il suppose que tu n'as pas vu la conversation d'origine. Lis d'abord `CLAUDE.md`, puis ce brief, puis les deux références ci-dessous.

## 1. Références (non modifiées, copiées telles quelles)

- `menu-sauvegarde-dark-fantasy.html` : maquette interactive, tokens CSS (couleurs, typographies).
- `SPEC_menu_sauvegarde_UE5.md` : spec **générique**, écrite pour un projet UE5 vierge. Une grande partie ne s'applique pas ici (section 3 ci-dessous).

Ces deux fichiers viennent du bureau de Timéo. Ne les modifie pas : si tu dois les corriger, écris l'écart dans ta propre spec.

## 2. Contexte et état actuel du projet

- Le jeu a déjà un **cadre de sauvegarde JSON complet** (`Save/`, `GameSave/`, section 17 de `documentation-technique.md`), avec un participant par système, livré par les items 5b-1 et 5b-2. L'onglet Sauvegardes du menu des paramètres existe : 3 emplacements manuels + 1 emplacement `Auto` (chargement seul), verrou des écritures pendant une vague, confirmations Écraser / Supprimer / Charger.
- Widgets concernés : `WBP_SettingsMenu` (parent `USettingsMenuWidget`, onglets Réglages / Sauvegardes, `WidgetSwitcher`), `WBP_SaveSlotsPanel` (parent `USaveSlotsPanelWidget`, 4 lignes, dialogue de confirmation, bandeau de statut) et `WBP_SaveSlotRow` (une ligne). La logique (droits, verrou, confirmations, textes) est **en C++** : `USaveSlotsPanelWidget::BuildView` produit des `FSaveSlotView` (dont `WaveText`, `ServantsText`, `PlayTimeText` en `FText`), le Blueprint ne fait que de la mise en page et de l'affichage.
- **État actuel de `WBP_SaveSlotRow`** (fin de 5b-2) : la ligne d'origine (11 enfants dans un seul `HorizontalBox`) débordait et masquait les boutons. Timéo l'a corrigée à la main : colonne d'infos en `VerticalBox` de taille Fill, paires libellé / valeur en `HorizontalBox` (date, « Terminées : », « Serviteurs : », « Temps de jeu : »), boutons à droite. C'est cette structure qui sert de point de départ. La mise en page est provisoire.
- Aucune police dans le Content aujourd'hui. Les autres écrans (Tab inventaire / serviteurs, O paramètres, Entrée contrôles) ont un aspect fonctionnel et provisoire.

## 3. Décisions de Timéo (citations)

- Sur la demande : « j'aimerais qu'à la fin du point 5b-2, tu écrives quelque chose pour une prochaine session qui va adapter l'ui que je t'ai envoyé pour mon projet et comme ça je pourrai la faire dans une prochaine session. »
- Adapter, pas copier : « J'aimerais justement l'adapter et j'aimerais que le settings menu prenne toute la fenêtre pour avoir bien de la place, faudra que tu te le notes. »
- Donc : adapter la maquette à la direction artistique dark fantasy du projet ; **le menu des paramètres (`WBP_SettingsMenu`, onglets Réglages / Sauvegardes) occupe toute la fenêtre** (place pour la colonne centrale d'environ 720 px de la maquette et pour les 4 emplacements). Aujourd'hui c'est un `Border` centré de 1100 x 640.
- La refonte se fait dans une **session dédiée, après la fusion de 5b-2**, sur une branche `feature/ui-save-menu` depuis `dev` : elle touche `WBP_SaveSlotRow`, `WBP_SaveSlotsPanel`, `WBP_SettingsMenu` ; jamais deux branches sur les mêmes `.uasset` (`CLAUDE.md` section 7).
- Timéo a déjà dit de la mise en page actuelle : « c'est pas encore au top mais c'est pas grave je remodifierai ça pendant la passe de design partout dans le jeu au bloc 2 » (`docs/DETTE_TECHNIQUE.md`).
- Libellé des vagues : Timéo a décidé « Terminées : x/total ». Voir la question ouverte en 6.

## 4. Style : à définir UNE fois, pour resservir sur tous les écrans

La passe de design du bloc 2 reprendra ce style sur tous les écrans (Tab, O, contrôles). Définis-le donc une seule fois et applique-le d'abord à l'écran de sauvegarde.

- Palette de la maquette : fond `#0B0A0D` ; pierre `#16131A` / `#211B22` ; fer `#3A3138` / `#574A52` ; or `#B8914A`, or clair `#E0BD72` ; braise `#C0392B` ; sang `#7A1710` ; os `#D9CFC0` ; discret `#8A7F73` ; spectral `#6FA39C` (emplacement de sauvegarde automatique).
- Deux polices : Cinzel (titres et boutons) et Crimson Pro (corps), licence OFL, **à importer par Timéo** (aucune police dans le Content aujourd'hui).
- UN widget de bouton réutilisable et UN panneau réutilisable, appliqués d'abord à l'écran de sauvegarde.

## 5. Ce qu'il ne faut PAS reprendre de la spec générique

Déjà livré par le cadre JSON de `Save/` (5b-1 et 5b-2) : section 3 (struct `FSaveSlotSummary`, `USaveGame` binaire, `USaveSlotSubsystem`), section 6, section 7 tests 1 à 8, recommandations R1 à R5, D1, D2, D4, D5. Les appliquer créerait un **second système de sauvegarde** et réintroduirait le piège de `CLAUDE.md` section 8 (`LoadGameFromSlot` sur un `USaveGame` corrompu fait asserter le moteur).

Seules les **sections 4 (interface) et 5 (direction artistique)** de la spec générique s'appliquent, plus les textes de la section 2.3 et la matrice 2.1 comme référence d'affichage (états d'une ligne : Auto / Vide / Occupé / Illisible).

## 6. À garder du jeu actuel malgré la maquette

- Le bouton **Écraser**, avec confirmation, sur un emplacement occupé (la maquette n'en a pas ; la spec générique elle-même le recommande, D1).
- Les confirmations **Charger** (Charger recharge le niveau : perte de la progression non sauvegardée) et **Supprimer**.
- `Auto` : chargement seul (ni écraser ni supprimer).
- Le verrou en vague (Créer / Écraser refusés, aussi dans la logique C++), l'état « illisible » (Charger refusé, Écraser et Supprimer permis), le bandeau de statut.
- La logique reste en C++ : la refonte ne déplace aucune règle dans les Blueprints. Les `FSaveSlotView` portent déjà des `FText`.

## 7. Propositions techniques à valider avec Timéo en début de session

Ce sont des propositions de l'orchestrateur, **non décidées** :

1. UMG simple, pas de Common UI : aucune dépendance dans le projet, `*.Build.cs` est un point chaud, et les autres menus sont de l'UMG simple avec des pièges de focus déjà vécus (bouton focusable qui consomme la touche de fermeture, `CLAUDE.md` section 8).
2. Pas de manette : `CLAUDE.md` section 6 (clavier / souris seulement), sujet séparé.
3. Pas de String Tables : rester sur `FText` / `LOCTEXT`.
4. Version 1 sans coins dorés ni vignettage (textures) : `Border` UMG simples, médaillon en cercle avec texte (« AUTO », I, II, III).
5. Format du temps : « 5 h 12 min » au lieu de « H:MM:SS ». Cela demande un petit changement C++ de `ASpooky_SporesCharacter::CollectSaveMetadata` et des tests : l'assertion « 1:02:05 » du test C3 de `SavePlayerSpec` et « 1:02:08 » de `SaveHeaderAutoSpec`. À décider avec Timéo.
6. Libellé des vagues : garder « Terminées : x/total » (décision de Timéo) ou passer à « Vagues terminées : x/total » comme la maquette. À trancher.

## 8. Pipeline de la session

`game-designer` (spec visuelle courte : tokens, états de la ligne selon la matrice 2.1) puis arrêt de Timéo, puis `bp-integration-planner`, `bp-integrator`, `editor-verifier`, puis test PIE de Timéo. Peu de C++ attendu (point 7.5 éventuel). Détail du workflow : `docs/WORKFLOW_AGENTS.md`.

Rappels de méthode : une mécanique par tâche, livrée entière. La refonte est un objectif de fond **secondaire** après la boucle principale jouable (`CLAUDE.md` section 9) : si le scope grossit, le dire à Timéo avant de continuer. Lire `docs/design/menu-sauvegarde/` suffit pour retrouver le contexte ; l'item de file correspondant est l'item 19 de `TODO.md`.
