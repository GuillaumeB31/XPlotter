# XPlotter

Traceur temporel de datarefs pour X-Plane 12 (Windows, Linux, macOS).
*Dataref time plotter for X-Plane 12 — English below.*

XPlotter trace dans le temps n'importe quel dataref (simulateur ou plugin), dans une
fenêtre ImGui d'X-Plane : jusqu'à 8 graphes analogiques plus un panneau logique,
enregistrement continu, export CSV, listes de canaux, interface anglais / français.

Manuels utilisateur : [`docs/`](docs/) (français et anglais).
Feuille de route / roadmap : [`ROADMAP.md`](ROADMAP.md).

## Compiler

### Windows — Visual Studio

Ouvrir `XPlotter.sln`, configuration **Release x64** (ou Debug x64), compiler.
Résultat : `Release\plugins\XPlotter\win_x64\XPlotter.xpl`.

Le SDK X-Plane est fourni dans `third_party/XPSDK` : rien d'autre à installer.
En Release, le runtime C++ est intégré (`/MT`).

Paquet de distribution Windows seul :

```
powershell -ExecutionPolicy Bypass -File package.ps1
```

→ `out\XPlotter_v<version>.zip`

### Linux / macOS — CMake

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Résultat : `build/XPlotter/<lin_x64|mac_x64>/XPlotter.xpl`.
Sous macOS le binaire est universel (Apple Silicon + Intel) et signé ad hoc.
Sous Linux il faut les en-têtes OpenGL (`libgl-dev`).

### Les trois systèmes — GitHub Actions

Onglet **Actions** > **XPlotter** > **Run workflow**. L'artefact `XPlotter_v<version>` contient le dossier `XPlotter/` prêt à zipper :
`win_x64/`, `lin_x64/`, `mac_x64/`, `README.txt`, `LICENSES.txt`.

### Publier une version

1. Mettre à jour `XPLOTTER_VERSION` dans `src/XPlotterAPI.h` et pousser.
2. Sur GitHub : **Releases** > **Draft a new release**, tag `v<version>` (ex. `v1.0.1`), publier.
3. La compilation se lance seule et ajoute `XPlotter_v<version>.zip` à la release (quelques minutes).

## Version

`XPLOTTER_VERSION` dans [`src/XPlotterAPI.h`](src/XPlotterAPI.h).

## Arborescence

| Dossier | Contenu |
| --- | --- |
| `src/` | Code du plugin (`main.cpp`, `PlotWindow`, `Recorder`, `Formula`, `DatarefCatalog`, `Lang.h`) |
| `src/ui/` | Fenêtre ImGui dans X-Plane (`ImGuiXPWindow`, rendu OpenGL) |
| `src/XPlotterAPI.h` | API publique pour les autres plugins |
| `third_party/` | Dear ImGui 1.91.9, ImPlot 0.16, SDK X-Plane 4.3.0 |
| `dist/README.txt` | README livré dans le zip |
| `docs/` | Manuels utilisateur (PDF) |

## Envoyer un dataref depuis un autre plugin

Copier `src/XPlotterAPI.h` dans le plugin, puis :

```cpp
#include "XPlotterAPI.h"

XPLMPluginID p = XPLMFindPluginBySignature(XPLOTTER_PLUGIN_SIG);   // "nemov31.xplotter"
if (p != XPLM_NO_PLUGIN_ID)
    XPLMSendMessageToPlugin(p, XPLOTTER_MSG_ADD_CHANNEL, (void*)"sim/cockpit2/gauges/indicators/airspeed_kts_pilot");
```

Pour un tableau : `nom[i]` (un élément), `nom[a-b]` (éléments a à b) ou `nom[*]`
(tous les éléments, 64 au plus). Les éléments d'une plage sont regroupés dans un
graphe libre. XPlotter ajoute le(s) canal(aux) et s'affiche.

Un canal calculé s'envoie de la même façon, précédé de `=` (voir la syntaxe dans
`src/Formula.h`) : `"=IAS km/h: sim/flightmodel/position/indicated_airspeed * 1.852"`.

---

## English

XPlotter plots any X-Plane dataref over time in an ImGui window inside X-Plane 12:
up to 8 analog plots plus a logic panel, continuous recording, CSV export, saved
channel lists, English / French interface. User manuals are in [`docs/`](docs/).

- **Windows**: open `XPlotter.sln`, build **Release x64**. `package.ps1` makes a Windows zip.
- **Linux / macOS**: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build`.
- **All three**: GitHub **Actions** > **XPlotter** > **Run workflow**; the
  `XPlotter_v<version>` artifact holds the ready-to-zip `XPlotter/` folder.
- **Other plugins** can send a dataref with `XPLMSendMessageToPlugin`, see `src/XPlotterAPI.h`
  (plugin signature `nemov31.xplotter`).

## Licence

MIT (`LICENSE`). Dear ImGui and ImPlot: MIT. X-Plane SDK: Laminar Research licence
(`third_party/XPSDK/license.txt`).
