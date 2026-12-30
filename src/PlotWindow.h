#pragma once
#ifndef XPLOTTER_PLOTWINDOW_H
#define XPLOTTER_PLOTWINDOW_H

#include "ui/ImGuiXPWindow.h"

#include "DatarefCatalog.h"
#include "Recorder.h"

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

namespace xplotter {

class PlotWindow : public xpgui::ImGuiXPWindow {
public:
	PlotWindow(Recorder& recorder, DatarefCatalog& catalog);

	// Ajout depuis l'interface ou l'exterieur (message d'un autre plugin).
	// Accepte "nom", "nom[i]", et les plages "nom[a-b]" / "nom[*]" : les
	// elements d'une plage sont regroupes dans un graphe libre.
	void addChannel(const std::string& spec);

	void loadPrefs();
	void savePrefs() const;

	// Appele quand l'utilisateur change de langue (textes du menu X-Plane)
	std::function<void()> onLanguageChanged;

protected:
	void buildInterface() override;

private:
	void drawToolbar();
	void drawChannelPanel();
	void drawListTools();
	void drawCatalog();
	void drawFormulaEditor();
	void insertInFormula(const std::string& text);
	void drawPlots();
	void drawHoverTooltip();
	void drawTrendSettings();
	void updateTrends();
	void exportCsv();
	void setStatus(const std::string& s, bool error = false);

	// Listes de canaux : Output/XPlotter/lists/<nom>.xpl (meme format que les prefs)
	void writeChannels(std::ostream& f) const;
	bool readChannelLine(const std::string& key, std::istream& is);
	bool saveList(const std::string& name);
	bool loadList(const std::string& name, bool append);
	void refreshListFiles();

	Recorder&       mRec;
	DatarefCatalog& mCatalog;

	bool  mFollow = true;
	float mWindowSec = 60.0f;
	bool  mExcelFr = false;
	bool  mShowCatalog = false;
	// Editeur de canal calcule
	bool  mShowFormula = false;
	char  mFormulaName[64] = { 0 };
	char  mFormulaExpr[1024] = { 0 };
	int   mFormulaEdit = -1;      // canal en cours de modification (-1 : nouveau)
	bool  mFormulaHelp = false;
	int   mArrayIndex = 0;
	int   mRangeFrom = 0;    // plage d'indices (menu contextuel des tableaux)
	int   mRangeTo = 0;
	char  mAddBuf[256] = { 0 };
	ImGuiTextFilter mCatalogFilter;
	char  mListName[64] = { 0 };
	bool  mListAppend = false;
	std::vector<std::string> mListFiles;
	int   mLastLoaded = -1;   // canal cible de la ligne "color" qui suit "chan"

	// Tendance : pente (regression lineaire) sur les mTrendWinSec dernieres
	// secondes. "Stable" si la variation sur cette fenetre est inferieure a
	// mTrendTolPct % de l'amplitude du canal sur la duree affichee.
	struct Trend {
		bool  valid = false;
		float slope = 0.0f;   // unite / s
		float angle = 0.0f;   // radians, 0 = stable, > 0 = monte
		float range = 0.0f;   // amplitude (max - min) sur la duree affichee
	};
	std::vector<Trend> mTrends;   // un par canal (meme indice)
	float mTrendWinSec = 1.0f;
	float mTrendTolPct = 2.0f;
	bool  mTrendOnPlots = true;
	float mRangeTime = -100.0f;   // dernier recalcul des amplitudes

	bool  mHovered = false;
	float mHoverT = 0.0f;

	float mTime = 0.0f;
	float mRetryTime = 0.0f;
	std::string mStatus;
	bool  mStatusError = false;
	float mStatusTime = -100.0f;

	// buffers temporaires de trace (decimation)
	std::vector<float> mXs, mYs;
};

} // namespace xplotter

#endif // XPLOTTER_PLOTWINDOW_H
