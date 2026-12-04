#include "PlotWindow.h"

#include "params/PlotterBridge.h"

#include "XPLMUtilities.h"

#include "implot.h"

#include <cmath>
#include <cstdio>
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

void PlotWindow::addChannel(const std::string& spec)
{
	std::string err;
	const int before = mRec.channelCount();
	const int idx = mRec.addChannel(spec, &err);
	if (idx < 0)
		setStatus(err, true);
	else if (!err.empty())
		setStatus(err, true);
	else if (mRec.channelCount() > before)
		setStatus("Ajoute : " + spec);
	else
		setStatus("Deja trace : " + spec);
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
		if (ImGui::Button("REC"))
			mRec.recording = false;
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Enregistrement en cours - cliquer pour suspendre");
	} else if (ImGui::Button("Pause")) {
		mRec.recording = true;
	} else if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("Enregistrement suspendu - cliquer pour reprendre");
	}
	ImGui::SameLine();
	if (ImGui::Button("Effacer"))
		mRec.clearData();
	ImGui::SameLine();
	ImGui::Checkbox("Suivre", &mFollow);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("L'axe des temps suit le dernier echantillon.\n"
		                  "Zoomer / deplacer un graphique desactive le suivi.");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##window", &mWindowSec, 5.0f, 600.0f, "%.0f s", ImGuiSliderFlags_Logarithmic);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Duree affichee en mode suivi");

	ImGui::SameLine();
	static const char* kPeriods[] = { "Chaque frame", "20 Hz", "10 Hz", "5 Hz", "1 Hz" };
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
		ImGui::SetTooltip("Periode d'echantillonnage (temps simulateur)");

	ImGui::SameLine();
	if (ImGui::Button("Export CSV"))
		exportCsv();
	ImGui::SameLine();
	ImGui::Checkbox("Excel FR", &mExcelFr);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Separateur ';' et virgule decimale");

	ImGui::SameLine();
	if (ImGui::SmallButton(isPoppedOut() ? "Rattacher" : "Detacher"))
		isPoppedOut() ? popIn() : popOut();

	ImGui::SameLine();
	const float span = mRec.size() ? mRec.lastTime() - mRec.firstTime() : 0.0f;
	ImGui::TextColored(kColDim, "%d ech. / %.0f s", mRec.size(), span);
	if (mRec.size() >= mRec.capacity()) {
		ImGui::SameLine();
		ImGui::TextColored(kColDim, "(buffer plein)");
	}

	if (mTime - mStatusTime < 5.0f) {
		ImGui::SameLine();
		ImGui::TextColored(mStatusError ? kColErr : kColOk, "%s", mStatus.c_str());
	}
}

void PlotWindow::drawChannelPanel()
{
	// Ajout manuel
	ImGui::SetNextItemWidth(-60.0f);
	const bool enter = ImGui::InputTextWithHint("##add", "dataref ou dataref[i]", mAddBuf, sizeof(mAddBuf),
	                                            ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if ((ImGui::Button("Ajouter") || enter) && mAddBuf[0]) {
		addChannel(mAddBuf);
		mAddBuf[0] = 0;
	}
	if (ImGui::Button(mShowCatalog ? "Fermer la liste des datarefs" : "Parcourir les datarefs..."))
		mShowCatalog = !mShowCatalog;

	// Canaux
	ImGui::SeparatorText("Canaux");
	if (mRec.channelCount() == 0)
		ImGui::TextDisabled("Aucun canal.\nAjoutez un dataref, ou depuis l'explorateur\n"
		                    "X-FMGEC : clic droit > Tracer dans XPlotter.");

	int removeIdx = -1;
	const float tableH = mShowCatalog ? ImGui::GetContentRegionAvail().y * 0.45f : 0.0f;
	if (mRec.channelCount() > 0 &&
	    ImGui::BeginTable("##channels", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
	                      ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV, ImVec2(0.0f, tableH))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Canal", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Valeur", ImGuiTableColumnFlags_WidthFixed, 70.0f);
		ImGui::TableSetupColumn("Graph", ImGuiTableColumnFlags_WidthFixed, 48.0f);
		ImGui::TableSetupColumn("Log.", ImGuiTableColumnFlags_WidthFixed, 26.0f);
		ImGui::TableHeadersRow();
		for (int i = 0; i < mRec.channelCount(); ++i) {
			Channel& c = mRec.channel(i);
			ImGui::PushID(i);
			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex(0);
			ImGui::ColorEdit3("##col", c.color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
			ImGui::SameLine();
			ImGui::Checkbox("##vis", &c.visible);
			ImGui::SameLine();
			const std::string sn = shortName(c.spec);
			if (!c.ref)
				ImGui::TextColored(kColErr, "%s", sn.c_str());
			else
				ImGui::TextUnformatted(sn.c_str());
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s\n%s%s", c.spec.c_str(), DatarefCatalog::typeLabel(c.types),
				                  c.ref ? "" : "\nintrouvable (re-essai toutes les 2 s)");
			if (ImGui::BeginPopupContextItem("##ctx")) {
				if (ImGui::MenuItem("Supprimer"))
					removeIdx = i;
				if (ImGui::MenuItem("Copier le nom"))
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
				const char* panels[] = { "1", "2", "3", "4" };
				if (ImGui::Combo("##panel", &c.panel, panels, Recorder::kMaxPanels))
					savePrefs();
			}

			ImGui::TableSetColumnIndex(3);
			if (ImGui::Checkbox("##dig", &c.digital))
				savePrefs();
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Trace logique (0/1), dans le panneau 'Logique'");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if (removeIdx >= 0) {
		mRec.removeChannel(removeIdx);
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
	ImGui::Checkbox("xfmgec/ seulement", &mOnlyXfmgec);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(70.0f);
	ImGui::InputInt("indice", &mArrayIndex);
	if (mArrayIndex < 0)
		mArrayIndex = 0;
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Element utilise pour les datarefs tableaux");

	std::vector<int> rows;
	const auto& entries = mCatalog.entries();
	for (int i = 0; i < (int)entries.size(); ++i) {
		const CatalogEntry& e = entries[i];
		if (mOnlyXfmgec && e.name.compare(0, 7, "xfmgec/") != 0)
			continue;
		if (!mCatalogFilter.PassFilter(e.name.c_str()))
			continue;
		rows.push_back(i);
	}
	ImGui::TextColored(kColDim, "%d / %d (double-clic pour tracer)", (int)rows.size(), (int)entries.size());

	if (ImGui::BeginTable("##catalog", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
	                      ImGuiTableFlags_SizingFixedFit)) {
		ImGui::TableSetupColumn("Nom", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 50.0f);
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
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					const bool isArray = (e.type & (xplmType_FloatArray | xplmType_IntArray | xplmType_Data)) &&
					                     !(e.type & (xplmType_Float | xplmType_Int | xplmType_Double));
					addChannel(isArray ? e.name + "[" + std::to_string(mArrayIndex) + "]" : e.name);
				}
				ImGui::PopID();
				ImGui::TableSetColumnIndex(1);
				ImGui::TextColored(kColDim, "%s", DatarefCatalog::typeLabel(e.type));
			}
		}
		ImGui::EndTable();
	}
}

// ----------------------------------------------------------------------------

void PlotWindow::drawPlots()
{
	// Panneaux utilises
	bool usedPanel[Recorder::kMaxPanels] = { false, false, false, false };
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
		ImGui::TextDisabled("Rien a tracer.");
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
		std::snprintf(id, sizeof(id), logic ? "Logique##plogic" : "##p%d", logic ? 0 : panels[row]);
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
		setStatus("Rien a exporter", true);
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
		setStatus("Exporte : " + path);
	else
		setStatus(err, true);
}

// ----------------------------------------------------------------------------
//  Preferences : Output/preferences/XPlotter.prf
//    window <s> / period <ms> / excelfr <0|1>
//    chan <panel> <digital> <visible> <spec>
// ----------------------------------------------------------------------------

void PlotWindow::savePrefs() const
{
	std::ofstream f(prefsFile());
	if (!f)
		return;
	f << "window " << mWindowSec << "\n";
	f << "period " << mRec.periodMs << "\n";
	f << "excelfr " << (mExcelFr ? 1 : 0) << "\n";
	for (int i = 0; i < mRec.channelCount(); ++i) {
		const Channel& c = mRec.channel(i);
		f << "chan " << c.panel << " " << (c.digital ? 1 : 0) << " " << (c.visible ? 1 : 0) << " " << c.spec << "\n";
	}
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
		if (key == "window") {
			is >> mWindowSec;
			if (mWindowSec < 5.0f || mWindowSec > 600.0f)
				mWindowSec = 60.0f;
		} else if (key == "period") {
			is >> mRec.periodMs;
		} else if (key == "excelfr") {
			int v = 0;
			is >> v;
			mExcelFr = v != 0;
		} else if (key == "chan") {
			int panel = 0, dig = 0, vis = 1;
			std::string spec;
			is >> panel >> dig >> vis;
			std::getline(is, spec);
			const int idx = mRec.addChannel(spec);
			if (idx >= 0) {
				Channel& c = mRec.channel(idx);
				c.panel = (panel >= 0 && panel < Recorder::kMaxPanels) ? panel : 0;
				c.digital = dig != 0;
				c.visible = vis != 0;
			}
		}
	}
}

} // namespace xplotter
