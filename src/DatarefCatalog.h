#pragma once
#ifndef XPLOTTER_DATAREFCATALOG_H
#define XPLOTTER_DATAREFCATALOG_H

// ============================================================================
//  Liste de tous les datarefs connus d'X-Plane (API SDK 4.0 / X-Plane 12).
//  Rafraichie a la demande et sur XPLM_MSG_DATAREFS_ADDED.
// ============================================================================

#include "XPLMDataAccess.h"

#include <string>
#include <vector>

namespace xplotter {

struct CatalogEntry {
	std::string    name;
	XPLMDataRef    ref = nullptr;
	XPLMDataTypeID type = 0;
	bool           writable = false;
};

class DatarefCatalog {
public:
	void markDirty() { mDirty = true; }
	// Relit la liste si necessaire. Peu couteux s'il n'y a rien de nouveau.
	void refreshIfNeeded();
	const std::vector<CatalogEntry>& entries() const { return mEntries; }

	static const char* typeLabel(XPLMDataTypeID t);

private:
	std::vector<CatalogEntry> mEntries;
	bool mDirty = true;
	int  mKnownCount = 0;
};

} // namespace xplotter

#endif // XPLOTTER_DATAREFCATALOG_H
