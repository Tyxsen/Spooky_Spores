# Spec — Sorts 2 et 3 : GEL et FEU, socle d'effets d'état
Item TODO : 11 (Sorts 2 et 3) | Branche : feature/spells-freeze-fire | Statut : brouillon

## Objectif
Le joueur dispose de deux sorts de bâton à cible unique qui changent le combat : GEL (le soldat ne bouge ni n'attaque) et FEU (dégâts sur la durée, annule le gel). Livre aussi un socle d'effets d'état générique (`UStatusEffectComponent`) que l'item 12 (lumière, en zone) réutilise. Dépend de l'item 10 (fait).

## Comportement
- **Effet = DataAsset** `UStatusEffectDefinition` (durée, intervalle et dégâts de tick, `bBlocksMovement`, `bBlocksAttacks`, `CancelsEffects`). Un sort porte un pointeur nullable `Effect` : pas de sous-classes (KISS). L'item 12 ajoutera des champs à la définition (ex. chance de rater) et un getter agrégé au composant ; l'API Apply/Remove/Has ne change pas. **Réserve : « sans modifier le socle » est vrai pour l'API, pas pour la définition.**
- **Composant** `UStatusEffectComponent`, sous-objet par défaut de `AEnemySoldier` (aucun Blueprint à configurer). Tick activé seulement quand un effet est actif (temps du composant : suit le time dilation, décidé). Tick et non timers : déterministe en test, rien à annuler.
- **Application** : `ApplyEffect` retire d'abord les effets de `CancelsEffects` (diffuse `OnEffectEnded`), puis applique. Effet déjà actif : durée et cadence de tick remises à zéro, aucun cumul, instigateur mis à jour, pas de nouveau `OnEffectStarted`.
- **Interactions par la donnée** : `DA_Effect_Burn.CancelsEffects = {DA_Effect_Freeze}` ; le gel ne liste rien, donc ne coupe pas le feu. Feu sur gelé = gel annulé + brûlure. Pas d'immunité après dégel (décision de Timéo : le coût en mana est le seul frein).
- **Brûlure** : à chaque tick `UGameplayStatics::ApplyDamage(Owner, TickDamage, InstigatorController, DamageCauser, UDamageType)` ; contrôleur et causeur = ceux du lancer (comme `ResolveHit`), pointeurs faibles. Nombre de ticks d'une application = `FloorToInt(Duration / TickInterval + 1e-4)` (5 pour 5 s / 1 s), compté sans comparer de flottants. Le tick qui tue : `OnDeath` → `Destroy` ; le composant ne touche plus son état ensuite (`IsValid(this)`).
- **Mort / destruction** : `EndPlay` vide les effets sans diffuser ; aucune brûlure après la mort. `ApplyEffect` refuse (`false`) si le propriétaire est en destruction.
- **Contrôleur, sans connaître les effets** : début de `AEnemyAIController::Tick`, si `IsMovementBlocked()` : `bIsMovingToTarget=false` **avant** `StopMovement()` (rappel synchrone de `OnMoveCompleted`), `GetCharacterMovement()->StopMovementImmediately()`, puis `return` (donc `DistanceAlongSpline` n'avance pas en `Transit`). Au dégel, `TickEngage` redemande le déplacement tout seul (`bIsMovingToTarget` faux) ou reprend l'attaque si à portée. `HandleAttackTimer` : si `IsAttackBlocked()`, coup sauté, timer conservé (comme « hors de portée »). Réservation de cible et `ExcludedTargets` inchangées pendant le gel. Vitesse nulle = pose repos de l'Anim BP (pas de gel d'animation, cosmétique plus tard).
- **Lancer** : `TryCastSpell` fige `LastCastEffect` au lancement (comme `LastCastDamage` ; `nullptr` pour l'attaque de base et le repli sans mana). `ResolveHit` : dégâts directs (0 pour gel et feu), puis `ApplyLastCastEffect(Target)` si la cible est valide. **Cible sans composant** (destructible) : effet ignoré sans erreur ; la mana est déjà dépensée au clic (même règle qu'un coup dans le vide, inchangée).
- **Sauvegarde** : aucun participant. Les soldats ne sont pas sauvegardés (la sauvegarde est verrouillée en vague, seuls vague et chrono le sont) ; effets de durée ≤ 5 s.
- **Repère visuel de test (DEBUG TEMPORAIRE)** : `SpellDebug::DrawMarker(World, Center, Radius, Color, Duration)` (`DrawDebugSphere` à durée, jamais persistant par tick), gaté par la CVar `Spooky.SpellDebug` (1 par défaut, 0 = rien) ; renvoie si dessiné. `ResolveHit` l'appelle : cible touchée = point d'impact, rayon 15, `DebugColor` du sort ; coup dans le vide = gris à `AttackRange` devant les yeux. Aucun widget. Le rayon permettra une sphère de zone à l'item 12.
- **Impact** : `UInteractionComponent::GetAttackImpactPoint` (nouveau) lit le `HitResult.Location` mémorisé par le trace (jamais lu sans touche, piège section 8).

- **Capsule du soldat visible du trace (ajout de revue, validé par Timéo)** : le trace de visée ne voit que le type d'objet `Interactable`. Le constructeur de `AEnemySoldier` fixe `GetCapsuleComponent()->SetCollisionObjectType(COLLISION_INTERACTABLE)` (`CollisionChannels.h`), sans changer profil ni réponses : un soldat devient visible du trace sans devenir saisissable ni interactif (il n'implémente ni `IGrabbable` ni `IInteractable`).

## Critères d'acceptation
- [ ] Capsule d'un `AEnemySoldier` fraîchement spawné : type d'objet = `COLLISION_INTERACTABLE` (le type, jamais le nom du profil, CLAUDE.md section 5) ; un trace `LineTraceSingleByObjectType` sur ce canal touche le soldat (mutation : ligne retirée -> rouge).
- [ ] `ApplyEffect(Freeze)` : `IsMovementBlocked` et `IsAttackBlocked` vrais ; à `Duration` écoulée (pas de 0.05 s) : faux, `OnEffectEnded` diffusé une fois, tick désactivé.
- [ ] Brûlure (5 s, 1 s, 10) sur 100 PV : exactement 5 ticks de 10, PV 50 ; instigateur reçu = le contrôleur passé, causeur = le causeur passé.
- [ ] Même effet réappliqué à mi-durée : `GetRemainingTime` repart à `Duration`, une seule instance, pas de second `OnEffectStarted` ; brûlure relancée : 5 ticks complets après le rafraîchissement.
- [ ] Gel puis feu : gel absent (`OnEffectEnded` Freeze), brûlure active, mouvement débloqué.
- [ ] Feu puis gel : brûlure continue et finit ses ticks, gel actif.
- [ ] Mort pendant la brûlure (tick fatal) : aucun crash, `OnDeath` une fois, plus aucun `ApplyDamage` ensuite ; `ApplyEffect` sur un propriétaire détruit : `false`.
- [ ] Soldat gelé en `Transit` : position et `DistanceAlongSpline` inchangés pendant 3 s, reprise du déplacement après ; gelé en `Engage` en déplacement : `bIsMovingToTarget` faux, plus aucune demande de déplacement, nouvelle demande après dégel ; vitesse nulle.
- [ ] Soldat gelé à portée : `Attack` jamais appelé pendant le gel ; reprend au dégel sans changer de cible ni de réservation.
- [ ] Cast avec le sort gel (mana 100) : mana −30, `GetLastCastEffect` = gel, effet posé sur une cible portant le composant ; mana < coût : attaque de base, aucun effet, mana intacte ; cible sans composant : aucune erreur.
- [ ] `DrawMarker` renvoie vrai à `Spooky.SpellDebug=1`, faux à 0 ; `DA_Spell_Freeze` (30 mana, gel 3 s) et `DA_Spell_Fire` (25 mana, 5 s / 1 s / 10) chargent avec ces valeurs.

## API exposée
```cpp
UCLASS(BlueprintType) class UStatusEffectDefinition : public UDataAsset  // StatusEffects/
 FText DisplayName; float Duration = 3.0f (ClampMin 0.1); float TickInterval = 0.0f (0 = pas de tick);
 float TickDamage = 0.0f; bool bBlocksMovement = false; bool bBlocksAttacks = false;
 TArray<TObjectPtr<UStatusEffectDefinition>> CancelsEffects;   // tous EditAnywhere, BlueprintReadOnly
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStatusEffectChanged, const UStatusEffectDefinition*, Effect);
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent)) class UStatusEffectComponent : public UActorComponent
 UFUNCTION(BlueprintCallable) bool ApplyEffect(const UStatusEffectDefinition* Effect, AActor* DamageCauser, AController* InstigatorController);
 UFUNCTION(BlueprintCallable) bool RemoveEffect(const UStatusEffectDefinition* Effect);   // false si absent
 UFUNCTION(BlueprintPure) bool HasEffect(const UStatusEffectDefinition* Effect) const;
 UFUNCTION(BlueprintPure) float GetRemainingTime(const UStatusEffectDefinition* Effect) const; // 0 si absent
 UFUNCTION(BlueprintPure) bool IsMovementBlocked() const;  bool IsAttackBlocked() const;  // agrégés sur les effets actifs
 UPROPERTY(BlueprintAssignable) FOnStatusEffectChanged OnEffectStarted, OnEffectEnded;
USpellDefinition : + TObjectPtr<UStatusEffectDefinition> Effect = nullptr; FLinearColor DebugColor;
USpellCastingComponent : + UFUNCTION(BlueprintPure) const UStatusEffectDefinition* GetLastCastEffect() const;
                           + void ApplyLastCastEffect(AActor* Target);   // C++, public : point de substitution des tests (pas de trace en test)
UInteractionComponent : + bool GetAttackImpactPoint(FVector& OutLocation) const;
```

## Valeurs réglables (placeholders, équilibrage à l'item 18)
`DA_Effect_Freeze` : Duration 3, blocages mouvement + attaque. `DA_Effect_Burn` : Duration 5, TickInterval 1, TickDamage 10, annule le gel. `DA_Spell_Freeze` : 30 mana, Damage 0. `DA_Spell_Fire` : 25 mana, Damage 0. Gel 30 / regen 5 par s / réserve 100 : ~3 gels de suite, à noter pour l'item 18. `Spooky.SpellDebug` : 1.

## Cas limites
- Rafraîchissement du feu au milieu : le total de ticks est celui de la dernière application, pas la somme.
- Feu qui annule un gel dont `CancelsEffects` serait auto-référent : ignoré (un effet ne s'annule pas lui-même).
- Sort sélectionné changé pendant les 0.2 s de `HitDelay` : l'effet lancé est celui figé au clic.
- Brûlure tuant le dernier soldat d'une vague : `OnDestroyed` du spawner reçu une seule fois.
- Time dilation de la roue : durées allongées (accepté) ; `USpellWheelComponent` non touché.

## Périmètre de fichiers
Créer (`Source/Spooky_Spores/`) : `StatusEffects/StatusEffectDefinition.h/.cpp`, `StatusEffects/StatusEffectComponent.h/.cpp`, `Spells/SpellDebug.h/.cpp` ; tests `Tests/StatusEffectSpec.cpp`, `Tests/EnemyStatusSpec.cpp` (contrôleur, via `ATestEnemyAIController` d'`EnemyTestActors.h`), `Tests/SpellEffectSpec.cpp`, `Tests/StatusEffectTestHelpers.h`.
Modifier : `Spells/SpellDefinition.h`, `Spells/SpellCastingComponent.h/.cpp`, `Interaction/InteractionComponent.h/.cpp`, `Enemies/EnemySoldier.h/.cpp` (composant), `Enemies/EnemyAIController.h/.cpp` (garde de `Tick` + `HandleAttackTimer`).
Assets (`Content/Spooky_Spores/Core/Spells/`) : `DA_Effect_Freeze`, `DA_Effect_Burn`, `DA_Spell_Freeze`, `DA_Spell_Fire` (création de DataAsset par le MCP **non vérifiée** : sinon étape humaine) ; `SpellSlots` de `BP_FirstPersonCharacter` (index 1 = gel, index 2 = feu). Étapes humaines : supprimer `DA_Spell_Provisional` (Content Browser + Fix Up Redirectors), vérifier que la capsule de `BP_EnemySoldier` est visible du trace `Interactable` (sinon aucun sort ne la touche), test PIE.
Points chauds : aucun fichier de la liste dans le code. Pour `consistency-keeper` en fin de branche : `documentation-technique.md` (sections 9, 11, nouveau domaine), `TODO.md`, `docs/DETTE_TECHNIQUE.md` : ajouter à « Avant toute Release » le repère `Spooky.SpellDebug` / `SpellDebug::DrawMarker` (appel dans `ResolveHit`, `GetAttackImpactPoint` à garder), retirer l'entrée `DA_Spell_Provisional`, noter les placeholders (item 18).
Mutations que les tests doivent casser : drapeau « bloqué » non remis à zéro au dégel ; gel qui n'avance pas moins `DistanceAlongSpline` ; `bIsMovingToTarget` baissé après `StopMovement` ; feu sans annulation du gel / gel qui éteint le feu ; réapplication qui cumule ou ne remet pas la cadence à zéro ; 4 ou 6 ticks au lieu de 5 ; instigateur nul ; tick actif après mort ; effet lu dans la sélection courante au lieu de `LastCastEffect`.

## Hors périmètre
- Sort de lumière, effet d'aveuglement, zone d'effet (item 12) ; animation de gel, VFX, sons.
- Immunité après dégel, empilement d'effets, résistances par ennemi.
- Sauvegarde des effets ; effets sur le joueur ou les serviteurs ; nouveau binding ; équilibrage (item 18).

## Questions pour l'orchestrateur
- La capsule de `BP_EnemySoldier` a-t-elle bien le type d'objet `Interactable` (sinon `IsAttackableTarget` ne voit jamais un soldat) ? Non vérifié dans le dépôt (asset binaire).
- Le MCP sait-il créer un `UDataAsset` et renseigner ses références ? Non vérifié.
- Le plafond de 100 lignes est tenu de justesse ; si le test du contrôleur s'avère lourd, scinder en deux branches : socle (composant + gel/feu sur la donnée) puis contrôleur + repère visuel.
