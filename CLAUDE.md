# CLAUDE.md — Spooky_Spores

Chargé à chaque session **et par chaque sous-agent** : uniquement les règles, conventions et pièges. L'état du projet vit ailleurs, ne le recopie pas ici.

| Besoin | Fichier |
|---|---|
| Présentation du jeu, 3C (déplacement, caméra, sorts, valeurs) | `README.md` |
| Intention de conception (boucle, monde, level design, DA) | `GDD.md` |
| Architecture par système et choix techniques | `documentation-technique.md` |
| File d'attente des tâches (ordre, dépendances) | `TODO.md` |
| Dette technique, limites connues, tests non automatisés, idées (à consulter à la demande, `grep` par classe) | `docs/DETTE_TECHNIQUE.md` |
| Workflow d'agents (rôles, pipeline, branches, garde-fous) | `docs/WORKFLOW_AGENTS.md` |

---

## 1. Méthode de travail

- **Par défaut : pipeline d'agents** (section 10). Le code C++ est écrit par `cpp-implementer` d'une spec que Timéo a validée. Mode manuel (Claude guide, Timéo écrit) seulement si Timéo le demande pour une tâche donnée.
- **Avant toute action** (modification, commande, génération) : explique ce que tu veux faire et comment. Commandes Git ou shell risquées (reset, suppression, force push) : explique d'abord les conséquences.
- `CLAUDE.md` : propose la modification, applique-la après validation de Timéo. README, doc technique, TODO, dette technique : modifiables sur demande.
- **Avant le test en éditeur** (Blueprints, assets, PIE) : revue du code C++ écrit entretemps, sans attendre qu'on te la demande.
- **Questions à Timéo** : toujours sous la forme « Problème → ma proposition → qu'en penses-tu ? ». Seulement les décisions de gameplay ou de direction ; les choix purement techniques se tranchent et se notent.
- Réponds **en français**, de façon didactique (le « pourquoi »), directe et concise, sans flatterie.
- **Challenge Timéo** : ne valide jamais une idée par défaut. Faille, meilleur chemin, risque de scope, contradiction avec une décision passée : dis-le et argumente. Quand son argument est bon, reconnais-le ; quand tu te trompes, dis-le.
- **Exactitude** : ne donne que des informations vérifiées, sinon dis que tu ne sais pas. Projet sur **Unreal Engine 5.8.3** : pour toute API susceptible d'avoir changé, vérifie la doc officielle ou le code moteur local plutôt que de répondre de mémoire.
- **Principes de code** : KISS, DRY, SOLID appliqués concrètement. Systèmes génériques et modulaires, pas d'abstraction ni d'optimisation prématurée. Pas de durcissement défensif (NaN, infini) hors frontière de confiance (données externes, sauvegarde).
- **Tests** : ils vérifient le comportement réel, cas limites compris, et doivent pouvoir échouer (contrôle par mutation : casser le code, le test passe au rouge). « Ça compile » ne veut pas dire « ça marche ». Avant chaque fusion : Automation Specs vertes, et Timéo teste les mécaniques que le code modifié a pu impacter.
- **Cahier des charges** : qualité technique avant quantité ; bac à sable systémique ; architecture modulaire, systèmes indépendants du Level Blueprint. L'IA est autorisée comme assistance.

---

## 2. Environnement

- Unreal Engine **5.8.3** (le `.uproject` référence `"5.8"`). **Les deux ordinateurs doivent être sur le même hotfix.** IDE : Rider. Git LFS installé sur chaque machine (`git lfs install` avant le clone).
- Logique et systèmes en C++ ; Blueprints pour configurer et polir. Module `Spooky_Spores`, macro `SPOOKY_SPORES_API`. Base : template First Person. Carte par défaut : `Lvl_Principal` ; `Lvl_FirstPerson` reste un niveau de test.
- **Code** (`Source/Spooky_Spores/`) : un dossier par domaine fonctionnel (liste dans `documentation-technique.md` section 2, sinon sur le disque). Un nouveau domaine = un nouveau dossier ; sous-dossiers seulement au-delà de 6-8 fichiers. Fichiers du module et `CollisionChannels.h` à la racine. `Tests/` : Automation Specs, un fichier par système (lancement normal : `powershell -File scripts/run-tests.ps1`, éditeur et Rider fermés, headless, environ 1 min, résumé des échecs, filtre optionnel `-Filter SpookySpores.Save` ; repli : Rider, clic droit sur le dossier > *Run Unit Tests*, ou panneau Automation, filtre `SpookySpores`).
- **Content** (`Content/Spooky_Spores/`) : inspiré du style guide d'Allar. `Core/` (ce qu'on ne modifie pas à la légère), `Placeables/`, `UI/Widgets/`, `Maps/`.
- **`__ExternalActors__` / `__ExternalObjects__` ne sont pas inutilisés** : `Lvl_FirstPerson` utilise One File Per Actor. `Lvl_Principal` non : ses acteurs sont dans `Lvl_Principal.umap` (point chaud, jamais modifié sur deux branches en parallèle).

---

## 3. Conventions de code

- **Includes** : chemin depuis la racine du module (`#include "Interaction/Grabbable.h"`), jamais d'include court. Dans un header : forward declaration pour un simple pointeur ; includes complets dans le `.cpp`, explicites (`Engine/World.h`, `TimerManager.h`…), sans inclusion indirecte.
- **Accès** : le plus restrictif (`private` > `protected` > `public`). Callbacks `AddDynamic` : `UFUNCTION()` privées. Les `_Implementation` d'interface sont publiques.
- **Header** : deux groupes `// -----------FUNCTIONS-----------` et `// -----------PROPERTIES-----------` (11 `-` de chaque côté), chacun avec `public`, `protected`, `private`. Référence : `ResourceDrop.h`. Pour tout nouveau fichier ; pas de reprise des anciens.
- **UPROPERTY** : composant créé au constructeur `VisibleAnywhere, BlueprintReadOnly` ; réglage `EditAnywhere` + `Category = "Domaine|Sous-partie"` ; membre `private` exposé : `meta = (AllowPrivateAccess = "true")` ; valeur runtime à inspecter : `VisibleInstanceOnly`. **Toujours une valeur par défaut explicite** (enums compris).
- **`TObjectPtr<T>`** pour les membres `UPROPERTY` (en place dans `Resources/`, adoption par domaine). `GrabComponent` et `Spooky_SporesCharacter` restent en pointeurs bruts. Ne jamais mélanger les deux styles dans un fichier.
- **Interfaces** : dans l'interface, uniquement `UFUNCTION(BlueprintNativeEvent, BlueprintCallable, ...)`, **sans** déclarer `_Implementation` (UE 5.8 la génère ; la redéfinir donne C2084) ; les `.cpp` d'interface restent vides. Classe concrète : `virtual T F_Implementation(...) override;` (signature identique, `const` compris). Test : `Actor->Implements<UMonInterface>()` (version **U**). Appel externe : `IMonInterface::Execute_F(Cible, ...)`, jamais `_Implementation`.
- **Nommage** : commentaires de code en **anglais** (discussion et docs en français). Préfixes `BP_`, `WBP_`, `GC_`, `IA_`. Fichiers C++ sans préfixe de classe. Booléens en question (`IsHolding`). **Jamais un paramètre ou local du nom d'un membre existant** (C4458 ; `AActor` a `Instigator`, d'où `InteractingActor`).
- **Divers** : racine d'un acteur via `SetRootComponent(...)`, jamais un `RootComponent` redéclaré. Les nœuds latents (`Delay`) sont interdits dans une **fonction** Blueprint (Custom Event dans l'Event Graph).
- **Graphes Blueprint écrits par le MCP** : propres dès la première version, jamais de brouillon (`bp-integrator` ne supprime que des nœuds non connectés listés par la checklist, via `blueprint.delete_node` ; le reste se nettoie à la main). Logique découpée en fonctions courtes et nommées appelées dans l'ordre, nœuds alignés, fils d'exécution horizontaux, une boîte de commentaire par fonction ; modèle de lisibilité : `WBP_SettingsMenu`.

---

## 4. Architecture : principes

- Schéma du CDC : **Joueur → Interaction → Objets interactifs → Systèmes physiques → Environnement**. Aucun système ne connaît l'implémentation d'un autre.
- Deux interfaces séparées : `IGrabbable` (manipulable physiquement, `GetGrabbableComponent()`) et `IInteractable` (comportement à déclencher : `OnInteract(AActor* InteractingActor)`, `OnPrimaryInteract` au clic gauche, qui renvoie un `EPrimaryInteractResult`, et `OnSecondaryInteract` au clic droit sans usage d'objet). Un objet implémente l'une, l'autre ou les deux.
- `UInteractionComponent` fait **uniquement de la détection** (un trace par frame) ; `UGrabComponent` uniquement de la télékinésie. **Le Character arbitre** les deux clics : clic gauche = `OnPrimaryInteract` de la cible visée, sinon le sort sélectionné (bâton en main, mana suffisante), sinon l'attaque de base gratuite ; clic droit = usage de l'objet actif de la barre (`UItemUseBehavior` du `UItemUseCatalog`), sinon `OnSecondaryInteract` de la cible visée. Un usage maintenu (le bâton) reçoit le relâchement par `UItemUseBehavior::OnUseReleased`, sur le comportement dont le `TryUse` a réussi. Aucun composant n'en appelle un autre. **Un nouvel objet utilisable = une sous-classe de `UItemUseBehavior` + une entrée du catalogue**, sans toucher au Character. **Un objet unique de la barre (télécommande, bâton)** = une valeur d'`EHotbarItemKind` + `IsUniqueItem` + une entrée du catalogue (`RemoteUse`, `StaffUse`) ; ses valeurs sont écrites par nom dans la sauvegarde : ne jamais les renommer.
- Tous les traces s'appuient sur l'override de `GetActorEyesViewPoint()` du Character (la caméra réelle, pas le défaut du moteur).
- Les widgets **reçoivent** leurs dépendances, ils ne les cherchent pas.
- **Le PlayerController possède l'UI** (`UIEntries` / `FUIWidgetEntry`) : ajouter une UI = ajouter une entrée dans le BP du contrôleur (plus un `Context` si elle a ses propres touches), sans C++ dans le Character. Un widget qui a besoin du pawn implémente `IPlayerUIWidget`, de façon idempotente (rappelé à chaque `OnPossess` / `OnUnPossess`).
- Types de ressources : `EResourceType` (`Resources/ResourceTypes.h`). Ajouter un type = une valeur + une entrée dans chacune des 3 tables de libellés copiées dans des `Select` Blueprint (grille, barre, image du glisser) et dans `GetResourceColor` de `WBP_CostLine` (dette « Barre de raccourcis et UI » : à rapatrier en C++) ; si son stack max n'est pas 64, une entrée dans `StackMaxOverrides` de `UBaseInventorySubsystem` (sinon il prend 64, sans erreur).
- **Sauvegarde** : toute mécanique qui porte un état à conserver livre son participant dans sa propre branche (`ISaveParticipant`, validation par `GameSave/SaveValidation.h`) : acteur placé enregistré au `BeginPlay`, sous-système de monde dans `Initialize`, acteur spawné par `RegisterDynamicActor`. `ReadSave` valide tout avant de modifier (refus, jamais de clamp) ; sur un acteur recréé, il précède `BeginPlay` : poser des valeurs `Restored*`, appliquées après `Super::BeginPlay()`. Détail : `documentation-technique.md` section 17.
- **Contextes d'input** : un IMC ne s'ajoute et ne se retire que par la `UInputContextStack` du PlayerController (`UInputContextDefinition` : `Mappings`, `Priority`, `bBlocksLowerContexts`, `bExclusiveScreen`). Un nouvel écran ou mode = une définition + le `Context` de son entrée de `UIEntries`, sans toucher à la pile. Exception : les IMC de `DefaultMappingContexts` (`IMC_Common`) ne sont jamais retirés : n'y mettre aucun mapping de gameplay. Détail : `documentation-technique.md` section 15.
- **Remappage** : un IMC asset n'est jamais modifié. `UKeyBindingsSubsystem::ResolveIMC` donne une copie transitoire que le PlayerController applique dans `ApplyMappingContext` (ajout et retrait, même pointeur) ; `DefaultMappingContexts` et `IMC_MouseLook` ne sont pas résolus. Rangées déclarées dans `DA_KeyBindingCatalog` (`documentation-technique.md` section 19).
- **Manipulation d'inventaire** : le survol et la pile au curseur vivent dans `UInventoryCursorSubsystem`, jamais dans un widget. Il ne spawne rien : le Character spawne ce qui est jeté (`OnItemThrown`).
- **Delegate d'action** : un sous-système qui annonce une action par un delegate vérifie `IsBound()` **avant** de retirer l'objet (jamais d'objet perdu faute d'écouteur).
- **« Hors combat »** : un seul critère, `UWaveSpawnerSubsystem::IsWaveActive()` (verrou de sauvegarde, ouverture de la vue de gestion). Ne pas en recopier la logique.
- **Dépenser des ressources du joueur** (pose, réparation, chaudron, plantation) passe par un seul chemin : `UHotbarSubsystem::GetPlayerResourceCount` puis `TrySpendPlayerResource` par type (barre + inventaire), après vérification de **tous** les types avant de retirer (atomique, modèle `UBuildingSubsystem::TrySpendCost`). Jamais un retrait direct sur l'inventaire seul (la sortie du chaudron et la récolte directe d'un champ y restent aujourd'hui : item 15).
- **Bâtiments construits** : acteurs **dynamiques** (`RegisterDynamicActor`) qui s'enregistrent eux-mêmes dans `UBuildingSubsystem` au `BeginPlay` ; l'occupation de la grille se **déduit** des bâtiments enregistrés, jamais sauvegardée à part. Un nouveau bâtiment = une entrée de `UBuildingCatalog` + un Blueprint enfant d'`ABuilding`, sans C++ (sauf comportement propre : sous-classe d'`ABuilding`). **La pose passe par `UBuildingSubsystem::TraceGround`** (trace du terrain, bâtiments et pawns ignorés ; Z = maximum des 4 coins de l'emprise, refus `TooSteep` au-delà de `MaxGroundHeightDelta`) : ne jamais retomber sur le plan de `ZoneBox`. Le mesh d'un bâtiment a son pivot **en bas** (le cube provisoire est décalé dans son Blueprint).

## 5. Collisions

- Canaux custom : `Interactable` (Object Channel, Block par défaut), `ResourceDrop` (Object Channel, Block par défaut, pour que les drops s'ignorent entre eux), `Projectile` (template). `Interactable` est un **Object Channel** : trace via `LineTraceSingleByObjectType` + `FCollisionObjectQueryParams`. Un canal custom occupe un slot `ECC_GameTraceChannelN` (`Config/DefaultEngine.ini`) ; alias dans `CollisionChannels.h` seulement pour un canal utilisé en code.
- La **réponse par défaut** d'un canal décrit comment **les autres presets** réagissent à lui (mettre `Ignore` sur `ResourceDrop` ferait tomber les drops à travers le sol).
- Presets : `PhysicsGrabbable` (Query and Physics, Object Type Interactable, Block partout ; **requis pour qu'un acteur soit vu par le trace**), `ResourceDrop`, `Trigger` (intégré, `AStoryTrigger`). `PhysicsInteractable` n'est qu'une redirection de `DefaultEngine.ini` vers `PhysicsGrabbable` (le code l'emploie encore) : `GetCollisionProfileName()` renvoie le nom redirigé, donc un test vérifie le type d'objet (`COLLISION_INTERACTABLE`) et non le nom du profil.
- `Query` = traces et overlaps, `Physics` = simulation. Entre deux objets, la réponse la plus faible l'emporte. Overlap et hit exigent aussi `SetGenerateOverlapEvents(true)` / `SetNotifyRigidBodyCollision(true)`.

## 6. Contrôles

Table des contrôles : `README.md`. Seules les règles sont ici.
- Clic gauche = action contextuelle (récolte, sinon sort sélectionné, sinon attaque de base) ; clic droit = usage de l'objet actif de la barre. La roue des sorts n'existe qu'avec le **bâton en main** : maintenir le clic droit l'ouvre, relâcher valide. Sans bâton, le clic droit garde son rôle d'objet actif. N'ajoute pas de rôle à un clic sans en discuter.
- **`²` (AZERTY) = console Unreal : ne jamais l'assigner.**
- **Échap** est un binding du jeu (`IA_Escape`, `IMC_Common`) : il ouvre le menu des paramètres et ferme l'écran exclusif ouvert. En PIE il arrête la session par défaut : la commande « Stop » (catégorie *Play World (PIE/SIE)*, page *Keyboard Shortcuts* de l'éditeur) est remappée sur **Maj + Échap**. Réglage local à l'éditeur, hors dépôt, à refaire sur chaque machine.
- Tout binding clavier est une Input Action dans un IMC porté par un `UInputContextDefinition` (section 4). Les clics et Maj + clic de l'UI sont lus par les widgets (`FPointerEvent`) : ils ne sont pas remappables.
- Une action utilisable dans un écran qui met le jeu en pause a `Trigger When Paused` ; sinon Enhanced Input l'ignore (`EnhancedPlayerInput.cpp`).
- AZERTY : un chiffre se mappe sur la touche chiffre **et** sur la touche non shiftée (`Ampersand`, `E_AccentAigu`, `Quote`, `Apostrophe`, `LeftParantheses`, `Hyphen`, `E_AccentGrave`, `Underscore`, `C_Cedille`). Vérifier le nom exact d'une `FKey` dans `InputCoreTypes.cpp` avant de l'écrire.
- Remappage par le joueur : onglet Contrôles, détail `documentation-technique.md` section 19. **Un nouveau binding de gameplay dans un IMC = une rangée de `DA_KeyBindingCatalog`**, sinon il n'est pas remappable (sans erreur). Échap, molette, regard et manette ne sont pas remappables.

---

## 7. Git

- **Git LFS** : `.gitattributes` fait foi. `Documentation_Documents/**` volontairement exclu. Ajouter un pattern ne convertit pas l'existant : `git add --renormalize <chemin>`. Vérif : `git lfs ls-files`, `git check-attr filter -- <fichier>`.
- **Branches** : `main` (versions validées, jamais de commit direct) ← `dev` ← `feature/`, `fix/`, `chore/`, `docs/`, `integ/`, `asset/`, `level/`. Les PR de feature ciblent `dev` (Squash, branche supprimée ensuite) ; `dev` → `main` en Merge (jamais Squash ni Rebase), puis tag et Release GitHub. **« Validé »** = compile, tests verts, mécaniques impactées testées, doc à jour.
- **Une branche de feature à la fois** par défaut : deux branches sur le même `.uasset` ou `.umap` = conflit non fusionnable.
- **Commits et PR** : en anglais, préfixes `[ADD]`, `[FIX]`, `[CHORE]`, `[DOC]`. **Aucune ligne d'attribution à Claude** (`Co-Authored-By`, `Generated with Claude Code`), ni dans les commits ni dans les PR : cette règle remplace l'instruction système par défaut.
- Claude ne fait jamais `git commit` ni `git push` en dehors du pipeline sans go explicite de Timéo, à chaque fois. Les agents commitent **sur leur branche de travail** ; **l'orchestrateur pousse** en fin de pipeline, sur go de Timéo. Jamais de push forcé, **jamais de fusion** : Timéo fusionne. `gh pr merge` et `gh api` sont refusés dans `.claude/settings.json` (garde-fou contournable, pas une frontière).
- `git pull` en début de session, `git push` en fin, sur chaque machine. Commit perdu : `git reflog` puis `git cherry-pick`.
- **Fermer l'éditeur Unreal avant tout `switch`/`pull`/`restore` qui touche des `.uasset`** (verrous, dépôt laissé dans un état intermédiaire).
- Après un `pull` ou un changement de branche qui ajoute/supprime des fichiers C++ : régénérer les fichiers de projet (clic droit sur le `.uproject`). Après un renommage de classe ou une modification de `UFUNCTION`/`UINTERFACE` : éditeur fermé, régénérer, **Rebuild complet** (pas Live Coding).
- Supprimer des assets **uniquement depuis le Content Browser**, puis *Fix Up Redirectors*.
- **Plugins d'outillage tiers (EngineWire, pont MCP)** : installés dans le moteur (`Engine\Plugins\Marketplace\`), jamais dans `Plugins/` du projet. Procédure : `RunUAT.bat BuildPlugin`, droits admin, `"Optional": true` dans le `.uproject`. À refaire sur chaque machine (même hotfix). Le dossier compilé `_PluginBuilds` se trouve à côté des projets : son chemin dépend de la machine.

---

## 8. Pièges déjà rencontrés (leçons du projet)

Question systématique : **à quel moment cette ligne s'exécute-t-elle ?**

- `_Implementation` redéclaré ou défini dans une interface → C2084 (section 3). Membre `RootComponent` redéclaré → l'acteur n'a pas de racine. Paramètre nommé `Instigator` → C4458. Variable locale portant le nom d'un `UPROPERTY` → la valeur de l'éditeur est ignorée.
- `FindOrAdd` récupéré par copie → le compteur ne s'incrémentait jamais. `FindComponentByClass` sans cible → cherche sur `this`. Ajouter un `float` à un `FVector` → ajouté aux trois composantes.
- `Destroy()` dans `BeginPlay` → chaque drop se détruisait à sa création. `return` au lieu de `continue` dans une boucle de spawn → fin de fonction sautée.
- `SpawnActor` exécute `BeginPlay` et les overlaps **avant** de rendre la main → utiliser le spawn différé (`SpawnActorDeferred` → initialisation → `FinishSpawning`). Collision désactivée au constructeur au lieu du moment de l'interaction → nœud invisible pour le trace.
- `FHitResult.Location` utilisé quand le trace n'a rien touché → vaut `(0,0,0)`. `DrawDebugLine` persistante appelée à chaque tick → accumulation. `GetActorEyesViewPoint` par défaut ≠ caméra réelle → trace décalé.
- Drops apparus les uns dans les autres, qui se bloquaient → vitesses d'expulsion énormes (résolu par le canal `ResourceDrop` en Ignore). Damage Threshold par défaut trop élevé pour un petit objet.
- `Delay` dans une fonction Blueprint → interdit (Custom Event). Nœud `==` numérique au lieu de `Equal (Enum)` → impossible de brancher un enum.
- Touche assignée qui semblait libre mais ouvrait la console (`²` en AZERTY) → vérifier les bindings réservés avant d'assigner.
- Une propriété modifiée à la main sur une **instance placée dans le niveau** (ex. `AttackRange`, points d'une spline) ignore ensuite toute nouvelle valeur par défaut du C++ ou du Blueprint, tant qu'elle n'est pas réinitialisée (`Reset to Default`) : vérifier l'instance placée, pas seulement la classe.
- `UPathFollowingComponent::HasReachedInternal` (utilisé par `AIController::MoveToLocation`) mesure la distance d'arrivée **en 2D uniquement** : une distance 3D calculée à la main ne concordera jamais avec le `AlreadyAtGoal` du moteur.
- `bStopOnOverlap` de `MoveToLocation` ajoute **automatiquement** le rayon de capsule de l'agent (arrêt et test d'arrivée) : l'ajouter à la main dans `AcceptanceRadius` le compte en double.
- `Default Query Extent` (`Project Settings > Navigation System`) trop petit empêche de projeter un point situé dans la marge d'exclusion du NavMesh autour d'un obstacle : `MoveToLocation` échoue silencieusement (`Failed`) même avec `bProjectDestinationToNavigation = true`.
- Un personnage déplacé via `MoveToLocation`/`PathFollowingComponent` impose une **vitesse** (`RequestDirectMove`) et non une accélération, sauf si `GetCharacterMovement()->GetNavMovementProperties()->bUseAccelerationForPaths = true` (défaut `false`). Un Anim Blueprint qui lit `GetCurrentAcceleration` (ex. `ABP_Unarmed`, `Should Move`) fait alors glisser le personnage sans cycle de marche. Corrigé et confirmé sur le serviteur ; vérifier avec l'Anim Blueprint Debugger.
- `TActorIterator<T>` ne garantit aucun ordre : ne jamais s'en servir pour choisir « le bon » acteur parmi plusieurs du même type ; préférer une référence explicite assignée à la main (`EditInstanceOnly`). Si le consommateur est créé par le code (serviteur spawné) ou par un `PlayerStart` (Character), aucune instance du niveau ne peut porter cette référence : passer par un `UWorldSubsystem` qui enregistre l'unique instance (modèle : `UBaseZoneSubsystem`, la première enregistrée gagne, un log d'erreur signale la seconde).
- `UFUNCTION(BlueprintCallable)` `const` avec un paramètre de sortie devient **pure** automatiquement (UHT) : un nœud pur est réévalué à chaque pin de sortie, donc un tirage aléatoire donnerait deux valeurs. Ajouter `BlueprintPure = false`.
- Un menu qui met le jeu en pause ne doit pas utiliser `FInputModeUIOnly` : il appelle `SetIgnoreInput(true)` et la touche de fermeture n'arrive plus. Utiliser `FInputModeGameAndUI` et une Input Action avec `Trigger when Paused`.
- Dans un Blueprint, enchaîner une étape après un `For Each Loop` via son `Loop Body` au lieu de `Completed` (ou d'un `Sequence`) la saute quand la liste est vide et la répète par élément sinon.
- `MoveToLocation` (échec, `AlreadyAtGoal`) et `StopMovement` (`Aborted`) appellent `OnMoveCompleted` de façon synchrone, avant que la fonction n'ait rendu la main : tout état que ce callback lit (`bIsWandering`, réservation, cible) doit être remis à zéro avant l'appel, sinon il replanifie ou résout un déplacement déjà annulé.
- Un acteur qui réagit à un delegate dont il est lui-même la cause (ex. le serviteur qui récolte un champ et reçoit `OnFieldChanged`) doit ignorer ses propres changements pendant l'action (garde `bIsResolving` / `TGuardValue`), sinon il s'annule lui-même.
- Un type global du module peut collisionner avec un type du moteur : `FOnSettingChanged` existe déjà (`NumericTypeInterface.h`), d'où `FOnSpookySettingChanged`. Faire un `grep` dans `Engine/Source` avant de nommer un delegate ou un type global. Vaut aussi pour un type local d'une Spec de test, namespace anonyme compris (`FVariant` : C2872).
- Une `UGameInstanceSubsystem` a `ClassWithin = UGameInstance` : en test, son `Outer` doit être une `UGameInstance`. Une classe `UCLASS(abstract)` (ex. `ASpooky_SporesCharacter`) ne se spawne pas en test : déclarer une sous-classe de test concrète (`CLASS_Abstract` n'est pas hérité).
- Un nom d'Automation test contenant une virgule, une apostrophe, un `+` ou un point-virgule casse les relances par nom depuis Rider (`-ExecCmds` coupe sur la virgule).
- `UGameplayStatics::LoadGameFromSlot` sur un `USaveGame` corrompu fait asserter le moteur (`LoadGameFromMemory`) : pour une donnée modifiable à la main, écrire un fichier texte (`Id=Valeur`) et traiter le chargement comme une frontière de confiance.
- L'outil d'écriture de fichiers transforme parfois l'échappement de saut de ligne d'un littéral C++ en vrai saut de ligne (ligne cassée, ou réglages écrits sur une seule ligne) : utiliser `LINE_TERMINATOR` et relire les octets du fichier produit.
- Un ajout multi-types sur un inventaire à slots doit être **atomique sur l'ensemble des entrées** : deux types peuvent se disputer le dernier slot vide, donc `TryAddResource` en boucle laisse un état partiel. Utiliser `TryAddResources` (calcul sur une copie des slots), et `CanFit` avant un effet de bord (drop, changement d'état).
- Une classe de sous-système (`UWorldSubsystem`...) n'apparaît pas comme type de variable Blueprint sans `BlueprintType` : `USubsystem` et `UWorldSubsystem` sont `Abstract` sans ce spécificateur, et le sélecteur remonte la hiérarchie (`IsAllowableBlueprintVariableType`, `EdGraphSchema_K2.cpp`). Écrire `UCLASS(..., BlueprintType)` dès la création si un Blueprint doit en tenir une référence ; ce changement de spécificateur demande un Rebuild complet (éditeur fermé).
- Un `Button` UMG focusable prend le focus clavier au clic et consomme la touche de fermeture de l'écran (Tab) : l'Input Action ne se déclenche plus et l'écran ne se referme pas. Décocher *Is Focusable* sur les boutons d'un écran qui se ferme par une touche (constaté sur les boutons d'onglet de `WBP_InventoryScreen`).
- `UWorldSubsystem::OnWorldBeginPlay` s'exécute **avant** le `BeginPlay` des acteurs (`WorldSubsystem.h`, UE 5.8) : un sous-système ne trouve pas à ce moment un acteur placé dans le niveau. L'acteur s'enregistre dans un registre qui diffuse un delegate natif auquel le sous-système s'abonne (modèle : `UWaveSpawnerSubsystem::OnSpawnerRegistered`, `UWaveAutosaveSubsystem`).
- Un rechargement de niveau (chargement d'une sauvegarde) détruit le pawn **pendant le démontage du monde** (`UWorld::bIsTearingDown`) : `OnUnPossess` s'exécute alors dans un monde mourant, et y recréer des widgets (la grille d'inventaire recrée ses cases) lève un `ensure` du moteur (`UserWidget.cpp`). Garde dans `InitializeWidgetsForPawn` ; toute nouvelle voie qui crée des widgets sur un événement de pawn ou d'inventaire doit la respecter. Il en va de même pour tout jet ou spawn déclenché à la fermeture d'un écran (`ReturnCursorStack`), et pour un événement Blueprint appelé à chaque mouvement (`ApplyView` de la roue) : il ne crée jamais de widget.
- Le time dilation **global** (`SetGlobalTimeDilation`) a un propriétaire unique, `USpellWheelComponent` (valeur mémorisée à l'ouverture, rendue sur toutes les voies de fermeture, y compris `EndPlay` et l'ouverture d'un écran `bPausesGame`) : un second écrivain entrerait en conflit. Il ralentit aussi le `DeltaTime` des composants (la mana comprise).
- Un tick de monde, donc de test, est plafonné à `MaxUndilatedFrameTime` = 0.4 s (`BaseGame.ini`) : `TickTestWorld(1.0f)` n'avance que de 0.4 s. Un test qui avance le temps le fait par pas de 0.05 s.
- Un Widget Blueprint créé par le MCP reçoit un `CanvasPanel` racine automatique que le MCP ne sait ni supprimer ni remplacer (pas de capacité de suppression de widget non plus) : la checklist d'intégration prévoit une étape humaine (*clic droit > Replace With*, puis supprimer les widgets devenus vides) pour toute racine qui n'est pas un `CanvasPanel`.
- Un `namespace { }` anonyme (ou un `static` de fichier) est **partagé entre les `.cpp` regroupés par l'unity build** : deux constantes de même nom dans deux `.cpp` du module collisionnent (C2374/C2086, constaté sur `MaxSavedSlotEntries`, `HotbarSubsystem.cpp` et `BaseInventorySubsystem.cpp`) alors que chaque fichier, lu seul, est correct. Préfixer par le domaine et faire un `grep` sur le module avant de nommer.
- Un header qui expose `FReply`, `FPointerEvent` ou `FGeometry` (overrides UMG : `NativeOnMouseButtonDown`, `NativeOnDrop`...) exige le module `SlateCore` dans `Spooky_Spores.Build.cs` : la compilation passe (les headers sont visibles), la liaison échoue (LNK2019, symboles non résolus).
- `UUserWidget::SetMinimumDesiredSize` n'est ni une `UFUNCTION` ni exposée en `UPROPERTY` (`UserWidget.h`) : pas de nœud Blueprint, pas de réglage dans les Class Defaults. Une cellule dont la racine est un `CanvasPanel` n'a de taille propre que si son enfant est en *Size To Content* (`SConstraintCanvas::ComputeDesiredSize` : un enfant non auto-dimensionné contribue la taille de son slot, soit 0 en ancres étirées) : la cellule est alors invisible dans une `HorizontalBox` (constaté sur `WBP_InventorySlot` dans `WBP_Hotbar`).
- `CreateWidget` renvoie `nullptr` pour un contrôleur sans `ULocalPlayer` (`CreateWidgetInstance`, `UserWidget.cpp`), donc dans un monde de test : un test ne peut pas exercer une création de widget par ce chemin. Prévoir un point de substitution protégé et virtuel pour toute création de widget qu'un test doit couvrir (modèles : `CreateUIWidget` du PlayerController, `CreateDragVisual` de `UItemSlotWidget`, `CreateCursorVisual` de `UInventoryScreenWidget`).
- `bBlocksLowerContexts` vaut `true` par défaut : une nouvelle `UInputContextDefinition` masque tout ce qui est dessous, `Gameplay` compris. Pour un contexte additif (onglet, roue), décocher la case, sinon il masque l'IMC de l'écran qui porte la touche de fermeture (Tab ne ferme plus).
- Un chord posé sur une Input Action (`ChordAction`) : le moteur le duplique sur le mapping et ajoute un `UInputTriggerChordBlocker` aux mappings de **même touche du même IMC** (`EnhancedInputSubsystemInterface.cpp`, `InjectChordBlockers` et `ReorderMappings`). Les deux mappings (Ctrl + A et A) doivent donc être dans le même IMC, et l'action de la touche modificatrice dans un IMC actif. Aucune Spec C++ ne le couvre (configuration d'assets) : test humain. Le remappage copie les IMC : chord et `ChordBlocker` restent dans la même copie tant que les deux mappings sont dans le même IMC ; à rejouer en PIE après toute modification des rangées concernées (`DropOne`). Même mécanisme pour un geste lié à un bouton de souris précis : le delta souris n'existe que pendant une capture du viewport (`SceneViewport.cpp`) et tout clic capture, donc une rotation « clic molette + souris » passe par un chord (`IA_ManagementLook` + `IA_ManagementLookHold`) dans le même IMC, jamais par `IA_Look`, qui ne doit jamais recevoir `Trigger When Paused`.
- Un appui sur Échap pendant la capture d'une touche peut être traité par Slate puis Enhanced Input, ou l'inverse : sans garde il ferme le menu. `HandleEscapeInput` consulte `UKeyBindingsSubsystem::IsEscapeGuardActive()` ; toute nouvelle voie Échap doit la respecter.
- `FKey::IsMouseButton()` est vrai aussi pour la molette : accepter la souris par liste blanche de boutons, jamais par ce test seul (`GetKeyRefusal`).
- `Saved/Settings/KeyBindings.txt` est modifiable à la main (frontière de confiance) : toute ligne invalide revient au défaut avec un `Warning`, jamais un `Error` (il ferait échouer les Specs). Les ids de rangée y sont écrits : ne jamais les renommer.
- Un `UE_LOG(..., Error, ...)` au `BeginPlay` d'un acteur fait échouer toute Automation Spec qui le spawne (un Error imprévu = un échec) : pour une configuration manquante, utiliser `Warning`.
- Une cellule d'UI qui traite un bouton de la souris doit renvoyer `Handled` **même quand l'action est refusée**, si l'écran parent réagit au même bouton : sinon le clic remonte (le clic droit refusé sur un slot jetait un objet). Le clic « hors slot » exige une racine hit-testable ; un visuel sous le curseur est `HitTestInvisible`.
- Slate peut envoyer le `Enter` de la cellule suivante **avant** le `Leave` de la précédente : un effacement du survol doit être conditionnel au slot encore survolé (`ClearHoveredSlot`), sinon il efface le survol de la nouvelle cellule.
- Une pause gèle les timers : un usage minuté (boisson, `UTimedUseComponent`) doit être annulé à l'ouverture d'un écran `bPausesGame` (le contrôleur appelle `Cancel` dans `SetUIOpen`), sinon il reprend à la fermeture comme si de rien n'était.
- `scripts/run-tests.ps1` **ne compile pas** : il lance le dernier binaire en place. Un échec identique, à la même ligne, après un correctif signale un binaire périmé (compiler *Development Editor* d'abord, jamais du Live Coding).
- `APlayerController::TickActor` appelle `InitInputSystem`, donc `SetupInputComponent`, au premier tick de monde si `PlayerInput` est nul : un harnais qui appelle `SetupInputComponent` à la main (`RunInputSetup()`) double les `BindAction` dès qu'il fait avancer le monde (une action `Triggered` s'applique deux fois). Créer le `PlayerInput` du contrôleur de test avant (modèle : `FRig::Build`, `ManagementViewSpec.cpp`). Sans effet en production, où `ReceivedPlayer` le crée.
- Le blend natif du view target ne tourne pas en pause (`UpdateCameraManager` n'est pas appelé, `LevelTick.cpp`) : un mouvement de caméra en pause se fait dans le `Tick` d'un acteur `bTickEvenWhenPaused` (`AManagementCamera`), avec `bShouldPerformFullTickWhenPaused` posé sur le contrôleur pendant la vue.
- Une rangée de `DA_KeyBindingCatalog` peut avoir des cibles dans plusieurs IMC (le déplacement de la vue de gestion est une 2e cible des rangées `Move*`) : compléter le catalogue **après** les mappings, car une cible dont le mapping manque fait ignorer la rangée entière (Warning `Key binding row`).
- `FInputModeGameAndUI` masque le curseur pendant tout appui de bouton **par défaut** (`bHideCursorDuringCapture` vaut `true`) : un clic gauche ou droit lu pour une action (pose d'un bâtiment) le ferait disparaître le temps de l'appui. `ApplyModalState` le pose donc à `false` pour tous les écrans ; seule la vue de gestion le masque, pendant le clic molette (`IA_ManagementLookHold`, `ApplyCursorCaptureHide`). Ne rien changer à ce réglage sans vérifier clic gauche, clic droit et clic molette en PIE.
- Une `UPROPERTY(EditAnywhere)` d'Input Action sur le contrôleur (`ManagementLookHoldAction`, `BuildConfirmAction`...) laissée à `None` : le binding n'est pas posé (`if (Action)`), **sans erreur ni avertissement** (constaté : `ManagementLookHoldAction` valait `None` après l'intégration, le curseur ne se serait jamais masqué). Après tout ajout, affecter la propriété dans `BP_FirstPersonPlayerController` et la faire relire par `editor-verifier`, puis tester en PIE.
- Le contrôleur met tout widget ouvert en `Visible` (`ApplyUIVisibility`) : un widget plein écran `Visible` (`BuildBar`, ouvert dès le départ, `ZOrder` 11) **peut avaler les clics** d'un écran sous lui (constaté sur l'inventaire, de même `ZOrder` 11, confirmé au Widget Reflector, *Pick Hit-Testable Widgets* ; la vue de gestion, `ZOrder` 10, reste cliquable : mécanisme exact non élucidé). Précaution : tout écran qui pause le jeu a un `ZOrder` supérieur à celui de `BuildBar` (`Inventory` 14, `Settings` 15). Piste propre non faite : un champ de visibilité à l'ouverture sur `FUIWidgetEntry` (`docs/DETTE_TECHNIQUE.md`).
- Masquer une entrée d'UI n'est pas la fermer : `FUIWidgetEntry::HideWhileOpen` (compteur par id dans le contrôleur) laisse l'id dans `OpenUIIds`, sans `CloseUI` ni `OnUIOpenChanged`, et rend l'état d'avant à la fin du masque. Pour retirer un HUD pendant un écran, utiliser ce champ, jamais `CloseUI` (il dépilerait le `Context` et casserait les widgets qui écoutent `OnUIOpenChanged`).

---

## 9. Planning

- Pas de découpage par semaines : on déroule `TODO.md`. Timéo signale lui-même chaque deadline ; ne suppose pas d'échéance non annoncée.
- **Une mécanique par tâche, livrée entière** avant la suivante. Quand une tâche déborde, on coupe ou on repousse en fin de file. IA (ennemi, serviteur) et conquête du village : minimum viable, premiers candidats à la coupe.
- Objectif de fond : la **boucle principale** jouable de bout en bout (récolter → planter → potion → combattre → os → serviteur → le serviteur récolte).
- **Avant toute Release** : retirer le code et les nœuds de debug et rétablir les réglages de développement (ex. `Hidden In Game`), listés dans la section « Avant toute Release » de `docs/DETTE_TECHNIQUE.md`.

---

## 10. Workflow d'agents

Détail : `docs/WORKFLOW_AGENTS.md`. Agents dans `.claude/agents/`. La session principale est l'**orchestrateur** : elle délègue, vérifie, ne code pas à la place des agents.

| Tâche | Agents |
|---|---|
| Nouvelle mécanique | `game-designer` → spec → `cpp-implementer` → `qa-test-writer` → `code-reviewer` + `consistency-keeper` (rapport) + `bp-integration-planner` → compilation + tests → `bp-integrator` → `editor-verifier` → test humain → `consistency-keeper` (docs) |
| Bug C++ | `cpp-implementer`, `qa-test-writer`, `code-reviewer` |
| Câblage d'un asset existant | `bp-integration-planner` → `bp-integrator` → `editor-verifier` |
| Valeur d'équilibrage, réécriture de docs | `consistency-keeper` seul |

**Arrêts obligatoires** (même sans demande) : 1. après la spec ; 2. avant `bp-integrator` (Timéo compile **et lance les Automation Specs** via `scripts/run-tests.ps1`) ; 3. après `editor-verifier` (test PIE de la feature et des mécaniques impactées, par Timéo) ; 4. avant le push (l'orchestrateur pousse la branche sur go de Timéo ; Timéo ouvre la PR et la fusionne, l'orchestrateur ne le fait jamais). « Fais la tâche X » = jusqu'au prochain arrêt.

**Règles**
- Une unité de travail = une branche depuis `dev`. Avant d'accepter le travail d'un agent, comparer `git diff --name-only` au « Périmètre de fichiers » de la spec. Avant deux branches parallèles, vérifier que leurs périmètres ne se recoupent pas.
- **Points chauds, toujours sérialisés** : `EResourceType`, `*.Build.cs`, `Default*.ini`, `TODO.md`, `docs/DETTE_TECHNIQUE.md`, `CLAUDE.md`, `documentation-technique.md`, `Lvl_Principal.umap`. Seul `consistency-keeper` met à jour les docs partagés, en fin de branche, et ne modifie jamais `CLAUDE.md`.
- **Briefs aux agents** : citer les décisions de Timéo **mot pour mot**, sans reformuler. Spec : ≤ 100 lignes, sinon découper la feature.
- **Spec et checklist d'intégration sont temporaires** : l'orchestrateur les supprime dans le dernier commit de la branche, avant la PR. Reste durable : le code, les tests, la doc technique.
- Seul `bp-integrator` écrit dans l'éditeur (MCP Unreal), un seul à la fois, après compilation. L'orchestrateur vérifie les préconditions (branche, arbre propre, éditeur joignable via `system_control.get_project_settings`) **avant** de le lancer.
- Un agent qui doute le dit au lieu d'inventer ; il ne délègue à aucun autre agent.
