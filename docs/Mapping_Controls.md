# Remapping des touches : système de contextes d'input

> Document de travail de l'item 9 de `TODO.md` (9a / 9b), pas une spec. Le brief d'origine de Timéo est conservé tel quel (sections 1 à 6) ; les ajouts de Claude sont marqués **[Proposition]** ou **[Question]**, les réponses de Timéo `-->` ou « Réponse ». **Les décisions finales sont en section 11**, base de la spec du 9a. **Le 9b est livré** (fin de branche `feature/equippable-items`, 2026-12-10) : l'état réel est décrit dans `documentation-technique.md` section 18 (clics, objets utilisables) et section 15 (E, Tab) ; les passages ci-dessous marqués **[Remplacé par le 9b]** sont conservés pour le journal des décisions, ne pas les prendre pour l'état actuel. **Le 4b (remappage) est livré** (fin de branche `feature/key-remapping`, 2026-12-10) : l'état réel est décrit dans `documentation-technique.md` section 19 ; les passages marqués **[Tranché au 4b]** ou **[Remplacé au 4b]** ci-dessous gardent la réflexion d'origine et ne reflètent pas l'état actuel.

## 1. Objectif

Mettre en place un système d'input **modulaire et générique** : la même touche peut déclencher des actions différentes selon l'état du jeu, sans que les états se gênent entre eux.

Exemple de référence : en gameplay, le clic droit utilise l'objet tenu en main. Dans l'inventaire, le clic droit sert à manipuler les slots et **ne doit pas** utiliser l'objet tenu en main.

Je veux ajouter d'autres features plus tard **sans repasser sur ce système**. Ajouter un mapping doit être simple et lisible.

Je veux également que le joueur puisse remapper ses touches ou les remettre à leur état par défaut lui même dans un nouvel onglet ("Contrôles") à côté de l'onglet de sauvegardes dans les paramètres.

**[Proposition : périmètre] (--> Ok pour ce que tu proposes)** `TODO.md` sépare déjà deux items : le **9** (contextes) et le **4b** (remappage par le joueur, « après l'item 9 »). Ce document les mélange. Je propose :
- **Item 9** : le système de contextes, les Input Actions, les IMC par défaut, l'activation de l'emplacement actif de la barre et de la télécommande, le remplacement de la touche provisoire **O**. Les bindings restent des assets IMC, mais le système est pensé pour que le 4b n'ait rien à refaire.
- **Item 4b** : l'onglet « Contrôles », la sauvegarde des bindings du joueur, la détection de conflits, le retour aux défauts.

Pourquoi : un item « contextes + remappage + refonte de l'inventaire + équipables » est trop gros pour une seule branche (`CLAUDE.md` section 9 : une mécanique par tâche, livrée entière). Le 4b se bâtit sur le 9 sans rien jeter.

## 2. Principe : les contextes d'input

Un **contexte d'input** correspond à un état du jeu (gameplay, inventaire, onglet Serviteurs, menu pause…). Chaque contexte déclare ses propres **actions logiques** et les touches qui les déclenchent.

Règles du système :
- Les contextes forment une **pile** : le dernier ouvert est au sommet.
- Chaque contexte a une **priorité**. L'input est proposé d'abord au contexte le plus prioritaire (sommet de pile).
- Si ce contexte gère l'input, il le **consomme** : les contextes en dessous ne le reçoivent pas.
- Si ce contexte ne gère pas l'input, il est transmis au suivant, selon que le contexte laisse « passer » ou « bloque » les inputs non gérés (propriété configurable par contexte).
- Échap ferme toujours le contexte au sommet de pile en premier. Le menu pause ne s'ouvre que s'il n'y a plus aucun contexte au-dessus du gameplay.
- Le code métier (inventaire, serviteurs…) ne lit jamais les touches directement. Il réagit uniquement à des **Input Actions** Enhanced Input (ex. `IA_Inventory_Toggle`, `IA_Inventory_QuickMove`), regroupées par **Input Mapping Context**. Les noms ci-dessus sont des exemples : respecte les conventions de nommage déjà présentes dans le projet.

### 2.1 [Proposition] (--> J'aimerais bien que tu me rééxpliques cette section plus simplement.) Architecture : une fine couche au-dessus d'Enhanced Input, pas un second système

**En une image** : Enhanced Input fonctionne par **calques de touches**. Un calque (un IMC) dit « telle touche → telle action ». On peut superposer plusieurs calques ; si deux calques veulent la même touche, celui du dessus gagne.

Ce qu'il fait déjà : superposer des calques avec une priorité, et empêcher qu'une touche prise par un calque du dessus serve aussi à un calque du dessous (`bConsumeInput`). Ce qu'il **ne fait pas** : savoir qu'un menu ouvert doit **cacher tout le gameplay**, mettre le jeu en **pause**, et réagir à **Échap**. C'est tout ce qu'on ajoute, et rien de plus.

**Ce qu'on ajoute : une liste d'états actifs et une fiche par état.**
- Une **fiche** (un Data Asset, `UInputContextDefinition`) décrit un état : quels calques il active, sa priorité, s'il cache ce qui est dessous, s'il met le jeu en pause, si Échap peut le fermer.
- Un **gestionnaire** (petite classe sans aucun lien avec les autres systèmes du jeu) tient la liste des états actifs : `PushContext`, `PopContext`. À chaque changement il active les bons calques et retire les autres.

**Exemple** : tu es en gameplay (seul état actif). Tu appuies sur la touche d'inventaire → le gestionnaire empile la fiche « Inventaire » (cache le dessous, pause). Le calque Gameplay est retiré, le calque Inventaire est ajouté, le jeu est en pause : plus aucune action de gameplay ne peut partir. Tu refermes → la fiche est retirée, Gameplay revient, la pause est levée.

**Branchement avec l'UI existante** : le PlayerController possède déjà la liste des UI (`FUIWidgetEntry`). Chaque entrée pointe vers sa fiche : ouvrir l'UI empile la fiche, la fermer la retire. Une nouvelle feature = une nouvelle fiche + un nouveau calque, **sans modifier le reste**. C'est le critère d'acceptation de la section 4.

**Deux mécanismes distincts, à ne pas confondre** (ton exemple de la section 2.2) :
1. **Les contextes (cette section)** répondent à « *dans quel état est le jeu ?* » : gameplay, inventaire, objet saisi, roue des sorts. Ils changent **quels calques sont actifs**.
2. **L'action contextuelle selon la cible** répond à « *qu'est-ce que je vise ?* » : clic gauche sur un champ = récolter, clic gauche dans le vide = attaquer. C'est **une seule action** (même touche, même calque), et c'est le Character qui arbitre d'après le trace de détection, comme il le fait déjà pour E (`CLAUDE.md` section 4). On ne crée **pas** de contexte « je vise un champ » : ce serait empiler/dépiler à chaque frame de visée.

À vérifier dans le code moteur 5.8.3 avant la spec : `FModifyContextOptions` (notamment `bIgnoreAllPressedKeysUntilRelease`, utile pour qu'un même appui sur une touche ne ferme pas aussitôt le contexte qu'il vient d'ouvrir) ; comportement de `bConsumeInput` entre deux IMC de priorités différentes.

### 2.2 [Proposition] (--> Okay pour moi, l'important c'est de pouvoir utiliser la même touche en fonction de ce que le joueur fait également, comme utiliser clic gauche pendant qu'il vise un champ ça le récupère alors que si il vise du vide, ça attaque.)Pourquoi « pile + priorités » reste utile alors que l'inventaire met déjà le jeu en pause

Pendant la pause, les Input Actions sans `bTriggerWhenPaused` ne se déclenchent déjà plus : le clic droit « lancer » ne peut pas partir depuis l'inventaire. Les écrans pausés sont donc déjà à moitié isolés. La vraie valeur des contextes est pour les états **sans pause** : tenir un objet saisi, la roue des sorts (item 10), la vue de gestion (item 13), les objets équipés. C'est là que le conflit du clic droit se joue (voir section 5).

## 3. Bindings modifiables par le joueur

> **[Tranché au 4b]** Réalisé par un catalogue (`UKeyBindingCatalog`) et des copies transitoires des IMC (`documentation-technique.md` section 19), **sans** `UEnhancedInputUserSettings` ni `PlayerMappableKeySettings` (persistance : fichier texte `Saved/Settings/KeyBindings.txt`). Pas de « position physique » : les touches suivent le caractère (un bouton « Disposition QWERTY (WASD) » remplace les quatre touches de déplacement). Conflit : même IMC = sauvegarde refusée ; IMC différents du même groupe = avertissement seul.

- Les touches ne sont **jamais codées en dur** dans la logique. Elles sont définies dans une **table de bindings** (action logique → touche ou combinaison), chargée depuis une configuration.
- Le joueur peut modifier ces bindings, qui sont sauvegardés et rechargés.
- Il faut des **valeurs par défaut** (celles de ce document) et une façon de revenir aux défauts.
- Les touches sont identifiées par leur **position physique** (code de touche), pas par le caractère produit, pour fonctionner pareil en AZERTY et QWERTY. *(À valider avec moi.)* **[Abandonné]** : voir la question 7 de la section 9 (« Oui très bien ça me va ») ; l'identité d'une touche est son `FKey`.
- Gérer les **conflits** : deux actions du **même contexte** ne peuvent pas partager la même touche (à signaler au joueur). Le même binding dans des contextes différents est autorisé, c'est le but du système.

**[Proposition] (--> Okay pour moi tant que ça fonctionne)** Cette section est le travail du **4b**, mais elle contraint déjà le 9 :
- La « table de bindings » existe déjà : ce sont les IMC. Pour le remappage joueur, UE propose le système d'**Enhanced Input User Settings** (Player Mappable Keys, déjà cité dans `TODO.md` 4b) : il sauvegarde et recharge les bindings. À vérifier : comment il se range avec notre sauvegarde maison (il écrit son propre fichier ; or `CLAUDE.md` section 8 déconseille `USaveGame` pour une donnée modifiable à la main). C'est un réglage, pas un slot de sauvegarde : probablement acceptable, à trancher dans la spec du 4b.
- Pour que le 4b soit possible, **chaque mapping remappable porte dès le 9 un nom et une catégorie** (`PlayerMappableKeySettings` sur l'action ou le mapping). Coût : zéro maintenant, évite de repasser sur tous les IMC ensuite. **[Non retenu au 4b]** : le nom et la section de chaque ligne vivent dans `DA_KeyBindingCatalog` ; les IMC et les actions n'ont pas été modifiés pour cela.
- **Position physique** : voir question 4.

## 4. Critères d'acceptation (extensibilité)

Le système est réussi seulement si :
1. Ajouter une feature = déclarer un nouveau contexte, ses actions et ses bindings par défaut **à un seul endroit**, sans modifier le code des autres contextes ni le cœur du système.

**[Proposition] Critères mesurables en plus** (pour que ce soit testable) :
2. Item 9 livré avec les contextes de la section 7 ; **la roue des sorts (item 10) et la vue de gestion (item 13) doivent s'ajouter sans toucher au gestionnaire de pile**. C'est le vrai test de la généricité : on les déclare comme contextes « prévus » dans la doc, et on vérifie à l'item 10.
3. Deux écrans empilés : fermer le dernier laisse le jeu en pause, fermer le premier le relance. --> Je pense qu'on ne devrait pas pouvoir ouvrir quelconque autre écran sans revenir au gameplay, par exemple je suis dans l'inventaire, j'appuie sur la touche pour accéder aux settings, ça ne fonctionne pas, il faut être dans le gameplay principal.
4. Un appui sur E (ou Tab) qui ouvre un contexte ne le referme pas dans la même frame.
5. Aucun `BindAction` ne lit une touche (`FKey`) en dur dans le C++ du jeu.

## 5. Contexte Gameplay

**[Proposition]** État de base, toujours en bas de pile (priorité 0), jamais fermé. Reprend le contenu actuel de `IMC_Default` (et `IMC_MouseLook`, exclu du mobile).

| Action logique | Input Action | Défaut | Statut |
|---|---|---|---|
| Se déplacer | `IA_Move` | Z Q S D | existant |
| Regarder | `IA_Look` / `IA_MouseLook` | Souris | existant |
| Sauter | `IA_Jump` | Espace | existant |
| Courir | `IA_Sprint` | Maj gauche | existant |
| Interagir / saisir / relâcher (contextuel, arbitré par le Character) | `IA_Interact` | E | existant | --> Je veux supprimer ça.
| Utiliser l'objet actif de la barre | à décider (question 1) | à décider | **nouveau** | --> Clic droit (avec le futur item du baton des sorts, ça activera la roue pour choisir le sort et le lancer avec clic gauche)
| Lancer un sort | `IA_CastSpell` | Clic gauche | existant (à rattacher à « utiliser l'objet actif » ?) |
| Poser une Necrospore | `IA_PlaceServant` | L | existant (à rattacher à « utiliser l'objet actif » ?) | --> Clic droit, ce sera un item basique de l'inventaire, le l est juste pour le test pour l'instant
| Emplacement précédent / suivant de la barre | `IA_SelectHotbarSlot` | Molette (bouclage 1 ↔ 9) | existant |
| Choisir directement l'emplacement N de la barre | `IA_SelectHotbar1` … `9` | 1 à 9 | **nouveau** |
| Ouvrir l'écran Inventaire / Serviteurs | `IA_ToggleInventory` | Tab | existant | --> Utiliser "E" pour l'inventaire, touche serviteurs à définir.
| Ouvrir le menu Paramètres / pause | `IA_ToggleSettings` | **Échap** (remplace O) | existant, touche à changer |
| Panneau de contrôles | `IA_ToggleControls` | Entrée | existant (voir question 8) | --> A supprimer et mettre en nouvel onglet dans les paramètres.

> **[Remplacé par le 9b]** Lignes de ce tableau devenues fausses : `IA_Interact` (E) **supprimée du mapping** (E ouvre l'inventaire, `IA_OpenInventory`) ; `IA_PlaceServant` (L) **supprimée du mapping** (clic droit avec la Necrospore en main) ; `IA_CastSpell` : le clic gauche est `IA_PrimaryAction` (action contextuelle, repli sur l'attaque de base **sans mana**) ; « utiliser l'objet actif » = `IA_UseActiveItem` sur le **clic droit** ; Tab = `IA_OpenServants` (ouvre sur l'onglet Serviteurs), la fermeture de l'écran est `IA_ToggleInventory` mappée sur E et Tab dans `IMC_InventoryScreen`. `IA_Interact`, `IA_PlaceServant`, `IA_CastSpell` et `IA_LaunchObjects` restent assignées dans les Blueprints, **sans touche** (dette).

Détails :
- **Nommage** : les IA existantes suivent `IA_<Verbe><Objet>` (`IA_ToggleInventory`, `IA_SelectHotbarSlot`), pas `IA_Inventory_Toggle` comme dans l'exemple du document. Je suis la convention du projet : `IA_SelectHotbar1..9` en gameplay, `IA_SwapHotbar1..9` en inventaire.
- **1 à 9 : neuf Input Actions, un seul handler.** Une IA par touche se remappe simplement (une ligne = une touche dans le futur onglet). Côté C++ une seule fonction reçoit l'index en payload, comme `HandleToggleInput` reçoit déjà l'`Id` de l'entrée.
- **Souris et molette** : `IA_SelectHotbarSlot` utilise `MouseWheelAxis` avec modificateur `Negate` ; à reprendre tel quel dans le nouvel IMC.
- **Renommer `IMC_Default` en `IMC_Gameplay`** : renommage d'asset, donc Fix Up Redirectors depuis le Content Browser (`CLAUDE.md` section 7).

### 5.1 [Proposition] (--> Pour le clic droit, il utilise l'objet sélectionné dans la hotbar, si c'est des graines ne fait rien logique, sauf dans le cas où je regarde un champ par exemple, est-ce plus clair ?) Le conflit du clic droit : un contexte « Grab » plutôt qu'un test dans le Character

Rôles du clic droit aujourd'hui / prévus : lancer l'objet saisi (README) ; maintenir pour la roue des sorts (item 10) ; et, d'après l'exemple de ce document, utiliser l'objet en main. Trois rôles sur une touche, c'est trop (`CLAUDE.md` : « n'ajoute pas de rôle sans en discuter »).

Je propose de résoudre ça **par l'état** et pas par des `if` :

- **Contexte `Grab`** (priorité 10, **passe** les inputs non gérés : on marche et on regarde en tenant l'objet) : poussé quand le joueur saisit un objet, retiré quand il le relâche ou le lance. Il mappe **Clic droit → `IA_LaunchObjects`** et consomme le clic droit.
- **Sans objet saisi**, le contexte `Grab` n'est pas actif : le clic droit appartient à la roue des sorts (item 10), qui sera son propre contexte. 
- Le clic droit n'a donc **jamais deux sens au même moment**. Le Character n'a plus à demander « est-ce que je tiens quelque chose ? » avant de router le clic.

> **[Remplacé par le 9b]** Le contexte `Grab` n'est pas livré : le grab est débranché de toute touche (il reviendra comme sort du bâton, items 10 à 12), et le clic droit est « utiliser l'objet actif de la barre ».

Limite honnête : `UGrabComponent` doit pouvoir signaler « saisie commencée / terminée » (un delegate existe-t-il déjà ? à vérifier), et c'est **le Character qui pousse/retire le contexte** (aucun composant n'en appelle un autre, `CLAUDE.md` section 4).

## 6. Contexte « Inventaire (référence : Minecraft Java Edition) / Serviteurs » 

Faire en sorte que l'inventaire se contrôle comme celui de Minecraft, avec ces bindings par défaut :

**Onglet Inventaire :** 

**Ouverture / fermeture**
- Ouvrir ou fermer l'inventaire : E (Échap ferme aussi)
- À la fermeture : les objets maintenus sont remis à leur slot d'origine

**Manipulation avec le curseur**
- Clic gauche : prendre toute la pile / la poser / échanger avec l'objet visé / fusionner si même objet
- Clic droit : prendre la moitié (arrondie au supérieur) / poser un seul objet

**Raccourcis clavier**
- Shift + clic : transfert rapide (inventaire <-> hotbar, vers le conteneur ouvert)
- Touches 1 à 9 : échange l'objet survolé avec le slot correspondant de la hotbar
- A : jette un objet de la pile survolée ; Ctrl + A : jette toute la pile
- Molette ou 1 à 9 (hors inventaire, contexte gameplay) : choisir le slot actif de la hotbar

**Onglet Serviteurs :**

- Touche d'ouverture directe du menu : **à ne pas inventer**. La laisser configurable et me demander ; le menu reste aussi accessible depuis l'inventaire.
- Drag and drop sur clic gauche pour déplacer un serviteur vers une tâche précise (Pour l'instant, recolte de champ ou attaque/défense), remettre à sa position d'origine du début du drag and drop si relacher en dehors d'une tâche.

### 6.1 [Proposition] Ce que je propose de faire de chaque ligne

**Écran (contexte parent `InventoryScreen`, bloque tout ce qui est dessous, pause le jeu)**

| Action | Défaut | Remarque |
|---|---|---|
| Ouvrir (depuis le gameplay) | **Tab** | **Pas E** : voir question 3 | --> Si il faut garder "E". 
| Fermer | **E**, **Échap** | E ferme sans conflit : dans l'écran, le contexte Gameplay est retiré, donc E n'est plus « interagir ». Chaque touche est une ligne distincte dans l'IMC. |
| À la fermeture, objet en cours de glisser | annulé, retour au slot d'origine | **Déjà implémenté** à l'item 8 (README : « fermer l'écran pendant un glisser l'annule »). À conserver, juste le couvrir par un test. |

**Onglet Inventaire (contexte `InventoryTab`, poussé au-dessus de l'écran quand l'onglet est affiché ; changer d'onglet = pop de l'un, push de l'autre)**

| Action | Défaut | Remarque |
|---|---|---|
| Échanger le slot survolé avec le slot N de la barre | **1 à 9** (`IA_SwapHotbar1..9`) | Mêmes touches que « choisir l'emplacement actif » en gameplay, sens différent : c'est l'illustration exacte du besoin de contextes. |
| Jeter 1 objet de la pile survolée | **A** | Doit créer un `ResourceDrop` aux pieds du joueur. À vérifier : le spawn alors que le jeu est en pause. |
| Jeter toute la pile survolée | **Ctrl + A** | Combinaison : un mapping avec modificateur (Chord) dans l'IMC, pas un test de Ctrl dans le code. |
| Transfert rapide inventaire ↔ barre | **Maj + clic gauche** | Clic de souris : voir 6.2. |
| Prendre / poser (souris) | Clic gauche, clic droit | Voir 6.2, ne se mappe pas comme un clavier. | --> Existe déjà actuellement.

**Onglet Serviteurs (contexte `ServantsTab`)**

| Action | Défaut | Remarque |
|---|---|---|
| Glisser un serviteur vers une tâche | Clic gauche maintenu | Souris, géré par le widget. Annulation si relâché hors d'une tâche. **Reporté** dans `docs/DETTE_TECHNIQUE.md` (dette technique de l'item 8), à faire quand on y revient. |
| Ouvrir directement l'onglet Serviteurs | **non assignée** | Comme tu l'as demandé, je n'invente pas de touche. Voir question 6. |

### 6.2 [Proposition] Les clics de souris dans un écran ne sont pas des Input Actions

Un clic sur une case d'inventaire est un événement **UMG/Slate** (`NativeOnMouseButtonDown`, `NativeOnDrop`), pas un événement Enhanced Input : le widget reçoit le clic parce que le curseur est dessus. Mettre les clics dans un IMC obligerait à refaire du « quel widget est sous la souris » à la main. Conséquence :

- **Clavier** (E, Tab, 1 à 9, A, Ctrl + A, Échap) : Input Actions dans les IMC, remappables au 4b **sauf Échap** (`IA_Escape` : réservée au menu, non remappable, tranché au 4b).
- **Souris et modificateurs de clic** (clic gauche, clic droit, Maj + clic) : lus par les widgets (`FPointerEvent`), **non remappables**. Minecraft fait pareil. Je le note explicitement pour ne pas promettre au joueur un remappage du clic. --> Oui je confirme que les raccourcis type Maj + clic ne peuvent pas être remappés par le joueur. 

## 7. [Proposition] Liste des contextes de l'item 9

> **Dépassé par la section 11 et par la spec 9a** (livrée : voir `documentation-technique.md` section 15, « Contextes d'input »). Les contextes réellement livrés sont `Gameplay`, `InventoryScreen`, `Settings`, `InventoryTab` et `ServantsTab` ; le contexte `Grab`, les pausants empilés et les autres propositions de cette section ne sont pas retenus. Conservé pour l'historique de la réflexion.

| Contexte | IMC | Priorité | Bloque dessous ? | Pause ? | Échap le ferme ? | Poussé par |
|---|---|---|---|---|---|---|
| `Gameplay` | `IMC_Gameplay` (+ `IMC_MouseLook`) | 0 | n/a (base) | non | non | démarrage |
| `Grab` | `IMC_Grab` | 10 | non (on bouge et on regarde) | non | non | Character, sur saisie |
| `InventoryScreen` | `IMC_InventoryScreen` | 100 | **oui** | **oui** | oui | entrée `Inventory` de `UIEntries` |
| `InventoryTab` | `IMC_InventoryTab` | 110 | oui | (hérité) | oui (ferme tout l'écran) | écran, au changement d'onglet |
| `ServantsTab` | `IMC_ServantsTab` | 110 | oui | (hérité) | oui | écran, au changement d'onglet |
| `Settings` (= menu pause) | `IMC_Settings` | 200 | **oui** | **oui** | oui | entrée `Settings` de `UIEntries` |

Déclarés mais **pas livrés** (pour prouver l'extensibilité à leur item) :

| Contexte | Item | Idée |
|---|---|---|
| `SpellWheel` | 10 | Clic droit maintenu. Priorité 20, passe le déplacement, consomme la souris (la sélection du secteur remplace le regard). Relâcher valide ; Échap annule. | --> Il faut effectivement que le maintien du clic droit ouvre la roue et qu'avec la souris le joueur sélectionne un sort et a juste à relacher la touche pour sélectionner le sort.
| `ManagementView` | 13 | Vue top-down, pause à l'entrée. Bloque le gameplay. Touche d'entrée **à définir avec toi à ce moment**. |
| `RebindCapture` | 4b | Pendant qu'on capture une nouvelle touche : bloque tout, Échap annule. **[Abandonné au 4b]** : pas de contexte ; le panneau Contrôles relaie les touches (`NativeOnPreviewKeyDown`) et une garde du contrôleur (`IsEscapeGuardActive`) empêche Échap de fermer le menu pendant la capture. |

**Échap, règle précise** : « ferme le contexte au sommet de pile *s'il est fermable* ; sinon, s'il ne reste que `Gameplay`, ouvre `Settings` ». J'ajoute `bClosableByCancel` parce que fermer `Grab` avec Échap (donc lâcher l'objet) serait une surprise ; l'Échap du joueur qui tient un objet doit ouvrir la pause, pas le lâcher. La règle du document (« ferme **toujours** le contexte au sommet ») est donc **nuancée** ici : à valider (question 7).

## 8. [Proposition] Tests (rigoureux, pas de complaisance)

Le gestionnaire de pile est de la logique pure : il se teste en Automation Spec sans éditeur. Cas à couvrir, chacun doit **échouer** si on casse le code (contrôle par mutation) :
- empiler A (bloquant) puis B (non bloquant) : l'ensemble actif contient B et A, pas Gameplay ; retirer B : A seul.
- deux contextes pausants empilés, retirer le premier fermé : toujours en pause ; retirer le second : plus en pause. (**Mutation** : remplacer le recalcul par un simple `SetPause(false)` à la fermeture → ce test doit passer au rouge.)
- Échap sur un contexte non fermable : il reste en place ; sur `Gameplay` seul : ouvre `Settings`.
- pousser deux fois le même `Id` : pas de doublon.
- retirer un `Id` absent : sans effet, sans crash.

Non automatisable (à tester par toi en PIE, listé dans la dette) : le « même appui ouvre puis referme », le clic droit réellement exclusif entre Grab et roue, les clics dans l'inventaire.

## 9. [Question] Points restant à trancher (refaits après tes réponses)

**Déjà tranché, pris en compte** : périmètre 9 / 4b séparés ; clic gauche = action contextuelle selon la cible (récolter un champ / attaquer dans le vide) ; clic droit = utiliser l'objet actif de la barre, et avec le futur bâton, **maintenir** ouvre la roue puis **relâcher** valide le sort (lancé au clic gauche) ; Necrospore = objet basique de la barre utilisé au clic droit, L est provisoire ; **E ouvre / ferme l'inventaire** (Échap ferme aussi), E « interagir » est **supprimé** ; Entrée (panneau de contrôles) à supprimer au profit d'un onglet des paramètres ; clics et Maj + clic non remappables ; **un écran ne s'ouvre que depuis le gameplay** (pas de pile d'écrans).

**Conséquence sur la section 4, critère 3** : « deux écrans empilés » disparaît, la pause dérivée devient un simple « en pause si un contexte actif pause » (aucun cas d'empilement d'écrans à gérer). Le gestionnaire reste une pile, mais pour les états non-écrans (objet saisi, roue des sorts, onglets d'un écran).

1. **E « interagir » supprimé : comment saisir, utiliser le chaudron, la télécommande ?**
   Problème : aujourd'hui `DoInteractAction` sur E arbitre tout : planter ou récolter un champ (`AFieldPlot::OnInteract`), saisir ou relâcher un objet, chaudron, télécommande. Si E devient l'inventaire, ces usages n'ont plus de touche.
   Proposition : tout ce qui est « interaction avec la cible visée » passe sur le **clic gauche** (récolter, chaudron, télécommande, **saisir** un objet saisissable) ; dans le vide, clic gauche = attaque. Objet saisi : **clic gauche relâche**, **clic droit lance** (contexte `Grab`). Le clic droit n'a donc que : utiliser l'objet actif, lancer (si saisi), roue (si bâton actif).
   Risque : clic gauche cumule « attaquer » et « interagir » ; en combat, viser un champ par erreur déclenche une récolte. Acceptable ? Sinon on garde une touche dédiée d'interaction (laquelle ?). 
   
   Réponse : Le chaudron plus tard devra ouvrir un menu lorsque l'on fera clic droit dessus avec rien ou un objet qui n'a pas d'utilité sur le clic droit. Donc pour ça pour l'instant on le met juste de côté je ne peux plus y accéder tant que cette feature n'est pas passée, c'est pas grave, pour la télécommande, il faut la sélectionner dans la main et faire clic droit avec pour ouvrir l'inventaire. Pour planter, il faut faire clic droit avec une graine dans la main. Pour saisir et relacher des objets il faudra utiliser le sort qui va pour cette action. Tout va être refait pour libérer la touche E qui était simplement là le temps de l'ajout des features du gameplay. La pose de necrospore ou même l'ingestion de potion par exemple se passe par le clic droit lorsque je l'ai en main et que je regarde le sol comme le faisait la touche "L" pour les nécrospores ou que je regarde rien qui n'est interactable pour la potion. Chaque item va avoir une action spécifique sur le clic droit ou non, la stone ou le bois par exemple ne servent à rien dans la main du joueur et ne font rien si on clic droit avec.

   > **[Livré au 9b]** Voir `documentation-technique.md` section 18. Le contexte « Grab » de la proposition n'existe pas (grab et chaudron débranchés, code et Input Actions conservés).

2. **Découper l'item 9 en 9a / 9b ?** (suffixes comme le reste de `TODO.md`)
   Problème : supprimer E « interagir » oblige à déplacer en même temps l'interaction, le grab, la plantation, la pose de Necrospore et l'usage de l'objet actif. C'est plus gros que « les contextes », et cela touche `AFieldPlot`, `UGrabComponent`, le Character et le jeu de test de tous ces systèmes.
   Proposition : **9a** = le système de contextes, Échap / menu des paramètres (fin de la touche O), 1 à 9, jeter avec A, **sans changer** E ni le clic droit (E reste « interagir », Tab reste l'inventaire en attendant). **9b** = les objets équipables : E devient l'inventaire, interaction sur clic gauche, usage de l'objet actif sur clic droit, `Grab`, fin de L. Intérêt : le 9a prouve le critère d'extensibilité (le 9b ne fait que **changer des IMC et ajouter des contextes**).
   Qu'en penses-tu ?

   Réponse : Ce découpage me convient totalement.

3. **Planter et télécommande : conséquences de « clic droit = objet actif ».**
   Problème : aujourd'hui E sur un champ plante avec les graines du stock (barre d'abord, sans les sélectionner). Avec « clic droit = objet actif », il faudra **sélectionner les graines dans la barre** pour planter. Les serviteurs ne changent pas (ils piochent dans l'inventaire). De plus, E ouvrant l'inventaire partout, la **télécommande** (objet de la barre, et télécommande posée dans la cabane) devient redondante.
   Proposition : planter = graines en main + clic droit sur le champ ; la télécommande garde un sens seulement comme objet diégétique de la cabane. Je ne sais pas si tu veux la **conserver** ou la **supprimer** : c'est une décision de gameplay.

   Réponse : Exactement ce que je veux pour les graines et pour la télécommande il faut clic droit avec pour accéder à l'inventaire, c'est utile pour quand le joueur est loin de la base.

4. **Rôle du clic droit dans l'inventaire** (`TODO.md` item 9, « à redéfinir » depuis l'item 8).
   Proposition : **glisser la moitié** de la pile (arrondie au supérieur) au clic droit maintenu ; on garde le glisser-déposer de l'item 8 (gauche = toute la pile, échange / fusion au dépôt). On renonce à « poser un seul objet ». Tu valides, ou tu veux autre chose ?

   Réponse : Quand le joueur clic droit sur une pile, ça divise au supérieur et fait un drag and drop classique (il n'a pas besoin de maintenir), c'est simplement pour prendre la moitié d'une pile. Si il refait clic droit sur un slot, ça transfére 1 par clic dans ce slot ou bien si il le fait en dehors de l'inventaire, ça jette 1 par clic. Et si il fait clic gauche avec le drag and drop du clic droit qui a divisé, ça fusionne la pile et laisse le reste dans le drag and drop. Comme dans minecraft finalement.

5. **Touche des Serviteurs.**
   Tab est libéré si E ouvre l'inventaire. Proposition (pas un choix) : **Tab ouvre l'écran directement sur l'onglet Serviteurs**, ce qui garde la touche que tu connais. La vue de gestion (item 13) reste à décider à ce moment. Tu en veux une autre, ou aucune ?

   Réponse : Cette touche me conviendrait oui. Dans tous les cas je pourrais la remappe quand je veux si j'ai envie.

6. **Écrans, objet saisi et Échap.**
   Problème : si les écrans ne s'ouvrent que depuis le gameplay, que se passe-t-il quand on **tient un objet saisi** (le contexte `Grab` est au-dessus de Gameplay) ? Impossible d'ouvrir la pause ou l'inventaire serait frustrant.
   Proposition : la règle est « un écran s'ouvre si aucun **écran** n'est ouvert » (`Grab` ne compte pas). L'objet reste tenu pendant l'écran. À vérifier : le comportement de `UGrabComponent` en pause. Échap ne ferme jamais `Grab` ; il ferme l'écran ouvert, sinon ouvre la pause. **Piège de test** : en PIE, Échap arrête la session (`CLAUDE.md` section 6) ; il faudra changer le raccourci « Stop Play in Editor » dans l'éditeur (emplacement exact à confirmer) ou tester en *Standalone*.

   Réponse : Oui le grab ne devrait pas bloquer, surtout maintenant que c'est un sort spécifique au baton.

7. **« Position physique » des touches** (pas encore répondu).
   À ma connaissance (non vérifié dans le code moteur), les touches d'Unreal suivent le **caractère** de la disposition du joueur, pas la position physique : un joueur QWERTY aurait Z et Q mal placés. Proposition : **ne pas faire de position physique** ; au 4b, un bouton « Disposition QWERTY (WASD) » dans l'onglet Contrôles remplace d'un coup les défauts de déplacement. Je vérifie dans le code moteur avant la spec. D'accord ?

   Réponse : Oui très bien ça me va.

8. **Deux petits points.**
   - **« Conteneur »** : ce mot vient de la liste Minecraft de ton document (« vers le conteneur ouvert » = un coffre). **Il n'y a aucun conteneur dans ton jeu** : le seul au sens du code est la barre de raccourcis (`UHotbarSubsystem`, séparée des 27 slots). Proposition : Maj + clic ne transfère qu'**inventaire ↔ barre**, et on retire le conteneur du document. D'accord ?

   Réponse : Oui évidemment que de l'inventaire vers la hotbar et inversement.

   - **Entrée (panneau de contrôles)** : tu veux le supprimer au profit d'un onglet. Cet onglet est le 4b. Proposition : le supprimer **au 4b** (avant, le joueur n'aurait plus aucun rappel des touches). Ou tu préfères le supprimer dès l'item 9 ?

   Réponse : On peut le supprimer dès l'item 9.


## 10. Risques

- **Hot spots** : `Lvl_Principal.umap` (cabane, télécommande) ne doit pas être touché ; `Default*.ini` (Enhanced Input, éventuel réglage User Settings) et `*.Build.cs` (module `EnhancedInput` déjà là ; `SlateCore` si les widgets lisent des `FPointerEvent`) sont à sérialiser.
- **Assets** : la refonte touche `IMC_Default`, `IMC_MouseLook`, les `IA_*`, `BP_FirstPersonCharacter`, le BP du PlayerController et `WBP_InventoryScreen` : **une seule branche à la fois**, pas d'item 19 (refonte visuelle des menus) en parallèle sur les mêmes `.uasset`.
- **Régression de mécaniques** (à tester en PIE par toi avant fusion) : déplacement, saisir/lancer, interaction E, sorts, molette de la barre, Tab, menu de paramètres, sauvegarde/chargement (rechargement de niveau pendant qu'un contexte est empilé : la pile doit se vider proprement, sinon l'IMC d'un écran fermé reste actif).

## 11. Décisions finales (base de la spec, fin de session du 2026-12-08)

**Découpage** (suffixes comme dans `TODO.md`) : **9a** puis **9b**, puis 4b (remappage). L'ancien « 9c » (manipulation Minecraft de l'inventaire) est **fusionné dans le 9a** à la demande de Timéo. Règle de `CLAUDE.md` section 10 : une spec fait ≤ 100 lignes, sinon on découpe. Si la spec du 9a dépasse, la coupe se fait entre « système de contextes + écrans + Échap » et « manipulation de l'inventaire », sans rediscuter.

**9a : contenu**
- Système de contextes (section 2.1) : fiches `UInputContextDefinition`, gestionnaire de pile, branchement sur `FUIWidgetEntry`. Contextes livrés : `Gameplay`, `InventoryScreen`, `InventoryTab`, `ServantsTab`, `Settings`. Critère d'extensibilité (section 4).
- Échap ouvre le menu des paramètres depuis le gameplay et ferme l'écran ouvert ; **fin de la touche O**. Un écran ne s'ouvre que si aucun autre écran n'est ouvert (un objet saisi ne compte pas, il reste tenu).
- **Fin du panneau de contrôles (Entrée)**, dès le 9a. Pas de remplaçant avant le 4b.
- Touches 1 à 9 en gameplay (emplacement actif de la barre) ; en inventaire, 1 à 9 échangent le slot survolé avec la barre.
- Manipulation de l'inventaire : voir « pile au curseur » ci-dessous, A / Ctrl + A (jeter), Maj + clic (transfert **inventaire ↔ barre seulement**, pas de conteneur dans le jeu).
- **Ne change pas** : E (reste « interagir »), Tab (reste l'inventaire), clic gauche, clic droit en gameplay, L. **[Remplacé par le 9b]** : valable pour le 9a seulement, tout cela change au 9b (ci-dessous).

**Pile au curseur (inventaire, Minecraft)**, en plus du glisser-déposer de l'item 8 (clic gauche : toute la pile, déplacer / fusionner / échanger au dépôt) :
- Clic droit sur une pile : prend la **moitié arrondie au supérieur** dans une pile au curseur (sans maintenir).
- Clic droit sur un slot (vide ou même type) : y dépose **1** par clic. Clic droit hors de l'inventaire : **jette 1** par clic.
- Clic gauche sur un slot avec la pile au curseur : fusion si même type, le reste demeure au curseur.
- **Fermeture de l'écran : la pile au curseur retourne à son slot d'origine** (Timéo).
- À définir dans la spec : touches 1 à 9, A, Ctrl + A pendant qu'on porte une pile (proposition : ignorées). La pile au curseur n'est jamais sauvegardée : un écran ne s'ouvre que depuis le gameplay, donc aucune sauvegarde ne peut avoir lieu écran ouvert.
- Clics et Maj + clic : lus par les widgets, **non remappables**. Clavier (E, Tab, 1 à 9, A) : Input Actions, remappables au 4b (livré) ; Échap n'est pas remappable.

**Drops jetés depuis l'inventaire** (Timéo : un petit bump dans la direction du regard ; il proposait de les mémoriser et de les faire apparaître au retour en gameplay) : **recommandation de Claude, retenue par défaut** : faire apparaître le drop **immédiatement**, devant le joueur (pas sous ses pieds), avec l'impulsion dirigée selon `GetActorEyesViewPoint()`, plutôt que de le mettre en file d'attente.
- Raisons : (1) une file d'attente fait disparaître l'objet à la fois de l'inventaire et du monde pendant l'écran, et exige de la sérialiser ou de la perdre si le niveau se recharge ; un drop spawné est déjà couvert par le participant de sauvegarde de `AResourceDrop`. (2) `AResourceDrop` a déjà une impulsion de spawn (`AddImpulse(DropVector…)`) et un `PickupDelay` par timer : les timers s'arrêtent en pause, donc le délai de ramassage ne court qu'après le retour au gameplay, le joueur ne reprend pas l'objet pendant l'écran.
- **Test PIE de l'item 9a par Timéo le 2026-12-09** (*« Tout fonctionne à merveille. Je suis très content. »*) : jugement global, le scénario « impulsion appliquée pendant la pause » n'a pas été isolé ni détaillé. Le jet immédiat est donc retenu et le repli par file d'attente n'est pas implémenté ; il redeviendrait utile si un jet semblait ne pas partir à la reprise. Précisions tranchées : le drop jeté ne reçoit pas le saut aléatoire de `BeginPlay`, seulement l'impulsion le long du regard (Timéo : « Je veux un pop comme quand on casse une pierre ou un arbre mais seulement dans la direction où regarde le joueur, pas aléatoirement autour de lui. ») ; face à un mur, aucune détection, le drop tombe dans le mur (Timéo : « Face à un mur je propose que l'objet tombe juste dans le mur, à la limite je le ferai rebondir plus tard pour du game feeling mais c'est tout. »).

**9b : contenu** (objets équipables, après le 9a)
- **E ouvre / ferme l'inventaire** (Échap ferme aussi) ; E « interagir » **supprimé**. **Tab ouvre l'écran directement sur l'onglet Serviteurs** (remappable ensuite). Entrée déjà supprimée au 9a.
- **Clic gauche** : action contextuelle selon la cible visée (champ prêt = récolter, vide = attaquer ; arbitrée par le Character).
- **Clic droit** : utilise l'objet actif de la barre, **spécifique à chaque objet**, ou ne fait rien (bois, pierre : rien). Graines : planter sur un champ. Necrospore : poser un serviteur en visant le sol (comme L). Potion : la boire en ne visant rien d'interactif. Télécommande : l'avoir en main puis clic droit ouvre l'inventaire (utile loin de la base). **L est supprimé.**
- **Chaudron et grab débranchés** (Timéo accepte qu'ils soient inutilisables jusqu'à leurs features : menu du chaudron au clic droit sur lui à mains vides ou objet sans usage ; grab = sort du bâton, items 10 à 12). **Le code et les Input Actions sont conservés** (pas de suppression), sans touche par défaut : à lister dans la dette de `docs/DETTE_TECHNIQUE.md` pour la boucle principale (potions) et le test du 3C.
- ~~Le contexte « objet équipé » est poussé selon l'emplacement actif de la barre ; la roue des sorts (item 10) s'ajoutera comme contexte sans toucher au gestionnaire (clic droit maintenu ouvre la roue, relâcher valide, clic gauche lance).~~ **[Remplacé par le 9b]** par les décisions ci-dessous.

**9b : décisions prises en cours de branche (2026-12-10)**
- **Contexte « objet équipé » : abandonné**, pas reporté à une date. Timéo : « Je ne vois pas l'utilité d'un jeu de touches pour ça ... ». Les deux clics sont des Input Actions fixes de `IMC_Gameplay` ; le Character arbitre.
- **Roue des sorts (item 10)** : Timéo : « La roue ne s'ouvrira qu'avec le baton en main, c'est à dire que quand le joueur fera un clic droit avec le baton en main ça fera son "action" et ça ouvrira la roue des sorts. » et « en fait en réalité il doit maintenir le clic droit mais seulement avec le baton en main, parce que le relachement du clic droit servira à sélectionner le sort sur lequel il est, dans le cas où il vise un sort et pas du rien évidemment. » Conséquence : le bâton est un objet de la barre dont l'usage (clic droit maintenu) ouvre la roue, relâcher valide ; sans bâton, le clic droit garde son rôle d'objet actif.
- **Potion** : Timéo : « Alors une potion servira pour créer une necrospore ou tout autre potion plus tard dans le jeu oui. Maintenant je propose de laisser comme on a fait pour cette session mais de faire une vraie passe dessus vers la fin de l'implémentation du gameplay. Le joueur peut se soigner n'importe quand. Le noyau est le coeur du joueur, c'est juste pour que ce soit plus simple à comprendre que je dis ça. » (« noyau » = « cœur du joueur » ; la passe potion est dans `docs/DETTE_TECHNIQUE.md`.)
- **Récolte et boisson** : le clic gauche récolte un champ à pleine maturité, rien sur une pousse ; toute action du clic gauche (attaque, récolte) interrompt la boisson ; déplacement interdit pendant la boisson ; pas d'interruption par les dégâts (futur cœur).

**Hors périmètre** : l'onglet « Contrôles » et le remappage joueur (4b), la disposition QWERTY (4b, après vérification dans le code moteur), la vue de gestion (13), la roue des sorts (10), le glisser-déposer du menu des serviteurs (dette de l'item 8).

**À reporter dans `TODO.md` / `README.md` à la fin des branches** (par `consistency-keeper`) : la table des contrôles change (O, Entrée, E, Tab, L, clic droit), l'item 9 devient 9a + 9b, le 4b garde le remappage. **Fait** : 9a (2026-12-09) et 9b (2026-12-10) reportés dans `README.md` (table des contrôles), `documentation-technique.md` (sections 15 et 18) et `TODO.md` (9b retiré de la file, contraintes pour le 4b et l'item 10). **Fait aussi** : 4b (2026-12-10) reporté dans `README.md` (onglet Contrôles), `documentation-technique.md` (section 19) et `TODO.md` (4b retiré de la file).

## 12. Item 4b : remappage des touches (brief de Timéo, 2026-12-10)

Brief de Timéo, tel quel :
- « quand le joueur met deux fois la même touche et que ça coincide, dans le sens ou c'est dans le même contexte, ça met un petit attention. »
- « un bouton sauvegarder en haut à droite de la nouvelle section de remapping, qu'on verra tout le temps qui permet d'actualiser les touches. »
- « au niveau de l'ui, j'aimerais donc un truc à la minecraft avec les différents contextes et touche des contextes. »
- Maquette demandée en plus de la spec du `game-designer` : artefact « Spooky Spores — Maquette onglet Contrôles » (https://claude.ai/artifact/6w9gBuKyNpAfd95mAgWCoT). **La maquette est la proposition de Claude, pas une décision** : elle attend le retour de Timéo.

Rappels déjà décidés (sections 3, 6.2, 9 et `TODO.md` item 4b) : conflit = deux actions du **même** contexte (le même binding dans deux contextes est autorisé, c'est le but du système) ; clics et Maj + clic de l'UI non remappables ; pas de « position physique » des touches (bouton « Disposition QWERTY (WASD) » prévu) ; onglet « Contrôles » à côté de « Sauvegardes » dans les paramètres.

### 12.1 [Proposition] Ce que montre la maquette

- **Une section par contexte** (Exploration, Inventaire, Réservé), comme les catégories de l'écran de touches de Minecraft : une ligne = une action, un bouton-touche, un bouton « par défaut » par ligne.
- **Clic sur la touche** → « > Appuie sur une touche < » ; **Échap annule** la capture.
- **Conflit** : la touche passe en ambre et une ligne « Conflit : même touche que… » apparaît sous les **deux** actions concernées. Ambre plutôt que rouge (lisibilité sans dépendre de la teinte). Non bloquant, comme demandé. **[Remplacé au 4b]** : bloquant pour deux actions du même IMC (voir 12.4).
- **Bouton « Sauvegarder » fixe en haut à droite**, hors de la zone qui défile ; à côté, un compteur (« 1 modification non sauvegardée · 2 en conflit »). Les touches modifiées mais non sauvegardées ont une bordure violette.
- **Pied de page** : « Tout réinitialiser », « Disposition QWERTY (WASD) ».
- **Lignes liées, non éditables** (grisées, cadenas) : « Jeter toute la pile » (= Ctrl + la touche de « Jeter 1 objet »), « Fermer l'écran » (reprend les touches d'ouverture, cf. `TODO.md` 4b). Section **Réservé** : Échap, clics de l'UI, console `²` **[Non livrée]** : l'onglet n'a que deux sections (Exploration, Inventaire), cf. 12.2b point 5 ; `²` et Échap sont seulement refusés à la capture.
- **Les chiffres 1 à 9** sont une rangée de 9 cases par contexte (un chiffre = deux touches physiques AZERTY liées, remappées ensemble).

### 12.2 [Question] Points que Claude ne peut pas trancher seul

> **[Tranché]** Tous les points ci-dessous le sont : réponses de Timéo en 12.2b, décision finale sur le conflit en 12.4. Conservés pour l'historique.

1. **Alerte de conflit : l'action perdante.** Deux actions sur la même touche dans le même IMC : la première prend l'input, l'autre ne se déclenche plus (consommation d'input). Alerte non bloquante = le joueur peut **sauvegarder un état où une action est morte**. Proposition : autoriser, comme tu l'as demandé, mais le message le dit explicitement (« l'une des deux actions sera ignorée »). OK, ou on bloque la sauvegarde tant qu'il reste un conflit ?
2. **Sauvegarder = appliquer.** Proposition : les changements restent en attente dans le menu, et ne s'appliquent au jeu qu'au clic sur « Sauvegarder ». Que devient une modification non sauvegardée quand on ferme le menu (Échap) ? Proposition : elle est **abandonnée**, et le compteur reste visible tant que le menu est ouvert. Ça te va, ou il faut une confirmation « quitter sans sauvegarder ? »
3. **Périmètre des touches remappables.** `TODO.md` liste `IA_PrimaryAction`, `IA_UseActiveItem`, `IA_OpenInventory`, `IA_OpenServants`, la barre et A. Le bouton QWERTY n'a de sens que si **déplacement, saut, course** le sont aussi : la maquette les inclut. D'accord ?
4. **Ctrl + A** : la maquette fige Ctrl et lie la touche à « Jeter 1 objet » (le moteur lie déjà les deux mappings dans le même IMC, cf. `CLAUDE.md` section 8). L'alternative (touche de chord libre) double les cas de conflit pour peu de valeur. D'accord ?
5. **Touches refusées** : `²` (console, `CLAUDE.md` section 6) ; Échap annule la capture. À valider : les boutons de souris sont-ils assignables à « Action principale » et « Utiliser l'objet » (oui, c'est leur défaut) mais pas ailleurs ?

### 12.2b Réponses de Timéo (2026-12-10) : décisions

1. Conflit : « J'aurais tendance à ne pas accepter la sauvegarde maintenant si ça ne crée aucun bug ou problème, c'est ok d'avoir juste un warning. » → **warning seul, la sauvegarde reste possible** ; la spec vérifie dans le moteur ce qui se passe réellement (action ignorée ou non) et le dit dans le message. **[Remplacé au 4b, voir 12.4]** : même IMC = sauvegarde refusée.
2. « Oui il faut faire en sorte que ça ne ferme pas le menu. » (Échap pendant la capture.)
3. « Oui on les abandonne si il ferme le menu sans sauvegarder. »
4. Persistance : « Pas de soucis. » (la spec tranche l'API ou le fichier texte).
5. « toutes les touches que le joueur va utiliser pour jouer et qui sont dans les input mapping context, doivent être remappables, évidemment dans ton artefact tu as mis des touches unreal mais on les ajoute pas hein, que ce qu'il y a dans les input mapping context. » → la liste vient **des IMC réels**, rien d'ajouté. La maquette a perdu la ligne « Console » et « Clics de l'UI » ; `²` reste seulement une touche **refusée** à la capture. **[Tranché au 4b, voir 12.4]** : Échap (`IA_Escape`, `IMC_Common`) est dans un IMC mais sert d'annulation de capture et de sortie du menu ; un joueur qui le remappe mal ne sait plus fermer le menu. **Non remappable**, pas de ligne verrouillée (aucune ligne). Idem le regard (`IA_Look`, axe, pas une touche) et la molette.
6. Ctrl + A : « Oui je suis d'accord. » (Ctrl figé, touche liée à « Jeter 1 objet »).

Maquette : « je valide complémentent l'artefact que tu m'as proposé » (avec la correction du point 5).

### 12.3 [Proposition] Pièges techniques à traiter dans la spec

- **Échap pendant la capture** : `IA_Escape` (`IMC_Common`, hors pile) ferme aujourd'hui le menu des paramètres. Pendant une capture il doit **annuler la capture et rien d'autre**. Le contexte `RebindCapture` déclaré en section 7 (bloque tout, Échap annule) est le candidat ; à vérifier qu'il masque bien `IMC_Common`, qui n'est pas géré par la pile. **[Tranché au 4b]** : `RebindCapture` abandonné (aucun contexte de capture) ; garde `IsEscapeGuardActive` du sous-système consultée par `HandleEscapeInput`.
- **Le clic qui lance la capture** ne doit pas être capturé comme la nouvelle touche d'une action sur clic.
- **Persistance** : `UEnhancedInputUserSettings` (Player Mappable Keys) écrit son propre `USaveGame`. Or `LoadGameFromSlot` sur un `USaveGame` corrompu fait asserter le moteur (`CLAUDE.md` section 8) et les bindings sont modifiables à la main : à trancher dans la spec après lecture du code 5.8.3 (API utilisée, ou fichier texte `Id=Valeur` comme les réglages), chargement traité comme une **frontière de confiance** (valeur invalide = refus, retour au défaut). **[Tranché au 4b]** : fichier texte `Saved/Settings/KeyBindings.txt`, pas de `UEnhancedInputUserSettings`.
- Un rechargement de niveau pendant la capture : la capture doit s'annuler proprement.

### 12.4 Décisions finales du 4b (2026-12-10)

Livré : `documentation-technique.md` section 19. Décisions de Timéo en fin de branche :
- Conflit : « pour des imc identiques, on ne puisse pas sauvegarder, par contre sur des imc différents juste un warning. » (remplace la réponse 1 de 12.2b).
- Périmètre : « toutes les touches que le joueur va utiliser pour jouer et qui sont dans les input mapping context, doivent être remappables ». Non remappables : Échap, molette, regard (« Non on ne remappe pas effectivement. »), manette (« si un jour je veux adapter le jeu pour manette pourquoi pas mais là non c'est pas le but. »).
- Flèches : « Les flêches devraient être complétement supprimés, je ne veux pas qu'elles aient une incidence sur le déplacement. » (retirées de `IMC_Gameplay`, ainsi que le stick de `IA_Move` et le regard manette de `IA_Look` ; `IA_Jump` garde son mapping manette).
- Souris : touches latérales captables, jamais par défaut ; `bAllowMouse` vrai pour la section Exploration, faux pour Inventaire (choix technique).
- Échap pendant la capture ne ferme pas le menu ; modifications non sauvegardées abandonnées à la fermeture du menu ; touches refusées : Échap, `Tilde` (`²`), manette, tactile, axes.
