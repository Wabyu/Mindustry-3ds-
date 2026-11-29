# 0.4 lot 4 : unités (Serpulo, Mindustry v146)

## 4a (eb84d72)
Usines terrestre et aérienne (Dagger, Flare), configuration tactile, ralliement avec contournement des murs et de l'eau profonde, commande du groupe, plafond d'unités du noyau, sauvegarde format 5.

## 4b
Toutes les valeurs viennent de `upstream/Mindustry` (v146) via `tools/build_assets.py`.

| Élément | Classe v146 | Porté |
|---|---|---|
| Plans multiples | `UnitFactory.plans` | usine aérienne : Flare (15 s, 15 silicium) puis Mono (35 s, 30 silicium + 15 plomb) ; le carré « plan » de la grille tactile fait défiler aucun → plan 1 → plan 2 → aucun |
| Reconstructeur additif | `Reconstructor` | 3×3, 3 énergie/tick, 40 silicium + 40 graphite, 10 s ; Dagger → Mace, Flare → Horizon, Mono → Poly. Reçoit l'unité d'une usine (ou d'un reconstructeur) dont la sortie le touche, sauf par sa propre sortie (`acceptPayload`) |
| Mono | `MinerAI` | mine le minerai (cuivre, plomb ; tier 1) dont le noyau a le moins, remplit sa pile (20) puis la dépose au noyau |
| Poly | `BuilderAI` (commande « reconstruire »), `RepairFieldAbility` | reconstruit les blocs détruits du joueur avec les ressources du noyau, aide aux plans du joueur, sinon suit le joueur ; soigne de 5 PV les unités alliées à 50 unités toutes les 8 s ; missiles autoguidés |
| Mace | `UnitType` + lance-flammes | flammes perçantes (2 cibles, bâtiments compris), brûlure |
| Horizon | `circleTarget`, `BombBulletType` | survole sa cible et largue des bombes (27 dégâts de zone, rayon 25, statut « soufflé ») ; ennemi : cible les usines (`targetFlags = factory`) |

Ciblage des volants ennemis selon `targetFlags` : Flare → générateurs, Horizon → usines, sinon le noyau.

Sauvegarde **format 6** : plan choisi, unité dans le reconstructeur, pile des unités, liste des blocs à reconstruire. Les formats 1 à 5 sont toujours lus.

### Simplifications
- Les missiles du Poly ne soignent pas les bâtiments alliés (`healPercent`, `collidesTeam` non portés).
- Le Horizon vole droit sur sa cible au lieu de tourner autour (`circleAttack`).
- Pas de transport d'unités en charge (`payload`) par convoyeurs de charges ; l'usine doit toucher le reconstructeur.
- Pas de munitions d'unités (`ammoType`).
- Crawler, Nova et les unités navales ne sont pas portés : l'usine terrestre n'a que le plan Dagger.

### Tests hôte (PC, pas une validation console)
11 vérifications (`testLot4b`) : plans de l'usine aérienne, Mono produit en 2100 ticks, Mono livre 60 cuivre en 60 s par piles de 20, mur détruit enregistré puis reconstruit par un Poly (6 cuivre pris au noyau), champ de soin +5, reconstructeur (Dagger remis à 900 ticks, Mace sorti 600 ticks plus tard, 40 silicium + 40 graphite consommés), relecture format 6, Horizon qui bombarde une presse à graphite. Total : 226 vérifications, 0 échec.

Capture de contrôle : `tests/units_shots.cpp` (usines, reconstructeur avec Mace en sortie, Mono qui mine).

### Essais console à faire
1. Usine aérienne : faire défiler les plans, produire un Mono, vérifier qu'il mine et livre.
2. Usine terrestre face à un reconstructeur additif : obtenir un Mace.
3. Faire détruire un mur par une vague avec un Poly en jeu : reconstruction.
4. Sauvegarder avec une unité dans le reconstructeur, recharger.
