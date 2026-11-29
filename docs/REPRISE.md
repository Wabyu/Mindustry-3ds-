# Reprise — enrichissement Serpulo (branche claude/serpulo-enrichment)

Point de départ : `3a7cf8a` (0.3.2 avec musique). Lots demandés, dans l'ordre :

| Lot | État | Reste à faire |
|---|---|---|
| 1. Transport et liquides | **fait** | — (tapis plastanium terminé au lot 3) |
| 2. Industrie et énergie | **fait** (lots 2a, 2b, attribut du cultivateur) | flaques (`Puddles`) de pétrole et leur inflammabilité |
| 3. Défense | **fait** ([LOT3_0.4.md](LOT3_0.4.md)) | boules de feu, flaques, armure des unités, clignotement des murs ; tourelles Wave/Ripple et suivantes hors périmètre |
| 4. Unités | à faire | usines sol/air, reconstructeur T2, poly/mono, commandement tactile, ralliement |
| 5. Construction | à faire | tracé en L, remplacement en ligne, schémas, démolition de zone, minimap, catalogue, diagnostic |
| 6. Progression | à faire | tutoriel Ground Zero à objectifs, recherche, noyaux, cargaisons, aperçu des vagues, modes survie et bac à sable, seeds |

Contraintes à garder :
- Title ID `000400000F4D5300`, dossier `SD:/3ds/mindustry-3ds/`, musique et DSP (droits du RSF vérifiés par `tools/verify_cia.py`).
- Sauvegardes : format 4 (lot 3 : projecteurs, bouclier, statuts, feux) ; format 3 (liquide produit, chaleur) ; format 2 avec table des noms (les nouveaux blocs n'exigent pas de nouveau format) ; formats 1 (0.2) et 2 (0.3) testés par fixtures.
- Palette paginée (commit 4f13c47).
- Build : `ffmpeg` sur l'hôte pour `romfs/music/*.pcm` si le conteneur devkitARM n'en a pas.

Outils : `sh tools/build_docker.sh cia` (assets sur l'hôte, compilation ARM dans le conteneur devkitARM, CIA vérifié) ; `SKIP_ATLAS=1 sh tests/run_scenes.sh` après `tools/atlas_debug.sh` dans le conteneur ; `tests/defense_shots.cpp` pour les captures du lot 3.
Prochain lot : 4 (unités : usines sol/air, reconstructeur T2, poly/mono, commandement tactile, ralliement).
