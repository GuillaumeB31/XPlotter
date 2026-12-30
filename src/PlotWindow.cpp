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

std::string shortName(const std::string& spec)
{
	const size_t p = spec.rfind('/');
	return p == std::string::npos ? spec : spec.substr(p + 1);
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

	drawToolbar();
	ImGui::Separator();

	ImGui::BeginChild("##left", ImVec2(330.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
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
	if (ImGui::Button("Export CSV"))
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

	// Canaux
	ImGui::SeparatorText(tr("Channels", "Canaux"));
	drawListTools();
	if (mRec.channelCount() == 0)
		ImGui::TextDisabled("%s", tr("No channel.\nType a dataref, browse the list or load a saved list.",
		                             "Aucun canal.\nSaisissez un dataref, parcourez la liste ou chargez une liste."));

	int removeIdx = -1;
	std::string removeArray;
	const float tableH = mShowCatalog ? ImGui::GetContentRegionAvail().y * 0.45f : 0.0f;
	if (mRec.channelCount() > 0 &&
	    ImGui::BeginTable("##channels", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
	                      ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV, ImVec2(0.0f, tableH))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(tr("Channel", "Canal"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn(tr("Value", "Valeur"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
		ImGui::TableSetupColumn("Graph", ImGuiTableColumnFlags_WidthFixed, 48.0f);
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
			const std::string sn = shortName(c.spec);
			if (!c.ref)
				ImGui::TextColored(kColErr, "%s", sn.c_str());
			else
				ImGui::TextUnformatted(sn.c_str());
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s\n%s%s", c.spec.c_str(), DatarefCatalog::typeLabel(c.types),
				                  c.ref ? "" : tr("\nnot found (retry every 2 s)", "\nintrouvable (re-essai toutes les 2 s)"));
			if (ImGui::BeginPopupContextItem("##ctx")) {
				if (ImGui::MenuItem(tr("Remove", "Supprimer")))
					removeIdx = i;
				if (c.index >= 0 && ImGui::MenuItem(tr("Remove all elements of this array", "Supprimer tous les elements de ce tableau")))
					removeArray = c.name;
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
			if (!c.digital) {
				ImGui::SetNextItemWidth(-1.0f);
				static const char* panels[Recorder::kMaxPanels] = { "1", "2", "3", "4", "5", "6", "7", "8" };
				if (ImGui::Combo("##panel", &c.panel, panels, Recorder::kMaxPanels))
					savePrefs();
			}

			ImGui::TableSetColumnIndex(3);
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
	} else if (!removeArray.empty()) {
		const int n = mRec.removeArrayChannels(removeArray);
		setStatus(std::string(tr("Removed: ", "Supprime : ")) + std::to_string(n) + " x " + removeArray + "[]");
		savePrefs();
	}

	if (mShowCatalog)
		drawCatalog();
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
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					addChannel(isArray ? e.name + "[" + std::to_string(mArrayIndex) + "]" : e.name);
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
				names[k] = shortName(mRec.channel(digital[k]).spec);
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
			for (int i = 0; i < mRec.channelCount(); ++i) {
				const Channel& c = mRec.channel(i);
				if (!c.visible || c.digital || c.panel != panels[row])
					continue;
				buildSeries(mRec, c, k0, k1, maxPts, 1.0f, 0.0f, mXs, mYs);
				const std::string label = shortName(c.spec) + "##" + c.spec;
				ImPlot::SetNextLineStyle(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f), 1.5f);
				ImPlot::PlotLine(label.c_str(), mXs.data(), mYs.data(), (int)mXs.size());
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
		ImGui::TextColored(ImVec4(c.color[0], c.color[1], c.color[2], 1.0f), "%-24s %s",
		                   shortName(c.spec).c_str(), val);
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
			std::snprintf(mListName, sizeof(mListName), "%s", "list");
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
		} else {
			readChannelLine(key, is);
		}
	}
}

} // namespace xplotter
