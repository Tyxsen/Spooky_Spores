# Spec — Sort 4 : lumière (zone, aveuglement) + teinte des effets
Item TODO : 12 | Branche : feature/spell-light | Statut : validée (révisée : mana 20, teinte par effet)

## Objectif
Un 3e sort du bâton, emplacement 4 de `SpellSlots` : un flash de lumière **autour du joueur** qui aveugle les soldats proches, lesquels ratent une partie de leurs attaques (README). Premier sort de zone, il réutilise le socle d'effets d'état (`documentation-technique.md` section 20). Les soldats affectés prennent une **teinte** (jaunâtre aveuglement, bleue gel, rouge feu) le temps de l'effet. Décisions de Timéo : emplacement 4, zone centrée sur le joueur, valeurs = placeholders (item 18), mana 20, teintes jaune / bleu / rouge.

## Comportement
- **Zone** : `USpellDefinition::AreaRadius` > 0 = sort de zone centré sur la position de l'acteur lanceur ; 0 (défaut) = cible unique, comportement actuel inchangé.
- **Résolution** : au `HitDelay` (`ResolveHit`), branche zone avant la visée : sans cible requise, mana dépensée même si personne n'est dans le rayon. Rayon figé au lancer.
- **Cibles** : `UEnemyRegistrySubsystem::GetLivingEnemies()` filtrés par distance 3D acteur-à-acteur `<= AreaRadius` (choix technique : registre existant, déterministe en test, pas de canal). Ni serviteurs ni destructibles.
- **Par cible** : `ApplyDamage(Damage)` si `Damage > 0`, puis `ApplyEffect` (même chemin que `ApplyLastCastEffect`). La lumière a `Damage` 0.
- **Aveuglement** : `UStatusEffectDefinition::MissChance` (0..1, défaut 0) ; l'effet ne bloque ni déplacement ni attaque. Même effet réappliqué = rafraîchi, jamais cumulé (socle). Effets différents : le **max** s'applique (KISS, pas de dérive vers 100 %).
- **Agrégat** : `UStatusEffectComponent::GetAttackMissChance()` = max des `MissChance` actives, 0 si aucune.
- **Raté** : `AEnemyAIController::HandleAttackTimer`, après les tests existants (cible vivante, `IsAttackBlocked`, portée), tire `RollAttackMiss(GetAttackMissChance())` ; raté = `Attack` non appelé, timer inchangé (prochain essai à `AttackInterval`), même cible. `protected virtual bool RollAttackMiss(float) const` = `FMath::FRand() < MissChance` (couture de test ; `FRand` ∈ [0,1) : 0 ne rate jamais, 1 rate toujours).
- **Teinte** (choix technique, vérifié dans `MeshComponent.h:44-56` et `MeshComponent.cpp:359-396`) : `UMeshComponent::SetOverlayMaterial` existe en 5.8.3 (UFUNCTION, matériau translucide dessiné par-dessus ; `SkinnedMeshComponent.cpp:3365` fournit l'overlay par défaut de l'asset). Ne touche pas aux matériaux des Blueprints ennemis. Un seul matériau partagé `M_StatusTint` (paramètre vecteur `TintColor`), une `UMaterialInstanceDynamic` par composant.
- **Où** : `UStatusEffectComponent` (générique, sans dépendance vers `Enemies/`). `UStatusEffectDefinition::bTintsOwner` (défaut faux) + `TintColor` (`FLinearColor`). Mesh = `ACharacter::GetMesh()` si le propriétaire est un `ACharacter`, sinon le premier `UMeshComponent` trouvé ; aucun mesh ou aucun `TintMaterial` : rien (un `Warning`, jamais `Error`, à la pose d'un effet teinté).
- **Priorité** : l'effet teinté actif **posé en dernier** gagne (ordre de `ActiveEffects` ; un rafraîchissement ne réordonne pas). Fin d'un effet : teinte de l'effet teinté restant, sinon l'overlay d'origine mémorisé est restauré (`OverlayMaterial` d'avant la première teinte, souvent nul). Mise à jour à `ApplyEffect` et `EndEffect` ; `EndPlay` ne fait rien (le propriétaire disparaît).
- **Repère** : `SpellDebug::DrawMarker` au lanceur, rayon `AreaRadius`, `DebugColor`, 2 s.
- **Sauvegarde** : aucune (effets de 5 s, soldats jamais sauvegardés). Time dilation et bindings non touchés.

## Critères d'acceptation
- [ ] `GetAttackMissChance()` : 0 sans effet ; la `MissChance` de l'effet actif ; max de 0.3 et 0.6 ; 0.3 l'effet 0.6 retiré ; 0 à l'expiration ; réappliquer le même effet ne la fait pas monter ni ne rediffuse `OnEffectStarted`.
- [ ] Soldat aveuglé (`MissChance` 1) en `Engage` à portée : aucun dégât sur plusieurs `AttackInterval`, puis coups repris sur la même cible à la fin ; avec 0, un coup par intervalle ; `IsMovementBlocked` et `IsAttackBlocked` restent faux.
- [ ] Avec `RollAttackMiss` forcé : « raté » saute le coup, « touché » le porte, et l'argument reçu est l'agrégat.
- [ ] Sort `AreaRadius` > 0 : l'effet est posé sur tout soldat vivant à distance `<= AreaRadius` (pile au rayon compris), sur aucun au-delà, ni sur un mort, un serviteur, un destructible.
- [ ] Un sort de zone se résout sans cible visée et dépense sa mana ; `AreaRadius` 0 garde le comportement actuel (Specs gel et feu vertes).
- [ ] `DA_Spell_Light` (index 3 de `SpellSlots` du Character), `DA_Effect_Blind` et les teintes des trois effets se chargent avec les valeurs ci-dessous.
- [ ] `GetActiveTintColor(Out)` : faux sans effet teinté ; vrai avec la couleur de l'effet ; faux après expiration ; un effet `bTintsOwner` faux ne teinte pas.
- [ ] Deux effets teintés (gel puis brûlure sur un gelé, hors annulation : définitions de test) : le dernier posé gagne ; son retrait redonne la teinte de l'autre ; les deux retirés, plus de teinte.
- [ ] Sur le mesh du propriétaire : teinte active = `OverlayMaterial` non nul portant la couleur ; fin = overlay d'origine restauré (nul ou préexistant) ; sans mesh ou sans `TintMaterial`, l'effet est posé quand même et rien ne plante.

## API exposée
- `USpellDefinition` : `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spell|Area", meta = (ClampMin = "0.0")) float AreaRadius = 0.0f;`
- `UStatusEffectDefinition` : `MissChance` (`Category = "StatusEffect|Accuracy"`, `ClampMin 0`, `ClampMax 1`, `= 0.0f`) ; `bool bTintsOwner = false;` et `FLinearColor TintColor = FLinearColor::White;` (`Category = "StatusEffect|Tint"`, `EditAnywhere, BlueprintReadOnly`).
- `UStatusEffectComponent` : `UFUNCTION(BlueprintPure, Category = "StatusEffect") float GetAttackMissChance() const;` ; `UFUNCTION(BlueprintPure = false, Category = "StatusEffect") bool GetActiveTintColor(FLinearColor& OutColor) const;` ; `UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StatusEffect|Tint") TObjectPtr<UMaterialInterface> TintMaterial;` (nul = pas de teinte, réglé sur `BP_EnemySoldier`).
- `AEnemyAIController` : `protected: virtual bool RollAttackMiss(float MissChance) const;`
- `USpellCastingComponent` : `LastCastAreaRadius` privé ; tests via `TryCastSpell` + ticks de 0.05 s.

## Valeurs réglables (placeholders, item 18)
`DA_Spell_Light` : `ManaCost` 20, `Damage` 0, `AreaRadius` 600, `DebugColor` jaune, `Effect` = `DA_Effect_Blind`. `DA_Effect_Blind` : 5 s, `MissChance` 0.5, `bTintsOwner`, `TintColor` jaune (1, 0.85, 0.2).
`DA_Effect_Freeze` : `bTintsOwner`, bleu (0.2, 0.5, 1). `DA_Effect_Burn` : `bTintsOwner`, rouge (1, 0.15, 0.1). Opacité : celle de `M_StatusTint` (0.35, réglable dans le matériau).

## Cas limites
- Sans composant d'interaction sur le lanceur, la zone se résout quand même.
- Un soldat tué par `Damage` en cours de boucle : boucle sur la copie de `GetLivingEnemies`, acteur invalide ignoré.
- Aveuglé en `Transit` : aucune conséquence (le tirage n'a lieu qu'en `Engage`, à portée).
- Distance acteur-à-acteur, non surface de capsule (doute : valider 600 en PIE).
- Un soldat mort pendant une teinte : `EndPlay` vide sans restaurer (acteur détruit).

## Périmètre de fichiers
Modifier : `Spells/SpellDefinition.h`, `Spells/SpellCastingComponent.h/.cpp`, `StatusEffects/StatusEffectDefinition.h`, `StatusEffects/StatusEffectComponent.h/.cpp`, `Enemies/EnemyAIController.h/.cpp` (sous `Source/Spooky_Spores/`).
Créer (`qa-test-writer`) : `Tests/BlindnessSpec.cpp`, `Tests/SpellAreaSpec.cpp`, `Tests/StatusTintSpec.cpp` ; étendre `SpellEffectSpec` (assets). Éditeur : créer `Core/Spells/DA_Effect_Blind`, `DA_Spell_Light`, `M_StatusTint` ; modifier `DA_Effect_Freeze`, `DA_Effect_Burn`, `BP_EnemySoldier` (`TintMaterial`), `BP_FirstPersonCharacter` (`SpellSlots[3]`).
Points chauds : aucun par le code ; fin de branche (`consistency-keeper`) : `documentation-technique.md` (9, 11, 20), `README.md`, `TODO.md`, `docs/DETTE_TECHNIQUE.md` (repère de test).

## Intégration éditeur
1. **Étape humaine probable** : `M_StatusTint` = Material, Blend Mode Translucent, Shading Unlit, Emissive = paramètre vecteur `TintColor`, Opacity = constante 0.35, *Used with Skeletal Meshes* coché (doute : le MCP sait-il créer un nœud de matériau ? sinon à la main). 2. `TintMaterial` sur le composant `StatusEffectComponent` de `BP_EnemySoldier` (instance du niveau : vérifier). 3. `DA_Effect_Blind`, `DA_Spell_Light` ; `bTintsOwner` + `TintColor` sur les trois effets. 4. `SpellSlots[3]` ; vérifier le 4e secteur de `WBP_SpellWheel` (doute : libellé peut-être dans le Blueprint). 5. PIE : sphère jaune, soldats jaunâtres puis normaux, ratés ~50 %, gel bleu, feu rouge ; la teinte doit couvrir le mesh entier, y compris une arme attachée (doute : elle n'est pas un `GetMesh()`).

## Hors périmètre
- Son, VFX, indicateur de raté ; teinte autre que par effet d'état.
- Zone sur autre chose que les soldats ; équilibrage (item 18) ; polish de la roue.
- Grab comme sort du bâton ; nouveau binding.
