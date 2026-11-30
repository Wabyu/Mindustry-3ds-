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

   | Scène | Images mesurées | Mouvement |
   |---|---|---|
   | Menu principal | 240 | — |
   | Ground Zero (carte officielle), à l'arrêt puis en vol | 300 + 600 | boucle autour du noyau |
   | Base industrielle de 2311 bâtiments (tapis pleins, 540 conduites), à l'arrêt puis en mouvement | 300 + 600 | caméra qui traverse la base |
   | Combat : Lancers, Arcs, Salvos, Scorchs, bouclier, murs de surtension, feux, ~50 ennemis | 600 | boucle |
   | 140 unités au sol et en vol | 600 | boucle |
   | Ruinous Shores (300 × 300, 362 bâtiments) | 900 | traversée de la carte |
   | Carte générée en vol, puis à l'arrêt avec la minimap ouverte | 2 × 300 | traversée, puis — |
   | Interfaces : base de données, arbre technologique, pause, menu des secteurs | 240 / 240 / 120 / 120 | — |

   Le mouvement passe par le stick, comme en jeu. Le joueur vole et la caméra le suit, donc de nouvelles cases entrent dans l'écran à chaque image. Sans unité joueur (base industrielle), la caméra se déplace à la même vitesse.

   Pour chaque scène :
   - FPS ;
   - temps d'image moyen, p95 et max ;
   - part des images au-delà de 16,7 et 33 ms ;
   - simulation et dessin CPU (moyenne et max), attente de la synchronisation verticale ;
   - simulation par phase (énergie, bâtiments, chemins, unités, projectiles, feux et effets) ;
   - dessin par partie : monde, HUD, écran du bas, avec le nombre d'appels de dessin de chacun et le nombre de morceaux de sol rendus ;
   - temps GPU (`C3D_GetDrawingTime`) ;
   - nombre de bâtiments, unités, projectiles et feux ;
   - pic de tas.
5. **Coût des appels de dessin** (après les chargements) :
   - temps CPU par appel pour un sprite, un sprite teinté, un changement de texture à chaque appel, un rectangle, une ligne de texte et un calque 128 × 128 ;
   - sens de stockage des calques, mesuré au démarrage.
6. **Mémoire** : tas utilisé après l'initialisation et à la fin, mémoire libre restante.

## Construction
- `make bench` dans le conteneur devkitARM, ou `sh tools/build_docker.sh cia bench`.
- La CI GitHub produit l'artefact `mindustry-3ds-bench` à chaque push.
- Vérification sans console : `sh tests/bench_host.sh` exécute tout le déroulé sur PC, avec une imitation minimale de libctru (`tests/benchshim/`). Les temps PC ne disent rien de la console ; ce mode sert seulement à attraper les plantages.

## Résultats sur console
### Old 3DS XL, 30/11/2026, v1 (`docs/bench/2026-11-30_old3dsxl_v1.txt`)
- **Tests** : 260 réussis, 0 échec sur l'ARM11 (23 s) : la simulation donne les mêmes résultats sur la console que sur PC.
- **60 FPS** : menu, Ground Zero, carte générée (avec ou sans minimap), écrans d'interface. GPU de 2 à 4 ms par image.
- **30 FPS** : base de 2311 bâtiments (simulation 7,3 ms par tick).
- **33 FPS** : 140 unités (simulation 13 ms en moyenne, 32 ms au pire).
- **Combat** : pics à 20 ms.
- **Calcul des chemins** : 140 ms sur les cartes de 300 × 300, refait à chaque pose ou destruction d'un bloc solide, d'où un à-coup visible.
- **Mémoire** : 1,8 Mo de tas au pic. Le « free app 0 KiB » vient du Homebrew Launcher, qui donne toute la région au tas.
- **Défaut de la v1 du benchmark** : son « draw CPU » incluait l'attente de synchronisation verticale (`C3D_FRAME_SYNCDRAW`). La v2 sépare le dessin réel de l'attente.

### Corrections qui en découlent (à vérifier avec la v2)
- Calcul des chemins **incrémental** : 4096 cases par tick, et les unités gardent l'ancien champ jusqu'à ce que le nouveau soit prêt. Plus d'à-coup à la pose d'un mur. Le premier calcul, au chargement de la carte, reste fait d'un bloc.
- **Grille spatiale des unités** (cases de 32 unités monde) : séparation et collisions projectile/unité ne comparent plus que les voisins, et dans le même ordre qu'avant (mêmes résultats aux tests).
- **Noyaux en cache** : `core()` et `closestCore()`, appelés par unité et par tick, ne parcourent plus tous les bâtiments.
- **Convoyeurs endormis** (`ConveyorBuild` → `sleep()`, comme v146) : un tapis vide n'est plus visité à chaque tick ; il se réveille quand un objet arrive ou quand un voisin change.
- Le benchmark v2 détaille la simulation par phase : énergie, bâtiments, chemins, unités, projectiles, feux et effets.

### Old 3DS XL, 30/11/2026, v2 (`docs/bench/2026-11-30_old3dsxl_v2.txt`)
- **Tests** : 260 réussis, 0 échec.
- **Unités** : 57,6 FPS au lieu de 32,7, simulation moyenne de 4,6 ms.
- **Calcul des chemins** : plus d'à-coup. La phase « chemins » coûte 0,13 ms par tick au plus.
- **Base industrielle** : toujours 30 FPS. La simulation prend 6,1 ms, dont 5,8 ms pour les bâtiments. Le dessin CPU prend 13,5 ms.
- **Dessin CPU** : 9,6 ms sur Ground Zero, 11 ms avec la minimap, alors que le GPU ne travaille que 3 à 4 ms. C'est devenu le premier poste.

### Corrections qui en découlent (à vérifier avec la v3)
- **Dessin** : le profilage sur PC (callgrind avec un backend vide) montre que notre code de dessin coûte environ 35 000 instructions par image, soit moins de 0,3 ms. Le temps console est donc dans citro2d.
  - citro2d vide son lot de sommets (un appel GPU complet) à chaque changement de texture.
  - Il le vide aussi à chaque alternance entre un rectangle plein et une image (`C2D_DrawRectSolid` puis `C2D_DrawImage` changent le mode de source ; vérifié dans `libcitro2d.a`).
  - Le HUD, les barres, les fonds de panneaux et la minimap alternaient sans arrêt.
  - Correctif 1 : les rectangles et les lignes sont maintenant dessinés avec un texel blanc présent dans chaque feuille (`world-solid`, `nine-solid`), en prenant celui de la feuille déjà liée.
  - Correctif 2 : l'atlas est regroupé par usage, monde d'un côté et interface de l'autre. Les objets sur les tapis ont leur copie dans la feuille du monde.
- **Unités et projectiles** : test d'obstacle au sol direct sur la grille, recherche de cibles bornée et sans doublon, tri de séparation supprimé. Callgrind : −38 % d'instructions sur la scène de combat, −35 % sur les unités.
- La v3 du benchmark déplace le joueur pendant les mesures et découpe le dessin en monde, HUD et écran du bas.

### Old 3DS XL, 30/11/2026, v3 (`docs/bench/2026-11-30_old3dsxl_v3.txt`)
- Le correctif des rectangles (texel blanc) n'a presque rien changé : Ground Zero dessine en 9,35 ms au lieu de 9,58.
- **Dessin par partie** :
  - le monde coûte 4,9 ms à l'arrêt et 7,6 ms en vol sur Ground Zero, 10 ms sur la base industrielle et 9,2 ms en traversant Ruinous Shores (48 FPS) ;
  - le HUD de Ground Zero coûte 3,1 ms (objectifs) ;
  - l'écran du bas coûte 1,4 ms, et 7,3 ms avec la minimap ouverte (42,7 FPS).
- Sur PC, on compte environ 210 appels pour le HUD de Ground Zero et 133 pour l'écran du bas. Cela fait 10 à 15 µs par appel sur console, beaucoup plus que prévu. La v4 mesure ce coût directement.

### Corrections qui en découlent (à vérifier avec la v4)
- **Cache du sol** :
  - le terrain statique (sol, minerai, ombres et corps des murs, décor) est rendu une fois dans des textures de 8 × 8 cases (128 × 128 pixels, en VRAM, en mémoire linéaire si la VRAM manque) ;
  - chaque image dessine une quinzaine de ces textures au lieu d'environ 500 sprites ;
  - les morceaux autour de la vue sont préparés à l'avance, deux par image ;
  - un morceau n'est affiché qu'à partir de l'image suivant son rendu ; si un morceau visible manque, l'image dessine le terrain directement, comme avant ;
  - le sens des lignes dans ces textures est mesuré au démarrage (`calibrateLayers`).
- **Minimap** : ses segments sont dessinés dans une texture, une part par image, puis affichés d'un bloc.
- **Contrôle** : `tests/run_scenes.sh` enregistre 51 vues (3 cartes, vol, téléportation, bord de carte, minimap) avec et sans cache. `tools/compare_shots.py` exige des images identiques au pixel près : 0 différence.
- **Texte** : recherche directe des glyphes ASCII.
