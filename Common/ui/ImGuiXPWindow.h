#pragma once
#ifndef XPGUI_IMGUIXPWINDOW_H
#define XPGUI_IMGUIXPWINDOW_H

// ============================================================================
//  ImGuiXPWindow : une fenetre X-Plane "moderne" (XPLMCreateWindowEx) dont le
//  contenu est dessine avec Dear ImGui.
//
//  Utilisation :
//      class MaFenetre : public xpgui::ImGuiXPWindow {
//      public:
//          MaFenetre() : ImGuiXPWindow("Titre", 600, 400) {}
//      protected:
//          void buildInterface() override { ImGui::Text("Hello"); }
//      };
//
//  - Une fenetre = un contexte ImGui (et un contexte ImPlot si
//    XPGUI_WITH_IMPLOT est defini). L'atlas de polices est partage.
//  - Rendu OpenGL "fixed pipeline", dans le callback de dessin de la fenetre,
//    dans le repere d'X-Plane (boxels) : compatible mise a l'echelle de l'UI
//    et fenetres detachees (pop-out).
//  - Le clavier n'est capture que lorsqu'un champ texte ImGui est actif, pour
//    ne pas voler les raccourcis du simulateur. Echap rend le clavier.
//  - A la fin du plugin : detruire les fenetres PUIS appeler
//    ImGuiXPWindow::shutdownShared().
// ============================================================================

#include "XPLMDisplay.h"
#include "XPLMProcessing.h"
#include "imgui.h"

namespace xpgui {

class ImGuiXPWindow {
public:
	ImGuiXPWindow(const char* title, int width, int height);
	virtual ~ImGuiXPWindow();

	ImGuiXPWindow(const ImGuiXPWindow&) = delete;
	ImGuiXPWindow& operator=(const ImGuiXPWindow&) = delete;

	void setVisible(bool visible);
	bool isVisible() const;
	void toggleVisible() { setVisible(!isVisible()); }
	void bringToFront();

	void popOut();
	void popIn();
	bool isPoppedOut() const;

	XPLMWindowID windowId() const { return mWindow; }

	// Police a chasse fixe (valeurs numeriques alignees). Peut etre nullptr
	// si la police d'X-Plane n'a pas ete trouvee : ImGui::PushFont(nullptr)
	// est alors sans effet (police par defaut).
	static ImFont* monoFont();

	// Libere la texture de police partagee. A appeler une fois, apres la
	// destruction de toutes les fenetres (XPluginStop).
	static void shutdownShared();

protected:
	// Contenu de la fenetre, appele a chaque frame quand elle est visible.
	// On est deja dans un ImGui::Begin() qui occupe toute la fenetre.
	virtual void buildInterface() = 0;

	// Drapeaux de la fenetre ImGui interne (ex. ImGuiWindowFlags_MenuBar).
	virtual ImGuiWindowFlags extraWindowFlags() const { return 0; }

private:
	static void cbDraw(XPLMWindowID id, void* refcon);
	static int cbMouseLeft(XPLMWindowID id, int x, int y, XPLMMouseStatus status, void* refcon);
	static int cbMouseRight(XPLMWindowID id, int x, int y, XPLMMouseStatus status, void* refcon);
	static int cbWheel(XPLMWindowID id, int x, int y, int wheel, int clicks, void* refcon);
	static void cbKey(XPLMWindowID id, char key, XPLMKeyFlags flags, char vkey, void* refcon, int losingFocus);
	static XPLMCursorStatus cbCursor(XPLMWindowID id, int x, int y, void* refcon);

	static float cbDeferred(float, float, int, void* refcon);
	void applyPendingMode();
	void draw();
	int  mouse(int x, int y, XPLMMouseStatus status, int button);
	void key(char key, XPLMKeyFlags flags, char vkey, int losingFocus);
	void updateMousePos(int x, int y);
	void makeCurrent();

	XPLMWindowID  mWindow = nullptr;
	ImGuiContext* mContext = nullptr;
	void*         mPlotContext = nullptr;   // ImPlotContext* si XPGUI_WITH_IMPLOT
	double        mLastTime = 0.0;
	bool          mMouseDown[2] = { false, false };
	int           mCursorX = 0, mCursorY = 0;  // derniere position connue (boxels globaux)
	bool          mCursorValid = false;
	XPLMFlightLoopID mDeferredLoop = nullptr;
	int           mPendingMode = 0;   // 0 rien, 1 detacher, 2 rattacher
};

} // namespace xpgui

#endif // XPGUI_IMGUIXPWINDOW_H
