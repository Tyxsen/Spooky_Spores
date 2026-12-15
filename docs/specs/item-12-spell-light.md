# Spec — Sort 4 : lumière (zone, aveuglement)
Item TODO : 12 | Branche : feature/spell-light | Statut : brouillon

## Objectif
Un 3e sort du bâton, emplacement 4 de `SpellSlots` : un flash de lumière **autour du joueur** qui aveugle les soldats proches, lesquels ratent une partie de leurs attaques (README : « aveuglement »). Premier sort de zone, il réutilise le socle d'effets d'état (item 11, `documentation-technique.md` section 20). Décisions de Timéo : emplacement 4, zone centrée sur le joueur, valeurs = placeholders (équilibrage à l'item 18).

## Comportement
- **Zone** : `USpellDefinition::AreaRadius` > 0 = sort de zone centré sur la position de l'acteur lanceur ; 0 (défaut) = cible unique, comportement actuel inchangé (gel, feu).
- **Résolution** : au `HitDelay` (`ResolveHit`), sans visée ni cible requise : la mana est dépensée même si personne n'est dans le rayon. Rayon figé au lancer (comme l'effet et les dégâts).
- **Cibles** : `UEnemyRegistrySubsystem::GetLivingEnemies()` filtrés par distance 3D (acteur lanceur vers acteur ennemi) `<= AreaRadius`. Pas de requête physique ni de canal (choix technique : registre existant, déterministe en test). Les serviteurs et destructibles ne sont jamais ciblés.
- **Par cible** : `ApplyDamage(Damage)` si `Damage > 0`, puis `ApplyEffect` (même chemin que `ApplyLastCastEffect`). Le sort de lumière a `Damage` 0.
- **Aveuglement** : `UStatusEffectDefinition::MissChance` (0..1, défaut 0). Un effet aveuglant = un DataAsset avec `MissChance` > 0, sans bloquer déplacement ni attaque.
- **Cumul** : même effet réappliqué = rafraîchi, jamais cumulé (règle du socle, inchangée). Effets différents portant une `MissChance` : le **max** s'applique (choix technique : KISS, pas de dérive vers 100 %).
- **Agrégat** : `UStatusEffectComponent::GetAttackMissChance()` = max des `MissChance` des effets actifs, 0 si aucun.
- **Raté** : `AEnemyAIController::HandleAttackTimer`, après les tests existants (cible vivante, `IsAttackBlocked`, portée), tire `RollAttackMiss(GetAttackMissChance())` ; raté = `Attack` non appelé, le timer continue (prochain essai à `AttackInterval`), aucun dégât, le soldat reste engagé sur la même cible.
- **Tirage** : `protected virtual bool RollAttackMiss(float MissChance) const` = `FMath::FRand() < MissChance` (couture de test, modèle `RequestMoveToTarget`). `FRand` ∈ [0,1) : 0 ne rate jamais, 1 rate toujours.
- **Repère** : `SpellDebug::DrawMarker(World, position du lanceur, AreaRadius, DebugColor, 2 s)` à la résolution d'un sort de zone.
- **Sauvegarde** : aucun état à conserver (effets de 5 s, soldats jamais sauvegardés, vague verrouillant la sauvegarde ; sélection non sauvegardée). Aucun participant.
- **Time dilation** : non touché (propriétaire unique : `USpellWheelComponent`). Pas de nouveau binding ni rangée de `DA_KeyBindingCatalog`.

## Critères d'acceptation
- [ ] `GetAttackMissChance()` vaut 0 sans effet et la `MissChance` de l'effet actif ; avec deux effets (0.3 et 0.6) il vaut 0.6 ; l'un retiré, 0.3 ; la valeur retombe à 0 à l'expiration.
- [ ] Réappliquer le même effet aveuglant ne fait pas monter l'agrégat (reste égal à sa `MissChance`) et ne rediffuse pas `OnEffectStarted`.
- [ ] Un soldat aveuglé avec `MissChance` 1 en `Engage` à portée n'inflige aucun dégât sur plusieurs `AttackInterval` ; la même situation avec 0 inflige un coup par intervalle.
- [ ] Après la fin de l'aveuglement (`MissChance` 1), les coups reprennent sur la même cible.
- [ ] Un aveuglement n'empêche pas le déplacement (`IsMovementBlocked` faux) ni ne bloque `IsAttackBlocked`.
- [ ] Avec `RollAttackMiss` forcé (sous-classe de test) : un tirage « raté » saute le coup, un tirage « touché » le porte, et la valeur passée à `RollAttackMiss` est l'agrégat.
- [ ] Lancer un sort `AreaRadius` > 0 pose l'effet sur tout soldat vivant à distance `<= AreaRadius` du lanceur (y compris pile au rayon) et sur aucun soldat au-delà.
- [ ] Un sort de zone se résout sans cible visée, dépense sa mana, et n'affecte ni un soldat mort ni un serviteur ni un destructible.
- [ ] Un sort `AreaRadius` 0 garde son comportement (cible unique visée, aucun voisin affecté) : les Specs gel / feu existantes restent vertes.
- [ ] `DA_Spell_Light` et `DA_Effect_Blind` se chargent depuis le disque avec les valeurs ci-dessous, `DA_Spell_Light->Effect` pointe sur `DA_Effect_Blind`, et `SpellSlots[3]` du Character est `DA_Spell_Light`.

## API exposée
- `USpellDefinition` : `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell|Area", meta = (ClampMin = "0.0")) float AreaRadius = 0.0f;`
- `UStatusEffectDefinition` : `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Accuracy", meta = (ClampMin = "0.0", ClampMax = "1.0")) float MissChance = 0.0f;`
- `UStatusEffectComponent` : `UFUNCTION(BlueprintPure, Category = "StatusEffect") float GetAttackMissChance() const;`
- `AEnemyAIController` : `protected: virtual bool RollAttackMiss(float MissChance) const;`
- `USpellCastingComponent` : membre privé `LastCastAreaRadius` (figé au lancer) ; pas de nouvelle UFUNCTION publique (les tests passent par `TryCastSpell` + ticks de 0.05 s, comme `SpellEffectSpec`).

## Valeurs réglables (placeholders, item 18)
`DA_Spell_Light` : `ManaCost` 30, `Damage` 0, `AreaRadius` 600 (6 m), `DebugColor` jaune, `Effect` = `DA_Effect_Blind`.
`DA_Effect_Blind` : `Duration` 5 s, `MissChance` 0.5, ne bloque rien, n'annule rien.

## Cas limites
- Sort de zone sans `Interaction` component sur le lanceur : la zone se résout quand même (la branche zone passe avant la visée dans `ResolveHit`).
- Soldat tué par `Damage` d'un sort de zone en cours de boucle : la boucle travaille sur le tableau copié par `GetLivingEnemies`, effet ignoré sur un acteur invalide.
- Aveuglé pendant `Transit` : aucune conséquence (le tirage n'a lieu qu'en `Engage`, à portée).
- Rayon dépassé de 1 uh : non affecté ; mesure acteur-à-acteur, non à la surface de capsule (doute : à valider en PIE avec 600).
- Soldat hors rayon lors de la résolution mais dans le rayon au lancer : seule la position à `HitDelay` compte.

## Périmètre de fichiers
Modifier : `Source/Spooky_Spores/Spells/SpellDefinition.h`, `Spells/SpellCastingComponent.h/.cpp`, `StatusEffects/StatusEffectDefinition.h`, `StatusEffects/StatusEffectComponent.h/.cpp`, `Enemies/EnemyAIController.h/.cpp`.
Créer (tests, `qa-test-writer`) : `Tests/BlindnessSpec.cpp` (agrégat, contrôleur), `Tests/SpellAreaSpec.cpp` (zone) ; assets de `SpellEffectSpec` à étendre (chargement des DataAssets).
Créer (éditeur, `bp-integrator`) : `Content/Spooky_Spores/Core/Spells/DA_Effect_Blind`, `DA_Spell_Light`. Modifier : `BP_FirstPersonCharacter` (`SpellSlots[3]`).
Points chauds : aucun touché par le code. En fin de branche (`consistency-keeper`) : `documentation-technique.md` (sections 9, 11, 20), `README.md`, `TODO.md`, `docs/DETTE_TECHNIQUE.md` (repère de test : le retrait inclut l'appel de zone).

## Intégration éditeur (pour le planificateur)
1. Créer `DA_Effect_Blind` (`UStatusEffectDefinition`) et `DA_Spell_Light` (`USpellDefinition`) avec les valeurs ci-dessus. 2. Renseigner `SpellSlots[3]` sur le composant `SpellCasting` de `BP_FirstPersonCharacter` (lire d'abord la valeur de l'instance, piège « propriété modifiée à la main »). 3. Vérifier que `WBP_SpellWheel` affiche le 4e secteur (doute : le C++ ne lit pas `DisplayName` ; le libellé est peut-être dans le Blueprint). 4. Test humain PIE : lancer, voir la sphère jaune, soldats aveuglés ratant ~la moitié de leurs coups.

## Hors périmètre
- Retour visuel / sonore de l'aveuglement ou du raté (item 14 ou passe visuelle).
- Zone sur autre chose que les soldats (serviteurs, archers : non livrés).
- Équilibrage des valeurs (item 18) ; polish de la roue (dette).
- Grab comme sort du bâton ; nouveau binding.
