# Spécification : menu de sauvegarde (Unreal Engine 5)

Document destiné à une session Claude Code. Il décrit **quoi** construire et **pourquoi**. Le **comment** dépend du projet existant : explore-le d'abord.

Référence visuelle et comportementale : `menu-sauvegarde-dark-fantasy.html` (à ouvrir dans un navigateur, elle est interactive).

---

## 0. Façon de travailler

1. **Explore avant d'agir** : lis le `.uproject` (version d'UE, plugins activés, notamment *Common UI* et *Enhanced Input*), le dossier `Source/`, le `Content/`, et repère ce qui existe déjà (système de sauvegarde, GameInstance, menus, HUD, gestion du temps de jeu).
2. **Explique ton plan avant toute modification** (fichiers à créer ou modifier, approche, risques), puis attends la validation.
3. **Challenge cette spec** : si tu vois une incohérence avec le projet réel, un meilleur chemin ou un risque, dis-le clairement plutôt que d'appliquer aveuglément. Les points déjà identifiés comme discutables sont en section 8.
4. **Tests rigoureux, pas de tests de complaisance** : voir section 7. Un test qui ne peut pas échouer n'a pas sa place.
5. **Ne devine pas** les parties du projet que tu n'as pas lues. Si une information manque (par exemple ce qu'est exactement « l'état de la partie »), pose la question.

---

## 1. Contexte

Jeu à vagues avec des serviteurs, ambiance **dark fantasy**. On ajoute un écran de sauvegarde avec :

- 1 emplacement **Sauvegarde auto** (en haut, seul) : on peut uniquement le **charger**.
- 3 emplacements manuels : on peut les **créer**, **charger** et **supprimer**.

Chaque sauvegarde existante affiche : date, `Vagues terminées : x/total`, `Serviteurs : x`, `Temps de jeu : x`.

> Ce que « l'état de la partie » contient réellement (positions, ressources, inventaire, etc.) n'est **pas** décrit ici : il faut le déterminer à partir du projet. Cette spec ne fixe que le résumé affiché et le mécanisme de slots.

---

## 2. Règles de comportement

### 2.1 Matrice des états et actions

| Emplacement | État | Boutons visibles | Affichage |
|---|---|---|---|
| Auto | Existe | **Charger** uniquement | Stats + « Mise à jour le … » |
| Auto | N'existe pas | Aucun bouton actif (Charger désactivé) | « Aucune sauvegarde automatique » |
| 1 à 3 | Vide | **Créer** uniquement | « Emplacement vide » |
| 1 à 3 | Occupé | **Charger** + **Supprimer** | Stats + « Sauvegardé le … » |
| 1 à 3 | Illisible (corrompu ou version trop récente) | **Supprimer** uniquement | « Sauvegarde illisible » |

Pour l'emplacement Auto, **Créer** et **Supprimer** ne doivent pas exister du tout dans l'arbre de widgets actif (visibilité `Collapsed`, pas seulement grisé).

### 2.2 Règles

- **R1, Créer** : uniquement sur un emplacement vide. Capture l'état courant de la partie. **Pas d'écrasement** (voir D1).
- **R2, Charger** : restaure l'état de la sauvegarde. Aucune écriture sur disque pendant un chargement.
- **R3, Supprimer** : toujours précédé d'une fenêtre de confirmation. Irréversible. Le focus par défaut de la fenêtre est sur **Annuler**.
- **R4, Sauvegarde auto** : n'est jamais écrite ni supprimée depuis ce menu. Elle est écrite par le jeu (déclencheur à confirmer, voir D4).
- **R5, Opérations asynchrones** : pendant une lecture ou écriture disque, les boutons de l'emplacement concerné sont désactivés (pas de double clic qui lance deux opérations).
- **R6, Retour utilisateur** : une notification brève (~2,4 s) après chaque action réussie.

### 2.3 Textes exacts (français)

| Usage | Texte |
|---|---|
| Titre de l'écran | `Sauvegardes` |
| Titre auto | `Sauvegarde auto` |
| Date auto | `Mise à jour le JJ/MM/AAAA à HH:MM` |
| Titre emplacement | `Emplacement N` (N = 1, 2, 3) |
| Date emplacement | `Sauvegardé le JJ/MM/AAAA à HH:MM` |
| Emplacement vide | `Emplacement vide` |
| Stat 1 | `Vagues terminées : x/total` |
| Stat 2 | `Serviteurs : x` |
| Stat 3 | `Temps de jeu : H h MM min` (ex. `5 h 12 min`) |
| Boutons | `Charger`, `Créer`, `Supprimer`, `Annuler` |
| Titre confirmation | `Supprimer ?` |
| Corps confirmation | `Détruire la sauvegarde de l'emplacement N ? Cette action est définitive.` |
| Toast création | `Partie sauvegardée dans l'emplacement N` |
| Toast chargement | `Emplacement N chargé` / `Sauvegarde auto chargée` |
| Toast suppression | `Emplacement N supprimé` |

Les textes doivent passer par le système de localisation d'UE (`FText`, String Tables), pas être codés en dur.

---

## 3. Données

Proposition (à adapter au code existant) :

```cpp
USTRUCT(BlueprintType)
struct FSaveSlotSummary
{
    GENERATED_BODY()
    UPROPERTY() FDateTime SavedAtUtc;
    UPROPERTY() int32 WavesCompleted = 0;
    UPROPERTY() int32 TotalWaves = 0;      // stocké dans la sauvegarde, pas relu depuis le niveau courant
    UPROPERTY() int32 MinionCount = 0;
    UPROPERTY() int64 PlaytimeSeconds = 0;
};

UCLASS()
class USaveGameData : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() int32 SaveVersion = 1;     // obligatoire : permet de refuser une version future
    UPROPERTY() FSaveSlotSummary Summary;
    // + payload de l'état réel de la partie, à définir d'après le projet
};
```

Choix à respecter ou à contester :

- **Noms de slots** : `Auto`, `Slot_1`, `Slot_2`, `Slot_3` (constantes, un seul endroit).
- **Total de vagues dans le résumé** : on l'affiche tel qu'il était à la sauvegarde.
- **Temps de jeu** : temps réellement joué (compteur du GameInstance), pas la différence d'horloge entre deux dates.
- **Un fichier par slot.** Si le payload devient lourd, prévoir un second fichier de métadonnées pour afficher la liste sans tout charger. À décider seulement si la taille le justifie.

### Sous-système (couche métier, sans aucune dépendance à l'UI)

`UGameInstanceSubsystem` (nom suggéré : `USaveSlotSubsystem`) :

- `RefreshSlots()` → délégué `OnSlotsRefreshed` avec 4 résumés (Auto + 3) et leur état (Vide / Occupé / Illisible).
- `CreateSave(int32 SlotIndex)` : échoue si le slot est occupé ou si l'index vaut Auto.
- `LoadSave(ESaveSlotId Slot)`.
- `DeleteSave(int32 SlotIndex)` : refuse l'index Auto.
- `WriteAutosave()` : appelée par le jeu uniquement.
- Utiliser les variantes asynchrones de `UGameplayStatics` (`AsyncSaveGameToSlot`, `AsyncLoadGameFromSlot`) ; `DoesSaveGameExist` et `DeleteGameInSlot` pour le reste. Vérifie la signature exacte dans la version d'UE du projet.
- Qui fournit le snapshot de l'état courant : à définir avec le code existant (interface, délégué, ou accès direct au GameState).

---

## 4. Interface (UMG + Common UI)

Si *Common UI* n'est pas activé dans le projet, **signale-le avant de l'activer** : c'est un choix d'architecture à valider.

```
WBP_SaveMenu            (UCommonActivatableWidget)
├─ Titre « Sauvegardes » + filet décoratif
├─ WBP_SaveSlot (mode Auto)
├─ Séparateur « Emplacements »
├─ WBP_SaveSlot ×3     (mode Manuel)
├─ Toast (zone de notification)
WBP_ConfirmDialog       (UCommonActivatableWidget, empilé au-dessus)
```

- **Un seul widget `WBP_SaveSlot`** avec un état (`Auto`, `Vide`, `Occupé`, `Illisible`) piloté par une struct de données (view model simple). Éviter quatre widgets quasi identiques.
- Classes de base en C++ (`BindWidget`), habillage dans les Blueprints.
- **Entrées** : souris **et** manette (navigation haut/bas, valider, retour pour fermer ; dans la confirmation, focus initial sur *Annuler*). Utiliser les actions Common UI / Enhanced Input, pas des touches codées en dur.
- Résolution de référence : **1920×1080**, avec DPI scaling. Colonne centrale d'environ 720 px de large, hauteur d'un emplacement ≈ 150 px.
- La maquette HTML est **une référence de rendu, pas du code à porter**. Les bordures (coins dorés, médaillon) se font avec des textures 9-slice / brushes à créer ; ne cherche pas une équivalence CSS.

---

## 5. Direction artistique (tokens issus de la maquette)

| Token | Hex | Usage |
|---|---|---|
| `bg` | `#0B0A0D` | Fond général |
| `stone` / `stone-2` | `#16131A` / `#211B22` | Panneau (dégradé vertical, clair en haut) |
| `iron` / `iron-hi` | `#3A3138` / `#574A52` | Bordures / bordure survolée |
| `gold` | `#B8914A` | Accent, valeurs des stats, coins ornés |
| `gold-hi` | `#E0BD72` | Titres, texte des boutons |
| `ember` | `#C0392B` | Braise : survol, lueur |
| `blood` | `#7A1710` | Suppression, bordure de confirmation |
| `bone` | `#D9CFC0` | Texte principal |
| `mute` | `#8A7F73` | Texte secondaire |
| `spectral` | `#6FA39C` | **Sauvegarde auto uniquement** (la distingue des slots manuels) |

- **Polices** : Cinzel (titres, boutons, majuscules espacées) et Crimson Pro (corps). Toutes deux sous licence OFL : à importer comme assets de police. Si le projet a déjà une police de marque, prends-la.
- **Boutons** : majuscules, espacement des lettres, bordure dorée ; au survol, fond rouge sombre et lueur braise. Bouton de suppression : bordure et texte sang, plein au survol.
- **Emplacement vide** : bordure en pointillés, médaillon éteint, texte atténué, pas de coins dorés.
- **Vignettage** sur le fond de l'écran.
- Respecter la préférence de réduction des animations si le projet l'expose.

---

## 6. Cas limites à gérer (absents de la maquette)

- Fichier corrompu ou illisible → état « Illisible », suppression possible, aucun crash.
- `SaveVersion` supérieure à celle que le code connaît → ne pas charger, ne pas écraser, état « Illisible ».
- Échec d'écriture (disque plein, droits) → message d'erreur, état de l'emplacement inchangé.
- Fermeture du jeu pendant une écriture → prévoir un fichier temporaire puis renommage, ou vérifier ce que fait déjà le moteur ; ne pas laisser un slot à moitié écrit.
- Chargement avec progression non sauvegardée (voir D2).

---

## 7. Tests

Objectif : détecter de vraies régressions de comportement, pas gonfler une couverture. Pas de test sur des getters triviaux ni sur des mocks qui rejouent l'implémentation.

**Sous-système (Automation Spec, avec un préfixe de slots dédié aux tests pour ne jamais toucher aux vraies sauvegardes ; nettoyage garanti en fin de test) :**

1. Créer sur emplacement vide : le fichier existe, et **chaque champ** du résumé relu (vagues, total, serviteurs, temps) égale le snapshot d'origine.
2. Créer sur emplacement occupé : retourne une erreur **et le contenu du fichier est strictement inchangé**.
3. Aller-retour créer → charger : l'état restauré est égal champ par champ à l'état sauvegardé.
4. Supprimer : le slot n'existe plus ; supprimer un slot déjà vide ne plante pas.
5. L'index Auto est refusé par `CreateSave` et `DeleteSave`, et créer/supprimer des slots 1 à 3 ne modifie jamais le fichier Auto.
6. Fichier rempli d'octets aléatoires → état Illisible, pas de crash, `DeleteSave` fonctionne.
7. `SaveVersion` future → chargement refusé et fichier intact.
8. Deux `CreateSave` successifs sur le même slot vide, sans attendre : un seul réussit, l'autre est rejeté.

**Interface :**

9. Pour chaque ligne de la matrice 2.1, vérifier la visibilité de chaque bouton. Pour Auto, **Créer** et **Supprimer** sont `Collapsed`.
10. Confirmation : *Annuler* n'appelle jamais `DeleteSave` ; *Supprimer* l'appelle exactement une fois avec le bon index ; le focus initial est sur *Annuler*.
11. Formatage : `PlaytimeSeconds = 18720` → `5 h 12 min` ; 59 min 59 s → `0 h 59 min` ; `0` → `0 h 00 min`.

Pour chaque test, vérifie qu'il **échoue** quand tu casses volontairement la règle qu'il protège.

---

## 8. Décisions ouvertes (à trancher avec l'utilisateur)

| # | Question | Défaut de cette spec |
|---|---|---|
| D1 | Pas d'écrasement : pour mettre à jour une sauvegarde, il faut la supprimer puis la recréer. Ajouter un bouton **Écraser** avec confirmation ? | Pas d'écrasement (demande initiale). **Recommandation : ajouter Écraser**, c'est un risque de perte de progression en cas d'erreur entre les deux étapes. |
| D2 | Prévenir avant de charger quand la progression courante n'est pas sauvegardée ? | Non demandé, mais à envisager. |
| D3 | Blueprint ou C++ ? | Sous-système et classes de base en C++, widgets en Blueprint. |
| D4 | Quand écrire l'auto-sauvegarde ? | Fin de chaque vague (comme la maquette). |
| D5 | Le temps passé dans les menus ou en pause compte-t-il dans le temps de jeu ? | Non. |
| D6 | Manette obligatoire dès la première version ? | Oui (clavier/souris + manette). |

---

## 9. Critères d'acceptation

- [ ] Les 4 emplacements s'affichent selon la matrice 2.1, avec les textes exacts de 2.3.
- [ ] Créer, charger et supprimer fonctionnent et survivent à un redémarrage du jeu.
- [ ] La sauvegarde auto ne peut être que chargée, depuis ce menu.
- [ ] La suppression exige une confirmation, focus par défaut sur *Annuler*.
- [ ] Tout se pilote à la souris et à la manette.
- [ ] Les tests de la section 7 passent, et échouent quand on casse la règle correspondante.
- [ ] Aucune sauvegarde réelle n'est touchée par les tests.
- [ ] Rendu fidèle à la direction artistique de la section 5.

## 10. Ordre de travail suggéré

1. Exploration du projet et plan validé.
2. Sous-système de sauvegarde + tests (sections 3 et 7, tests 1 à 8).
3. Widgets slot, menu et confirmation, avec les tests d'interface.
4. Intégration dans le menu principal / pause existant.
5. Habillage visuel selon la section 5.
