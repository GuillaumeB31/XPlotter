#include "DatarefCatalog.h"

#include <algorithm>

namespace xplotter {

void DatarefCatalog::refreshIfNeeded()
{
	const int count = XPLMCountDataRefs();
	if (!mDirty && count == mKnownCount)
		return;
	mDirty = false;
	mKnownCount = count;

	std::vector<XPLMDataRef> refs(count > 0 ? count : 0);
	if (count > 0)
		XPLMGetDataRefsByIndex(0, count, refs.data());

	mEntries.clear();
	mEntries.reserve(refs.size());
	for (XPLMDataRef r : refs) {
		if (!r)
			continue;
		XPLMDataRefInfo_t info;
		info.structSize = sizeof(info);
		XPLMGetDataRefInfo(r, &info);
		if (!info.name)
			continue;
		CatalogEntry e;
		e.name = info.name;
		e.ref = r;
		e.type = info.type;
		e.writable = info.writable != 0;
		mEntries.push_back(std::move(e));
	}
	std::sort(mEntries.begin(), mEntries.end(),
	          [](const CatalogEntry& a, const CatalogEntry& b) { return a.name < b.name; });
}

const char* DatarefCatalog::typeLabel(XPLMDataTypeID t)
{
	if (t & xplmType_Double)     return "double";
	if (t & xplmType_Float)      return "float";
	if (t & xplmType_Int)        return "int";
	if (t & xplmType_FloatArray) return "float[]";
	if (t & xplmType_IntArray)   return "int[]";
	if (t & xplmType_Data)       return "data";
	return "?";
}

} // namespace xplotter
