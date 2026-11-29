# Interface : direction artistique de Mindustry

Demande du 29/11/2026 : l'interface doit coller à la DA de Mindustry v146 tout en restant pratique sur 3DS XL.

## Ce qui vient de l'original

| Élément | Source v146 | Sur 3DS |
|---|---|---|
| Police | `core/assets/fonts/font.woff` | pixellisée par `tools/build_assets.py` en 8, 10, 12, 14, 18 et 24 px dans l'atlas ; jeu de caractères : ASCII, toutes les lettres des bundles fr/en/de/es/it et des textes de l'interface. Le japonais garde la police système (repli automatique, `gfx::sysText`) |
| Boutons | `Tex.button` / `button-over` (bord or, élément actif) / `button-red` (démolition) — `Styles.defaultt` | 9-patch officiels, coupés selon leurs repères et réduits de moitié comme les sprites du monde (coins à 45° de 6 px) |
| Panneaux | `Tex.pane` (noir 60 %, bord gris), `Tex.wavepane` (panneau de vague du HUD) | fiche du bloc, barre du haut, panneau de vague de l'écran supérieur |
| Palette de construction | `PlacementFragment` : catégories `Styles.clearTogglei` (cochée = `Tex.flatDown`), blocs `Styles.selecti` (choisi = `Tex.buttonSelect`) | onglet actif et bloc choisi encadrés d'or, icônes sans fond, grisées si trop chères |
| Dialogues | `BaseDialog` : titre en `Pal.accent` sur une ligne or, fond noir | menu des secteurs, pause, écran du bas sur fond noir |

`source/font.cpp` regroupe le texte et les 9-patch. Il est commun à la version console (citro2d) et à l'enregistreur PC (`tests/gfx_host.cpp`), si bien que les captures PC montrent exactement les mêmes glyphes que la console. `tools/host_shots.sh` compile et rend une scène hôte.

Planche : `docs/captures/interfaces_da.png` (rendu PC avec le vrai atlas, pas une capture console).

## À vérifier sur console
- Lisibilité du texte de 8 et 10 px sur l'écran inférieur de la 3DS XL.
- FPS du menu pause : l'atlas tient maintenant sur deux feuilles (les glyphes en débordent), d'où un changement de texture de plus par image au maximum.

## Disposition (étape 2)
- **Ressources du noyau** (`CoreItemsDisplay`) : en haut à gauche de l'écran supérieur, sous le panneau de vague, fond `Styles.black6`, trois par rangée (au-delà de 9999 : « 12k »).
- **Palette** : l'écran du bas gagne une rangée, soit 7 × 3 = 21 blocs par page au lieu de 14.
- **Barre de placement** (`MobileInput.buildPlacementUI`) : ligne `Pal.gray`, puis boutons icônes transparents tirés de `icon.ttf`. On y trouve le marteau (démolir, en rouge quand actif), la pioche (miner), la copie (mode schéma), la flèche orientée selon la rotation (l'icône « rotation » en mode schéma) et la validation (zone de démolition ou pose du schéma, grisée s'il n'y a rien à valider). Toucher un mode actif ramène à la construction, comme dans Mindustry.
- **Schémas** : mode copie. Maintenir A sur une zone la copie (rectangle or) ; ensuite A ou ✓ pose la copie centrée sur le curseur (aperçu fantôme, rouge là où la pose est impossible), X ou ↻ la tourne d'un quart de tour, B l'efface. Les liens des nœuds électriques et les réglages (trieur, pont) ne sont pas copiés.

Planche : `docs/captures/interfaces_da_hud.png`.

## Base de données (étape 3)
Menu pause → « Base de données » (`DatabaseDialog`). L'écran du bas porte les onglets Blocs / Objets / Unités (`content.*.name`) et une grille de 8 × 4 icônes avec défilement. L/R changent d'onglet, la croix ou le tactile choisissent, B revient. L'écran du haut affiche la fiche (`ContentInfoDialog`) : icône et nom en or, ligne or, description officielle (`*.description`), puis les caractéristiques regroupées comme dans Mindustry : Caractéristiques, Énergie, Liquides, Fabrication, Fonction. Libellés et unités viennent des bundles (`stat.*`, `category.*`, `unit.*`).

Planche : `docs/captures/base_de_donnees.png`.

## Minimap (étape 4)
Bouton carte (`Icon.map`) dans la barre du haut de l'écran inférieur, à gauche de « Vague suiv. ». La carte remplace la palette (`MinimapFragment`) :
- sols, minerais et murs aux couleurs moyennes de leurs sprites (`Block.mapColor`, calculées à la génération) ;
- bâtiments aux couleurs d'équipe ;
- unités en points ;
- rectangle de la vue de l'écran du haut.

Toucher un point y envoie le vaisseau du joueur ; le stick reprend la main. B ou le bouton carte referment.

Pour l'Old 3DS, la carte est dessinée en segments horizontaux de même couleur. Ils sont recalculés une fois par seconde, seulement quand la carte est ouverte.

Planche : `docs/captures/minimap.png`.

## Suite
- Lot 6 (progression).
