XPlotter {VERSION} - Dataref time plotter for X-Plane 12
=========================================================

[English]

XPlotter plots any X-Plane dataref over time (simulator or plugin datarefs),
in a window inside X-Plane. It works on its own, without any other plugin.

Requirements
  - X-Plane 12 (does not load in X-Plane 11)
  - Windows 64-bit, Linux 64-bit (glibc 2.34 or newer, e.g. Ubuntu 22.04+)
    or macOS 10.15+ (Apple Silicon and Intel)

Installation
  Copy the "XPlotter" folder into "X-Plane 12/Resources/plugins/".
  You should get: X-Plane 12/Resources/plugins/XPlotter/win_x64/XPlotter.xpl
  (X-Plane picks win_x64, lin_x64 or mac_x64 for your system by itself.)
  macOS: if X-Plane refuses to load the plugin after a download, run in Terminal
    xattr -dr com.apple.quarantine "<X-Plane 12>/Resources/plugins/XPlotter"

Use
  Menu Plugins > XPlotter > Show / hide the plotter,
  or bind a key to the command "xplotter/toggle".
  The EN / FR button in the toolbar switches the interface language.
  See the user manual for details.

Files written by XPlotter
  Output/preferences/XPlotter.prf   settings and channel list
  Output/XPlotter/*.csv             CSV exports
  Output/XPlotter/lists/*.xpl       saved channel lists

For plugin developers
  Plugin signature: nemov31.xplotter
  Another plugin can send a dataref to plot with XPLMSendMessageToPlugin,
  see the user manual ("For developers").

Licence: see LICENSES.txt.


[Francais]

XPlotter trace dans le temps n'importe quel dataref d'X-Plane (simulateur ou
plugin), dans une fenetre d'X-Plane. Il fonctionne seul, sans autre plugin.

Configuration requise
  - X-Plane 12 (ne se charge pas dans X-Plane 11)
  - Windows 64 bits, Linux 64 bits (glibc 2.34 ou plus recent, ex. Ubuntu 22.04+)
    ou macOS 10.15+ (Apple Silicon et Intel)

Installation
  Copier le dossier "XPlotter" dans "X-Plane 12/Resources/plugins/".
  On doit obtenir : X-Plane 12/Resources/plugins/XPlotter/win_x64/XPlotter.xpl
  (X-Plane choisit seul win_x64, lin_x64 ou mac_x64 selon le systeme.)
  macOS : si X-Plane refuse de charger le plugin apres un telechargement, lancer
  dans le Terminal
    xattr -dr com.apple.quarantine "<X-Plane 12>/Resources/plugins/XPlotter"

Utilisation
  Menu Plugins > XPlotter > Show / hide the plotter,
  ou une touche affectee a la commande "xplotter/toggle".
  Le bouton EN / FR de la barre d'outils change la langue de l'interface.
  Voir le manuel utilisateur pour le detail.

Fichiers ecrits par XPlotter
  Output/preferences/XPlotter.prf   reglages et liste des canaux
  Output/XPlotter/*.csv             exports CSV
  Output/XPlotter/lists/*.xpl       listes de canaux sauvees

Pour les developpeurs de plugins
  Signature du plugin : nemov31.xplotter
  Un autre plugin peut envoyer un dataref a tracer avec
  XPLMSendMessageToPlugin, voir le manuel ("Pour les developpeurs").

Licence : voir LICENSES.txt.
