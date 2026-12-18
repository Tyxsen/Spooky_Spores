# Guide du joueur — Spooky_Spores

Ce guide explique l'univers du jeu, comment y jouer, et comment la partie se gagne ou se perd. Il s'adresse à quelqu'un qui découvre le projet. Pour la table complète des touches et les valeurs du personnage, voir [`README.md`](../README.md). Pour l'intention de conception, voir [`GDD.md`](../GDD.md).

## Ce qui est jouable aujourd'hui, ce qui ne l'est pas

Le projet est en développement actif. Ce guide sépare ce qui existe dans le code de ce qui est annoncé.

| Statut | Contenu |
|---|---|
| **Jouable** | Déplacement, récolte (arbres, pierres, plantes), plantation et récolte de champs, inventaire et barre de raccourcis, bâton et sorts (gel, feu, lumière), vagues de soldats ennemis, os laissés par les soldats, pose de serviteurs, assignation de leurs tâches, récolte de champ et combat par les serviteurs, vue de gestion et construction de murs, sauvegardes, remappage des touches |
| **Arrive dans le build de rendu** (voir l'encadré ci-dessous) | Menu principal, mort du joueur par la destruction du Heart, interface de sélection des recettes du chaudron |
| **Prévu, pas encore implémenté** | Zone de fin et victoire (items 16 et 17 de `TODO.md`), tutoriel guidé par quêtes, découverte de l'objet maudit sous la cabane, cinématique de fin, effets des bâtiments autres que le mur, agrandissement de la base, effets de potions autres que le soin |

> **Encadré : fonctionnalités qui arrivent dans le build de rendu.**
> Ces trois éléments sont en cours de développement au moment de l'écriture. Ils ne sont **pas** décrits comme existants dans le reste du guide.
> - **Menu principal** : trois boutons, *Start game*, *Settings* (affiche le même menu de paramètres que celui ouvert en jeu avec Échap) et *Quit game*. Version rapide, à améliorer plus tard.
> - **Mort du joueur** : un objet « Heart », un simple cube destructible placé dans la cabane. Sa destruction fait perdre la partie. Il correspond vraisemblablement au « noyau » du GDD (section 1).
> - **Interface du chaudron** : un menu pour choisir la recette à préparer, avec les objets nécessaires affichés. Il s'ouvre par un clic droit sur le chaudron, avec rien en main ou un objet sans action, comme pour la télécommande de la cabane.
>
> *À ajuster par l'orchestrateur selon ce qui est réellement livré dans le build.*

---

## 1. L'univers

Le joueur est un **exilé**. Il vivait autrefois dans un village, dont il a été chassé (la raison exacte n'est pas décidée dans le GDD : ce qui compte est ce qu'il fait après). Il tombe sur une **cabane abandonnée** au sommet d'une colline, installée dans une forêt, avec une vue dégagée sur le chemin qui descend vers le village.

La cabane appartenait à un ancien moine du village, mort de vieillesse. Personne n'a voulu la reprendre. Le moine pratiquait en secret la nécromancie, dans un sous-sol caché sous la cabane : c'est là que le joueur doit trouver un **objet maudit** qui lui donne le pouvoir de devenir nécromancien. Rejeté par le village, il décide de lever une armée de serviteurs morts-vivants pour s'en emparer.

Le **village voisin** est peuplé de gens ordinaires, sans organisation militaire au départ. Ils remarquent le nécromancien et la puissance qu'il accumule, et envoient des soldats pour l'arrêter. Les premiers ne reviennent jamais. À mesure que le temps passe sans nouvelles, le village envoie des groupes plus nombreux, puis plus puissants. Le joueur est donc un vrai antagoniste : il ne pille pas le village, mais menace de le détruire, et le village se défend légitimement. La fin de la partie n'est pas conçue comme un triomphe pur (`GDD.md`, section 2).

L'ambiance est volontairement sombre : lumière chaude et contrôlée près de la base, teintes froides et peu éclairées dans les zones sauvages.

**État dans le jeu** : la cabane, la colline, le chemin du village, la clôture de la base et un texte de narration à la porte de la cabane existent. Le sous-sol, l'objet maudit et le village lui-même n'existent pas encore (le joueur n'atteint jamais le village : la conquête est une zone de fin suivie d'une cinématique, voir la section 4).

---

## 2. Comment jouer

### La boucle principale

> récolter → planter → fabriquer une potion → combattre → ramasser les os → ressusciter un serviteur → le serviteur récolte → (recommencer)

- **Récolter** : les ressources sauvages proches de la cabane s'épuisent avec le temps. Planter permet de garantir un accès continu sans s'éloigner.
- **Combattre** n'est pas optionnel : une vague d'ennemis détruit ce qu'elle atteint si elle n'est pas repoussée.
- **Les serviteurs** prennent en charge une partie du travail, parce qu'un seul joueur ne peut pas à la fois défendre sa base et faire prospérer ses champs.

Une partie est conçue comme une **run bornée d'environ 1 h à 1 h 30**, pas comme un bac à sable infini (`GDD.md`, section 1).

### Se déplacer et agir

Le jeu est en vue à la première personne. Les touches par défaut sont adaptées à un clavier AZERTY : **Z Q S D** pour se déplacer, **Espace** pour sauter, **Maj gauche** pour courir (l'endurance permet une dizaine de secondes de course, puis se recharge après 4 secondes sans courir). La souris oriente le regard. Les flèches ne déplacent pas.

Deux clics résument presque toutes les actions :

- **Clic gauche** : action sur la cible visée (récolter un champ mûr, casser un arbre ou une pierre, etc.). Sinon, avec le bâton en main et un sort sélectionné, lancer ce sort. Sinon, attaque de base au corps à corps, gratuite.
- **Clic droit** : utiliser l'objet actif de la barre de raccourcis (planter des graines, poser une Necrospore, boire une potion, ouvrir l'inventaire avec la télécommande). Avec rien d'utilisable en main, un objet interactif visé reçoit le clic (c'est ainsi que la télécommande posée dans la cabane ouvre l'inventaire).

La **barre de raccourcis** en bas de l'écran compte 9 emplacements : molette ou touches 1 à 9 pour choisir. Le **bâton** (emplacement 8) et la **télécommande** (emplacement 9) y sont placés au départ ; ni l'un ni l'autre ne se jette ni ne se range dans l'inventaire.

### Récolter

Une plante se récolte immédiatement d'un clic gauche. Un arbre ou une pierre a de la santé : on les attaque (clic gauche) jusqu'à ce qu'ils cèdent, puis ils laissent tomber leurs ressources au sol. Il faut marcher dessus pour les ramasser ; si l'inventaire est plein, elles restent au sol (elles disparaissent au bout de 300 secondes). Les types de ressources sont : graine, blé, bois, pierre, potion, os et Necrospore.

### Planter

Prendre des **graines** en main (emplacement actif), viser un **champ vide** et faire un clic droit. Le champ pousse pendant 30 secondes (valeur par défaut), puis un clic gauche le récolte (graines et blé). Un champ qui n'est pas mûr ne réagit pas au clic gauche.

### Fabriquer au chaudron

Le chaudron transforme des ressources en un nouvel objet. Deux recettes existent dans le code :

1. 3 bois + 1 pierre + 2 blé → 1 **potion**.
2. des os + 1 potion → 1 **Necrospore**, l'objet qui sert à poser un serviteur.

Chaque recette demande 30 secondes de préparation. La sortie est déposée dans l'inventaire ; s'il est plein, le chaudron attend qu'une place se libère.

**État dans le jeu** : tant que l'interface de sélection des recettes n'existe pas, le chaudron n'est relié à aucune touche (voir l'encadré en haut de page). Les recettes et la préparation sont codées et testées ; l'accès par le joueur est ce qui arrive dans le build de rendu.

La **potion** peut aussi être bue : 10 secondes sans pouvoir se déplacer, puis 30 points de vie rendus, seulement si la santé n'est pas pleine. Changer d'emplacement, ouvrir un écran ou un clic gauche qui agit interrompt la boisson sans rien consommer.

### Les vagues d'ennemis

Les villageois envoient des **soldats** par le chemin qui monte à la cabane. Ils suivent ce chemin, puis attaquent les éléments de la base : bâtiments construits, serviteurs et autres objets destructibles de la zone de base. **Ils n'attaquent jamais le joueur lui-même.**

- Une vague apparaît soldat par soldat (un toutes les 1,5 seconde). Le chrono de la vague suivante (180 secondes aujourd'hui) ne démarre que quand tous les soldats de la vague en cours sont morts : on peut souffler et reconstruire entre deux vagues.
- La difficulté doit monter d'abord en nombre d'ennemis, puis en puissance. Aujourd'hui, la partie compte **20 vagues** de 3 soldats chacune : ce sont des valeurs provisoires, l'équilibrage est prévu (item 18 de `TODO.md`).
- Un soldat vaincu laisse des **os**.
- La sauvegarde automatique s'écrit à la fin de chaque vague.

**État dans le jeu** : dans le code actuel, le déclenchement automatique de la première vague (à la fin du tutoriel) n'est pas branché. Les vagues se lancent aujourd'hui avec une touche de test (**H**), prévue pour être supprimée avant la Release (`docs/DETTE_TECHNIQUE.md`, « Avant toute Release »). *À ajuster par l'orchestrateur selon la configuration du build.*

### Les sorts et le bâton

Les sorts ne se lancent qu'avec le **bâton en main**. Maintenir le **clic droit** ouvre la **roue des sorts** (le monde ralentit, la caméra se fige) ; déplacer la souris vers un secteur et relâcher sélectionne le sort. Relâcher sur le sort déjà sélectionné le désélectionne. Le clic gauche lance ensuite le sort choisi. Sans mana suffisante, c'est l'attaque de base gratuite qui part.

| Sort | Secteur de la roue (haut = emplacement 1, libre) | Effet | Coût en mana (valeurs de départ) |
|---|---|---|---|
| Gel | droite (emplacement 2) | le soldat visé ne bouge plus et n'attaque plus pendant 3 s | 30 |
| Feu | bas (emplacement 3) | 10 dégâts par seconde pendant 5 s sur le soldat visé ; annule un gel | 25 |
| Lumière | gauche (emplacement 4) | sort de zone autour du joueur (rayon de 600 unités) : aveugle les soldats pendant 5 s, ils ratent environ une attaque sur deux | 20 |

La réserve de mana est de 100, régénérée à 5 par seconde. Un soldat sous l'effet d'un sort prend une teinte (bleue pour le gel, rouge pour le feu, jaunâtre pour la lumière).

### Os, Necrospore et serviteurs

1. Ramasser les os laissés par les soldats.
2. Les combiner à une potion au chaudron pour obtenir une **Necrospore**.
3. Mettre la Necrospore dans l'emplacement actif de la barre, viser le sol et faire un clic droit : un **serviteur** apparaît, dans la limite d'un point de sol valide à moins de 3 mètres.
4. Le serviteur erre dans la zone de base. Pour lui donner du travail, ouvrir l'écran serviteurs avec **Tab** : deux colonnes, les serviteurs non assignés à gauche, une section par tâche à droite. On sélectionne un serviteur par un clic, puis on clique sur la colonne voulue.

Deux tâches existent :

- **Récolte de champ** : le serviteur récolte les champs mûrs et les replante avec les graines de l'inventaire partagé. Il dépose le rendement directement dans l'inventaire, et ne récolte que si tout le rendement y rentre.
- **Attaque / défense** : le serviteur poursuit et frappe les ennemis présents dans la zone de base.

Un serviteur assigné retourne errer quand il n'a plus rien à faire. Un serviteur tué pendant une vague disparaît définitivement, sans restituer d'os. Un serviteur n'a accès qu'à l'inventaire partagé, jamais à la barre de raccourcis du joueur.

### L'inventaire

**E** ouvre l'inventaire (27 emplacements partagés avec les serviteurs, plus la barre de raccourcis du joueur) ; le jeu est en pause. On manipule les piles à la souris, « à la Minecraft » : glisser-déposer, clic droit pour prendre la moitié d'une pile, Maj + clic pour transférer entre l'inventaire et la barre, **A** pour jeter un objet. Le détail est dans le tableau des contrôles du [`README.md`](../README.md).

### La vue de gestion et la construction

**B** bascule en **vue de dessus** sur la base. Le jeu est en pause et la zone de base est teintée au sol. Cette vue est **refusée en silence pendant une vague** : elle s'ouvre entre deux vagues.

- **Caméra** : Z Q S D pour la déplacer, clic molette maintenu et souris pour la faire pivoter, molette pour zoomer.
- **Construire** : choisir un bâtiment dans la barre en bas de l'écran (aujourd'hui, le **mur** : 2 bois + 2 pierre, valeurs provisoires), puis le poser avec le clic gauche. L'aperçu est vert si la pose est possible, rouge sinon. **R** tourne le bâtiment d'un quart de tour. Le clic droit annule.
- **Où construire** : uniquement dans la zone de base, sur une grille, sur une case libre et non occupée par le joueur ou un serviteur, sur un terrain pas trop pentu. Les cases du **chemin des ennemis sont verrouillées** : il est impossible de bloquer entièrement le chemin.
- **Déplacer** un bâtiment déjà posé : clic gauche dessus, puis le reposer. C'est gratuit, mais ce n'est pas un moyen de le réparer.
- **Démolir** : **Suppr** sur le bâtiment survolé. Le coût est rendu en entier si le bâtiment n'a jamais été abîmé, rien sinon.
- **Réparer** : bouton « Mode réparation » au-dessus de la barre. Les bâtiments se teintent du vert (intact) au rouge (très abîmé) ; un clic sur l'un d'eux le répare, pour un coût proportionnel à la santé manquante.

B ou Échap quitte la vue.

### Sauvegarder, régler, remapper

**Échap** ouvre le menu des paramètres (et met le jeu en pause), avec trois onglets :

- **Réglages** : le champ de vision (FOV), de 60° à 120°, 100° par défaut.
- **Sauvegardes** : trois emplacements manuels et un emplacement automatique (écrit à la fin de chaque vague, chargeable seulement). Créer et écraser sont impossibles pendant une vague.
- **Contrôles** : remappage de la plupart des touches.

La sauvegarde restitue notamment la position et l'état du joueur, l'inventaire, les serviteurs, l'avancement des vagues, les champs, les bâtiments et les ressources récoltées. Elle ne restitue pas encore les potions en cours, les sorts sélectionnés ni les champignons fracturés. Liste détaillée dans le [`README.md`](../README.md).

---

## 3. Contrôles essentiels

Touches par défaut (clavier AZERTY). La table complète, avec tous les cas particuliers, est dans le [`README.md`](../README.md).

| Action | Touche |
|---|---|
| Se déplacer / sauter / courir | Z Q S D / Espace / Maj gauche |
| Action contextuelle, lancer le sort sélectionné, attaque de base | Clic gauche |
| Utiliser l'objet actif (graines, Necrospore, potion, télécommande) | Clic droit |
| Roue des sorts (bâton en main) | Maintenir le clic droit, relâcher sur le sort |
| Choisir un emplacement de la barre | Molette ou 1 à 9 |
| Inventaire / serviteurs | E / Tab |
| Vue de gestion | B |
| Menu des paramètres et sauvegardes | Échap |

---

## 4. Gagner et perdre

### Perdre

- **Aujourd'hui, le joueur ne peut pas perdre** : les ennemis ne l'attaquent pas, et aucun objet dont la destruction mette fin à la partie n'est encore en jeu.
- **Prévu et en cours de développement** : la défaite arrive avec le **Heart** (voir l'encadré en haut de page). Dans le GDD, la destruction de cet objet est la **seule condition de défaite** : la run s'arrête et le joueur recommence depuis le début. Tout le reste est récupérable : un serviteur tué est perdu, un bâtiment détruit se reconstruit, un champ détruit redonne une graine (cette dernière règle est décidée mais pas encore implémentée, item 15 de `TODO.md`).
- La télécommande posée dans la cabane ne peut jamais être détruite par les ennemis.

### Gagner

**La victoire n'est pas encore implémentée** (items 16 et 17 de `TODO.md`). Ce qui est prévu, d'après le GDD (sections 2 et 4) :

- Le joueur ne rejoint jamais le village à pied. Une **zone de fin** devient accessible le long du chemin, avec un indicateur visuel.
- Elle se débloque de deux façons : en ayant survécu à un nombre de vagues (valeur à fixer par essais de jeu), **ou** en ayant tué les 20 vagues de la partie. Dans ce second cas, le village est vide : le joueur a gagné par défaut, même sans la puissance nécessaire.
- En entrant dans la zone, le joueur choisit entre **terminer la partie** et **continuer à jouer**.
- S'il termine, une cinématique montre le joueur et son armée conquérir le village. Elle existe en un petit nombre de variantes (petite, moyenne ou grande armée) selon le nombre de serviteurs. La victoire reste teintée par le fait que le joueur est l'antagoniste de l'histoire.
- À la fin d'une run, des récompenses cosmétiques de méta-progression sont prévues, calculées sur le nombre de vagues survécues.

Ce qui existe déjà côté code : le spawner de vagues émet bien un signal `OnAllWavesCleared` après la dernière vague, mais rien ne l'utilise encore.

---

## Pour aller plus loin

- [`README.md`](../README.md) : présentation, 3C, table des contrôles complète, sauvegardes.
- [`GDD.md`](../GDD.md) : intention de conception (boucle, monde, level design, direction artistique).
- [`documentation-technique.md`](../documentation-technique.md) : architecture du code par système.
- [`TODO.md`](../TODO.md) : ce qui reste à faire, dans l'ordre.
- [`docs/DETTE_TECHNIQUE.md`](DETTE_TECHNIQUE.md) : limites connues et dette technique.
