# Spooky_Spores

Jeu en vue à la première personne, sous Unreal Engine 5.8.3, dans lequel le joueur incarne un **nécromancien exilé** : il récolte, plante, prépare des potions, lève des serviteurs morts-vivants et défend sa base contre les soldats du village voisin qui cherche à l'arrêter.

> Projet réalisé dans le cadre du Master *Réalisation de Jeux Vidéo, Rendu Temps Réel 3D et Technologies Immersives* — Gaming Campus (GTech 4).

**Pour commencer** : le [guide du joueur](docs/GUIDE_JOUEUR.md) explique l'univers, comment jouer, comment gagner et perdre.

## Sommaire

- [Pitch](#pitch)
- [État du projet](#état-du-projet)
- [Builds et captures](#builds-et-captures)
- [Lancer ou compiler le projet](#lancer-ou-compiler-le-projet)
- [Documentation](#documentation)
- [Structure du dépôt](#structure-du-dépôt)
- [Usage de l'IA](#usage-de-lia)
- [3C : Character, Camera, Controls](#3c--character-camera-controls) (valeurs du personnage, table des contrôles, remappage, sauvegardes, gestion de la base)

---

## Pitch

Le joueur s'installe dans une cabane abandonnée au sommet d'une colline. Il récolte des ressources, plante des champs, prépare des potions au chaudron et, avec les os laissés par les soldats ennemis, ressuscite des serviteurs : certains récoltent les champs, d'autres défendent la base. Le village voisin envoie des vagues de soldats de plus en plus nombreuses, qui s'en prennent aux bâtiments et aux serviteurs de la base. Depuis une vue de dessus, le joueur construit et répare des murs pour se défendre, et lance des sorts (gel, feu, lumière) avec son bâton.

Le jeu est conçu comme une **run bornée d'environ 1 h à 1 h 30**, qui se termine par la conquête du village (fin de partie) ou par une défaite. L'univers et les règles sont détaillés dans le [guide du joueur](docs/GUIDE_JOUEUR.md).

---

## État du projet

Le projet est un prototype jouable en développement actif. La boucle de jeu est implémentée pour l'essentiel, mais **tout le contenu et toutes les fins de partie ne le sont pas**.

**Implémenté et testé** : déplacement, endurance, récolte, plantation, inventaire partagé et barre de raccourcis, bâton et roue des sorts, sorts de gel, de feu et de lumière avec un système générique d'effets d'état, soldats ennemis et vagues, serviteurs (pose, errance, récolte de champ, combat), vue de gestion et construction de murs sur grille, sauvegarde modulaire (3 emplacements et un automatique), remappage des touches. Le code est couvert par des Automation Specs (`Source/Spooky_Spores/Tests/`).

**Non implémenté à ce jour** : zone de fin et victoire, tutoriel guidé, découverte de l'objet maudit sous la cabane, effets des bâtiments autres que le mur, effets de potions autres que le soin, équilibrage (la plupart des valeurs de jeu sont des valeurs de départ provisoires). Le chaudron existe en code mais n'est pas encore accessible au joueur (son interface de choix de recette est en cours de développement).

**En cours pour le build de rendu** : menu principal, mort du joueur (objet « Heart »), interface de sélection des recettes du chaudron. Voir l'encadré du [guide du joueur](docs/GUIDE_JOUEUR.md#ce-qui-est-jouable-aujourdhui-ce-qui-ne-lest-pas).

La file d'attente exacte des tâches est dans [`TODO.md`](TODO.md), la dette technique et les limites connues dans [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md). Beaucoup d'éléments visuels (modèles, icônes, interface) sont des placeholders.

---

## Builds et captures

Les builds jouables sont publiés dans la section **[Releases](../../releases)** de ce dépôt GitHub.

Aucune capture d'écran de gameplay n'est versionnée dans le dépôt pour l'instant. Des images et GIFs techniques (organisation du Content Browser, détection, fracture) sont dans [`Documentation_Documents/`](Documentation_Documents/) et référencés par la [documentation technique](documentation-technique.md).

---

## Lancer ou compiler le projet

**Prérequis**
- **Unreal Engine 5.8.3** (le `.uproject` référence `"5.8"` ; le même hotfix est recommandé sur toutes les machines).
- **Git LFS** installé *avant* le clone (`git lfs install`) : les assets (`.uasset`, `.umap`, images, modèles) sont suivis par LFS (`.gitattributes`).
- Un IDE C++ : le projet est développé avec **JetBrains Rider**.

**Étapes**
1. Cloner : `git lfs install`, puis `git clone https://github.com/Tyxsen/Spooky_Spores.git`.
2. Clic droit sur `Spooky_Spores.uproject` > *Generate project files* (génère les fichiers de projet).
3. Compiler la configuration **Development Editor**, par exemple dans Rider.
4. Ouvrir `Spooky_Spores.uproject` : la carte par défaut est `Lvl_Principal` (`Lvl_FirstPerson` reste un niveau de test). Lancer avec *Play*.

**Tests automatisés** : éditeur et Rider fermés, après compilation, `powershell -File scripts/run-tests.ps1` (headless, environ une minute, résumé des échecs ; filtre optionnel, par exemple `-Filter SpookySpores.Save`). Le script **ne compile pas** : il lance le dernier binaire construit.

---

## Documentation

| Document | Contenu |
|---|---|
| [`docs/GUIDE_JOUEUR.md`](docs/GUIDE_JOUEUR.md) | Univers, comment jouer, comment gagner et perdre |
| [`GDD.md`](GDD.md) | Intention de conception : boucle de jeu, monde et factions, level design, mécaniques, direction artistique |
| [`documentation-technique.md`](documentation-technique.md) | Architecture du code par système et choix techniques |
| [`TODO.md`](TODO.md) | File d'attente des tâches restantes |
| [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md) | Dette technique, limites connues, tests non automatisés, idées |
| [`docs/WORKFLOW_AGENTS.md`](docs/WORKFLOW_AGENTS.md) | Workflow d'agents IA utilisé pour développer le projet |
| [`CLAUDE.md`](CLAUDE.md) | Règles, conventions de code et pièges déjà rencontrés (chargé par l'assistant IA à chaque session) |

---

## Structure du dépôt

```
Source/Spooky_Spores/   Code C++ du module, un dossier par domaine (Core, Interaction, Resources,
                        Inventory, Items, Spells, StatusEffects, Enemies, Servants, Base, Building,
                        Save, GameSave, Settings, KeyBindings, Input, UI...)
  Tests/                Automation Specs, un fichier par système
Content/Spooky_Spores/  Assets Unreal : Core/, Placeables/, UI/Widgets/, Characters/, Materials/, Maps/
Config/                 Réglages du projet et des entrées (Default*.ini)
Documentation_Documents/ Images et GIFs utilisés par la documentation technique
docs/                   Guide du joueur, dette technique, workflow d'agents, notes de conception
scripts/                run-tests.ps1 (lancement des tests automatisés)
GDD.md, documentation-technique.md, TODO.md, CLAUDE.md
```

La logique et les systèmes sont en C++ ; les Blueprints servent à configurer et à polir (interface, valeurs, placement). Le détail de l'architecture est dans la [documentation technique](documentation-technique.md), section 2.

---

## Usage de l'IA

Le cahier des charges du projet autorise l'IA comme assistance. Elle est utilisée ici de façon encadrée, avec Claude Code et des agents spécialisés :

- Une tâche du `TODO.md` devient une **spécification** relue et validée par l'auteur avant tout code.
- Le code C++ est écrit par un agent à partir de cette spécification ; les tests sont écrits par un autre agent **à partir de la spécification seule**, sans lire l'implémentation, et doivent pouvoir échouer ; le diff est relu par un troisième.
- L'auteur reste dans la boucle à des arrêts obligatoires : validation de la spécification, compilation et lancement des tests, test en jeu des mécaniques concernées, fusion des branches. Les agents ne fusionnent jamais.
- Les règles d'architecture, de style et les pièges rencontrés sont consignés dans [`CLAUDE.md`](CLAUDE.md) ; le détail du pipeline (rôles, branches, garde-fous) est dans [`docs/WORKFLOW_AGENTS.md`](docs/WORKFLOW_AGENTS.md).

Les décisions de conception (GDD, règles de gameplay) sont prises par l'auteur.

---

## 3C : Character, Camera, Controls

### Character

Le personnage est de taille moyenne (environ 1m80). Il peut se déplacer, courir pour aller plus vite, interagir avec plusieurs types d'objets ou d'environnements (champs, chaudron, ressources de l'environnement, os laissés par les ennemis morts), et lancer des sorts pour attaquer les soldats ennemis venant assaillir la base.

**Déplacement**
- Vitesse de marche : **400 unités**
- Vitesse de course : **650 unités**
- Endurance : suffisante pour courir une dizaine de secondes, se recharge après 4 secondes sans courir

**Interaction**
- Portée d'interaction et d'attaque : **2 mètres** (200 unités), depuis la caméra ; portée de pose d'un serviteur : **3 mètres** (300 unités)
- Objet grab : peut être lancé avec une impulsion définie (1000) ; **débranché des touches** pour l'instant (il reviendra comme sort du bâton)

**Combat**
- Sorts infligeant des dégâts modérés, proportionnels au niveau du sort
- Sorts livrés avec un effet qui dure. À cible unique (le soldat visé) : **gel** (le soldat ne bouge plus et n'attaque plus pendant 3 s) et **feu** (10 dégâts par seconde pendant 5 s ; annule un gel en cours). Gel sur un soldat qui brûle : la brûlure continue. Relancer le même sort rafraîchit la durée, sans cumul. **Lumière**, sort **de zone** centré sur le joueur (rayon de 600 unités, sans viser) : aveugle pendant 5 s les soldats vivants du rayon, qui ratent une partie de leurs attaques (environ une sur deux, valeur de départ) mais continuent d'avancer. Un soldat sous l'effet d'un sort prend une teinte le temps de l'effet : jaunâtre (lumière), bleue (gel), rouge (feu) ; si plusieurs effets teintés sont actifs, le dernier lancé l'emporte
- Coût en mana avec recharge automatique : réserve de 100, régénération de 5 par seconde, coût de 30 pour le gel, de 25 pour le feu et de 20 pour la lumière (valeurs de départ) : **3 gels** ou **4 feux** au maximum d'affilée, et 5 à 6 secondes de régénération pour récupérer un sort. L'attaque de base est gratuite et sert de repli quand la mana ne suffit pas
- 4 emplacements de sorts, un sort sélectionné à la fois (non sauvegardé). Aujourd'hui : emplacement 2 = gel, emplacement 3 = feu, emplacement 4 = lumière ; l'emplacement 1 est libre

### Camera

Caméra en **première personne**, choisie pour maximiser l'immersion du joueur dans l'univers et le personnage. Positionnée à hauteur d'un humain d'1m80, elle facilite les interactions avec les champs, les établis, et l'environnement en général (le joueur interagit en regardant un objet et en cliquant).

- FOV par défaut : **100°**, réglable de 60° à 120° dans le menu des paramètres (touche **Échap**). Le jeu est en pause quand le menu est ouvert : le nouveau FOV n'est visible qu'à la reprise. Le même menu a deux autres onglets, **Sauvegardes** et **Contrôles** (voir plus bas)

### Controls

Les touches ci-dessous sont les **touches par défaut** : le joueur les remappe dans l'onglet **Contrôles** du menu des paramètres (voir plus bas). Ne sont pas remappables : Échap, la molette (barre de raccourcis, zoom de la vue de gestion), le clic molette (rotation de la vue de gestion), le bouton « Mode réparation » de la vue de gestion, le regard à la souris, la manette, les clics lus par l'interface de l'inventaire (clic droit sur une pile, Maj + clic).

| Action | Touche |
|---|---|
| Déplacement (les flèches ne déplacent pas) | Z Q S D |
| Sauter | Espace |
| Courir | Maj gauche |
| Regarder autour de soi | Souris |
| Ouvre le menu des paramètres et des sauvegardes (deux onglets changés à la souris ; met le jeu en pause) ; ferme l'écran ouvert, inventaire compris. Un seul écran à la fois (un objet saisi ne compte pas, il reste tenu) | Échap |
| Ouvre l'écran inventaire / serviteurs sur l'onglet **Inventaire** (deux onglets, changés aussi à la souris ; met le jeu en pause). Dans l'inventaire, glisser un stack à la souris (clic gauche maintenu) vers un autre emplacement ou vers la barre de raccourcis : emplacement vide = déplacement, même type = fusion, type différent = échange ; fermer l'écran pendant un glisser l'annule | E |
| Ouvre le même écran directement sur l'onglet **Serviteurs** (assignation des tâches) | Tab |
| Ferme l'écran inventaire / serviteurs ouvert (Échap le ferme aussi) | E ou Tab |
| Dans l'inventaire, **clic droit** sur une pile : la moitié (arrondie au supérieur) passe dans une pile au curseur, sans maintenir ; clic droit sur un slot : y dépose 1 par clic ; clic droit hors de l'inventaire : jette 1 par clic ; clic gauche sur un slot avec la pile au curseur : fusion (même type, le reste demeure au curseur), dépôt dans un slot vide, ou échange ; fermer l'écran rend la pile à son slot d'origine | Clic droit / clic gauche (souris) |
| Dans l'inventaire, transférer le stack survolé entre l'inventaire et la barre de raccourcis (remplit d'abord les piles du même type, puis les slots vides) | Maj + clic gauche |
| Dans l'inventaire, jeter 1 objet de la pile survolée / toute la pile (l'objet apparaît devant le joueur, avec une impulsion dans la direction du regard). Sans effet pendant qu'une pile est au curseur | A / Ctrl + A |
| Action contextuelle sur la cible visée : récolter un champ à pleine maturité (rien sur une pousse ou un champ vide), récolter un nœud de ressource sans santé ; sinon, **bâton en main avec un sort sélectionné et assez de mana** : lance le sort (coût en mana) ; sinon attaque de base au corps à corps, **sans coût en mana** (elle casse aussi le bois, la pierre et les récoltes à santé), qui sert aussi de repli quand la mana ne suffit pas. Sans effet pendant que la roue est ouverte. Une action réelle (attaque qui part, récolte effective) interrompt une boisson en cours | Clic gauche |
| Utilise l'**objet actif** de la barre de raccourcis, spécifique à chaque objet. **Graines** : planter sur le champ vide visé. **Necrospore** : poser un serviteur sur le sol visé. **Potion** : la boire (10 s, déplacement interdit, +30 pv), seulement si la santé n'est pas pleine et si rien d'interactif n'est visé ; interrompue sans rien consommer par un changement d'emplacement, l'ouverture d'un écran ou un clic gauche qui agit. **Télécommande** (en main, ou posée dans la cabane et visée) : ouvre l'inventaire. Bois, pierre, blé, os ou emplacement vide : rien (un interactable visé reçoit le clic) | Clic droit |
| **Roue des sorts**, avec le **bâton en main** seulement (le bâton est un objet de la barre, emplacement 8 au départ, ni jetable ni rangeable dans l'inventaire, comme la télécommande, emplacement 9) : maintenir le clic droit ouvre la roue (4 secteurs : haut, droite, bas, gauche), le monde est ralenti et la caméra figée, la souris déplace un curseur ; relâcher sur un sort le sélectionne. Relâcher sur le sort **déjà sélectionné** le désélectionne (retour à l'attaque de base) ; relâcher au centre ou sur un secteur vide ne change rien. La roue se ferme sans rien changer si on change d'emplacement, ouvre un écran ou si le bâton quitte la main. Sans bâton, le clic droit garde son rôle d'objet actif | Maintenir clic droit puis relâcher sur le sort voulu |
| Saisir, relâcher et lancer un objet (télékinésie), utiliser le chaudron : **débranchés** de toute touche jusqu'à leurs features (sort du bâton, menu du chaudron) | — |
| Barre de raccourcis (9 emplacements, affichée en bas de l'écran) : emplacement précédent / suivant, avec bouclage 1 ↔ 9 | Molette (haut = précédent) ; sans effet quand l'écran inventaire est ouvert |
| Barre de raccourcis : choisir directement un emplacement. Dans l'inventaire, la même touche échange le slot survolé avec cet emplacement de la barre (fusion si même type ; sans effet pendant qu'une pile est au curseur). La télécommande et le bâton ne sont ni divisibles ni jetables | 1 à 9 (en AZERTY, la touche chiffre ou la touche non shiftée) |
| **Vue de gestion** (top-down) : ouvre la vue de dessus sur la base, le jeu est en pause. Refusée en silence pendant une vague d'ennemis (rien ne se passe) ; entre deux vagues elle s'ouvre. Pendant la vue, E, Tab et le menu des paramètres ne s'ouvrent pas | B |
| Vue de gestion : déplacer la caméra, relativement à sa direction (avant = là où la caméra regarde, à plat) ; borné à la base et à une petite marge. Suit le choix ZQSD / WASD des paramètres | Z Q S D |
| Vue de gestion : faire pivoter la caméra sur place (souris à droite = tourne à droite, souris en haut = regarde plus haut ; inclinaison bornée de -85° à -30°) ; le curseur se masque pendant le maintien | Clic molette maintenu + souris |
| Vue de gestion : zoomer (monter ou descendre, hauteur bornée de 12 à 40 mètres au-dessus de la base) | Molette |
| Vue de gestion, **construction** : choisir un bâtiment dans la barre en bas de l'écran (un clic sur son slot ; son coût s'y affiche, en rouge ce qui manque), puis poser l'aperçu (vert = pose possible, rouge = refusée : hors de la zone de base, sur le chemin des ennemis, case occupée ou joueur / serviteur dessus). On reste en pose tant que les ressources suffisent, sinon retour à la barre. Un clic gauche sur un bâtiment déjà posé le reprend pour le **déplacer**, gratuitement | Clic gauche |
| Vue de gestion : annuler la pose ou le déplacement en cours (un bâtiment déplacé reste où il était) ; quitter le mode réparation | Clic droit |
| Vue de gestion : tourner le bâtiment à poser d'un quart de tour | R |
| Vue de gestion : **démolir** le bâtiment survolé (barre visible, hors pose). Le coût est rendu en entier si le bâtiment n'a jamais été abîmé, rien sinon | Suppr |
| Vue de gestion : **mode réparation** (bouton « Mode réparation » au-dessus de la barre, à la souris, non remappable) : les bâtiments se teintent du vert (intact) au rouge (très abîmé) ; survoler l'un d'eux affiche sa santé et le coût de réparation (proportionnel à la santé manquante), un clic gauche le répare à pleine santé | Bouton, puis clic gauche |
| Quitter la vue de gestion (la caméra glisse jusqu'aux yeux du personnage, qui a déjà la main) | B ou Échap |

L'onglet Réglages ne règle aujourd'hui que le FOV ; le réglage du son y sera ajouté plus tard.

**Remappage des touches** (onglet **Contrôles**) : une ligne par action, deux sections (Exploration : déplacement, saut, course, action principale, objet actif, ouvrir l'inventaire, ouvrir les serviteurs, vue de gestion, barre 1 à 9, et en construction poser / annuler / tourner / démolir (clic gauche, clic droit, R, Suppr) ; Inventaire : jeter 1 objet, échanger avec la barre 1 à 9).
- Cliquer sur la touche d'une ligne, puis appuyer sur la nouvelle touche (clavier ; souris : clic gauche, droit, milieu et touches latérales, seulement pour les actions de la section Exploration). Échap annule la capture sans fermer le menu. Refusées : Échap, `²` (console), manette. « Par défaut » restaure une ligne, « Tout réinitialiser » toutes, « Disposition QWERTY (WASD) » remplace les quatre touches de déplacement.
- Un chiffre de la barre est une seule ligne (la touche chiffre et la touche non shiftée AZERTY correspondante) ; « Jeter toute la pile » suit la touche de « Jeter 1 objet » (avec Ctrl) ; fermer l'inventaire suit les touches d'ouverture.
- Les changements ne s'appliquent qu'au clic sur **Sauvegarder** (bouton fixe en haut à droite) et sont abandonnés si le menu est fermé avant. Même touche sur deux actions du même contexte : sauvegarde impossible, la raison est affichée. Même touche sur deux actions d'une même section mais de contextes d'input différents (ex. « Ouvrir l'inventaire », dont la touche ferme aussi l'écran, et « Jeter 1 objet ») : simple avertissement, une seule des deux actions fonctionnera. Une même touche dans deux sections (ex. Exploration et Inventaire) ne gêne pas.
- Les touches sont écrites dans `Saved/Settings/KeyBindings.txt` (seulement celles qui diffèrent du défaut).

**Sauvegardes** (onglet Sauvegardes du menu, touche **Échap**) : trois emplacements manuels et un emplacement automatique.
- Emplacement vide : *Créer*. Emplacement occupé : *Charger*, *Écraser* ou *Supprimer*. Chaque emplacement affiche la date de sa dernière sauvegarde, le nombre de vagues terminées, le nombre de serviteurs et le temps de jeu.
- L'emplacement automatique est écrit à la fin de chaque vague d'ennemis ; on peut seulement le charger, jamais l'écraser ni le supprimer à la main.
- Pendant une vague, créer et écraser sont impossibles ; charger et supprimer restent possibles. Entre deux vagues, on sauvegarde quand on veut.
- Écraser, supprimer et charger demandent une confirmation. Charger fait perdre la progression non sauvegardée : « En chargeant cette sauvegarde vous perdrez votre progression non sauvegardée. »
- La sauvegarde restitue : la position, la santé, l'endurance et la mana du joueur ; l'inventaire et la barre de raccourcis (télécommande et bâton compris ; l'emplacement actif repart au premier ; une sauvegarde faite avant le bâton ne restitue pas la barre) ; les serviteurs (position, santé, tâche, numéro) ; l'avancement des vagues et le temps avant la suivante ; les champs et le chaudron (état, temps restant) ; les bâtiments construits (type, position, santé, savoir s'ils ont déjà été abîmés) ; les arbres et pierres déjà récoltés ; les objets déplacés ; les déclencheurs de narration déjà joués ; les ressources tombées au sol. Pas encore sauvegardés : potions, sorts, champignons fracturés. Un arbre ou une pierre entamé revient en pleine santé, et un serviteur reprend sans son travail en cours.
- Un fichier de sauvegarde illisible s'affiche comme « Sauvegarde illisible » : il ne peut pas être chargé, mais peut être écrasé ou supprimé.

### Gestion de la base

Une touche dédiée (**B**, remappable) permet de basculer de la vue première personne par défaut vers une vue de dessus (top-down), pensée pour la gestion des serviteurs, de la base, des champs, et de tout ce qui s'y rattache. Le jeu se met en pause (seulement hors vague), la caméra glisse vers le dessus de la base, se déplace librement (ZQSD, rotation au clic molette, zoom à la molette) et la zone de la base apparaît teintée au sol. Le personnage reste visible, figé, comme si la caméra quittait sa tête. Depuis cette vue, le joueur **construit** : il choisit un bâtiment dans une barre dédiée (aujourd'hui le mur, 2 bois et 2 pierre, valeurs provisoires), le pose sur une grille à l'intérieur de la zone de base, le tourne, le déplace gratuitement, le démolit (coût rendu si le bâtiment n'a jamais été abîmé) ou le répare (coût proportionnel à la santé manquante). Les cases du chemin des ennemis sont verrouillées. Les ennemis attaquent les bâtiments pendant les vagues. Le curseur de la souris ne se masque que pendant le clic molette (rotation de la caméra).
