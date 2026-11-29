# 0.4 lot 3 : défense (Serpulo, Mindustry v146)

Toutes les valeurs (dégâts, portées, cadences, durées, multiplicateurs) sont extraites de `upstream/Mindustry` (v146) par `tools/build_assets.py`. Aucune valeur n'est recopiée à la main, sauf indication contraire. Les règles sont des portages C++ des classes citées.

Planche de captures : `docs/captures/5_defense.png` (reconstruction hôte des appels de dessin avec le vrai atlas ; **ce ne sont pas des captures console**). Pour la régénérer : `tests/defense_shots.cpp`.

## Contenu

| Bloc | Classe v146 | Porté |
|---|---|---|
| Scorch | `ItemTurret`, `BulletType` (flamme) | perçant, brûlure 4 s (charbon) / 10 s (pyratite), refroidissement ×1,5 |
| Salvo | `ItemTurret` | rafale de 4 tirs espacés de 3 ticks (`ShootPattern`), une munition par tir (`consumeAmmoOnce = false`), 5 munitions dont pyratite incendiaire à dégâts de zone |
| Lancer | `PowerTurret` + `LaserBulletType` | 6 énergie/tick, charge de 40 ticks (`firstShotDelay`, ne tourne pas pendant la charge), laser de 173 de long, 140 dégâts, perce 4 cibles, ×0,25 sur les bâtiments |
| Arc | `PowerTurret` + `LightningBulletType` | éclair de 25 segments (`Lightning.create` : saut vers l'ennemi le plus lointain dans 30 unités), statut « choqué » |
| Parallax | `TractorBeamTurret` | cibles aériennes, force 12 + 6 selon la distance, 0,3 dégât/tick |
| Segment | `PointDefenseTurret` | abat les projectiles ennemis (30 dégâts de projectile, rechargement 8) |
| Murs plastanium, thorium, phase, surtension (+ grands) | `Wall` | plastanium : isolant (coupe les éclairs) et absorbe les lasers ; phase : renvoi avec la probabilité `10 / dégâts` ; surtension : 5 % d'éclair (20 dégâts, longueur 17) |
| Réparateur, projecteur de réparation | `MendProjector` | soin de 4 % / 11 % toutes les 200 / 250 ticks, montée en chauffe, boost silicium / tissu phasé (+4 / +15 %, portée +20 / +50) |
| Projecteur d'accélération | `OverdriveProjector` | `applyBoost` ×1,5 (×2,25 avec tissu phasé) sur les bâtiments à portée : `timeScale` appliqué à `delta()` |
| Projecteur de champ de force | `ForceProjector` | hexagone de rayon 101,7, absorbe les projectiles ennemis, se brise à 750, refroidissement 1,5/tick (0,35 cassé), eau/cryofluide accélèrent |

Mécaniques communes :

- **Refroidissement des tourelles** (`ReloadTurret.updateCooling`, `ConsumeCoolant`) : eau ou cryofluide par conduite, `rechargement += quantité × capacité thermique × coolantMultiplier`. Duo : ×1,2 à l'eau, ×1,45 au cryofluide (mesuré : 59 / 70 / 84 tirs). Huile (inflammable) et laitier (chaud) refusés.
- **Statuts** (`StatusEffects`, `StatusComp`) : brûlure, gel, mouillé, boue, fonte, sapé, goudron, choqué, soufflé, ralenti. Multiplicateurs de vitesse, de santé, de dégâts et de rechargement, dégâts continus, réactions (opposés : le statut existant perd la moitié de la durée appliquée ; affinités : mouillé + choqué = 14 dégâts, brûlure + goudron, gel + soufflé...). Les sols appliquent leur statut (eau peu profonde : mouillé 90 ticks).
- **Incendie** (`Fires`, `FireComp`) : feux par case, durée 1000, s'éteignent 9× plus vite sans combustible, se propagent si l'inflammabilité de la case dépasse 1 (objets et liquides stockés, sols liquides), 1,8 dégât au bâtiment et 3 dégâts + brûlure 5 s aux unités au sol toutes les 40 ticks. Allumés par `makeFire`, `incendAmount` et les dégâts de zone incendiaires.
- **Projectiles** : perforation (`pierce`, `pierceCap`, `pierceBuilding`), statut au contact et en zone, éclairs, lasers instantanés (`Damage.collideLaser` avec absorption), projectiles « touchables » (défense ponctuelle), absorbables (bouclier), réfléchissables (mur de phase).

Également terminé dans ce lot (restes des lots 1 et 2) : **tapis plastanium** (`StackConveyor` : états chargement / transit / déchargement, piles de 10, recharge, remplacement d'un convoyeur avec ses objets) et **bonus d'attribut du cultivateur** (`AttributeCrafter` : spores du sol, ×1,6 sur mousse).

## Sauvegarde

Format 4 : charge des projecteurs, accumulation et état du bouclier, statuts des unités, feux. Les formats 1 (0.2), 2 (0.3) et 3 sont toujours lus (fixtures testées).

## Simplifications (documentées, non masquées)

- Pas de boules de feu (`Bullets.fireball`) : la propagation se fait seulement de case en case.
- Pas de flaques (`Puddles`) : leur inflammabilité n'est pas comptée.
- L'armure des unités n'est pas portée : la part « perçante » des réactions de statut est donc identique à la part normale.
- Le mur de phase et le mur de surtension ne font pas clignoter leur sprite (`flashHit`).
- Les effets de tir (fumées, étincelles) sont réduits à des formes simples ; le laser, les éclairs, le faisceau tracteur, le bouclier et le feu (sprites officiels `fire0..39`, une image sur cinq) sont dessinés.

## Tests hôte (PC, pas une validation console)

31 nouvelles vérifications dans `tests/host_test.cpp` (`testLot3*`, `testPlastaniumAndCultivator`) : brûlure 10,02 dégâts/60 ticks, réactions mouillé+choqué = 14, gel ×0,6 vitesse et ×0,8 santé, statut de sol, refroidissement eau/cryofluide, filtre du liquide de refroidissement, rafale du Salvo (4 tirs en 9 ticks, 4 munitions), flammes perçantes du Scorch, Lancer (charge, perforation de 4 sur 5, sans énergie = pas de tir, mur plastanium), Arc (sol oui, air non), mur de phase (113/200 renvois pour une probabilité de 50 %), mur de surtension, réparateur et boost silicium, accélération ×1,5 à portée seulement, bouclier (absorption, rupture à 750, retour après 2143 ticks = 750 / 0,35), Segment, Parallax, incendie (extinction, propagation, dégâts), relecture au format 4. Total : 194 vérifications, 0 échec.

Scènes de contrôle visuel inchangées : 0 sprite à 0°/90° entre deux pixels, 0 texel hors sprite, panoramiques identiques au pixel près.

Bench hôte (`tests/bench.cpp`, 2311 bâtiments) : 32,6 µs/tick, du même ordre qu'avant le lot (29–59 µs). Ce chiffre ne remplace pas une mesure sur Old 3DS.

## Essais console à faire

1. Poser chaque tourelle du lot, l'alimenter (munitions, énergie) et vérifier tir, rotation et effets ; relever les FPS du menu pause pendant un combat avec Lancer/Arc et un bouclier.
2. Brancher de l'eau sur un Duo puis un Salvo : cadence visiblement plus rapide.
3. Bouclier sous le feu d'une vague, puis rupture et retour.
4. Allumer un feu (Salvo pyratite près d'un stock de charbon ennemi, ou cible incendiée) : propagation et extinction.
5. Sauvegarder pendant un combat (statuts, feux, bouclier entamé), quitter, recharger.
