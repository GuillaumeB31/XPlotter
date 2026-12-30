#include "PlotWindow.h"
#include "Lang.h"


#include "XPLMUtilities.h"

#include "implot.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace xplotter {

namespace {

const ImVec4 kColDim(0.60f, 0.60f, 0.60f, 1.0f);
const ImVec4 kColErr(1.00f, 0.40f, 0.40f, 1.0f);
const ImVec4 kColOk (1.00f, 0.75f, 0.20f, 1.0f);
constexpr float kLogicStep = 1.5f;   // ecart vertical entre deux pistes logiques

// Pente (unite/s) par moindres carres sur les echantillons de ]t(kEnd)-win, t(kEnd)].
// sigma : ecart-type de la pente estimee (bruit autour de la droite), pour
// distinguer une vraie tendance du bruit.
bool regressionSlope(const Recorder& r, const Channel& c, int kEnd, float win, float& slope, float* sigma = nullptr)
{
	if (kEnd < 0 || kEnd >= r.size())
		return false;
	const float tEnd = r.time(kEnd);
	double n = 0, st = 0, sv = 0, stt = 0, stv = 0, svv = 0;
	double v0 = 0.0;
	bool first = true;
	for (int k = kEnd; k >= 0; --k) {
		const float t = r.time(k);
		if (tEnd - t > win)
			break;
		const float raw = r.value(c, k);
		if (std::isnan(raw))
			continue;
		if (first) {
			v0 = raw;   // valeurs centrees : precision pour les grandes valeurs
			first = false;
		}
		const double x = (double)t - tEnd, v = (double)raw - v0;
		n += 1.0;
		st += x;
		sv += v;
		stt += x * x;
		stv += x * v;
		svv += v * v;
	}
	if (n < 3.0)
		return false;
	const double sxx = stt - st * st / n;
	if (sxx <= 1e-12)
		return false;
	const double sxv = stv - st * sv / n;
	const double svvc = svv - sv * sv / n;
	const double b = sxv / sxx;
	slope = (float)b;
	if (sigma) {
		const double ssr = std::max(0.0, svvc - b * sxv);
		*sigma = (float)std::sqrt(ssr / (n - 2.0) / sxx);
	}
	return std::isfinite(slope);
}

// Fleche de tendance centree sur p, inclinee de angle (radians, > 0 = vers le haut)
void drawTrendArrow(ImDrawList* dl, ImVec2 p, float size, float angle, ImU32 col, float thick = 2.0f)
{
	const float dx = std::cos(angle), dy = -std::sin(angle);
	const float h = size * 0.5f;
	const ImVec2 a(p.x - dx * h, p.y - dy * h);
	const ImVec2 b(p.x + dx * h, p.y + dy * h);
	const float head = size * 0.42f;
	const ImVec2 base(b.x - dx * head, b.y - dy * head);
	const ImVec2 l(base.x - dy * head * 0.6f, base.y + dx * head * 0.6f);
	const ImVec2 rr(base.x + dy * head * 0.6f, base.y - dx * head * 0.6f);
	dl->AddLine(a, base, col, thick);
	dl->AddTriangleFilled(b, l, rr, col);
}

// Extrait les echantillons [k0, k1) d'un canal, decimes en min/max par
// paquet pour ne pas depasser ~maxPts points (les pics restent visibles).
void buildSeries(const Recorder& r, const Channel& c, int k0, int k1, int maxPts,
                 float yScale, float yOffset, std::vector<float>& xs, std::vector<float>& ys)
{
	xs.clear();
	ys.clear();
	const int n = k1 - k0;
	if (n <= 0)
		return;
	if (maxPts < 16)
		maxPts = 16;
	if (n <= maxPts) {
		for (int k = k0; k < k1; ++k) {
			const float v = r.value(c, k);
			if (std::isnan(v))
				continue;
			xs.push_back(r.time(k));
			ys.push_back(v * yScale + yOffset);
		}
		return;
	}
	const int buckets = maxPts / 2;
	for (int b = 0; b < buckets; ++b) {
		const int a = k0 + (int)((long long)n * b / buckets);
		const int e = k0 + (int)((long long)n * (b + 1) / buckets);
		int kMin = -1, kMax = -1;
		float vMin = 0.0f, vMax = 0.0f;
		for (int k = a; k < e; ++k) {
			const float v = r.value(c, k);
			if (std::isnan(v))
				continue;
			if (kMin < 0 || v < vMin) { vMin = v; kMin = k; }
			if (kMax < 0 || v > vMax) { vMax = v; kMax = k; }
		}
		if (kMin < 0)
			continue;
		const int first = kMin < kMax ? kMin : kMax;
		const int second = kMin < kMax ? kMax : kMin;
		xs.push_back(r.time(first));
		ys.push_back(r.value(c, first) * yScale + yOffset);
		if (second != first) {
			xs.push_back(r.time(second));
			ys.push_back(r.value(c, second) * yScale + yOffset);
		}
	}
}

std::string outputDir()
{
	char sys[1024] = { 0 };
	XPLMGetSystemPath(sys);
	return std::string(sys) + "Output" + XPLMGetDirectorySeparator() + "XPlotter";
}

std::string listsDir()
{
	return outputDir() + XPLMGetDirectorySeparator() + "lists";
}

// Nom de fichier sur : lettres, chiffres, '-', '_', espace ; le reste -> '_'
std::string sanitizeName(const std::string& in)
{
	std::string out;
	for (char ch : in) {
		const unsigned char u = (unsigned char)ch;
		out += (std::isalnum(u) || ch == '-' || ch == '_' || ch == ' ' || ch == '.') ? ch : '_';
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
		out.pop_back();
	while (!out.empty() && out.front() == ' ')
		out.erase(out.begin());
	return out;
}

std::string prefsFile()
{
	char buf[1024] = { 0 };
	XPLMGetPrefsPath(buf);
	XPLMExtractFileAndPath(buf);
	return std::string(buf) + XPLMGetDirectorySeparator() + "XPlotter.prf";
}

} // namespace

// ----------------------------------------------------------------------------

PlotWindow::PlotWindow(Recorder& recorder, DatarefCatalog& catalog)
	: ImGuiXPWindow("XPlotter", 1000, 600), mRec(recorder), mCatalog(catalog)
{
}

void PlotWindow::setStatus(const std::string& s, bool error)
{
	mStatus = s;
	mStatusError = error;
	mStatusTime = mTime;
}

void PlotWindow::addChannel(const std::string& rawSpec)
{
	std::vector<std::string> specs;
	std::string err;
	if (!Recorder::expandSpec(rawSpec, specs, &err)) {
		setStatus(err, true);
		return;
	}
	if (specs.size() > 1 || !err.empty()) {
		// Plage d'elements : premier graphe analogique encore vide, sinon le 1
		bool used[Recorder::kMaxPanels] = {};
		for (int i = 0; i < mRec.channelCount(); ++i) {
			const Channel& c = mRec.channel(i);
			if (!c.digital && c.panel >= 0 && c.panel < Recorder::kMaxPanels)
				used[c.panel] = true;
		}
		int panel = 0;
		for (int p = 0; p < Recorder::kMaxPanels; ++p)
			if (!used[p]) {
				panel = p;
				break;
			}
		int added = 0;
		std::string notFound;
		for (const std::string& s : specs) {
			const int before = mRec.channelCount();
			std::string e;
			const int idx = mRec.addChannel(s, &e);
			if (idx >= 0 && mRec.channelCount() > before) {
				mRec.channel(idx).panel = panel;
				++added;
			}
			if (!e.empty() && notFound.empty())
				notFound = e;
		}
		char buf[256];
		std::snprintf(buf, sizeof(buf), tr("Added %d element(s): %s", "%d element(s) ajoute(s) : %s"), added,
		              specs.empty() ? rawSpec.c_str()
		              : (specs.front() + (specs.size() > 1 ? " ... " + specs.back() : std::string())).c_str());
		std::string msg = buf;
		if (!err.empty())
			msg += " - " + err;
		else if (!notFound.empty())
			msg += " - " + notFound;
		setStatus(msg, !err.empty() || !notFound.empty());
		savePrefs();
		return;
	}
	const std::string& spec = specs.front();
	const int before = mRec.channelCount();
	const int idx = mRec.addChannel(spec, &err);
	if (idx < 0)
		setStatus(err, true);
	else if (!err.empty())
		setStatus(err, true);
	else if (mRec.channelCount() > before)
		setStatus(std::string(tr("Added: ", "Ajoute : ")) + spec);
	else
		setStatus(std::string(tr("Already plotted: ", "Deja trace : ")) + spec);
	savePrefs();
}

void PlotWindow::buildInterface()
{
	mTime += ImGui::GetIO().DeltaTime;

	// Datarefs pas encore publies (plugin charge apres nous...) : re-essai
	if (mTime - mRetryTime > 2.0f) {
		mRetryTime = mTime;
		if (mRec.hasUnresolved())
			mRec.retryResolve();
	}

	updateTrends();
	drawToolbar();
	ImGui::Separator();

	ImGui::BeginChild("##left", ImVec2(360.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
	drawChannelPanel();
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild("##right", ImVec2(0.0f, 0.0f));
	drawPlots();
	ImGui::EndChild();
}

// ----------------------------------------------------------------------------

void PlotWindow::drawToolbar()
{
	if (mRec.recording) {
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.10f, 0.10f, 1.0f));
		if (ImGui::Button("REC###rec"))
			mRec.recording = false;
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tr("Recording - click to pause", "Enregistrement en cours - cliquer pour suspendre"));
	} else if (ImGui::Button(tr("Paused###rec", "Pause###rec"))) {
		mRec.recording = true;
	} else if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("%s", tr("Recording paused - click to resume", "Enregistrement suspendu - cliquer pour reprendre"));
	}
	ImGui::SameLine();
	if (ImGui::Button(tr("Clear###clear", "Effacer###clear")))
		mRec.clearData();
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Erase recorded data (channels are kept)",
		                            "Efface les donnees enregistrees (les canaux restent)"));
	ImGui::SameLine();
	ImGui::Checkbox(tr("Follow###follow", "Suivre###follow"), &mFollow);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("The time axis follows the latest sample.\n"
		                           "Zooming / panning a plot turns follow off.",
		                           "L'axe des temps suit le dernier echantillon.\n"
		                           "Zoomer / deplacer un graphique desactive le suivi."));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##window", &mWindowSec, 5.0f, 600.0f, "%.0f s", ImGuiSliderFlags_Logarithmic);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Time span shown in follow mode", "Duree affichee en mode suivi"));

	ImGui::SameLine();
	const char* kPeriods[] = { tr("Every frame", "Chaque frame"), "20 Hz", "10 Hz", "5 Hz", "1 Hz" };
	static const float kPeriodMs[] = { 0.0f, 50.0f, 100.0f, 200.0f, 1000.0f };
	int cur = 0;
	for (int i = 0; i < 5; ++i)
		if (std::fabs(mRec.periodMs - kPeriodMs[i]) < 0.5f)
			cur = i;
	ImGui::SetNextItemWidth(110.0f);
	if (ImGui::Combo("##period", &cur, kPeriods, 5)) {
		mRec.periodMs = kPeriodMs[cur];
		savePrefs();
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Sampling period (simulator time)", "Periode d'echantillonnage (temps simulateur)"));

	ImGui::SameLine();
	drawTrendSettings();

	ImGui::SameLine();
	if (ImGui::Button(tr("Export CSV###csv", "Exporter CSV###csv")))
		exportCsv();
	ImGui::SameLine();
	ImGui::Checkbox("Excel FR", &mExcelFr);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("';' separator and decimal comma (French Excel)", "Separateur ';' et virgule decimale"));

	ImGui::SameLine();
	if (ImGui::SmallButton(isPoppedOut() ? tr("Dock###pop", "Rattacher###pop") : tr("Undock###pop", "Detacher###pop")))
		isPoppedOut() ? popIn() : popOut();

	ImGui::SameLine();
	if (ImGui::SmallButton(gLang == Lang::FR ? "FR###lang" : "EN###lang")) {
		gLang = gLang == Lang::FR ? Lang::EN : Lang::FR;
		savePrefs();
		if (onLanguageChanged)
			onLanguageChanged();
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Language: English (click for French)", "Langue : francais (cliquer pour l'anglais)"));

	ImGui::SameLine();
	const float span = mRec.size() ? mRec.lastTime() - mRec.firstTime() : 0.0f;
	ImGui::TextColored(kColDim, tr("%d samples / %.0f s", "%d ech. / %.0f s"), mRec.size(), span);
	if (mRec.size() >= mRec.capacity()) {
		ImGui::SameLine();
		ImGui::TextColored(kColDim, "%s", tr("(buffer full)", "(buffer plein)"));
	}

	if (mTime - mStatusTime < 5.0f) {
		ImGui::SameLine();
		ImGui::TextColored(mStatusError ? kColErr : kColOk, "%s", mStatus.c_str());
	}
}

void PlotWindow::drawChannelPanel()
{
	// Ajout manuel
	ImGui::SetNextItemWidth(-ImGui::CalcTextSize(tr("Add", "Ajouter")).x - 2.0f * ImGui::GetStyle().FramePadding.x - ImGui::GetStyle().ItemSpacing.x);
	const bool enter = ImGui::InputTextWithHint("##add", tr("dataref, dataref[i], [a-b] or [*]", "dataref, dataref[i], [a-b] ou [*]"), mAddBuf, sizeof(mAddBuf),
	                                            ImGuiInputTextFlags_EnterReturnsTrue);
	if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
		ImGui::SetTooltip("%s", tr("name       : simple dataref\n"
		                           "name[3]    : element 3 of an array\n"
		                           "name[0-7]  : elements 0 to 7 (same graph)\n"
		                           "name[*]    : every element of the array",
		                           "nom        : dataref simple\n"
		                           "nom[3]     : element 3 d'un tableau\n"
		                           "nom[0-7]   : elements 0 a 7 (meme graphe)\n"
		                           "nom[*]     : tous les elements du tableau"));
	ImGui::SameLine();
	if ((ImGui::Button(tr("Add###add", "Ajouter###add")) || enter) && mAddBuf[0]) {
		addChannel(mAddBuf);
		mAddBuf[0] = 0;
	}
	if (ImGui::Button(mShowCatalog ? tr("Close dataref list###cat", "Fermer la liste des datarefs###cat")
	                                : tr("Browse datarefs...###cat", "Parcourir les datarefs...###cat")))
		mShowCatalog = !mShowCatalog;
	ImGui::SameLine();
	if (ImGui::Button(mShowFormula ? tr("Close formula###fx", "Fermer la formule###fx")
	                               : tr("Computed channel...###fx", "Canal calcule...###fx"))) {
		mShowFormula = !mShowFormula;
		if (mShowFormula) {
			mFormulaEdit = -1;
			mFormulaName[0] = 0;
			mFormulaExpr[0] = 0;
		}
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Channel computed from datarefs: operators, functions, derivative, filters...",
		                           "Canal calcule a partir de datarefs : operateurs, fonctions, derivee, filtres..."));
	if (mShowFormula)
		drawFormulaEditor();

	// Canaux
	ImGui::SeparatorText(tr("Channels", "Canaux"));
	drawListTools();
	if (mRec.channelCount() == 0)
		ImGui::TextDisabled("%s", tr("No channel.\nType a dataref, browse the list or load a saved list.",
		                             "Aucun canal.\nSaisissez un dataref, parcourez la liste ou chargez une liste."));

	int removeIdx = -1;
	int editFormula = -1;
	std::string removeArray;
	const float tableH = mShowCatalog ? ImGui::GetContentRegionAvail().y * 0.45f : 0.0f;
	if (mRec.channelCount() > 0 &&
	    ImGui::BeginTable("##channels", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
	                      ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV, ImVec2(0.0f, tableH))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(tr("Channel", "Canal"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn(tr("Value", "Valeur"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
		ImGui::TableSetupColumn(tr("Trend", "Tend."), ImGuiTableColumnFlags_WidthFixed, 36.0f);
		ImGui::TableSetupColumn(tr("Graph", "Graphe"), ImGuiTableColumnFlags_WidthFixed, 48.0f);
		ImGui::TableSetupColumn(tr("Bool", "Log."), ImGuiTableColumnFlags_WidthFixed, 26.0f);
		ImGui::TableHeadersRow();
		for (int i = 0; i < mRec.channelCount(); ++i) {
			Channel& c = mRec.channel(i);
			ImGui::PushID(i);
			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex(0);
			ImGui::ColorEdit3("##col", c.color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
			if (ImGui::IsItemDeactivatedAfterEdit())
				savePrefs();
			ImGui::SameLine();
			if (ImGui::Checkbox("##vis", &c.visible))
				savePrefs();
			ImGui::SameLine();
			const std::string sn = c.displayName();
			if (!c.found())
				ImGui::TextColored(kColErr, "%s", sn.c_str());
			else
				ImGui::TextUnformatted(sn.c_str());
			if (ImGui::IsItemHovered())
			{
				if (c.formula)
					ImGui::SetTooltip("%s\n%s%s", c.spec.c_str(), tr("computed channel", "canal calcule"),
					                  c.found() ? "" : tr("\ndataref(s) not found (retry every 2 s)", "\ndataref(s) introuvable(s) (re-essai toutes les 2 s)"));
				else
					ImGui::SetTooltip("%s\n%s%s", c.spec.c_str(), DatarefCatalog::typeLabel(c.types),
					                  c.ref ? "" : tr("\nnot found (retry every 2 s)", "\nintrouvable (re-essai toutes les 2 s)"));
			}
			if (ImGui::BeginPopupContextItem("##ctx")) {
				if (ImGui::MenuItem(tr("Remove", "Supprimer")))
					removeIdx = i;
				if (c.index >= 0 && ImGui::MenuItem(tr("Remove all elements of this array", "Supprimer tous les elements de ce tableau")))
					removeArray = c.name;
				if (c.formula && ImGui::MenuItem(tr("Edit formula...", "Modifier la formule...")))
					editFormula = i;
				if (ImGui::MenuItem(tr("Copy name", "Copier le nom")))
					ImGui::SetClipboardText(c.spec.c_str());
				ImGui::EndPopup();
			}

			ImGui::TableSetColumnIndex(1);
			ImGui::PushFont(monoFont());
			if (std::isnan(c.last))
				ImGui::TextDisabled("---");
			else if (c.digital)
				ImGui::TextColored(c.last != 0.0f ? ImVec4(0.0f, 1.0f, 0.3f, 1.0f) : ImVec4(1.0f, 0.25f, 0.25f, 1.0f),
				                   "%.0f", c.last);
			else
				ImGui::Text("%.4g", c.last);
			ImGui::PopFont();

			ImGui::TableSetColumnIndex(2);
			if (!c.digital && i < (int)mTrends.size() && mTrends[i].valid) {
				const Trend& tr_ = mTrends[i];
				const float sz = ImGui::GetTextLineHeight();
				const ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, sz));
				const ImU32 col = tr_.angle == 0.0f ? ImGui::GetColorU32(kColDim) : ImGui::GetColorU32(ImGuiCol_Text);
				drawTrendArrow(ImGui::GetWindowDrawList(), ImVec2(p.x + 15.0f, p.y + sz * 0.5f), sz * 0.95f, tr_.angle, col);
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip(tr("%+.4g /s over the last %.3g s\n%s", "%+.4g /s sur les %.3g dernieres s\n%s"),
					                  (double)tr_.slope, (double)mTrendWinSec,
					                  tr_.angle == 0.0f ? tr("stable", "stable")
					                  : tr_.angle > 0.0f ? tr("rising", "en hausse") : tr("falling", "en baisse"));
			}

			ImGui::TableSetColumnIndex(3);
			if (!c.digital) {
				ImGui::SetNextItemWidth(-1.0f);
				static const char* panels[Recorder::kMaxPanels] = { "1", "2", "3", "4", "5", "6", "7", "8" };
				if (ImGui::Combo("##panel", &c.panel, panels, Recorder::kMaxPanels))
					savePrefs();
			}

			ImGui::TableSetColumnIndex(4);
			if (ImGui::Checkbox("##dig", &c.digital))
				savePrefs();
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", tr("Boolean trace (0/1), in the 'Logic' panel", "Trace logique (0/1), dans le panneau 'Logique'"));
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if (removeIdx >= 0) {
		mRec.removeChannel(removeIdx);
		savePrefs();
	} else if (editFormula >= 0) {
		const Channel& c = mRec.channel(editFormula);
		std::snprintf(mFormulaName, sizeof(mFormulaName), "%s", c.label.c_str());
		std::snprintf(mFormulaExpr, sizeof(mFormulaExpr), "%s", c.name.c_str());
		mFormulaEdit = editFormula;
		mShowFormula = true;
	} else if (!removeArray.empty()) {
		const int n = mRec.removeArrayChannels(removeArray);
		setStatus(std::string(tr("Removed: ", "Supprime : ")) + std::to_string(n) + " x " + removeArray + "[]");
		savePrefs();
	}

	if (mShowCatalog)
		drawCatalog();
}

void PlotWindow::insertInFormula(const std::string& text)
{
	std::string e = mFormulaExpr;
	if (!e.empty() && e.back() != ' ' && e.back() != '(')
		e += ' ';
	e += text;
	std::snprintf(mFormulaExpr, sizeof(mFormulaExpr), "%s", e.c_str());
}

void PlotWindow::drawFormulaEditor()
{
	if (mFormulaEdit >= mRec.channelCount())
		mFormulaEdit = -1;
	ImGui::SeparatorText(mFormulaEdit >= 0 ? tr("Edit computed channel", "Modifier le canal calcule")
	                                       : tr("New computed channel", "Nouveau canal calcule"));
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##fxname", tr("name (optional), e.g. IAS km/h", "nom (facultatif), ex. IAS km/h"),
	                         mFormulaName, sizeof(mFormulaName));
	ImGui::InputTextMultiline("##fxexpr", mFormulaExpr, sizeof(mFormulaExpr),
	                          ImVec2(-1.0f, ImGui::GetTextLineHeight() * 3.6f));
	if (mFormulaExpr[0] == 0 && !ImGui::IsItemActive()) {
		const ImVec2 p = ImGui::GetItemRectMin();
		const ImGuiStyle& st = ImGui::GetStyle();
		ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + st.FramePadding.x, p.y + st.FramePadding.y),
		                                    ImGui::GetColorU32(ImGuiCol_TextDisabled),
		                                    tr("e.g. sim/flightmodel/position/indicated_airspeed * 1.852",
		                                       "ex. sim/flightmodel/position/indicated_airspeed * 1.852"));
	}

	// Insertion d'un canal deja trace
	ImGui::SetNextItemWidth(150.0f);
	if (ImGui::BeginCombo("##fxins", tr("Insert channel", "Inserer un canal"), ImGuiComboFlags_HeightLarge)) {
		for (int i = 0; i < mRec.channelCount(); ++i) {
			const Channel& c = mRec.channel(i);
			if (c.formula)
				continue;
			ImGui::PushID(i);
			if (ImGui::Selectable(c.spec.c_str()))
				insertInFormula(c.spec);
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	if (ImGui::SmallButton(mFormulaHelp ? tr("Hide help###fxh", "Masquer l'aide###fxh") : tr("Help###fxh", "Aide###fxh")))
		mFormulaHelp = !mFormulaHelp;

	// Verification en direct
	std::string expr = mFormulaExpr;
	for (char& ch : expr)
		if (ch == '\n' || ch == '\r' || ch == '\t')
			ch = ' ';
	std::string err;
	int errPos = 0;
	std::shared_ptr<Formula> f;
	bool ok = false;
	if (expr.find_first_not_of(' ') != std::string::npos) {
		f = Formula::parse(expr, &err, &errPos);
		ok = f != nullptr;
		if (!ok) {
			ImGui::TextColored(kColErr, tr("Error (char. %d): %s", "Erreur (car. %d) : %s"), errPos + 1, err.c_str());
		} else {
			for (const auto& d : f->datarefs())
				ImGui::TextColored(d.second ? kColDim : kColErr, "%s %s", d.second ? "ok " : "?? ", d.first.c_str());
			if (f->datarefs().empty())
				ImGui::TextColored(kColDim, "%s", tr("(no dataref: constant)", "(aucun dataref : constante)"));
		}
	}
	std::string name = mFormulaName;
	name.erase(std::remove(name.begin(), name.end(), ':'), name.end());
	const std::string spec = "=" + (name.find_first_not_of(' ') != std::string::npos ? name + ": " : std::string()) + expr;

	ImGui::BeginDisabled(!ok);
	if (mFormulaEdit >= 0) {
		if (ImGui::Button(tr("Apply###fxok", "Appliquer###fxok"))) {
			std::string e;
			if (mRec.replaceFormula(mFormulaEdit, spec, &e)) {
				setStatus(std::string(tr("Formula updated: ", "Formule modifiee : ")) + mRec.channel(mFormulaEdit).displayName());
				savePrefs();
				mShowFormula = false;
			} else {
				setStatus(e, true);
			}
		}
	} else if (ImGui::Button(tr("Add###fxok", "Ajouter###fxok"))) {
		addChannel(spec);
		mFormulaName[0] = 0;
		mFormulaExpr[0] = 0;
	}
	ImGui::EndDisabled();
	if (mFormulaEdit >= 0) {
		ImGui::SameLine();
		if (ImGui::Button(tr("Cancel###fxno", "Annuler###fxno")))
			mShowFormula = false;
	}

	if (mFormulaHelp) {
		ImGui::PushFont(monoFont());
		ImGui::TextColored(kColDim, "%s", tr(
			"Operands: dataref, dataref[i], {any/name}, 1.5, pi\n"
			"Operators: + - * / % ^   < <= > >= == !=   && || !\n"
			"  Division: spaces around / (a / b), since\n"
			"  dataref names contain '/'.\n"
			"Functions: abs sqrt exp log log10 sign\n"
			"  floor ceil round  min(a,b,..) max(a,b,..)\n"
			"  clamp(x,lo,hi)  if(cond,a,b)\n"
			"  sin cos tan asin acos atan atan2(y,x) (deg)\n"
			"Time (sim time, frozen when paused):\n"
			"  deriv(x)   derivative, unit/s\n"
			"  integ(x)   integral, unit.s\n"
			"  lp(x,tau)  low-pass, time constant tau (s)\n"
			"  avg(x,T)   moving average over T s\n"
			"Examples:\n"
			"  sim/.../indicated_airspeed * 1.852\n"
			"  deriv(sim/flightmodel/position/elevation) * 196.85\n"
			"  sim/.../N1_percent[0] - sim/.../N1_percent[1]\n"
			"  abs(x) > 5   (0/1, logic panel)",
			"Operandes : dataref, dataref[i], {nom/quelconque}, 1.5, pi\n"
			"Operateurs : + - * / % ^   < <= > >= == !=   && || !\n"
			"  Division : espaces autour de / (a / b), car\n"
			"  les noms de datarefs contiennent des '/'.\n"
			"Fonctions : abs sqrt exp log log10 sign\n"
			"  floor ceil round  min(a,b,..) max(a,b,..)\n"
			"  clamp(x,min,max)  if(cond,a,b)\n"
			"  sin cos tan asin acos atan atan2(y,x) (degres)\n"
			"Temps (temps simu, fige en pause) :\n"
			"  deriv(x)   derivee, unite/s\n"
			"  integ(x)   integrale, unite.s\n"
			"  lp(x,tau)  passe-bas, constante de temps tau (s)\n"
			"  avg(x,T)   moyenne glissante sur T s\n"
			"Exemples :\n"
			"  sim/.../indicated_airspeed * 1.852\n"
			"  deriv(sim/flightmodel/position/elevation) * 196.85\n"
			"  sim/.../N1_percent[0] - sim/.../N1_percent[1]\n"
			"  abs(x) > 5   (0/1, panneau logique)"));
		ImGui::PopFont();
	}
	if (!mShowCatalog)
		ImGui::TextColored(kColDim, "%s", tr("Tip: open the dataref list, double-click inserts.",
		                                     "Astuce : ouvrez la liste des datarefs, le double-clic insere."));
}

void PlotWindow::drawCatalog()
{
	ImGui::SeparatorText("Datarefs");
	mCatalog.refreshIfNeeded();

	ImGui::SetNextItemWidth(-1.0f);
	mCatalogFilter.Draw("##catfilter");
	ImGui::SetNextItemWidth(70.0f);
	ImGui::InputInt(tr("index###idx", "indice###idx"), &mArrayIndex);
	if (mArrayIndex < 0)
		mArrayIndex = 0;
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Element used for array datarefs", "Element utilise pour les datarefs tableaux"));

	std::vector<int> rows;
	const auto& entries = mCatalog.entries();
	for (int i = 0; i < (int)entries.size(); ++i) {
		const CatalogEntry& e = entries[i];
		if (!mCatalogFilter.PassFilter(e.name.c_str()))
			continue;
		rows.push_back(i);
	}
	if (mShowFormula)
		ImGui::TextColored(kColOk, tr("%d / %d (double-click: insert into the formula)",
		                              "%d / %d (double-clic : inserer dans la formule)"),
		                   (int)rows.size(), (int)entries.size());
	else
		ImGui::TextColored(kColDim, tr("%d / %d (double-click to plot, right-click an array for more)",
		                               "%d / %d (double-clic pour tracer, clic droit sur un tableau pour plus)"),
		                   (int)rows.size(), (int)entries.size());

	if (ImGui::BeginTable("##catalog", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
	                      ImGuiTableFlags_SizingFixedFit)) {
		ImGui::TableSetupColumn(tr("Name", "Nom"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 80.0f);
		ImGuiListClipper clipper;
		clipper.Begin((int)rows.size());
		while (clipper.Step()) {
			for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
				const CatalogEntry& e = entries[rows[r]];
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::PushID(rows[r]);
				ImGui::Selectable(e.name.c_str(), false,
				                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick);
				const bool isArray = Recorder::isArrayType(e.type);
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					const std::string s = isArray ? e.name + "[" + std::to_string(mArrayIndex) + "]" : e.name;
					if (mShowFormula)
						insertInFormula(s);   // editeur ouvert : on compose la formule
					else
						addChannel(s);
				}
				const int n = isArray ? Recorder::arraySize(e.ref, e.type) : 0;
				if (isArray && ImGui::BeginPopupContextItem("##arr")) {
					if (ImGui::IsWindowAppearing()) {
						mRangeFrom = 0;
						mRangeTo = std::max(0, std::min(n, Recorder::kMaxExpand) - 1);
					}
					ImGui::TextColored(kColDim, "%s  (%d %s)", e.name.c_str(), n, tr("elements", "elements"));
					ImGui::Separator();
					char label[96];
					std::snprintf(label, sizeof(label), tr("Plot element [%d]", "Tracer l'element [%d]"), mArrayIndex);
					if (ImGui::MenuItem(label, nullptr, false, mArrayIndex < n))
						addChannel(e.name + "[" + std::to_string(mArrayIndex) + "]");
					std::snprintf(label, sizeof(label), tr("Plot all elements (%d)", "Tracer tous les elements (%d)"), n);
					if (ImGui::MenuItem(label, nullptr, false, n > 0))
						addChannel(e.name + "[*]");
					if (n > Recorder::kMaxExpand && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
						ImGui::SetTooltip(tr("Limited to the first %d elements", "Limite aux %d premiers elements"), Recorder::kMaxExpand);
					ImGui::Separator();
					ImGui::TextUnformatted(tr("Elements from", "Elements de"));
					ImGui::SameLine();
					ImGui::SetNextItemWidth(80.0f);
					ImGui::InputInt("##from", &mRangeFrom);
					ImGui::SameLine();
					ImGui::TextUnformatted(tr("to", "a"));
					ImGui::SameLine();
					ImGui::SetNextItemWidth(80.0f);
					ImGui::InputInt("##to", &mRangeTo);
					mRangeFrom = std::clamp(mRangeFrom, 0, std::max(0, n - 1));
					mRangeTo = std::clamp(mRangeTo, 0, std::max(0, n - 1));
					ImGui::SameLine();
					ImGui::BeginDisabled(n <= 0);
					if (ImGui::Button(tr("Plot###rng", "Tracer###rng"))) {
						addChannel(e.name + "[" + std::to_string(mRangeFrom) + "-" + std::to_string(mRangeTo) + "]");
						ImGui::CloseCurrentPopup();
					}
					ImGui::EndDisabled();
					ImGui::EndPopup();
				}
				ImGui::PopID();
				ImGui::TableSetColumnIndex(1);
				if (isArray) {
					char t[32];
					const char* base = DatarefCatalog::typeLabel(e.type);
					const size_t bl = std::strlen(base);
					// "float[]" -> "float[12]"
					std::snprintf(t, sizeof(t), "%.*s%d]", (int)(bl > 0 ? bl - 1 : 0), base, n);
					if (e.type & xplmType_Data)
						std::snprintf(t, sizeof(t), "data[%d]", n);
					ImGui::TextColored(kColDim, "%s", t);
				} else {
					ImGui::TextColored(kColDim, "%s", DatarefCatalog::typeLabel(e.type));
				}
			}
		}
		ImGui::EndTable();
	}
}

// ----------------------------------------------------------------------------

void PlotWindow::drawPlots()
{
	// Panneaux utilises
	bool usedPanel[Recorder::kMaxPanels] = {};
	std::vector<int> digital;
	for (int i = 0; i < mRec.channelCount(); ++i) {
		const Channel& c = mRec.channel(i);
		if (!c.visible)
			continue;
		if (c.digital)
			digital.push_back(i);
		else
			usedPanel[c.panel < 0 || c.panel >= Recorder::kMaxPanels ? 0 : c.panel] = true;
	}
	std::vector<int> panels;
	for (int p = 0; p < Recorder::kMaxPanels; ++p)
		if (usedPanel[p])
			panels.push_back(p);
	const bool hasLogic = !digital.empty();
	const int rows = (int)panels.size() + (hasLogic ? 1 : 0);
	if (rows == 0) {
		ImGui::TextDisabled("%s", tr("Nothing to plot.", "Rien a tracer."));
		return;
	}

	// Hauteur relative : panneau logique proportionnel au nombre de pistes
	std::vector<float> ratios;
	for (size_t i = 0; i < panels.size(); ++i)
		ratios.push_back(1.0f);
	if (hasLogic)
		ratios.push_back(0.25f + 0.12f * (float)digital.size());

	const float tLast = mRec.lastTime();
	const float xMinFollow = tLast - mWindowSec;
	bool anyHovered = false;
	float hoverT = mHoverT;

	ImPlotSubplotFlags sflags = ImPlotSubplotFlags_LinkAllX | ImPlotSubplotFlags_NoResize;
	if (!ImPlot::BeginSubplots("##plots", rows, 1, ImGui::GetContentRegionAvail(), sflags, ratios.data()))
		return;

	for (int row = 0; row < rows; ++row) {
		const bool logic = hasLogic && row == rows - 1;
		char id[32];
		if (logic)
			std::snprintf(id, sizeof(id), "%s###plogic", tr("Logic", "Logique"));
		else
			std::snprintf(id, sizeof(id), "##p%d", panels[row]);
		if (!ImPlot::BeginPlot(id, ImVec2(-1, 0), ImPlotFlags_NoTitle | (logic ? ImPlotFlags_NoLegend : 0)))
			continue;

		const bool lastRow = row == rows - 1;
		ImPlot::SetupAxis(ImAxis_X1, lastRow ? "t (s)" : nullptr, lastRow ? 0 : ImPlotAxisFlags_NoTickLabels);
		if (logic) {
			const int n = (int)digital.size();
			ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoGridLines);
			ImPlot::SetupAxisLimits(ImAxis_Y1, -0.3, (n - 1) * kLogicStep + 1.3, ImPlotCond_Always);
			std::vector<double> pos(n);
			std::vector<std::string> names(n);
			std::vector<const char*> labels(n);
			for (int k = 0; k < n; ++k) {
				pos[k] = (n - 1 - k) * kLogicStep + 0.5;
				names[k] = mRec.channel(digital[k]).displayName();
				labels[k] = names[k].c_str();
			}
			ImPlot::SetupAxisTicks(ImAxis_Y1, pos.data(), n, labels.data());
		} else {
			ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_AutoFit);
			ImPlot::SetupLegend(ImPlotLocation_NorthWest);
		}
		if (mFollow)
			ImPlot::SetupAxisLimits(ImAxis_X1, xMinFollow, tLast, ImPlotCond_Always);
		else if (row == 0)
			ImPlot::SetupAxisLimits(ImAxis_X1, xMinFollow, tLast, ImPlotCond_Once);

		// Plage visible -> indices
		const ImPlotRect lim = ImPlot::GetPlotLimits();
		int k0 = mRec.lowerBound((float)lim.X.Min) - 1;
		int k1 = mRec.lowerBound((float)lim.X.Max) + 1;
		if (k0 < 0) k0 = 0;
		if (k1 > mRec.size()) k1 = mRec.size();
		const int maxPts = (int)ImPlot::GetPlotSize().x;   // ~1 point / pixel (min/max par paquet de 2 px)

		if (logic) {
			const int n = (int)digital.size();
			for (int k = 0; k < n; ++k) {
				const Channel& c = mRec.channel(digital[k]);
				buildSeries(mRec, c, k0, k1, maxPts, 1.0f, (float)((n - 1 - k) * kLogicStep), mXs, mYs);
				ImPlot::SetNextLineStyle(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f), 1.5f);
				ImPlot::PlotStairs(c.spec.c_str(), mXs.data(), mYs.data(), (int)mXs.size());
			}
		} else {
			std::vector<int> trendIdx;
			for (int i = 0; i < mRec.channelCount(); ++i) {
				const Channel& c = mRec.channel(i);
				if (!c.visible || c.digital || c.panel != panels[row])
					continue;
				buildSeries(mRec, c, k0, k1, maxPts, 1.0f, 0.0f, mXs, mYs);
				const std::string label = c.displayName() + "##" + c.spec;
				ImPlot::SetNextLineStyle(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f), 1.5f);
				ImPlot::PlotLine(label.c_str(), mXs.data(), mYs.data(), (int)mXs.size());
				trendIdx.push_back(i);
			}
			// Fleches de tendance au bout des courbes (si le dernier echantillon est visible)
			if (mTrendOnPlots && mRec.size() > 0 && tLast >= lim.X.Min && tLast <= lim.X.Max + 1e-3) {
				ImDrawList* dl = ImPlot::GetPlotDrawList();
				const ImVec2 pPos = ImPlot::GetPlotPos(), pSize = ImPlot::GetPlotSize();
				const float sz = ImGui::GetTextLineHeight() * 1.1f;
				ImPlot::PushPlotClipRect();
				for (int i : trendIdx) {
					if (i >= (int)mTrends.size() || !mTrends[i].valid)
						continue;
					const Channel& c = mRec.channel(i);
					const float v = mRec.value(c, mRec.size() - 1);
					if (std::isnan(v))
						continue;
					ImVec2 p = ImPlot::PlotToPixels(tLast, v);
					p.x = std::min(p.x, pPos.x + pSize.x - sz * 0.7f) - sz * 0.2f;
					p.y = std::clamp(p.y, pPos.y + sz * 0.6f, pPos.y + pSize.y - sz * 0.6f);
					dl->AddCircleFilled(p, sz * 0.62f, IM_COL32(0, 0, 0, 160));
					drawTrendArrow(dl, p, sz, mTrends[i].angle,
					               ImGui::ColorConvertFloat4ToU32(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f)), 2.0f);
				}
				ImPlot::PopPlotClipRect();
			}
		}

		// Curseur vertical commun a tous les panneaux
		if (mHovered) {
			const double ht = mHoverT;
			ImPlot::SetNextLineStyle(ImVec4(1, 1, 1, 0.5f), 1.0f);
			ImPlot::PlotInfLines("##cursor", &ht, 1);
		}

		if (ImPlot::IsPlotHovered()) {
			anyHovered = true;
			hoverT = (float)ImPlot::GetPlotMousePos().x;
			// Interaction utilisateur => on arrete de suivre pour le laisser zoomer
			const ImGuiIO& io = ImGui::GetIO();
			if (mFollow && (io.MouseWheel != 0.0f || ImGui::IsMouseDragging(ImGuiMouseButton_Left) ||
			                ImGui::IsMouseDragging(ImGuiMouseButton_Right)))
				mFollow = false;
		}
		ImPlot::EndPlot();
	}
	ImPlot::EndSubplots();

	mHovered = anyHovered;
	mHoverT = hoverT;
	if (mHovered)
		drawHoverTooltip();
}

void PlotWindow::updateTrends()
{
	const int n = mRec.channelCount();
	if ((int)mTrends.size() != n) {
		mTrends.assign(n, Trend());
		mRangeTime = -100.0f;
	}
	const int last = mRec.size() - 1;
	// Amplitudes sur la duree affichee : couteux, recalcule 4 fois par seconde
	if (mTime - mRangeTime > 0.25f && last >= 0) {
		mRangeTime = mTime;
		const int k0 = mRec.lowerBound(mRec.lastTime() - mWindowSec);
		for (int i = 0; i < n; ++i) {
			const Channel& c = mRec.channel(i);
			float lo = 0.0f, hi = 0.0f;
			bool any = false;
			if (!c.digital && c.visible) {
				for (int k = k0; k <= last; ++k) {
					const float v = mRec.value(c, k);
					if (std::isnan(v))
						continue;
					if (!any) { lo = hi = v; any = true; }
					lo = std::min(lo, v);
					hi = std::max(hi, v);
				}
			}
			mTrends[i].range = any ? hi - lo : 0.0f;
		}
	}
	for (int i = 0; i < n; ++i) {
		Trend& t = mTrends[i];
		const Channel& c = mRec.channel(i);
		float sigma = 0.0f;
		t.valid = !c.digital && regressionSlope(mRec, c, last, mTrendWinSec, t.slope, &sigma);
		if (!t.valid)
			continue;
		// Stable si la pente n'est pas significative face au bruit (|pente| < 2.5 sigma),
		// ou si la variation sur la fenetre est faible devant l'amplitude affichee
		const float rel = t.range > 0.0f ? t.slope * mTrendWinSec / t.range : 0.0f;
		if (std::fabs(t.slope) < 2.5f * sigma || std::fabs(rel) * 100.0f < mTrendTolPct || !std::isfinite(rel))
			t.angle = 0.0f;
		else   // 25 % de l'amplitude par fenetre => 45 deg ; plafonne a ~80 deg
			t.angle = std::atan(std::clamp(rel / 0.25f, -6.0f, 6.0f));
	}
}

void PlotWindow::drawTrendSettings()
{
	if (ImGui::Button(tr("Trend...###trend", "Tendance...###trend")))
		ImGui::OpenPopup("##trendcfg");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Trend arrows settings", "Reglages des fleches de tendance"));
	if (!ImGui::BeginPopup("##trendcfg"))
		return;
	bool changed = false;
	ImGui::TextUnformatted(tr("Trend arrows", "Fleches de tendance"));
	ImGui::Separator();
	static const float kWins[] = { 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f };
	static const char* kWinLabels[] = { "0.5 s", "1 s", "2 s", "5 s", "10 s", "30 s" };
	int cur = 1;
	for (int i = 0; i < 6; ++i)
		if (std::fabs(mTrendWinSec - kWins[i]) < 1e-3f)
			cur = i;
	ImGui::SetNextItemWidth(90.0f);
	if (ImGui::Combo(tr("Computed over###tw", "Calculee sur###tw"), &cur, kWinLabels, 6)) {
		mTrendWinSec = kWins[cur];
		changed = true;
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Slope = linear regression over the last N seconds.\nLonger = smoother, but slower to react.",
		                           "Pente = regression lineaire sur les N dernieres secondes.\nPlus long = plus lisse, mais plus lent a reagir."));
	ImGui::SetNextItemWidth(90.0f);
	ImGui::SliderFloat(tr("Stable below###tt", "Stable sous###tt"), &mTrendTolPct, 0.0f, 20.0f, "%.1f %%");
	if (ImGui::IsItemDeactivatedAfterEdit())   // sauvegarde au relachement seulement
		changed = true;
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", tr("Horizontal grey arrow when the change over the computation window\n"
		                           "is below this share of the channel's amplitude on screen.",
		                           "Fleche horizontale grise quand la variation sur la fenetre de calcul\n"
		                           "est inferieure a cette part de l'amplitude du canal a l'ecran."));
	if (ImGui::Checkbox(tr("Arrows at the end of curves###tp", "Fleches au bout des courbes###tp"), &mTrendOnPlots))
		changed = true;
	ImGui::TextColored(kColDim, "%s", tr("Arrow slope = how fast the value changes.",
	                                     "Inclinaison de la fleche = vitesse de variation."));
	ImGui::EndPopup();
	if (changed)
		savePrefs();
}

void PlotWindow::drawHoverTooltip()
{
	if (mRec.size() == 0)
		return;
	int k = mRec.lowerBound(mHoverT);
	if (k >= mRec.size())
		k = mRec.size() - 1;
	if (k > 0 && std::fabs(mRec.time(k - 1) - mHoverT) < std::fabs(mRec.time(k) - mHoverT))
		--k;

	ImGui::BeginTooltip();
	ImGui::TextColored(kColDim, "t = %.3f s", mRec.time(k));
	ImGui::PushFont(monoFont());
	for (int i = 0; i < mRec.channelCount(); ++i) {
		const Channel& c = mRec.channel(i);
		if (!c.visible)
			continue;
		const float v = mRec.value(c, k);
		char val[32];
		if (std::isnan(v))
			std::snprintf(val, sizeof(val), "---");
		else if (c.digital)
			std::snprintf(val, sizeof(val), "%d", v != 0.0f ? 1 : 0);
		else
			std::snprintf(val, sizeof(val), "%.5g", (double)v);
		char slope[32] = "";
		float s = 0.0f;
		if (!c.digital && !std::isnan(v) && regressionSlope(mRec, c, k, mTrendWinSec, s))
			std::snprintf(slope, sizeof(slope), "%+.3g/s", (double)s);
		ImGui::TextColored(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f), "%-24s %-12s %s",
		                   c.displayName().c_str(), val, slope);
	}
	ImGui::PopFont();
	ImGui::EndTooltip();
}

// ----------------------------------------------------------------------------

void PlotWindow::exportCsv()
{
	if (mRec.size() == 0) {
		setStatus(tr("Nothing to export", "Rien a exporter"), true);
		return;
	}
	const std::string dir = outputDir();
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::u8path(dir), ec);

	char stamp[32];
	const std::time_t now = std::time(nullptr);
	std::tm tmv{};
#if defined(_WIN32)
	localtime_s(&tmv, &now);
#else
	localtime_r(&now, &tmv);
#endif
	std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &tmv);
	const std::string path = dir + XPLMGetDirectorySeparator() + "xplotter_" + stamp + ".csv";

	std::string err;
	if (mRec.exportCsv(path, mExcelFr, &err))
		setStatus(std::string(tr("Exported: ", "Exporte : ")) + path);
	else
		setStatus(err, true);
}

// ----------------------------------------------------------------------------
//  Listes de canaux
// ----------------------------------------------------------------------------

void PlotWindow::drawListTools()
{
	if (ImGui::SmallButton(tr("Save list...###lsave", "Sauver la liste...###lsave"))) {
		if (!mListName[0])
			std::snprintf(mListName, sizeof(mListName), "%s", tr("list", "liste"));
		ImGui::OpenPopup("##listsave");
	}
	ImGui::SameLine();
	if (ImGui::SmallButton(tr("Load list...###lload", "Charger une liste...###lload"))) {
		refreshListFiles();
		ImGui::OpenPopup("##listload");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(mRec.channelCount() == 0);
	if (ImGui::SmallButton(tr("Remove all###lclear", "Tout supprimer###lclear")))
		ImGui::OpenPopup("##listclear");
	ImGui::EndDisabled();

	// --- Sauvegarde
	if (ImGui::BeginPopup("##listsave")) {
		ImGui::TextUnformatted(tr("Save the channel list as:", "Sauver la liste des canaux sous :"));
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();
		const bool enter = ImGui::InputText("##lname", mListName, sizeof(mListName), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string name = sanitizeName(mListName);
		std::error_code ec;
		const bool exists = !name.empty() &&
			std::filesystem::exists(std::filesystem::u8path(listsDir() + XPLMGetDirectorySeparator() + name + ".xpl"), ec);
		if (exists)
			ImGui::TextColored(kColOk, "%s", tr("A list with this name exists: it will be replaced.",
			                                    "Une liste de ce nom existe : elle sera remplacee."));
		ImGui::BeginDisabled(name.empty() || mRec.channelCount() == 0);
		if (ImGui::Button(tr("Save###lsok", "Sauver###lsok")) || (enter && !name.empty() && mRec.channelCount() > 0)) {
			saveList(name);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button(tr("Cancel###lscancel", "Annuler###lscancel")))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	// --- Chargement
	if (ImGui::BeginPopup("##listload")) {
		if (mListFiles.empty()) {
			ImGui::TextDisabled("%s", tr("No saved list.", "Aucune liste enregistree."));
		} else {
			ImGui::TextUnformatted(tr("Click a list to load it:", "Cliquer sur une liste pour la charger :"));
			ImGui::Checkbox(tr("Add to current channels###lappend", "Ajouter aux canaux actuels###lappend"), &mListAppend);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", tr("Unchecked: the current channels are replaced",
				                           "Decoche : les canaux actuels sont remplaces"));
			ImGui::Separator();
			std::string toDelete;
			for (const std::string& n : mListFiles) {
				ImGui::PushID(n.c_str());
				if (ImGui::Selectable(n.c_str())) {
					loadList(n, mListAppend);
					std::snprintf(mListName, sizeof(mListName), "%s", n.c_str());
					ImGui::CloseCurrentPopup();
				}
				if (ImGui::BeginPopupContextItem("##lctx")) {
					if (ImGui::MenuItem(tr("Delete this list", "Supprimer cette liste")))
						toDelete = n;
					ImGui::EndPopup();
				}
				ImGui::PopID();
			}
			ImGui::TextColored(kColDim, "%s", tr("Right-click: delete", "Clic droit : supprimer"));
			if (!toDelete.empty()) {
				std::error_code ec;
				std::filesystem::remove(std::filesystem::u8path(listsDir() + XPLMGetDirectorySeparator() + toDelete + ".xpl"), ec);
				refreshListFiles();
			}
		}
		ImGui::EndPopup();
	}

	// --- Tout supprimer (confirmation)
	if (ImGui::BeginPopup("##listclear")) {
		ImGui::Text(tr("Remove all %d channels?", "Supprimer les %d canaux ?"), mRec.channelCount());
		if (ImGui::Button(tr("Remove###lcok", "Supprimer###lcok"))) {
			mRec.removeAllChannels();
			savePrefs();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button(tr("Cancel###lccancel", "Annuler###lccancel")))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void PlotWindow::refreshListFiles()
{
	mListFiles.clear();
	std::error_code ec;
	for (std::filesystem::directory_iterator it(std::filesystem::u8path(listsDir()), ec), end; !ec && it != end; it.increment(ec)) {
		const std::filesystem::path& p = it->path();
		if (p.extension() == ".xpl")
			mListFiles.push_back(p.stem().u8string());
	}
	std::sort(mListFiles.begin(), mListFiles.end());
}

bool PlotWindow::saveList(const std::string& name)
{
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::u8path(listsDir()), ec);
	const std::string path = listsDir() + XPLMGetDirectorySeparator() + name + ".xpl";
	std::ofstream f(std::filesystem::u8path(path));
	if (!f) {
		setStatus(std::string(tr("Cannot write ", "Impossible d'ecrire ")) + path, true);
		return false;
	}
	writeChannels(f);
	setStatus(std::string(tr("List saved: ", "Liste sauvee : ")) + name);
	return true;
}

bool PlotWindow::loadList(const std::string& name, bool append)
{
	const std::string path = listsDir() + XPLMGetDirectorySeparator() + name + ".xpl";
	std::ifstream f(std::filesystem::u8path(path));
	if (!f) {
		setStatus(std::string(tr("Cannot read ", "Impossible de lire ")) + path, true);
		return false;
	}
	if (!append)
		mRec.removeAllChannels();
	std::string line;
	while (std::getline(f, line)) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		std::istringstream is(line);
		std::string key;
		is >> key;
		readChannelLine(key, is);
	}
	savePrefs();
	setStatus(std::string(tr("List loaded: ", "Liste chargee : ")) + name);
	return true;
}

// ----------------------------------------------------------------------------
//  Preferences : Output/preferences/XPlotter.prf
//    lang <en|fr> / window <s> / period <ms> / excelfr <0|1>
//    chan <panel> <digital> <visible> <spec>
//    color <r> <g> <b>          (couleur du canal precedent)
//  Les listes de canaux (.xpl) n'ont que les lignes chan / color.
// ----------------------------------------------------------------------------

void PlotWindow::writeChannels(std::ostream& f) const
{
	for (int i = 0; i < mRec.channelCount(); ++i) {
		const Channel& c = mRec.channel(i);
		f << "chan " << c.panel << " " << (c.digital ? 1 : 0) << " " << (c.visible ? 1 : 0) << " " << c.spec << "\n";
		f << "color " << c.color[0] << " " << c.color[1] << " " << c.color[2] << "\n";
	}
}

bool PlotWindow::readChannelLine(const std::string& key, std::istream& is)
{
	if (key == "chan") {
		int panel = 0, dig = 0, vis = 1;
		std::string spec;
		is >> panel >> dig >> vis;
		std::getline(is, spec);
		mLastLoaded = mRec.addChannel(spec);
		if (mLastLoaded >= 0) {
			Channel& c = mRec.channel(mLastLoaded);
			c.panel = (panel >= 0 && panel < Recorder::kMaxPanels) ? panel : 0;
			c.digital = dig != 0;
			c.visible = vis != 0;
		}
		return true;
	}
	if (key == "color") {
		float r = 1.0f, g = 1.0f, b = 1.0f;
		if ((is >> r >> g >> b) && mLastLoaded >= 0 && mLastLoaded < mRec.channelCount()) {
			Channel& c = mRec.channel(mLastLoaded);
			c.color[0] = std::clamp(r, 0.0f, 1.0f);
			c.color[1] = std::clamp(g, 0.0f, 1.0f);
			c.color[2] = std::clamp(b, 0.0f, 1.0f);
		}
		return true;
	}
	return false;
}

void PlotWindow::savePrefs() const
{
	std::ofstream f(prefsFile());
	if (!f)
		return;
	f << "lang " << (gLang == Lang::FR ? "fr" : "en") << "\n";
	f << "window " << mWindowSec << "\n";
	f << "period " << mRec.periodMs << "\n";
	f << "excelfr " << (mExcelFr ? 1 : 0) << "\n";
	f << "trend " << mTrendWinSec << " " << mTrendTolPct << " " << (mTrendOnPlots ? 1 : 0) << "\n";
	writeChannels(f);
}

void PlotWindow::loadPrefs()
{
	std::ifstream f(prefsFile());
	if (!f)
		return;
	std::string line;
	while (std::getline(f, line)) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		std::istringstream is(line);
		std::string key;
		is >> key;
		if (key == "lang") {
			std::string v;
			is >> v;
			gLang = v == "fr" ? Lang::FR : Lang::EN;
		} else if (key == "window") {
			is >> mWindowSec;
			if (mWindowSec < 5.0f || mWindowSec > 600.0f)
				mWindowSec = 60.0f;
		} else if (key == "period") {
			is >> mRec.periodMs;
		} else if (key == "excelfr") {
			int v = 0;
			is >> v;
			mExcelFr = v != 0;
		} else if (key == "trend") {
			float w = 1.0f, tol = 2.0f;
			int onPlots = 1;
			if (is >> w >> tol >> onPlots) {
				mTrendWinSec = std::clamp(w, 0.1f, 60.0f);
				mTrendTolPct = std::clamp(tol, 0.0f, 50.0f);
				mTrendOnPlots = onPlots != 0;
			}
		} else {
			readChannelLine(key, is);
		}
	}
}

} // namespace xplotter
