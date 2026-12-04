#pragma once
#ifndef XPLOTTER_PLOTWINDOW_H
#define XPLOTTER_PLOTWINDOW_H

#include "ui/ImGuiXPWindow.h"

#include "DatarefCatalog.h"
#include "Recorder.h"

#include <string>
#include <vector>

namespace xplotter {

class PlotWindow : public xpgui::ImGuiXPWindow {
public:
	PlotWindow(Recorder& recorder, DatarefCatalog& catalog);

	// Ajout depuis l'exterieur (message d'un autre plugin, preferences...)
	void addChannel(const std::string& spec);

	void loadPrefs();
	void savePrefs() const;

protected:
	void buildInterface() override;

private:
	void drawToolbar();
	void drawChannelPanel();
	void drawCatalog();
	void drawPlots();
	void drawHoverTooltip();
	void exportCsv();
	void setStatus(const std::string& s, bool error = false);

	Recorder&       mRec;
	DatarefCatalog& mCatalog;

	bool  mFollow = true;
	float mWindowSec = 60.0f;
	bool  mExcelFr = false;
	bool  mShowCatalog = false;
	bool  mOnlyXfmgec = true;
	int   mArrayIndex = 0;
	char  mAddBuf[256] = { 0 };
	ImGuiTextFilter mCatalogFilter;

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
