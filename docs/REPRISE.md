# Reprise — enrichissement Serpulo (branche claude/serpulo-enrichment)

Point de départ : `3a7cf8a` (0.3.2 avec musique). Lots demandés, dans l'ordre :

| Lot | État | Reste à faire |
|---|---|---|
| 1. Transport et liquides | **fait** | — (tapis plastanium terminé au lot 3) |
| 2. Industrie et énergie | **fait** (lots 2a, 2b, attribut du cultivateur) | flaques (`Puddles`) de pétrole et leur inflammabilité |
| 3. Défense | **fait** ([LOT3_0.4.md](LOT3_0.4.md)) | boules de feu, flaques, armure des unités, clignotement des murs ; tourelles Wave/Ripple et suivantes hors périmètre |
| 4. Unités | **4a + 4b** ([LOT4_0.4.md](LOT4_0.4.md)) : usines (plans multiples), reconstructeur additif, Mono, Poly, Mace, Horizon, ralliement | Crawler, Nova, Atrax, Pulsar ; convoyeurs de charges ; soins des missiles du Poly |
| 5. Construction | **fait** ([LOT5_0.4.md](LOT5_0.4.md), [INTERFACE_DA.md](INTERFACE_DA.md)) : tracé en L, remplacement en ligne, démolition de zone, schémas (copier, tourner, poser), minimap tactile, base de données (catalogue) | liens électriques et réglages dans les schémas ; page de diagnostic dédiée (la fiche du bloc donne déjà la raison) |
| 6. Progression | **fait** ([LOT6_0.4.md](LOT6_0.4.md)) : tutoriel Ground Zero (17 objectifs), arbre technologique, aperçu des vagues, noyau Fondation, cargaisons, partie personnalisée (survie à difficulté, bac à sable, cartes générées par graine) | lancement de noyau et plateforme de lancement de v146, noyau Nucleus, limite de zone des cartes, processeurs logiques |

Contraintes à garder :
- Title ID `000400000F4D5300`, dossier `SD:/3ds/mindustry-3ds/`, musique et DSP (droits du RSF vérifiés par `tools/verify_cia.py`).
- Sauvegardes : format 8 (lot 6 : objectifs, mode, graine, difficulté) ; format 6 (lot 4b : plan d'usine, reconstructeur, piles des unités, blocs à reconstruire) ; format 5 (lot 4a) ; format 4 (lot 3 : projecteurs, bouclier, statuts, feux) ; format 3 (liquide produit, chaleur) ; format 2 avec table des noms (les nouveaux blocs n'exigent pas de nouveau format) ; formats 1 (0.2) et 2 (0.3) testés par fixtures.
- Palette paginée (commit 4f13c47).
- Build : `ffmpeg` sur l'hôte pour `romfs/music/*.pcm` si le conteneur devkitARM n'en a pas.

Outils : `sh tools/build_docker.sh cia` (assets sur l'hôte, compilation ARM dans le conteneur devkitARM, CIA vérifié) ; `SKIP_ATLAS=1 sh tests/run_scenes.sh` après `tools/atlas_debug.sh` dans le conteneur ; `tests/defense_shots.cpp` pour les captures du lot 3.
**En jeu (lot 4a).** Ouvrir la catégorie Unités et orienter la sortie avec X avant la pose. Alimenter l’usine en électricité et en matériaux. Appuyer sur A sur l’usine puis toucher directement le plan voulu (Dagger au sol, Flare ou Mono dans l’usine aérienne). Désélectionner le plan remet le cycle en cours à zéro et conserve les matériaux. Un cycle dure 15 secondes à pleine puissance. La sortie doit être libre. Une unité prête attend si la sortie est bloquée ou le plafond atteint.

**Ralliement.** Dans la configuration de l’usine, placer le curseur sur la destination et valider avec A. Les prochaines unités y vont. Activer « Commander le groupe » avant de valider transmet aussi l’ordre aux unités alliées du même type déjà sorties. Valider sur l’usine efface l’ordre. Les unités terrestres contournent les murs et l’eau profonde. Si un passage est fermé, elles reprennent leur ordre quand le terrain redevient praticable.

**Sauvegarde.** Le format 5 mémorise le plan, son avancement, l’unité en attente et les ordres de ralliement. Le chargeur accepte aussi les formats 1 à 4.

**Interfaces à retravailler (demande du 29/11/2026).** Reprendre les interfaces (palette, fiches de blocs, grilles de configuration, menus, pause) pour qu'elles collent à Mindustry d'origine (disposition, aspect, menus) tout en restant pratiques sur 3DS XL : deux écrans, tactile, croix et boutons. Valider avec l'utilisateur avant les gros changements de disposition.

**DA Mindustry (en cours, [INTERFACE_DA.md](INTERFACE_DA.md)).** Police `font.woff` et 9-patch officiels appliqués à tout l'écran du bas et au panneau de vague. Ressources du noyau sur l'écran du haut, palette 7 × 3, barre d'icônes Mindustry, mode schéma (copier, tourner, poser). Base de données (menu pause) et minimap tactile faites.

Suite : essais console des lots 1 à 6 ; ensuite unités restantes (Crawler, Nova...), flaques, processeurs logiques.

**Interfaces tactiles.** Les plans de l’usine affichent leurs ingrédients. La fiche d’inspection porte une jauge de vie sous l’icône du bâtiment. Dans le menu pause, toucher la ligne d’autosauvegarde ou appuyer sur X change son intervalle. [Aperçu des écrans rendu sur PC](captures/interfaces_tactiles.png).

**Placement des grands blocs.** Un plan réserve toutes ses cases, même avant l’arrivée des matériaux. Un contour rouge signale un emplacement refusé. B sur une case du plan annule un chantier en attente. Au chargement d’une ancienne partie, les chantiers entamés sont prioritaires, puis le premier plan compatible dans l’ordre de la file.
