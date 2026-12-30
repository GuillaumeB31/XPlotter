#include "Recorder.h"
#include "Lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>

namespace xplotter {

namespace {

const float kNaN = std::numeric_limits<float>::quiet_NaN();

// Palette (lisible sur fond sombre)
const float kPalette[][3] = {
	{ 0.30f, 0.75f, 1.00f }, { 1.00f, 0.60f, 0.20f }, { 0.40f, 0.90f, 0.40f },
	{ 1.00f, 0.35f, 0.40f }, { 0.80f, 0.55f, 1.00f }, { 1.00f, 0.90f, 0.30f },
	{ 0.30f, 0.95f, 0.85f }, { 1.00f, 0.55f, 0.80f }, { 0.75f, 0.75f, 0.75f },
	{ 0.65f, 0.80f, 0.30f },
};
constexpr int kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);

// "nom[3]" -> ("nom", 3) ; "nom" -> ("nom", -1)
void parseSpec(const std::string& spec, std::string& name, int& index)
{
	name = spec;
	index = -1;
	const size_t open = spec.rfind('[');
	if (open != std::string::npos && !spec.empty() && spec.back() == ']') {
		const std::string num = spec.substr(open + 1, spec.size() - open - 2);
		char* end = nullptr;
		const long v = std::strtol(num.c_str(), &end, 10);
		if (!num.empty() && end && *end == 0 && v >= 0) {
			name = spec.substr(0, open);
			index = (int)v;
		}
	}
}

std::string trim(const std::string& s)
{
	const size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return std::string();
	const size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

} // namespace

// ----------------------------------------------------------------------------

bool Channel::resolve()
{
	if (ref)
		return true;
	ref = XPLMFindDataRef(name.c_str());
	if (!ref)
		return false;
	types = XPLMGetDataRefTypes(ref);
	return true;
}

float Channel::read() const
{
	if (!ref)
		return kNaN;
	if (index >= 0) {
		if (types & xplmType_FloatArray) {
			float v = kNaN;
			return XPLMGetDatavf(ref, &v, index, 1) == 1 ? v : kNaN;
		}
		if (types & xplmType_IntArray) {
			int v = 0;
			return XPLMGetDatavi(ref, &v, index, 1) == 1 ? (float)v : kNaN;
		}
		if (types & xplmType_Data) {
			unsigned char b = 0;
			return XPLMGetDatab(ref, &b, index, 1) == 1 ? (float)b : kNaN;
		}
		return kNaN;
	}
	if (types & xplmType_Float)
		return XPLMGetDataf(ref);
	if (types & xplmType_Double)
		return (float)XPLMGetDatad(ref);
	if (types & xplmType_Int)
		return (float)XPLMGetDatai(ref);
	// tableau sans indice : premier element
	if (types & xplmType_FloatArray) {
		float v = kNaN;
		return XPLMGetDatavf(ref, &v, 0, 1) == 1 ? v : kNaN;
	}
	if (types & xplmType_IntArray) {
		int v = 0;
		return XPLMGetDatavi(ref, &v, 0, 1) == 1 ? (float)v : kNaN;
	}
	return kNaN;
}

// ----------------------------------------------------------------------------

Recorder::Recorder()
	: mTimes(kCapacity, 0.0f)
{
	mSimTime = XPLMFindDataRef("sim/time/total_running_time_sec");
}

int Recorder::addChannel(const std::string& rawSpec, std::string* error)
{
	const std::string spec = trim(rawSpec);
	if (spec.empty()) {
		if (error)
			*error = tr("Empty dataref name", "Nom de dataref vide");
		return -1;
	}
	for (int i = 0; i < (int)mChannels.size(); ++i)
		if (mChannels[i].spec == spec)
			return i;

	Channel c;
	c.spec = spec;
	parseSpec(spec, c.name, c.index);
	const bool found = c.resolve();
	// Entier => trace logique par defaut (booleens publies en int).
	// Bascule automatique en analogique si une valeur hors {0,1} apparait.
	c.digital = found && (c.types & (xplmType_Int | xplmType_IntArray)) && !(c.types & (xplmType_Float | xplmType_Double));
	const float* col = kPalette[mColorIndex++ % kPaletteSize];
	c.color[0] = col[0];
	c.color[1] = col[1];
	c.color[2] = col[2];
	c.values.assign(kCapacity, kNaN);
	mChannels.push_back(std::move(c));
	if (!found && error)
		*error = std::string(tr("Dataref not found yet (will retry automatically): ",
		                        "Dataref introuvable pour l'instant (re-essai automatique) : ")) + spec;
	return (int)mChannels.size() - 1;
}

void Recorder::removeChannel(int i)
{
	if (i >= 0 && i < (int)mChannels.size())
		mChannels.erase(mChannels.begin() + i);
}

int Recorder::removeArrayChannels(const std::string& name)
{
	const size_t before = mChannels.size();
	mChannels.erase(std::remove_if(mChannels.begin(), mChannels.end(),
	                               [&](const Channel& c) { return c.index >= 0 && c.name == name; }),
	                mChannels.end());
	return (int)(before - mChannels.size());
}

bool Recorder::isArrayType(XPLMDataTypeID t)
{
	return (t & (xplmType_FloatArray | xplmType_IntArray | xplmType_Data)) &&
	       !(t & (xplmType_Float | xplmType_Int | xplmType_Double));
}

int Recorder::arraySize(XPLMDataRef ref, XPLMDataTypeID t)
{
	if (!ref)
		return 0;
	if (t & xplmType_FloatArray)
		return std::max(0, XPLMGetDatavf(ref, nullptr, 0, 0));
	if (t & xplmType_IntArray)
		return std::max(0, XPLMGetDatavi(ref, nullptr, 0, 0));
	if (t & xplmType_Data)
		return std::max(0, XPLMGetDatab(ref, nullptr, 0, 0));
	return 0;
}

bool Recorder::expandSpec(const std::string& rawSpec, std::vector<std::string>& out, std::string* error)
{
	out.clear();
	const std::string spec = trim(rawSpec);
	const size_t open = spec.rfind('[');
	if (open == std::string::npos || open == 0 || spec.back() != ']') {
		out.push_back(spec);
		return true;
	}
	const std::string name = trim(spec.substr(0, open));
	const std::string in = trim(spec.substr(open + 1, spec.size() - open - 2));

	auto toInt = [](const std::string& s, int& v) {
		const std::string t = trim(s);
		if (t.empty() || t.find_first_not_of("0123456789") != std::string::npos || t.size() > 9)
			return false;
		v = std::atoi(t.c_str());
		return true;
	};

	int first = 0, last = -1;   // last = -1 : jusqu'a la fin du tableau
	const size_t dash = in.find('-');
	if (in == "*") {
		// tous
	} else if (dash != std::string::npos) {
		const std::string a = in.substr(0, dash), b = in.substr(dash + 1);
		if (!toInt(a, first) || (!trim(b).empty() && !toInt(b, last))) {
			if (error)
				*error = std::string(tr("Invalid index range: ", "Plage d'indices invalide : ")) + spec;
			return false;
		}
		if (last >= 0 && last < first)
			std::swap(first, last);
	} else {
		out.push_back(spec);   // "nom[i]" ou autre : pas une plage
		return true;
	}

	// Borne haute : taille reelle du tableau si le dataref est connu
	const XPLMDataRef ref = XPLMFindDataRef(name.c_str());
	const XPLMDataTypeID types = ref ? XPLMGetDataRefTypes(ref) : 0;
	const int n = arraySize(ref, types);
	if (last < 0) {
		if (n <= 0) {
			if (error)
				*error = std::string(ref ? tr("Not an array (or empty): ", "Pas un tableau (ou tableau vide) : ")
				                         : tr("Dataref not found: ", "Dataref introuvable : ")) + name;
			return false;
		}
		last = n - 1;
	} else if (n > 0 && last >= n) {
		last = n - 1;
	}
	if (ref && !isArrayType(types)) {
		if (error)
			*error = std::string(tr("Not an array: ", "Pas un tableau : ")) + name;
		return false;
	}
	if (first > last) {
		if (error)
			*error = std::string(tr("Index out of range: ", "Indice hors limites : ")) + spec;
		return false;
	}
	if (last - first + 1 > kMaxExpand) {
		if (error) {
			char buf[160];
			std::snprintf(buf, sizeof(buf), tr("%d elements requested, limited to %d (indexes %d-%d)",
			                                   "%d elements demandes, limite a %d (indices %d-%d)"),
			              last - first + 1, kMaxExpand, first, first + kMaxExpand - 1);
			*error = buf;
		}
		last = first + kMaxExpand - 1;
	}
	for (int i = first; i <= last; ++i)
		out.push_back(name + "[" + std::to_string(i) + "]");
	return true;
}

void Recorder::removeAllChannels()
{
	mChannels.clear();
	mColorIndex = 0;
}

void Recorder::clearData()
{
	mHead = 0;
	mSize = 0;
	mT0 = -1.0;
	mLastSampleTime = -1.0;
	for (Channel& c : mChannels)
		std::fill(c.values.begin(), c.values.end(), kNaN);
}

bool Recorder::hasUnresolved() const
{
	for (const Channel& c : mChannels)
		if (!c.ref)
			return true;
	return false;
}

void Recorder::retryResolve()
{
	for (Channel& c : mChannels)
		if (!c.ref && c.resolve() && (c.types & (xplmType_Int | xplmType_IntArray)) &&
		    !(c.types & (xplmType_Float | xplmType_Double)))
			c.digital = true;
}

void Recorder::tick()
{
	// Valeur courante toujours a jour (affichage), meme sans enregistrement
	for (Channel& c : mChannels)
		c.last = c.read();

	if (!recording || mChannels.empty() || !mSimTime)
		return;

	const double simTime = XPLMGetDataf(mSimTime);
	if (simTime == mLastSimTime)
		return;                                 // simulateur en pause
	if (mLastSimTime >= 0.0 && simTime < mLastSimTime)
		clearData();                            // rechargement de situation : on repart a zero
	mLastSimTime = simTime;

	if (periodMs > 0.0f && mLastSampleTime >= 0.0 && (simTime - mLastSampleTime) * 1000.0 < periodMs - 0.5)
		return;
	mLastSampleTime = simTime;

	if (mT0 < 0.0)
		mT0 = simTime;
	mTimes[mHead] = (float)(simTime - mT0);
	for (Channel& c : mChannels) {
		c.values[mHead] = c.last;
		if (c.digital && !std::isnan(c.last) && c.last != 0.0f && c.last != 1.0f)
			c.digital = false;
	}
	mHead = (mHead + 1) % kCapacity;
	if (mSize < kCapacity)
		++mSize;
}

int Recorder::lowerBound(float t) const
{
	int lo = 0, hi = mSize;
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (time(mid) < t)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

bool Recorder::exportCsv(const std::string& path, bool excelFr, std::string* error) const
{
	std::ofstream f(path, std::ios::binary);
	if (!f) {
		if (error)
			*error = std::string(tr("Cannot write ", "Impossible d'ecrire ")) + path;
		return false;
	}
	const char sep = excelFr ? ';' : ',';
	auto num = [excelFr](char* buf, size_t n, float v, int prec) {
		std::snprintf(buf, n, "%.*f", prec, (double)v);
		if (excelFr)
			for (char* p = buf; *p; ++p)
				if (*p == '.')
					*p = ',';
	};

	f << "time_s";
	for (const Channel& c : mChannels)
		f << sep << c.spec;
	f << "\r\n";

	char buf[64];
	for (int k = 0; k < mSize; ++k) {
		num(buf, sizeof(buf), time(k), 4);
		f << buf;
		for (const Channel& c : mChannels) {
			f << sep;
			const float v = value(c, k);
			if (!std::isnan(v)) {
				num(buf, sizeof(buf), v, 6);
				f << buf;
			}
		}
		f << "\r\n";
	}
	return (bool)f;
}

} // namespace xplotter
