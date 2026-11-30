# 0.4 lot 6 : progression

## Tutoriel Ground Zero : objectifs mesurés
La carte officielle `groundZero.msav` contient 17 `MapObjectives`. `tools/build_assets.py` les ajoute à la carte `.m3d` (nouvelle section, lue si présente) et le moteur les suit comme v146 :

| Classe | Condition |
|---|---|
| `Item` | objets dans le noyau |
| `CoreItem` | objets livrés au noyau (statistique) |
| `BuildCount` | nombre de blocs construits |
| `Timer` | durée écoulée |
| `DestroyUnits` | ennemis détruits |
| `Flag` | voir ci-dessous |

Un objectif s'active quand ses parents sont faits. `flagsAdded` déclenche une vague (`spawnWave`) ou lance le minuteur des vagues (`allowWaves`). Ground Zero commence donc **sans vagues automatiques** jusqu'à la fin du tutoriel, comme dans v146 ; le bouton « Vague suiv. » reste disponible.

Les textes sont ceux du bundle, en version tactile (`gz.*.mobile`). Ils s'affichent en haut à droite de l'écran supérieur. Les glyphes de la police d'icônes et les balises de couleur sont retirés. Le texte « Arrivée des ennemis dans {0} » affiche le compte à rebours.

Les drapeaux `duoAmmo` / `scatterAmmo` sont levés dans v146 par les processeurs de la carte (non portés). Ici, ils sont lus directement sur les tourelles : un Duo ou un Disperseur approvisionné. La limite de zone de carte (`limitMapArea`) n'est pas portée.

Sauvegarde **format 7** : définitions et progression des objectifs.

## Recherche (arbre technologique)
`SerpuloTechTree.java` est analysé à la génération : 86 nœuds portés, avec leur parent porté le plus proche et les conditions `SectorComplete` des secteurs portés. Les coûts suivent `Block.researchRequirements()` : `60 × m + quantité^1,11 × 20 × m`, arrondi à 10, puis `UI.roundAmount`. Par exemple, le convoyeur coûte 80 cuivre et la jonction 100. L'arrondi `Mathf.round(int, pas)` d'Arc est supposé tronquer.

- Le paiement se fait avec le noyau du secteur en cours. Dans v146, les objets de tous les secteurs comptent.
- Dans une campagne neuve, seule la racine (noyau Éclat) et les blocs hors de l'arbre sont débloqués ; une campagne antérieure à l'arbre garde tout débloqué. La palette et la base de données n'affichent que les blocs débloqués. La progression est sauvée dans `campaign.txt` (ligne `research=`).
- **Écran** : menu pause → « Arbre technologique ». En bas, l'arbre en ordre préfixe (chaque nœud suit son parent) : blocs recherchés en couleur, accessibles grisés (avec bord or si le noyau peut payer), inaccessibles en « ? ». En haut, la fiche : coût avec stock actuel / requis, secteur requis, description. A, ou le bouton « Rechercher », paie et débloque.

Planche : `docs/captures/arbre_technologique.png` (rendu PC avec le vrai atlas).

## Aperçu des vagues
Le panneau de vague (`Tex.wavepane`) affiche, sous le compte à rebours, la composition de la prochaine vague : icône de l'unité et nombre (`SpawnGroup.getSpawned × nombre de points d'apparition`), en bleu clair si elle porte un bouclier.

## Noyau amélioré
`CoreBlock.canPlaceOn` / `placeBegan` : un noyau Fondation ne se pose que sur un noyau plus petit de l'équipe, et l'amélioration est **instantanée**, payée par le noyau (3000 cuivre, 3000 plomb, 2000 silicium). Les objets sont conservés, dans la limite de la nouvelle capacité. Les noyaux des cartes officielles sont posés tels quels au chargement.

## Cargaisons entre secteurs
À la capture d'un secteur, le contenu de son noyau part en cargaison (`cargo=` dans `campaign.txt`, plafonné à 4000 par objet). Au démarrage d'un **nouveau** secteur, la cargaison arrive avec le noyau (dans la limite de sa capacité), avec un message. C'est une adaptation simple du lancement de noyau et de la plateforme de lancement de v146, qui ne sont pas portés.

## Partie personnalisée : survie et bac à sable
Menu des secteurs → « Partie personnalisée » (`customgame`) :
- mode Survie ou Bac à sable ;
- difficulté Facile, Normale ou Difficile, en survie ;
- graine de carte aléatoire (X ou toucher pour en tirer une autre) ;
- Nouvelle partie, ou Continuer (`custom.sav`, copie `.prev` conservée).

**Carte générée** (`source/mapgen.cpp`) : 96 × 72 cases, à partir d'une graine. Biome tiré au sort parmi les sols et murs des cartes officielles. Relief en bruit de valeur pour les murs et l'eau, une couche de bruit par minerai (titane et ferraille plus loin du noyau), cuivre et plomb garantis près du noyau. Un chemin terrestre est creusé du point d'apparition au noyau. Même graine, même carte. C'est une adaptation compacte de `SerpuloPlanetGenerator`, qui dépend du maillage de la planète.

- **Vagues** : `DefaultWaves` de `game/Waves.java`, sans fin.
- **Difficulté** (adaptation, v146 n'a pas de réglage de difficulté) : intervalle des vagues ×1,5 / ×1 / ×0,75 et santé des ennemis ×0,75 / ×1 / ×1,5.
- **Bac à sable** : `Rules.infiniteResources` (construction gratuite), tous les blocs disponibles, vagues seulement à la demande (« Vague suiv. »).
- Les parties personnalisées ne touchent ni à la recherche ni à la campagne.

Sauvegarde **format 8** : mode, graine, difficulté.

Planche : `docs/captures/partie_personnalisee.png`.

## Tests
`testGroundZeroObjectives`, `testCoreUpgrade` et `testCustomGames` dans `tests/host_test.cpp`, ainsi que la vérification de recherche dans `tests/control_scenes.cpp`.
