#pragma once
#ifndef XPLOTTER_LANG_H
#define XPLOTTER_LANG_H

// ============================================================================
//  Langue de l'interface (anglais par defaut, francais en option).
//  Usage : tr("Clear", "Effacer")
//  Le choix est enregistre dans XPlotter.prf (cle "lang en|fr").
// ============================================================================

namespace xplotter {

enum class Lang { EN = 0, FR = 1 };

inline Lang gLang = Lang::EN;

inline const char* tr(const char* en, const char* fr)
{
	return gLang == Lang::FR ? fr : en;
}

} // namespace xplotter

#endif // XPLOTTER_LANG_H
