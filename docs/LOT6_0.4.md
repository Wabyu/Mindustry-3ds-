# 0.4 lot 6 : progression (en cours)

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

## Reste du lot 6
Aperçu des vagues, survie à difficulté réglable sur carte générée par graine, bac à sable, noyau Fondation par amélioration du noyau, cargaisons entre secteurs.
