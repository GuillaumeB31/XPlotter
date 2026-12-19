// ============================================================================
//  XPlotter : traceur temporel de datarefs pour X-Plane 12.
//
//  Plugin autonome : il trace n'importe quel dataref (X-Plane ou plugin).
//  Un autre plugin peut lui envoyer un dataref a tracer (voir XPlotterAPI.h).
//
//  Menu : Plugins > XPlotter
//  Commande : xplotter/toggle (affectable a une touche)
// ============================================================================

#include "XPLMDataAccess.h"
#include "XPLMMenus.h"
#include "XPLMPlugin.h"
#include "XPLMProcessing.h"
#include "XPLMUtilities.h"

#include "XPlotterAPI.h"
#include "ui/ImGuiXPWindow.h"

#include "DatarefCatalog.h"
#include "Lang.h"
#include "PlotWindow.h"
#include "Recorder.h"

#include <cstring>

#ifndef XPLM400
#error XPlotter doit etre compile avec le SDK X-Plane 4.x (XPLM400) : enumeration des datarefs
#endif

namespace {

xplotter::Recorder*       gRecorder = nullptr;
xplotter::DatarefCatalog* gCatalog = nullptr;
xplotter::PlotWindow*     gWindow = nullptr;
XPLMFlightLoopID          gLoop = nullptr;
XPLMMenuID                gMenu = nullptr;
int                       gMenuItem = -1;
int                       gToggleItem = -1;
XPLMCommandRef            gToggleCmd = nullptr;
float                     gRetryTimer = 0.0f;

void toggleWindow()
{
	if (gWindow)
		gWindow->toggleVisible();
}

void menuHandler(void*, void* item)
{
	if (item && !std::strcmp((const char*)item, "toggle"))
		toggleWindow();
}

int toggleCommand(XPLMCommandRef, XPLMCommandPhase phase, void*)
{
	if (phase == xplm_CommandBegin)
		toggleWindow();
	return 0;
}

// Apres le modele de vol : les plugins de calcul ont deja tourne
// pour cette frame.
float flightLoop(float elapsed, float, int, void*)
{
	if (gRecorder) {
		gRecorder->tick();
		gRetryTimer += elapsed;
		if (gRetryTimer > 2.0f) {
			gRetryTimer = 0.0f;
			if (gRecorder->hasUnresolved())
				gRecorder->retryResolve();
		}
	}
	return -1.0f;
}

void updateMenuNames()
{
	if (gMenu && gToggleItem >= 0)
		XPLMSetMenuItemName(gMenu, gToggleItem,
		                    xplotter::tr("Show / hide the plotter", "Afficher / masquer le traceur"), 0);
}

} // namespace

PLUGIN_API int XPluginStart(char* outName, char* outSig, char* outDesc)
{
	std::strcpy(outName, "XPlotter");
	std::strcpy(outSig, XPLOTTER_PLUGIN_SIG);
	std::strcpy(outDesc, "Dataref time plotter v" XPLOTTER_VERSION);

	XPLMEnableFeature("XPLM_USE_NATIVE_PATHS", 1);
	XPLMEnableFeature("XPLM_WANTS_DATAREF_NOTIFICATIONS", 1);

	gRecorder = new xplotter::Recorder();
	gCatalog = new xplotter::DatarefCatalog();
	gWindow = new xplotter::PlotWindow(*gRecorder, *gCatalog);
	gWindow->loadPrefs();

	gToggleCmd = XPLMCreateCommand("xplotter/toggle", "XPlotter: show / hide the plotter");
	XPLMRegisterCommandHandler(gToggleCmd, toggleCommand, 1, nullptr);

	gMenuItem = XPLMAppendMenuItem(XPLMFindPluginsMenu(), "XPlotter", nullptr, 0);
	gMenu = XPLMCreateMenu("XPlotter", XPLMFindPluginsMenu(), gMenuItem, menuHandler, nullptr);
	// L'item de menu declenche la commande (le raccourci clavier s'affiche dans le menu)
	gToggleItem = XPLMAppendMenuItemWithCommand(gMenu, "Show / hide the plotter", gToggleCmd);
	updateMenuNames();   // langue lue dans les preferences
	gWindow->onLanguageChanged = updateMenuNames;

	XPLMCreateFlightLoop_t fl;
	fl.structSize = sizeof(fl);
	fl.phase = xplm_FlightLoop_Phase_AfterFlightModel;
	fl.callbackFunc = flightLoop;
	fl.refcon = nullptr;
	gLoop = XPLMCreateFlightLoop(&fl);
	return 1;
}

PLUGIN_API void XPluginStop(void)
{
	if (gWindow)
		gWindow->savePrefs();
	if (gLoop) {
		XPLMDestroyFlightLoop(gLoop);
		gLoop = nullptr;
	}
	if (gToggleCmd)
		XPLMUnregisterCommandHandler(gToggleCmd, toggleCommand, 1, nullptr);
	if (gMenu)
		XPLMDestroyMenu(gMenu);
	delete gWindow;
	gWindow = nullptr;
	xpgui::ImGuiXPWindow::shutdownShared();
	delete gCatalog;
	gCatalog = nullptr;
	delete gRecorder;
	gRecorder = nullptr;
}

PLUGIN_API int XPluginEnable(void)
{
	if (gLoop)
		XPLMScheduleFlightLoop(gLoop, -1.0f, 1);
	return 1;
}

PLUGIN_API void XPluginDisable(void)
{
	if (gLoop)
		XPLMScheduleFlightLoop(gLoop, 0.0f, 1);
	if (gWindow)
		gWindow->savePrefs();
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID, int inMsg, void* inParam)
{
	if (inMsg == XPLOTTER_MSG_ADD_CHANNEL && inParam && gWindow) {
		gWindow->addChannel((const char*)inParam);
		if (!gWindow->isVisible())
			gWindow->setVisible(true);
	} else if (inMsg == XPLM_MSG_DATAREFS_ADDED) {
		if (gCatalog)
			gCatalog->markDirty();
		if (gRecorder && gRecorder->hasUnresolved())
			gRecorder->retryResolve();
	}
}
