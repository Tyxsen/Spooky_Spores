# GDD — Spooky_Spores

Document de conception complet du jeu : pourquoi chaque mécanique existe, comment elles s'articulent entre elles, et ce qui doit guider les décisions de level design et de contenu à venir.

Contrairement à [`documentation-technique.md`](documentation-technique.md), qui décrit le code et les systèmes **tels qu'ils existent**, ce document décrit **l'intention** derrière le jeu — la fiction, le monde, la progression du joueur, et les règles qui doivent trancher une décision de conception sans avoir à improviser à chaque fois.

**Statut** : rédaction terminée (démarrée le 2026-10-26, close le 2026-11-03). La file d'attente des mécaniques est dans `TODO.md`.

**Document complet et autonome** : ce GDD doit pouvoir se lire seul, sans avoir à ouvrir d'autres fichiers pour comprendre le jeu. Le 3C ([`README.md`](README.md)) et l'architecture technique actuelle ([`documentation-technique.md`](documentation-technique.md)) sont donc recopiés ici quand ils sont nécessaires à une section, même si l'information existe déjà ailleurs. Ces deux fichiers restent les sources canoniques de leurs propres domaines : en cas de changement d'une valeur (vitesse, FOV, implémentation...), il faut répercuter la mise à jour dans les documents concernés.

Non dupliqué : le backlog, le planning et la dette technique ([`TODO.md`](TODO.md), [`docs/DETTE_TECHNIQUE.md`](docs/DETTE_TECHNIQUE.md)) — ce n'est pas de la conception, c'est du suivi de projet, qui n'a pas sa place ici.

---

## 1. Boucle de jeu et progression

### Le tutoriel comme première boucle complète

Le joueur apparaît dans la cabane abandonnée en exilé ordinaire, sans pouvoir — pas encore nécromancien. Une zone d'exploration courte et linéaire (rien d'autre à y faire, pas besoin de bloquer techniquement les systèmes de jeu) le mène jusqu'au sous-sol caché (voir section 2), où il découvre l'objet maudit. Cette découverte, racontée avec les outils déjà en place (`AStoryTrigger`/`WBP_StoryText`, du texte pour l'instant — pas une cinématique montée, qui reste du ressort du Bloc 3), le fait devenir nécromancien et débloque le tutoriel.

Une série de quêtes guide ensuite le joueur à travers un **premier passage complet de la boucle de jeu principale** : récolter une première ressource à la main, planter, préparer une première potion au chaudron, puis affronter la toute première vague d'ennemis (déclenchée à la fin du tutoriel), récupérer les os laissés au sol, ressusciter un premier serviteur, et lui assigner une tâche.

**Choix de conception — le tutoriel utilise les systèmes réels, pas une version dédiée** : la première vague, la première résurrection et le premier serviteur sont mis en scène par des marqueurs de quête sur les mécaniques génériques déjà prévues (vagues, résurrection, assignation de tâches), pas par un système parallèle « spécial tutoriel ». Objectif : un seul système à maintenir et équilibrer, cohérent avec le principe déjà appliqué dans le code (composition générique plutôt que système dédié à chaque cas, voir `documentation-technique.md` section 11).

### La boucle principale

récolter → planter → fabriquer (chaudron, et d'autres systèmes à venir) → combattre → ressusciter → assigner des tâches aux serviteurs → récolter.

Ce qui pousse le joueur à avancer à chaque étape n'est pas uniforme :
- **Récolte → plantation** : nécessité, pas incitation. Les ressources sauvages à proximité de la cabane s'épuisent avec le temps ; planter dans son propre territoire garantit un accès continu sans avoir à s'éloigner (et s'éloigner devient plus risqué à mesure que les vagues progressent).
- **Fabrication** : transforme les ressources brutes en progression concrète (potions, et d'autres usages à venir).
- **Combat** : obligatoire, pas un choix. Une vague d'ennemis détruit ce qu'elle atteint si le joueur ne la repousse pas (voir « enjeu et conditions d'échec » ci-dessous).
- **Résurrection → serviteurs** : nécessité de temps, pas curiosité. Un seul joueur ne peut pas à la fois défendre sa base et faire prospérer ses champs ; les serviteurs prennent en charge une partie du travail pour le libérer.

### Rythme : une run bornée, pas une partie infinie

La partie se joue en **une run d'environ 1h à 1h30**, pas une partie persistante infinie. Une run se termine par une victoire (voir l'objectif de fin, section 2) ou une défaite (destruction du noyau). Les deux issues débloquent des récompenses de méta-progression — cosmétiques pour le joueur et/ou la cabane, calculées sur le nombre de vagues survécues pendant la run — qui donnent envie de relancer une nouvelle run plutôt que de continuer la même indéfiniment.

**Choix de conception — pourquoi une run bornée plutôt qu'un bac à sable persistant** : évite le risque qu'une boucle qui ne fait que « grossir » (plus de champs, plus de serviteurs, vagues plus difficiles) finisse par lasser faute de nouveauté. Avec une durée connue à l'avance, la difficulté et les débloquages (nouveaux sorts, nouveaux bâtiments — file d'attente `TODO.md`) peuvent être calibrés sur un rythme précis, plutôt que de devoir inventer indéfiniment du contenu pour soutenir une progression sans fin.

### Déclenchement des vagues

La toute première vague attend que le joueur ait terminé le tutoriel. Ensuite, chaque vague suivante arrive après un **chrono qui ne démarre qu'une fois tous les ennemis de la vague en cours tués** : le joueur peut ainsi se reposer et refaire sa base, qui a pu être détruite entre-temps. Le rythme dépend donc de la vitesse à laquelle le joueur vient à bout d'une vague — pas de seuil de progression à atteindre. La difficulté augmente d'abord en **quantité** d'ennemis, puis en **puissance**, à mesure que la run avance.

### Enjeu et conditions d'échec

Le joueur est **invincible** : les ennemis n'attaquent jamais le joueur lui-même, seulement les serviteurs et les bâtiments de sa base. Pendant une vague, le joueur agit uniquement via ses sorts, pour protéger ce qui peut être détruit.

- **Serviteurs** : peuvent être tués pendant une vague. Un serviteur tué disparaît définitivement — pas de restitution d'os à sa mort, pour éviter qu'un joueur puisse sacrifier des serviteurs à volonté afin d'en fabriquer d'autres sans coût réel.
- **Bâtiments secondaires** (champs, clôtures...) : leur destruction n'est qu'une perte temporaire, il faut les reconstruire. Un champ détruit redonne une graine au joueur, pour qu'il ne perde jamais définitivement l'accès à une ressource. Si l'inventaire est plein, la graine apparaît au sol aux pieds du joueur, comme le drop d'un objet détruit (Timéo, 2026-12-02 : « Je voudrais que la graine spawne aux pieds du joueur comme si elle avait drop d'un objet détruit, comme l'inventaire est plein »).
- **Le noyau** : objet unique du monde, lié à l'origine du joueur en tant que nécromancien (détail narratif : section 2). Sa destruction est la seule condition de défaite : la run s'arrête, le joueur recommence une nouvelle run depuis le début.

### Le recyclage des ressources (éviter les impasses)

Principe : une ressource ne doit jamais devenir totalement inutile une fois son besoin initial comblé — mais chaque ressource règle ce problème à sa manière, plutôt que via un système générique unique :
- **Bois / pierre** : la reconstruction des bâtiments détruits par les vagues est un puits de consommation continu — pas besoin de mécanique dédiée.
- **Graines** : l'inventaire partagé est maintenant limité (27 slots, voir section 4) : un surplus de graines occupe des slots, il n'est plus gratuit. Reste à revérifier, par playtest, si cette limite suffit à régler le cas du surplus ou si une règle propre aux graines est nécessaire (non tranché).
- **Os** : les ennemis plus forts (plus rares) donnent des os de meilleure qualité, qui servent à ressusciter des serviteurs plus efficaces — c'est la voie principale. En complément, un surplus de petits os peut être converti vers l'équivalent d'un os de meilleure qualité, mais à un taux volontairement défavorable : cette conversion est un pis-aller pour qu'un stock de petits os ne devienne jamais un pur déchet, pas un substitut à la chasse aux ennemis forts (sinon la rareté des bons os perdrait tout son sens). Chaque conversion produit un **nouveau serviteur indépendant** (pas une amélioration rétroactive d'un serviteur existant). **Détail d'implémentation restant (lieu de la conversion — chaudron ou mécanique séparée) à trancher en section 4, voir dépendance avec l'UI de sélection de recette.**
  **Sacrifice volontaire d'un serviteur** : en complément, le joueur peut aussi sacrifier de son plein gré un serviteur existant (hors combat, à son initiative) contre un remboursement partiel en os — toujours inférieur au coût de création initial. Objectif : pouvoir se débarrasser d'un serviteur jugé trop faible sans que ce soit gratuit, sans pour autant être aussi punitif qu'une mort au combat (qui ne redonne jamais rien). Les deux règles coexistent volontairement, avec deux intentions différentes : empêcher un farming d'os sans coût (mort au combat) d'un côté, permettre un vrai choix de gestion de son armée à un coût réel (sacrifice volontaire) de l'autre.

---

## 2. Monde et factions

### Qui sont les villageois, et pourquoi ils attaquent

Des gens ordinaires d'un village voisin, sans organisation militaire particulière au départ. Ils remarquent la présence du joueur devenu nécromancien et la puissance qu'il accumule, et décident de l'arrêter avant qu'il ne devienne trop dangereux. Les premiers envoyés ne reviennent jamais ; à mesure que le temps passe sans nouvelles, le village envoie des groupes de plus en plus nombreux, puis de plus en plus puissants — ce qui justifie directement, dans la fiction, l'escalade mécanique des vagues (nombre d'abord, puissance ensuite, voir section 1). Plus la run avance, plus le village « se vide » de ses défenseurs, ce qui prépare aussi la logique du déblocage de la fin de partie (voir plus bas).

**Choix narratif — le joueur est un vrai antagoniste** : il ne pille pas les ressources du village, mais menace de tout détruire. Le village se défend légitimement ; ce n'est pas une agression irrationnelle de leur part. Conséquence à garder en tête pour la direction artistique (section 5) : la fin de partie ne doit pas être jouée comme une victoire purement triomphante.

### L'origine du joueur

Le joueur vivait autrefois dans ce village, avant d'en être exilé — la raison exacte n'est pas encore décidée, et rien n'indique qu'elle ait besoin de l'être : c'est ce que le joueur fait *après* son exil (lever une armée, menacer de tout détruire) qui justifie la réaction du village, pas l'exil en lui-même. Après son exil, il tombe sur une cabane abandonnée et s'y installe.

En explorant les environs, il découvre un sous-sol caché sous la cabane, où l'ancien occupant (voir ci-dessous) pratiquait secrètement la nécromancie. Il y trouve un objet maudit qui lui donne le pouvoir de devenir nécromancien à son tour. Habité par l'envie de vengeance contre le village qui l'a rejeté, il décide de lever une armée de serviteurs pour le conquérir.

**Le noyau** (défini en section 1 comme condition de défaite) est cet objet maudit, ou ce qu'il en reste une fois son pouvoir déployé — visuel exact à préciser plus tard, pas bloquant pour l'instant.

### La cabane et son passé

La cabane appartenait à un ancien moine du village, mort de vieillesse ; personne n'a voulu la récupérer après sa mort, et elle s'est progressivement dégradée. Le moine pratiquait lui-même la nécromancie en secret, dans un sous-sol caché sous la cabane — c'est là que le joueur trouve l'objet maudit. Ce lien explique pourquoi un objet aussi dangereux se trouvait justement à cet endroit, plutôt que n'importe où ailleurs.

**Choix technique — pas de refonte de la cabane existante** : l'extérieur de la cabane (déjà construit et fusionné, voir `documentation-technique.md` section 10) reste inchangé — une cabane modeste convient très bien à un moine vivant simplement. Le sous-sol est un **ajout**, pas une reconstruction : une pièce indépendante plutôt qu'une excavation du Landscape existant (creuser une vraie grotte dans un terrain déjà sculpté est une opération technique risquée, à éviter). La solution la plus simple : une petite pièce fermée construite avec la même technique que la cabane elle-même (géométrie simple, assets d'environnement achetés), reliée à l'extérieur par une trappe ou une porte — pas une vraie excavation du terrain. Détail d'implémentation exact à trancher quand cette tâche arrivera dans la file d'attente, pas maintenant.

### Ce que signifie « conquérir le village »

Le joueur n'atteint jamais physiquement le village — il n'y a pas de niveau d'assaut jouable. Dans la continuité du chemin qui descend de la colline (déjà prévu, voir `documentation-technique.md` section 10), une zone de fin devient accessible une fois le joueur suffisamment puissant (seuil exact — nombre de serviteurs ou de vagues survécues — à trancher en section 4). Le joueur reçoit un indicateur quand cette condition est remplie. En entrant dans cette zone, il déclenche un choix : terminer la partie maintenant, ou continuer à jouer normalement.

S'il choisit de terminer, une cinématique montre le joueur et son armée conquérir le village, et la run se termine sur une victoire — teintée par le fait que le joueur reste, de son plein gré, l'antagoniste de cette histoire (voir plus haut).

**Choix de conception — quelques variantes à seuils, pas une variation continue** : la cinématique varie selon la performance (nombre de serviteurs, vagues survécues), avec davantage d'alliés visibles et davantage de victimes montrées côté village pour une run plus aboutie — ça renforce le ton antagoniste posé plus haut. Mais plutôt qu'une population dynamique de la séquence pilotée en direct par les données de sauvegarde (lourd techniquement, et toujours du ressort du Bloc 3), on vise un **petit nombre de variantes distinctes** (ex : petite / moyenne / grande armée), choisies par un seuil.

**Conséquence** : pas de village jouable ni de patrouilles de soldats à construire, seulement une zone de déclenchement et une cinématique.

---

## 3. Piliers de level design

3 à 4 règles simples qui doivent guider chaque espace construit, pour pouvoir juger une décision de level design sans avoir à repartir des principes à chaque fois.

### Le retour a un coût, pas l'éloignement en lui-même

Les ressources sont réparties de façon globalement uniforme sur toute la carte (hors chemin d'accès, voir pilier suivant) — pas de densité volontairement décroissante avec la distance à la base. Le risque ne vient donc pas d'une carte conçue pour punir l'éloignement, mais d'un mécanisme déjà posé en section 1 : les ressources sauvages proches de la cabane s'épuisent avec le temps, ce qui pousse naturellement le joueur à s'aventurer plus loin — où le vrai risque devient le temps nécessaire pour revenir défendre la base en cas de vague, pas une menace directe sur place.

**Conséquence concrète pour le placement** : un nœud de ressource peut être placé n'importe où sur la carte tant que ça reste cohérent avec l'environnement (pas d'arbre planté en plein milieu du chemin praticable) — y compris loin de la base. Pas de zone « riche » artificiellement réservée aux abords immédiats de la cabane.

### Le chemin d'accès reste toujours praticable

Il n'existe qu'un seul chemin reliant la cabane au village (celui déjà sculpté dans le Landscape, voir `documentation-technique.md` section 10), et ça restera le cas — pas de pluralité de fronts à défendre prévue. Ce chemin doit rester **impossible à bloquer entièrement** par une construction du joueur : le murer reviendrait à neutraliser toutes les vagues sans effort, ce qui viderait le combat de son enjeu.

**Choix de conception — système de construction en grille** : le système de construction (vue top-down, section 4 « Vue de gestion top-down et construction de base ») repose sur une grille de cases virtuelles, comme dans un city-builder. Les cases correspondant au chemin sont marquées non constructibles en permanence (affichées en rouge dans l'interface de placement : l'aperçu du bâtiment passe au rouge) — pas de règle de « largeur minimale à préserver » à vérifier au cas par cas : la contrainte est déjà résolue par la grille elle-même, une case est soit constructible, soit non, sans dégradé possible.

### Une colline, pas un monde ouvert

L'espace explorable reste borné à la colline et ses abords immédiats — assez pour une vraie variété de ressources et un aller-retour qui a un coût réel (pilier précédent), mais pas une carte ouverte étendue à explorer. Toute extension de l'espace construit doit être justifiée par un besoin mécanique concret (une ressource de plus à placer, par exemple), pas par du remplissage.

**Point ouvert, pas bloquant pour ce document** : une zone jouable bornée s'arrête quelque part — reste à décider comment habiller ce qui se trouve au-delà pour éviter un vide visuel (forêt dense formant un horizon naturel, brouillard de distance, relief qui ferme la vue...). Détail à trancher au moment de construire concrètement ces abords, pas maintenant.

---

## 4. Mécaniques et leurs dépendances

Liste des mécaniques déjà en place et à venir, et comment elles dépendent les unes des autres. Cette section tranche aussi les deux points laissés ouverts en sections 1 et 2 (lieu du rituel de résurrection, seuil de déblocage de la fin).

### Déjà en place (détail complet : `documentation-technique.md`)

Interaction et manipulation physique (grab/lancer : code en place, débranché des touches jusqu'au sort du bâton), récolte de ressources (nœuds → drops), plantation (`AFieldPlot`), chaudron (deux recettes : ressources → potion, os + potion → Necrospore ; code en place, débranché des touches jusqu'à son menu), composant de santé générique, mana, bâton et roue des sorts, premier sort provisoire, environnement de base (colline, cabane, clôture délimitant le territoire), soldat ennemi (suit un chemin, attaque, laisse des os), résurrection (chaudron → Necrospore, pose d'un serviteur par clic droit avec la Necrospore en main), zone de base, errance des serviteurs, menu d'assignation des tâches, récolte de champ par les serviteurs assignés (le serviteur crédite directement l'inventaire partagé de la base et ne récolte que si tout le rendement y rentre), inventaire partagé de la base limité (voir plus bas), combat des serviteurs assignés « attaque/défense » (ils poursuivent et frappent les ennemis de la base ; les soldats peuvent les cibler, un serviteur tué disparaît sans os).

### De la mort du soldat au serviteur assigné

**Chaîne de résurrection** : l'idée initiale (« potion + cadavre = serviteur », interaction directe sur le cadavre) ne tient plus depuis que la section 1 fait des os une ressource à paliers de rareté, stockable et convertible — une ressource qu'on stocke ne peut pas aussi être une interaction instantanée. Chaîne retenue :

1. Un soldat ennemi vaincu (soldat ennemi, déjà en place) laisse tomber des **os** au sol : une nouvelle entrée dans `EResourceType` (aux côtés de Seed, Wood, Stone), qui réutilise telle quelle l'architecture de récolte déjà en place (`AResourceDrop`) — aucun nouveau système, juste un type de plus.
2. Au chaudron, une **recette dédiée** transforme des os + une potion en un objet de résurrection. Le palier exact de serviteur obtenu selon la quantité/qualité des os utilisés est un détail d'équilibrage à définir au moment de l'implémentation, pas maintenant.
3. Le résultat de la recette est un **objet ajouté à l'inventaire partagé de la base** (comme un œuf de monstre dans Minecraft) — pas un serviteur qui apparaît directement dans le monde.
4. Le joueur le pose librement, n'importe où, directement depuis le personnage — pas via la grille de construction des bâtiments (vue top-down, voir plus bas) : un serviteur se déplace tout seul une fois posé, une grille rigide n'a pas de sens pour lui.
5. À la pose, le serviteur apparaît et erre sans tâche dans la zone de la base, jusqu'à être assigné (voir ci-dessous). S'il est posé en dehors de cette zone, il y retourne automatiquement.

**Zone de base** : elle existe (`ABaseZone`, `documentation-technique.md` section 13), un volume (`UBoxComponent`) calé sur la clôture `BP_Fences`. Il sert à la fois de limite pour les serviteurs errants et de périmètre pour la vue de gestion top-down (voir plus bas).

### Assignation des tâches aux serviteurs

Menu dédié (onglet Serviteurs de l'écran inventaire, ouvert par Tab), deux colonnes : à gauche les serviteurs non assignés, à droite une section par catégorie de tâche (« attaque/défense », « récolte de champ », d'autres à ajouter au fil des besoins), chacune listant les serviteurs qui lui sont actuellement affectés. Glisser-déposer un serviteur d'une colonne à l'autre change son affectation.

**Conséquence** : la récolte automatique découle de l'assignation à la catégorie « récolte de champ », pas d'un comportement indépendant sans supervision du joueur.

**Errance de fond** : l'assignation n'enlève pas l'errance. Un serviteur assigné ne la quitte que s'il y a quelque chose à faire (un champ à gérer, un ennemi à tuer) et y revient dès qu'il n'y a plus rien, en attendant de nouvelles choses à faire.

### Inventaire partagé de la base

L'inventaire est un **inventaire partagé en remote**, à distance : celui du joueur et celui des serviteurs, qui y piochent (pour replanter) et y déposent leur récolte.

- **Forme** : un inventaire de type Minecraft, 3 barres de 9 slots, plus une 4ᵉ barre de 9 slots qui est la **barre de raccourcis du joueur**. Les serviteurs n'ont accès qu'à l'inventaire partagé, jamais à la barre de raccourcis : le joueur y met à l'abri ce qu'il ne veut pas leur laisser. Les ressources se rangent par piles, avec une taille de pile propre à chaque type (les valeurs sont des placeholders, `docs/DETTE_TECHNIQUE.md`).
- **L'objet « télécommande »** : l'accès à l'inventaire est un objet spécifique, présent dans la barre de raccourcis (au slot 9 par défaut, déplaçable dans la barre, jamais jetable ni rangeable dans l'inventaire) pour y accéder à distance (en main, le clic droit ouvre l'inventaire), et qui existe aussi posé dans la base : le viser et faire un clic droit ouvre le même écran. Il ne peut **jamais être détruit par les ennemis**, contrairement au noyau du joueur dont la destruction fait perdre la partie.
- **Récolte** : quand c'est un serviteur qui récolte, rien n'apparaît au sol : le rendement s'ajoute directement à l'inventaire, et il ne récolte que si tout le rendement y rentre. Quand c'est le joueur, les drops tombent au sol comme avant ; s'il n'a pas la place, ils restent sous ses pieds, sans être récoltés, tant qu'il ne fait pas de la place. Le joueur plante avec les graines de sa barre de raccourcis : graines en main (emplacement actif), clic droit sur un champ vide ; ça ne change que pour le serviteur.
- **Manipulation** : l'inventaire se manipule « à la Minecraft » : une pile prise au curseur (clic droit : la moitié arrondie au supérieur), déposée un par un ou fusionnée, des transferts rapides entre l'inventaire et la barre, des échanges avec la barre au clavier. Le joueur peut **jeter** 1 objet ou toute une pile : le drop apparaît tout de suite devant lui et part dans la direction de son regard, comme un objet qu'on casse. La télécommande ne se divise ni ne se jette.
- **Sortie du chaudron** : si elle ne rentre pas dans l'inventaire, le chaudron reste prêt (`Ready`) jusqu'à ce qu'il y ait de la place.
- **Champ détruit, inventaire plein** : tranché (section 1, « Bâtiments secondaires ») : la graine tombe au sol aux pieds du joueur. Aucune autre règle de la section 1 n'est connue pour être affectée par la limite ; à revérifier au playtest.

### Vue de gestion top-down et construction de base

À l'entrée dans cette vue, **le jeu se met en pause** — la gestion de la base (construction, assignation des tâches) ne se fait jamais sous la pression d'une vague en cours. L'accès est donc **refusé pendant une vague** : la touche ne fait rien, sans message ni son (décision de Timéo : « Un refus silencieux est très bien, plus tard je pense qu'il y aura la touche visible à l'écran et le joueur verra qu'elle est grisée. »). « Hors combat » suit le même critère que la sauvegarde des paramètres : aucune vague active (entre deux vagues, la vue s'ouvre).

**Caméra libre, comme dans un éditeur de niveau** (Timéo : « type planet coaster, c'est à dire comme dans un éditeur de niveau, on peut se déplacer à notre bon vouloir ») : ZQSD déplace la caméra « en fonction de la direction de la caméra », le clic molette fait pivoter la caméra, la molette zoome. Les touches de déplacement suivent le choix du joueur (ZQSD ou WASD) dans les paramètres de contrôles. La caméra reste confinée à la base et à une marge autour, pour ne pas se perdre : la construction n'a lieu que dans la base.

**Marquage de la base et joueur visible** : la zone de la base est marquée au sol, visiblement, pendant la vue (Timéo : « J'aimerais un marquage visible de à quoi ressemble la zone de la base, le joueur pourra construire que dedans »). Le joueur reste visible en pause, figé (Timéo : « c'est juste comme si on enlevait la caméra de la tête du joueur »).

**Choix de conception — construction façon city-builder (Planet Coaster)** : complète le pilier B de la section 3 (grille de cases, chemin verrouillé en non constructible). Depuis cette vue, le joueur place un bâtiment avec un aperçu de validité (vert/rouge selon la case), peut le faire pivoter, et peut déplacer ou retirer un bâtiment déjà posé. La vue top-down n'a de sens que pour ce système de construction, mais les deux sont livrées en deux temps : la vue (entrée gardée, pause, caméra libre, marquage de la zone) est livrée **avant** les bâtiments (Timéo : « L'item 13 je préfère le traiter seul. »), la construction (grille, placement, sélection au clic gauche) venant ensuite dans cette vue, et livrée depuis.

**Choix de conception — règles de la construction** (décidées avec Timéo, valeurs de départ provisoires) :
- **Choix et pose** : le joueur choisit un bâtiment dans une barre dédiée, séparée de la barre de raccourcis d'inventaire ; chaque bâtiment a un coût en ressources, payé sur l'ensemble du stock du joueur (barre de raccourcis puis inventaire). Après une pose il reste en pose tant qu'il peut payer le suivant (*« Ta proposition me convient oui »*). Une pose est refusée hors de la zone de base, sur une case du chemin verrouillé, sur une case occupée, ou si le joueur ou un serviteur se trouve dessus ; un coût impayable laisse l'aperçu tel quel et refuse la pose.
- **Chemin verrouillé** : une case dont le centre est à moins d'une demi-largeur du chemin des ennemis (300 unités au départ, à régler en playtest) ne peut jamais recevoir de bâtiment, ce qui garantit que le chemin reste praticable (section 3).
- **Déplacement gratuit** : reprendre un bâtiment déjà posé pour le poser ailleurs ne coûte rien et lui garde sa santé ; ce n'est pas un moyen de le réparer.
- **Démolition remboursée si le bâtiment n'a jamais été touché** : le coût entier revient au joueur (le reste tombe à ses pieds si le stock est plein) ; un bâtiment qui a déjà subi des dégâts, même réparé depuis, ne rend rien (`bTouched`, jamais remis à faux). Un bâtiment détruit par les ennemis ne rend rien.
- **Réparation à coût proportionnel** : en mode réparation, les bâtiments se teintent du vert (santé pleine) au rouge selon leur santé et un clic répare à pleine santé contre une part du coût : `ceil(coût x santé manquante)` par ressource, au moins une unité de chaque type dès qu'il manque un peu de santé. Timéo : *« Je préfère le cout proportionnel »*. Un bâtiment intact n'a rien à réparer.
- **Bâtiments ciblés** : les ennemis attaquent les bâtiments comme les autres destructibles de la base.

### Déblocage de la zone de fin

Condition de déblocage : un **nombre de vagues survécues** (valeur exacte non fixée ici, à régler par playtest une fois le rythme des vagues calibré). Le nombre de serviteurs au moment du déclenchement ne conditionne pas ce déblocage, il sert uniquement à choisir la variante de cinématique (petite/moyenne/grande armée, voir section 2) — un seul levier à équilibrer plutôt que deux à combiner.

**Victoire par défaut** : la partie compte **20 vagues par défaut** (valeur réglable). Si le joueur les tue toutes, la zone de fin lui est accessible même sans la puissance nécessaire : dans l'histoire, tous les villageois sont morts, il ne reste personne dans le village pour le défendre. Cette règle **s'ajoute** au seuil ci-dessus (le joueur peut toujours finir plus tôt, selon sa puissance), elle ne le remplace pas. La cinématique reste la même (variante choisie selon le nombre de serviteurs).

---

## 5. Direction artistique minimale

Ton, ambiance, références. Assez pour trancher si un choix (asset, couleur, son) colle au jeu ou pas, sans y repenser à chaque fois.

### Ton général

Pas de référence externe précise à citer ici (contrairement au level design, qui s'appuie sur Totten, section 3) — la direction reste volontairement simple : un jeu **sombre**, cohérent avec le ton nécromancien/abandonné déjà posé par l'éclairage actuel du niveau (Post Process Volume, Exposure Compensation négative, Directional Light faible, voir `documentation-technique.md` section 10). Un choix (asset, couleur, musique) qui alourdit ou édulcore ce ton sombre ne colle pas au jeu.

### Le contraste lumière comme principe récurrent

**Choix de conception** : le contraste déjà en place pour la cabane (lumière intérieure chaude tranchant avec l'extérieur sombre) devient une règle générale, pas un choix local isolé — la lumière sert de signal de sécurité, pas seulement de décor :
- **Zones sûres / proches de la base** : lumière chaude, contrôlée (feux, lanternes, lumière intérieure).
- **Zones sauvages / éloignées** : teintes froides, sombres, peu éclairées.

Ça donne une traduction visuelle directe au pilier de level design « le risque vient de l'éloignement » (section 3) — sans texte ni UI, la lumière seule doit déjà faire sentir au joueur qu'il s'éloigne de la sécurité.

### Progression visuelle des ennemis

Au début d'une run, les soldats envoyés par le village sont peu équipés (armure légère ou absente, armement rudimentaire) — cohérent avec des gens ordinaires sans armée organisée (section 2). Au fil des vagues, leur équipement devient progressivement plus complet et plus menaçant. Cette progression visuelle traduit concrètement l'escalade déjà décidée en section 1 (quantité d'abord, puissance ensuite) : le joueur doit pouvoir *voir* la difficulté monter, pas seulement la ressentir dans les chiffres.

### Identité visuelle des serviteurs — point ouvert, non bloquant

Pas encore tranché (squelette, cadavre réanimé, autre forme) — à décider au moment de sourcer les assets, probablement en réutilisant la même logique que la cabane (géométrie simple + assets d'environnement achetés, voir section 3). Pas bloquant pour ce document.

### Son

Direction minimale, à affiner plus tard (en discussion avec un musicien) : ambiance sonore discrète en exploration/gestion, montée de tension (musique et/ou son) pendant les vagues, pour marquer clairement la bascule entre les deux états du jeu.
