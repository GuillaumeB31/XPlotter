# Feuille de route / Roadmap

Améliorations envisagées pour les prochaines versions de XPlotter. Rien n'est figé :
l'ordre, le contenu et la forme de chaque point peuvent évoluer.
*Planned improvements — English below.*

## Idées

### 1. Indicateur de tendance sur les courbes — *fait (prochaine version)*

Voir d'un coup d'œil si une valeur monte, descend ou reste stable.

Pistes :
- flèche ↑ / ↓ / → à côté de chaque canal dans la liste et dans la légende ;
- valeur de la pente (dérivée, en unité/s) dans l'infobulle de survol ;
- seuil réglable pour considérer une valeur comme « stable » (éviter le scintillement dû au bruit) ;
- calcul sur une fenêtre glissante (moyenne sur N échantillons ou N secondes).

### 2. Outils de calcul sur les datarefs — *fait (prochaine version)*

Créer des canaux « virtuels » calculés à partir d'autres canaux.

Pistes :
- opérations entre canaux : `A + B`, `A − B`, `A × B`, `A / B` ;
- opérations avec une constante : décalage, facteur d'échelle, conversion d'unités ;
- fonctions : `abs`, `min`, `max`, dérivée, intégrale, moyenne glissante / filtre passe-bas ;
- saisie sous forme d'expression (ex. `sim/flightmodel/position/indicated_airspeed * 1.852`) ;
- canaux virtuels enregistrés dans les listes de canaux et exportés en CSV comme les autres.

### 3. Tracer les éléments d'un tableau en un clic — *fait (prochaine version)*

Pour les datarefs de type tableau (`float[]`, `int[]`) :
- bouton « tracer tous les index » dans le navigateur de datarefs ;
- ou plage d'index à choisir (de *i* à *j*) avant l'ajout ;
- couleurs attribuées automatiquement, regroupement dans le même graphe.

## Proposer une idée

Ouvrez une *issue* sur le dépôt GitHub en décrivant le besoin et, si possible, un cas d'usage.

---

## English

Planned improvements for upcoming XPlotter versions. Nothing is set in stone.

1. **Trend indicator on curves** *(done, next release)* — ↑ / ↓ / → arrow next to each channel, slope (units/s)
   in the hover tooltip, adjustable "stable" threshold, computed over a sliding window.
2. **Calculation tools on datarefs** *(done, next release)* — virtual channels built from other channels:
   arithmetic between channels, constants (offset, scale, unit conversion), functions
   (`abs`, `min`, `max`, derivative, integral, moving average / low-pass filter),
   expression input; saved in channel lists and exported to CSV.
3. **Plot array elements in one click** *(done, next release)* — "plot all indexes" button in the dataref
   browser for array datarefs, or a from–to index range; automatic colours, same graph.

Ideas welcome: open an issue on the GitHub repository.
