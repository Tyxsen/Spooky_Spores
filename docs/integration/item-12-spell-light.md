# Checklist d'intégration éditeur — Item 12 : sort de lumière + teintes des effets
Branche : `feature/spell-light` | Spec : `docs/specs/item-12-spell-light.md` | Éditeur lu le 2026-12-15 (Lvl_Principal ouvert, MCP joignable).
**11 étapes [MCP], 0 [HUMAIN] obligatoire (2 replis humains possibles : étapes 3 et 11). Lancer `bp-integrator`.** Aucune étape ne touche une instance de niveau ni `Lvl_Principal.umap`.

## Pré-requis
- Branche `feature/spell-light`, arbre propre, C++ compilé (Development Editor), Automation Specs lancées. Classes à voir dans l'éditeur : `USpellDefinition.AreaRadius`, `UStatusEffectDefinition.MissChance/bTintsOwner/TintColor`, `UStatusEffectComponent.TintMaterial`.
- Existent déjà (lus) : `Core/Spells/DA_Effect_Freeze` (« Gel », bloque mvt + attaques), `DA_Effect_Burn` (« Brûlure », 5 s, tick 1 s x 10, annule Freeze), `DA_Spell_Freeze` (30, DebugColor (0,0.8,1)), `DA_Spell_Fire` (25, (1,0.3,0)). `SpellSlots` de `BP_FirstPersonCharacter` = (None, Freeze, Fire, None) : 4 entrées, seul l'index 3 change.
- N'existent pas encore (vérifié) : `M_StatusTint`, `DA_Effect_Blind`, `DA_Spell_Light`.
- Chaque capacité d'écriture demande son `describe` (consentement `explicit` pour material.* et asset.duplicate) ; ne jamais deviner un nom de paramètre.

## Étapes
Matériau (dossier existant `/Game/Spooky_Spores/Materials`, qui porte déjà Grass/Ground/Landscape ; pas de sous-dossier). Le test lit le matériau via `TintMaterial` du soldat : seul le nom `TintColor` est imposé.
1. **[MCP]** `material.create_material` {`kind`:`material`, `name`:`M_StatusTint`, `path`:`/Game/Spooky_Spores/Materials`, `materialDomain`:`Surface`, `blendMode`:`Translucent`, `shadingModel`:`Unlit`, `twoSided`:false}. Attendu : `asset.query_asset` `material_stats` → `blendMode` Translucent, `shadingModel` Unlit.
2. **[MCP]** `material.add_material_node` `nodeKind`:`batch` sur `/Game/Spooky_Spores/Materials/M_StatusTint`, `operations` : `{edit:add_vector_parameter, id:tint, parameterName:TintColor, defaultValue:[1,0.85,0.2,1]}` ; `{edit:add_material_node, id:opa, nodeType:Constant, defaultValue:0.35}` ; `{from:"$tint", to:"Main.EmissiveColor"}` ; `{from:"$opa", to:"Main.Opacity"}`. Si un nom de broche est refusé (`PIN_NOT_FOUND` liste les entrées), prendre celui listé (sortie RGB du paramètre). Attendu : `material.get_material_info` → paramètre vecteur `TintColor`, 2 liens, `compiled` vrai.
3. **[MCP]** `inspect.set_property` {`objectPath`:`/Game/Spooky_Spores/Materials/M_StatusTint.M_StatusTint`, `propertyName`:`bUsedWithSkeletalMesh`, `value`:true}, puis `material.compile_material`. Attendu : `system_control.validate_assets` sur ce chemin → `materialUsage` sans manque. **Repli [HUMAIN]** si refusé : ouvrir le matériau, Details > Usage > cocher *Used with Skeletal Meshes*, sauver. Les tests relisent `GetUsageByFlag(MATUSAGE_SkeletalMesh)` sur l'asset sauvé.
Effets (`Core/Spells/`, l'API MCP ne crée pas de DataAsset de classe C++ : duplication d'un existant puis écrasement de **tous** les champs listés).
4. **[MCP]** `asset.duplicate` {`sourcePath`:`/Game/Spooky_Spores/Core/Spells/DA_Effect_Freeze`, `destinationPath`:`/Game/Spooky_Spores/Core/Spells`, `newName`:`DA_Effect_Blind`}.
5. **[MCP]** `inspect.set_property` sur `/Game/Spooky_Spores/Core/Spells/DA_Effect_Blind.DA_Effect_Blind`, `properties` : `Duration`:5, `TickInterval`:0, `TickDamage`:0, `bBlocksMovement`:false, `bBlocksAttacks`:false, `MissChance`:0.5, `bTintsOwner`:true, `TintColor`:{R:1,G:0.85,B:0.2,A:1}, `DisplayName`:"Aveuglement". Attendu (export T3D, `inspect.query_object` `lookup`:`export`) : ces valeurs, `CancelsEffects` vide, `DisplayName` en `NSLOCTEXT` « Aveuglement ». Si le texte n'est pas relu en FText : l'écrire à la main (cosmétique, ne bloque aucun test).
6. **[MCP]** `inspect.set_property` sur `DA_Effect_Freeze` : `bTintsOwner`:true, `TintColor`:{R:0.2,G:0.5,B:1,A:1}. **Ne rien d'autre** (Duration 3, blocages et `CancelsEffects` vide restent). Attendu : export = valeurs d'avant + ces 2 lignes.
7. **[MCP]** Idem sur `DA_Effect_Burn` : `bTintsOwner`:true, `TintColor`:{R:1,G:0.15,B:0.1,A:1}. Attendu : export garde Duration 5, TickInterval 1, TickDamage 10, `CancelsEffects(0)` = Freeze.
Sort.
8. **[MCP]** `asset.duplicate` `DA_Spell_Freeze` → `/Game/Spooky_Spores/Core/Spells/DA_Spell_Light`.
9. **[MCP]** `inspect.set_property` sur `DA_Spell_Light.DA_Spell_Light`, `properties` : `ManaCost`:20, `Damage`:0, `AreaRadius`:600, `DebugColor`:{R:1,G:0.9,B:0.1,A:1} (jaune : test R>=0.8, G>=0.8, B<=0.4), `Effect`:`/Game/Spooky_Spores/Core/Spells/DA_Effect_Blind.DA_Effect_Blind`, `DisplayName`:"Lumière". Attendu : export complet de ces 6 valeurs (`Effect` ne doit plus pointer Freeze).
Câblage.
10. **[MCP]** `inspect.set_component_property` {`objectPath`:`/Game/Spooky_Spores/Placeables/Enemies/BP_EnemySoldier.Default__BP_EnemySoldier_C`, `componentName`:`StatusEffectComponent`, `propertyName`:`TintMaterial`, `value`:`/Game/Spooky_Spores/Materials/M_StatusTint.M_StatusTint`}. Composant natif hérité (visible dans `get_blueprint_details`, source Native), pas SCS : `edit_scs` ne s'applique pas. Repli de forme : `inspect.set_property` sur `…Default__BP_EnemySoldier_C:StatusEffectComponent`. Attendu : export de `…Default__BP_EnemySoldier_C:StatusEffectComponent` (aujourd'hui sans aucune valeur) contient `TintMaterial=…M_StatusTint`.
11. **[MCP]** `blueprint.edit_scs` `edit`:`set_property`, {`blueprintPath`:`/Game/Spooky_Spores/Core/Character/BP_FirstPersonCharacter`, `componentName`:`SpellCasting`, `propertyName`:`SpellSlots`, `propertyValue`: tableau **complet** de 4 entrées `[None, DA_Spell_Freeze, DA_Spell_Fire, DA_Spell_Light]` (chemins `/Game/Spooky_Spores/Core/Spells/…`)}. Un tableau est remplacé en bloc : relire avant (aujourd'hui `None, Freeze, Fire, None`). Attendu : export de `…BP_FirstPersonCharacter_C:SpellCasting_GEN_VARIABLE` = `SpellSlots(0)=None, (1)=Freeze, (2)=Fire, (3)=Light`. Si le format `None` du tableau est refusé : **repli [HUMAIN]**, Class Defaults > SpellCasting > Spell Slots, index 3 seul.

## À ne pas toucher (aucune suppression, `bp-integrator` ne supprime rien hors checklist)
`WBP_SpellWheel` en entier, `BP_FirstPersonCharacter` (EventGraph 20 nœuds, autres composants, `SpellSlots[0..2]`), autres champs de `DA_Spell_*`/`DA_Effect_*`, `BP_EnemyWaveSpawner` et son instance, `Lvl_Principal.umap`, `Lvl_FirstPerson`, `SKM_Manny_Simple`, `MI_Manny_*`.

## Lectures faites (pas d'action)
- **Roue** : rien à faire. `WBP_SpellWheel` a déjà 4 secteurs (`Sector0..3`, `Text0..3`) ; `UpdateSectors` appelle `StyleSector` 4 fois, qui fait `Get(View.SlotNames[Index])` puis `SetText`. `SlotNames` vient de `Spell->DisplayName` (`SpellWheelWidget.cpp:106`), donc le libellé est le `DisplayName` du DataAsset : étape 9 suffit.
- **Instance placée** : aucun soldat dans `Lvl_Principal` (spawner sans `EnemyClass` renseignée par défaut, `bAutoStart` faux). Un seul soldat placé, dans `Lvl_FirstPerson`. `TintMaterial` est une propriété neuve : aucune instance ne peut la surcharger, elle suivra la classe.
- **Doute overlay levé** : `SKM_Manny_Simple` et `CharacterMesh0` du BP n'ont aucun `OverlayMaterial` (export). Le BP n'a ni composant SCS ni arme attachée : un seul mesh à teinter. Reste à vérifier à l'œil que l'overlay translucide à 0.35 se voit.

## Compilation et rechargement (humain, avant `bp-integrator`)
Fermer l'éditeur, rebuild Development Editor dans Rider sur `feature/spell-light`, `powershell -File scripts/run-tests.ps1` (les Specs d'assets « Item 12 » restent rouges jusqu'à l'intégration : normal), rouvrir sur `Lvl_Principal`. Après l'intégration : relancer les Specs (elles passent au vert).

## Scénario de contrôle pour `editor-verifier`
Exports T3D des 5 DataAssets, du `SpellCasting_GEN_VARIABLE` et du composant du soldat ; `material_stats` + `get_material_info` de `M_StatusTint` ; `validate_assets` sur `/Game/Spooky_Spores/Core/Spells` et le matériau ; `read_log` sans `Warning` « no mesh or no TintMaterial ».

## Scénario de test humain (PIE ; soldat disponible dans `Lvl_FirstPerson`, bâton en main, roue = clic droit maintenu)
1. Roue : 4 secteurs, libellés (vide, Gel, Feu, Lumière) ; sélectionner Lumière.
2. Clic gauche sans viser : mana -20 (régénération en plus), sphère jaune de rayon ~600 autour du joueur 2 s (`Spooky.SpellDebug` = 1) ; même sans soldat dans le rayon, la mana baisse.
3. Soldat à moins de 600 : jaunâtre ~5 s puis couleur normale ; au-delà de 600 : inchangé (valeur de distance à valider, doute de la spec).
4. Soldat aveuglé en combat : ~50 % de coups ratés, il continue d'avancer et d'attaquer ; hors effet, aucun raté.
5. Gel : soldat bleu, immobile, redevient normal. Feu : rouge, dégâts. Feu sur un gelé : le gel s'arrête, rouge. Gel sur un brûlé : bleu, puis rouge après 3 s. Lumière sur un gelé : jaune par-dessus (dernier posé gagne).
6. La teinte couvre tout le corps ; relancer un sort pendant l'effet rafraîchit sans cumuler.
7. Un serviteur dans le rayon : ni teinte ni effet. Mécaniques impactées : gel et feu à cible unique, clic gauche sans bâton (attaque de base), mana et roue (ralenti rendu à la fermeture).
