# Benchmark console : `mindustry-3ds-bench.3dsx`

Un programme Homebrew distinct du jeu, construit depuis les mêmes sources et la même RomFS. Il regroupe tout ce qu'il faut mesurer sur une vraie console. Il ne touche **à aucune sauvegarde** :
- les cartes sont lues directement, sans passer par les sauvegardes de secteur ;
- l'autosauvegarde est désactivée ;
- les fichiers vont dans `SD:/3ds/mindustry-3ds/bench/`.

## Utilisation
1. Copier `mindustry-3ds-bench.3dsx` dans `SD:/3ds/` (à côté du jeu).
2. Le lancer depuis le Homebrew Launcher, console branchée et couvercle ouvert.
3. A : lancer. Durée : environ 3 minutes. START interrompt.
4. À la fin, les résultats s'affichent (croix pour défiler) et sont écrits dans :
   - `SD:/3ds/mindustry-3ds/bench/results.txt` : le fichier à renvoyer ;
   - `SD:/3ds/mindustry-3ds/bench/tests.txt` : détail des 260 vérifications.

## Ce qui est mesuré
1. **Système** : modèle (Old/New 3DS XL…), mémoire libre (application, linéaire, VRAM), son (NDSP et `dspfirm.cdc`).
2. **Tests de simulation** : la suite complète `tests/host_test.cpp` exécutée sur l'ARM11. Elle vérifie que le compilateur ARM et le processeur donnent les mêmes résultats que le PC. Les sauvegardes de référence 0.2 et 0.3 sont intégrées au programme.
3. **Chargements** : lecture, chargement et champ de déplacement des 5 cartes officielles ; sauvegarde d'une partie, écriture et relecture sur la SD.
4. **Scènes de performance**, rendues pour de vrai par citro2d. Chaque image avance la simulation d'un tick à 60 Hz.

   | Scène | Images mesurées |
   |---|---|
   | Menu principal | 240 |
   | Ground Zero (carte officielle) | 600 |
   | Base industrielle de 2311 bâtiments (tapis pleins, 540 conduites) | 600 |
   | Combat : Lancers, Arcs, Salvos, Scorchs, bouclier, murs de surtension, feux, ~80 ennemis | 600 |
   | 140 unités au sol et en vol | 600 |
   | Carte générée, puis la même avec la minimap ouverte | 2 × 300 |
   | Interfaces : base de données, arbre technologique, pause, menu des secteurs | 240 / 240 / 120 / 120 |

   Pour chaque scène :
   - FPS ;
   - temps d'image moyen, p95 et max ;
   - part des images au-delà de 16,7 et 33 ms ;
   - simulation et dessin CPU (moyenne et max) ;
   - temps GPU (`C3D_GetDrawingTime`) ;
   - nombre de bâtiments, unités, projectiles et feux ;
   - pic de tas.
5. **Mémoire** : tas utilisé après l'initialisation et à la fin, mémoire libre restante.

## Construction
- `make bench` dans le conteneur devkitARM, ou `sh tools/build_docker.sh cia bench`.
- La CI GitHub produit l'artefact `mindustry-3ds-bench` à chaque push.
- Vérification sans console : `sh tests/bench_host.sh` exécute tout le déroulé sur PC, avec une imitation minimale de libctru (`tests/benchshim/`). Les temps PC ne disent rien de la console ; ce mode sert seulement à attraper les plantages.
