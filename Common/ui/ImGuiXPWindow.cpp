#include "ImGuiXPWindow.h"

#include "XPLMDataAccess.h"
#include "XPLMGraphics.h"
#include "XPLMProcessing.h"
#include "XPLMUtilities.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#elif defined(__APPLE__)
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#ifdef XPGUI_WITH_IMPLOT
#include "implot.h"
#endif

#include <cfloat>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace xpgui {

// ----------------------------------------------------------------------------
//  Atlas de polices partage entre toutes les fenetres du plugin
// ----------------------------------------------------------------------------
namespace {

constexpr float kBaseFontSize = 14.0f;

ImFontAtlas* gAtlas = nullptr;
ImFont*      gMonoFont = nullptr;
int          gFontTexture = 0;     // 0 = pas encore cree
float        gUiScale = 1.0f;
int          gWindowCount = 0;

bool fileExists(const std::string& path)
{
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
		return false;
	std::fclose(f);
	return true;
}

void buildAtlas()
{
	if (gAtlas)
		return;

	// Les polices sont rasterisees a la taille reelle en pixels (echelle de
	// l'UI d'X-Plane) puis redescendues par FontGlobalScale : texte net meme
	// a 150 / 200 %.
	if (XPLMDataRef r = XPLMFindDataRef("sim/graphics/misc/user_interface_scale")) {
		float s = XPLMGetDataf(r);
		if (s >= 0.5f && s <= 4.0f)
			gUiScale = s;
	}

	gAtlas = IM_NEW(ImFontAtlas)();
	char sysPath[512] = { 0 };
	XPLMGetSystemPath(sysPath);
	const std::string fonts = std::string(sysPath) + "Resources/fonts/";
	const float px = kBaseFontSize * gUiScale;

	const std::string sans = fonts + "DejaVuSans.ttf";
	const std::string mono = fonts + "DejaVuSansMono.ttf";
	ImFont* main = nullptr;
	if (fileExists(sans))
		main = gAtlas->AddFontFromFileTTF(sans.c_str(), px, nullptr, gAtlas->GetGlyphRangesDefault());
	if (!main) {
		ImFontConfig cfg;
		cfg.SizePixels = 13.0f * gUiScale;
		gAtlas->AddFontDefault(&cfg);
	}
	if (fileExists(mono))
		gMonoFont = gAtlas->AddFontFromFileTTF(mono.c_str(), px, nullptr, gAtlas->GetGlyphRangesDefault());
	gAtlas->Build();
}

void createFontTexture()
{
	if (gFontTexture != 0 || !gAtlas)
		return;
	unsigned char* pixels = nullptr;
	int w = 0, h = 0;
	gAtlas->GetTexDataAsRGBA32(&pixels, &w, &h);

	XPLMGenerateTextureNumbers(&gFontTexture, 1);
	XPLMBindTexture2d(gFontTexture, 0);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

	gAtlas->SetTexID((ImTextureID)(intptr_t)gFontTexture);
	gAtlas->ClearTexData();   // les pixels sont dans la texture GL
}

// ----------------------------------------------------------------------------
//  Conversion boxels -> pixels pour glScissor
// ----------------------------------------------------------------------------
struct BoxelToPixel {
	float m[16];   // projection * modelview (colonne majeure)
	int   vp[4];

	void capture()
	{
		float mv[16], pj[16];
		glGetFloatv(GL_MODELVIEW_MATRIX, mv);
		glGetFloatv(GL_PROJECTION_MATRIX, pj);
		glGetIntegerv(GL_VIEWPORT, vp);
		for (int c = 0; c < 4; ++c)
			for (int r = 0; r < 4; ++r) {
				float s = 0.0f;
				for (int k = 0; k < 4; ++k)
					s += pj[k * 4 + r] * mv[c * 4 + k];
				m[c * 4 + r] = s;
			}
	}

	void apply(float x, float y, float& px, float& py) const
	{
		const float cx = m[0] * x + m[4] * y + m[12];
		const float cy = m[1] * x + m[5] * y + m[13];
		float cw = m[3] * x + m[7] * y + m[15];
		if (cw == 0.0f)
			cw = 1.0f;
		px = vp[0] + (cx / cw + 1.0f) * 0.5f * vp[2];
		py = vp[1] + (cy / cw + 1.0f) * 0.5f * vp[3];
	}
};

// Rendu des listes ImGui. (left, top) = coin haut-gauche de la fenetre en boxels.
void renderDrawData(ImDrawData* dd, int left, int top)
{
	if (!dd || dd->CmdListsCount == 0)
		return;

	XPLMSetGraphicsState(0 /*fog*/, 1 /*tex units*/, 0 /*lighting*/, 0 /*alpha test*/,
	                     1 /*alpha blend*/, 0 /*depth test*/, 0 /*depth write*/);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	BoxelToPixel xf;
	xf.capture();

	glPushAttrib(GL_SCISSOR_BIT | GL_ENABLE_BIT | GL_CURRENT_BIT);
	glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	glDisable(GL_CULL_FACE);
	glEnable(GL_SCISSOR_TEST);

	// Repere ImGui : origine en haut a gauche, y vers le bas.
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glTranslatef((float)left, (float)top, 0.0f);
	glScalef(1.0f, -1.0f, 1.0f);

	for (int n = 0; n < dd->CmdListsCount; ++n) {
		const ImDrawList* cl = dd->CmdLists[n];
		const ImDrawVert* vtx = cl->VtxBuffer.Data;
		const ImDrawIdx*  idx = cl->IdxBuffer.Data;

		for (int c = 0; c < cl->CmdBuffer.Size; ++c) {
			const ImDrawCmd* cmd = &cl->CmdBuffer[c];
			if (cmd->UserCallback) {
				if (cmd->UserCallback != ImDrawCallback_ResetRenderState)
					cmd->UserCallback(cl, cmd);
				continue;
			}
			// Rectangle de decoupe ImGui -> pixels ecran
			float x1, y1, x2, y2;
			xf.apply(left + cmd->ClipRect.x, top - cmd->ClipRect.w, x1, y1);  // bas-gauche
			xf.apply(left + cmd->ClipRect.z, top - cmd->ClipRect.y, x2, y2);  // haut-droit
			const int sx = (int)(x1 < x2 ? x1 : x2);
			const int sy = (int)(y1 < y2 ? y1 : y2);
			const int sw = (int)(x1 < x2 ? x2 - x1 : x1 - x2) + 1;
			const int sh = (int)(y1 < y2 ? y2 - y1 : y1 - y2) + 1;
			if (sw <= 1 || sh <= 1)
				continue;
			glScissor(sx, sy, sw, sh);

			// VtxOffset : ImGui decoupe les grosses listes (courbes ImPlot) en
			// blocs de < 65536 sommets adresses par des index 16 bits.
			const ImDrawVert* v = vtx + cmd->VtxOffset;
			glVertexPointer(2, GL_FLOAT, sizeof(ImDrawVert), (const GLvoid*)((const char*)v + offsetof(ImDrawVert, pos)));
			glTexCoordPointer(2, GL_FLOAT, sizeof(ImDrawVert), (const GLvoid*)((const char*)v + offsetof(ImDrawVert, uv)));
			glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(ImDrawVert), (const GLvoid*)((const char*)v + offsetof(ImDrawVert, col)));

			XPLMBindTexture2d((int)(intptr_t)cmd->GetTexID(), 0);
			glDrawElements(GL_TRIANGLES, (GLsizei)cmd->ElemCount,
			               sizeof(ImDrawIdx) == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
			               idx + cmd->IdxOffset);
		}
	}

	glPopMatrix();
	glPopClientAttrib();
	glPopAttrib();
}

ImGuiKey mapVirtualKey(unsigned char vk)
{
	switch (vk) {
	case XPLM_VK_BACK:       return ImGuiKey_Backspace;
	case XPLM_VK_TAB:        return ImGuiKey_Tab;
	case XPLM_VK_RETURN:     return ImGuiKey_Enter;
	case XPLM_VK_ENTER:      return ImGuiKey_Enter;
	case XPLM_VK_NUMPAD_ENT: return ImGuiKey_KeypadEnter;
	case XPLM_VK_ESCAPE:     return ImGuiKey_Escape;
	case XPLM_VK_SPACE:      return ImGuiKey_Space;
	case XPLM_VK_PRIOR:      return ImGuiKey_PageUp;
	case XPLM_VK_NEXT:       return ImGuiKey_PageDown;
	case XPLM_VK_END:        return ImGuiKey_End;
	case XPLM_VK_HOME:       return ImGuiKey_Home;
	case XPLM_VK_LEFT:       return ImGuiKey_LeftArrow;
	case XPLM_VK_UP:         return ImGuiKey_UpArrow;
	case XPLM_VK_RIGHT:      return ImGuiKey_RightArrow;
	case XPLM_VK_DOWN:       return ImGuiKey_DownArrow;
	case XPLM_VK_INSERT:     return ImGuiKey_Insert;
	case XPLM_VK_DELETE:     return ImGuiKey_Delete;
	default: break;
	}
	if (vk >= XPLM_VK_A && vk <= XPLM_VK_Z)
		return (ImGuiKey)(ImGuiKey_A + (vk - XPLM_VK_A));
	if (vk >= XPLM_VK_0 && vk <= XPLM_VK_9)
		return (ImGuiKey)(ImGuiKey_0 + (vk - XPLM_VK_0));
	return ImGuiKey_None;
}

} // namespace

// ----------------------------------------------------------------------------
//  ImGuiXPWindow
// ----------------------------------------------------------------------------

ImGuiXPWindow::ImGuiXPWindow(const char* title, int width, int height)
{
	buildAtlas();
	++gWindowCount;

	ImGuiContext* previous = ImGui::GetCurrentContext();
	mContext = ImGui::CreateContext(gAtlas);
	ImGui::SetCurrentContext(mContext);
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;        // pas de imgui.ini dans le dossier d'X-Plane
	io.LogFilename = nullptr;
	io.BackendRendererName = "xpgui_opengl_fixed";
	io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;   // > 65536 sommets par liste
	io.FontGlobalScale = 1.0f / gUiScale;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	ImGui::StyleColorsDark();
	ImGuiStyle& st = ImGui::GetStyle();
	st.WindowRounding = 0.0f;
	st.WindowBorderSize = 0.0f;
	st.FrameRounding = 2.0f;
	st.WindowPadding = ImVec2(6, 6);
	st.Colors[ImGuiCol_WindowBg].w = 0.0f;   // X-Plane dessine deja le fond
#ifdef XPGUI_WITH_IMPLOT
	ImPlotContext* previousPlot = ImPlot::GetCurrentContext();
	ImPlotContext* plot = ImPlot::CreateContext();
	mPlotContext = plot;
	ImPlot::SetCurrentContext(previousPlot);
#endif
	ImGui::SetCurrentContext(previous);

	int l, t, r, b;
	XPLMGetScreenBoundsGlobal(&l, &t, &r, &b);
	XPLMCreateWindow_t p;
	p.structSize = sizeof(p);
	p.left = l + 80 + 30 * (gWindowCount % 6);
	p.top = t - 80 - 30 * (gWindowCount % 6);
	p.right = p.left + width;
	p.bottom = p.top - height;
	p.visible = 0;
	p.drawWindowFunc = cbDraw;
	p.handleMouseClickFunc = cbMouseLeft;
	p.handleRightClickFunc = cbMouseRight;
	p.handleMouseWheelFunc = cbWheel;
	p.handleKeyFunc = cbKey;
	p.handleCursorFunc = cbCursor;
	p.refcon = this;
	p.layer = xplm_WindowLayerFloatingWindows;
	p.decorateAsFloatingWindow = xplm_WindowDecorationRoundRectangle;
	mWindow = XPLMCreateWindowEx(&p);

	XPLMSetWindowPositioningMode(mWindow, xplm_WindowPositionFree, -1);
	XPLMSetWindowResizingLimits(mWindow, 200, 120, 4000, 3000);
	XPLMSetWindowTitle(mWindow, title);

	// Boucle de vol (non planifiee) qui applique les changements de mode
	// detache / rattache EN DEHORS du callback de dessin.
	XPLMCreateFlightLoop_t fl;
	fl.structSize = sizeof(fl);
	fl.phase = xplm_FlightLoop_Phase_BeforeFlightModel;
	fl.callbackFunc = cbDeferred;
	fl.refcon = this;
	mDeferredLoop = XPLMCreateFlightLoop(&fl);
}

ImGuiXPWindow::~ImGuiXPWindow()
{
	if (mDeferredLoop)
		XPLMDestroyFlightLoop(mDeferredLoop);
	if (mWindow) {
		if (XPLMHasKeyboardFocus(mWindow))
			XPLMTakeKeyboardFocus(nullptr);
		XPLMDestroyWindow(mWindow);
	}
#ifdef XPGUI_WITH_IMPLOT
	if (mPlotContext)
		ImPlot::DestroyContext(static_cast<ImPlotContext*>(mPlotContext));
#endif
	if (mContext)
		ImGui::DestroyContext(mContext);
	--gWindowCount;
}

void ImGuiXPWindow::setVisible(bool visible)
{
	if (!mWindow)
		return;
	XPLMSetWindowIsVisible(mWindow, visible ? 1 : 0);
	if (visible)
		XPLMBringWindowToFront(mWindow);
	else if (XPLMHasKeyboardFocus(mWindow))
		XPLMTakeKeyboardFocus(nullptr);
}

bool ImGuiXPWindow::isVisible() const
{
	return mWindow && XPLMGetWindowIsVisible(mWindow) != 0;
}

void ImGuiXPWindow::bringToFront()
{
	if (mWindow)
		XPLMBringWindowToFront(mWindow);
}

// IMPORTANT : changer le mode de positionnement depuis le callback de dessin
// (cas d'un bouton ImGui "Detacher" / "Rattacher") detruit la fenetre OS et
// son contexte graphique pendant qu'on dessine dedans => crash d'X-Plane.
// On memorise donc la demande et on l'applique a la boucle de vol suivante.
void ImGuiXPWindow::popOut()
{
	mPendingMode = 1;
	if (mDeferredLoop)
		XPLMScheduleFlightLoop(mDeferredLoop, -1.0f, 1);
}

void ImGuiXPWindow::popIn()
{
	mPendingMode = 2;
	if (mDeferredLoop)
		XPLMScheduleFlightLoop(mDeferredLoop, -1.0f, 1);
}

float ImGuiXPWindow::cbDeferred(float, float, int, void* refcon)
{
	static_cast<ImGuiXPWindow*>(refcon)->applyPendingMode();
	return 0.0f;   // ne plus rappeler
}

void ImGuiXPWindow::applyPendingMode()
{
	const int mode = mPendingMode;
	mPendingMode = 0;
	if (!mWindow || mode == 0)
		return;

	// Le clic qui a declenche la demande ne sera jamais relache dans cette
	// fenetre : on relache les boutons cote ImGui.
	makeCurrent();
	ImGuiIO& io = ImGui::GetIO();
	for (int b = 0; b < 2; ++b) {
		if (mMouseDown[b])
			io.AddMouseButtonEvent(b, false);
		mMouseDown[b] = false;
	}
	mCursorValid = false;
	if (XPLMHasKeyboardFocus(mWindow))
		XPLMTakeKeyboardFocus(nullptr);

	if (mode == 1) {
		XPLMSetWindowPositioningMode(mWindow, xplm_WindowPopOut, -1);
		return;
	}

	// Rattachement : on garde la taille et on replace la fenetre dans l'ecran
	// principal d'X-Plane (ses coordonnees de fenetre OS n'y ont pas de sens).
	int l, t, r, b;
	XPLMGetWindowGeometry(mWindow, &l, &t, &r, &b);
	int w = r - l, h = t - b;
	XPLMSetWindowPositioningMode(mWindow, xplm_WindowPositionFree, -1);
	int sl, st, sr, sb;
	XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
	if (w < 200 || w > sr - sl - 100) w = (sr - sl) / 2;
	if (h < 120 || h > st - sb - 100) h = (st - sb) / 2;
	XPLMSetWindowGeometry(mWindow, sl + 80, st - 80, sl + 80 + w, st - 80 - h);
}

bool ImGuiXPWindow::isPoppedOut() const
{
	return mWindow && XPLMWindowIsPoppedOut(mWindow) != 0;
}

ImFont* ImGuiXPWindow::monoFont()
{
	return gMonoFont;
}

void ImGuiXPWindow::shutdownShared()
{
	if (gFontTexture != 0) {
		GLuint t = (GLuint)gFontTexture;
		glDeleteTextures(1, &t);
		gFontTexture = 0;
	}
	if (gAtlas && gWindowCount == 0) {
		IM_DELETE(gAtlas);
		gAtlas = nullptr;
		gMonoFont = nullptr;
	}
}

void ImGuiXPWindow::makeCurrent()
{
	ImGui::SetCurrentContext(mContext);
#ifdef XPGUI_WITH_IMPLOT
	ImPlot::SetCurrentContext(static_cast<ImPlotContext*>(mPlotContext));
#endif
}

void ImGuiXPWindow::updateMousePos(int x, int y)
{
	mCursorX = x;
	mCursorY = y;
	mCursorValid = true;
}

void ImGuiXPWindow::draw()
{
	makeCurrent();
	createFontTexture();

	int l, t, r, b;
	XPLMGetWindowGeometry(mWindow, &l, &t, &r, &b);
	ImGuiIO& io = ImGui::GetIO();
	io.DisplaySize = ImVec2((float)(r - l), (float)(t - b));
	if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f)
		return;

	// Horloge murale (XPLMGetElapsedTime perd en precision au fil des heures)
	const double now = std::chrono::duration<double>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
	io.DeltaTime = (mLastTime > 0.0 && now > mLastTime) ? (float)(now - mLastTime) : (1.0f / 60.0f);
	mLastTime = now;

	// Position de la souris. Fenetre dans X-Plane : position globale lue a
	// chaque frame (survol fiable). Fenetre detachee : derniere position recue
	// par les callbacks (souris / curseur).
	int mx = mCursorX, my = mCursorY;
	bool valid = mCursorValid;
	if (!isPoppedOut()) {
		XPLMGetMouseLocationGlobal(&mx, &my);
		valid = true;
	}
	const bool inside = valid && mx >= l && mx < r && my <= t && my > b;
	if (inside || mMouseDown[0] || mMouseDown[1])
		io.AddMousePosEvent((float)(mx - l), (float)(t - my));
	else
		io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);

	ImGui::NewFrame();

	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(io.DisplaySize);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoBringToFrontOnFocus | extraWindowFlags();
	ImGui::Begin("##xpgui_root", nullptr, flags);
	buildInterface();
	ImGui::End();

	ImGui::Render();
	renderDrawData(ImGui::GetDrawData(), l, t);

	// Clavier : on ne le prend que si un champ texte est actif.
	const bool hasFocus = XPLMHasKeyboardFocus(mWindow) != 0;
	if (io.WantTextInput && !hasFocus)
		XPLMTakeKeyboardFocus(mWindow);
	else if (!io.WantTextInput && hasFocus)
		XPLMTakeKeyboardFocus(nullptr);
}

int ImGuiXPWindow::mouse(int x, int y, XPLMMouseStatus status, int button)
{
	makeCurrent();
	ImGuiIO& io = ImGui::GetIO();
	updateMousePos(x, y);

	int l, t, r, b;
	XPLMGetWindowGeometry(mWindow, &l, &t, &r, &b);
	io.AddMousePosEvent((float)(x - l), (float)(t - y));

	switch (status) {
	case xplm_MouseDown:
		XPLMBringWindowToFront(mWindow);
		mMouseDown[button] = true;
		io.AddMouseButtonEvent(button, true);
		break;
	case xplm_MouseDrag:
		break;
	case xplm_MouseUp:
		mMouseDown[button] = false;
		io.AddMouseButtonEvent(button, false);
		break;
	default:
		break;
	}
	return 1;
}

void ImGuiXPWindow::key(char keyChar, XPLMKeyFlags flags, char vkey, int losingFocus)
{
	makeCurrent();
	ImGuiIO& io = ImGui::GetIO();
	if (losingFocus) {
		io.AddFocusEvent(false);
		return;
	}
	const bool down = (flags & xplm_DownFlag) != 0;
	const bool up = (flags & xplm_UpFlag) != 0;
	const bool ctrl = (flags & xplm_ControlFlag) != 0;

	io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
	io.AddKeyEvent(ImGuiMod_Shift, (flags & xplm_ShiftFlag) != 0);
	io.AddKeyEvent(ImGuiMod_Alt, (flags & xplm_OptionAltFlag) != 0);

	const unsigned char vk = (unsigned char)vkey;
	const ImGuiKey k = mapVirtualKey(vk);
	if (k != ImGuiKey_None && (down || up))
		io.AddKeyEvent(k, down);

	if (down && !ctrl) {
		const unsigned char c = (unsigned char)keyChar;
		if (c >= 32 && c != 127)
			io.AddInputCharacter(c);
	}

	// Echap : on rend le clavier a X-Plane
	if (down && vk == XPLM_VK_ESCAPE)
		XPLMTakeKeyboardFocus(nullptr);
}

// --- callbacks XPLM -----------------------------------------------------------

void ImGuiXPWindow::cbDraw(XPLMWindowID, void* refcon)
{
	ImGuiContext* previous = ImGui::GetCurrentContext();
	static_cast<ImGuiXPWindow*>(refcon)->draw();
	ImGui::SetCurrentContext(previous);
}

int ImGuiXPWindow::cbMouseLeft(XPLMWindowID, int x, int y, XPLMMouseStatus status, void* refcon)
{
	return static_cast<ImGuiXPWindow*>(refcon)->mouse(x, y, status, 0);
}

int ImGuiXPWindow::cbMouseRight(XPLMWindowID, int x, int y, XPLMMouseStatus status, void* refcon)
{
	return static_cast<ImGuiXPWindow*>(refcon)->mouse(x, y, status, 1);
}

int ImGuiXPWindow::cbWheel(XPLMWindowID, int x, int y, int wheel, int clicks, void* refcon)
{
	ImGuiXPWindow* self = static_cast<ImGuiXPWindow*>(refcon);
	self->makeCurrent();
	self->updateMousePos(x, y);
	ImGuiIO& io = ImGui::GetIO();
	if (wheel == 0)
		io.AddMouseWheelEvent(0.0f, (float)clicks);
	else
		io.AddMouseWheelEvent((float)-clicks, 0.0f);
	return 1;
}

void ImGuiXPWindow::cbKey(XPLMWindowID, char key, XPLMKeyFlags flags, char vkey, void* refcon, int losingFocus)
{
	static_cast<ImGuiXPWindow*>(refcon)->key(key, flags, vkey, losingFocus);
}

XPLMCursorStatus ImGuiXPWindow::cbCursor(XPLMWindowID, int x, int y, void* refcon)
{
	static_cast<ImGuiXPWindow*>(refcon)->updateMousePos(x, y);
	return xplm_CursorDefault;
}

} // namespace xpgui
