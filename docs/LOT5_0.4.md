# 0.4 lot 5 : construction (partiel)

| Fonction | Commandes | Règle v146 |
|---|---|---|
| Tracé en L | maintenir A et déplacer le curseur : si le curseur saute de plusieurs cases, la ligne suit l'axe X puis l'axe Y, case par case, et s'arrête au premier obstacle | `Placement` (ligne de pose) |
| Pas selon la taille | les blocs de 2×2 ou plus sont posés tous les `size` cases le long du tracé | espacement des lignes de `Placement` |
| Remplacement en ligne | poser un bloc du même groupe et de la même taille sur un bloc existant le remplace (murs cuivre → titane, convoyeur → jonction ou tapis plastanium, conduite → routeur de liquide, tourelle → tourelle) | `Block.canReplace` (`BlockGroup` : transport, murs, liquides, tourelles) |
| Démolition de zone | mode Démolir : maintenir A d'un coin à l'autre (rectangle rouge), relâcher, puis **X** pour confirmer ou **B** pour annuler ; une seule case est démolie sans confirmation | sélection rectangulaire de démolition ; le noyau est toujours exclu |

Tests hôte : 5 vérifications (`testLot5`) : chemin en L, 5 murs de cuivre remplacés par du titane et reconstruits, jonction acceptée sur un convoyeur et mur ou conduite refusés, démolition d'une zone (6 blocs, aucun doublon, noyau exclu). Total : 231 vérifications, 0 échec.

Le remplacement ne rembourse pas le bloc remplacé. C'était déjà le cas pour les convoyeurs ; le remboursement exact de v146 reste à vérifier.

## Reste du lot 5
- Schémas copiables et rotatifs
- Minimap tactile : il faut une texture dynamique, car dessiner case par case serait trop lent sur Old 3DS.
- Catalogue des recettes
- Page de diagnostic des blocages : la fiche du bloc donne déjà l'état et sa raison.
