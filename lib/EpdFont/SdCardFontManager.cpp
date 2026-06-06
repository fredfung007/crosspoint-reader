#include "SdCardFontManager.h"

#include <EpdFontFamily.h>
#include <GfxRenderer.h>
#include <Logging.h>
#include <SdCardFont.h>
#include <SdCardFontRegistry.h>

SdCardFontManager::~SdCardFontManager() {
  for (auto& lf : loaded_) {
    delete lf.font;
  }
}

// FNV-1a continuation: seeds with contentHash, then hashes family name + point size.
// Produces a deterministic ID that is stable across load/unload cycles and reboots,
// and changes when font content changes (different header/TOC = different contentHash).
int SdCardFontManager::computeFontId(uint32_t contentHash, const char* familyName, uint8_t pointSize) {
  static constexpr uint32_t FNV_PRIME = 16777619u;
  uint32_t hash = contentHash;
  while (*familyName) {
    hash ^= static_cast<uint8_t>(*familyName++);
    hash *= FNV_PRIME;
  }
  hash ^= pointSize;
  hash *= FNV_PRIME;
  int id = static_cast<int>(hash);
  return id != 0 ? id : 1;  // 0 is reserved as "not found" sentinel
}

bool SdCardFontManager::loadFamily(const SdCardFontFamilyInfo& family, GfxRenderer& renderer, uint8_t fontSizeEnum) {
  // Select size *first* (supports additive multi-family: we need the target point size
  // to decide "already have exact name+size?" or "same name, different size → unload just that").
  // Select by ordinal position: sort available sizes, then map the font size
  // enum (SMALL=0 .. EXTRA_LARGE=3) to the corresponding slot. When the
  // family has fewer sizes than 4, clamp to the last available size.
  auto sizes = family.availableSizes();
  if (sizes.empty()) {
    LOG_ERR("SDMGR", "Family %s has no files to load", family.name.c_str());
    return false;
  }

  uint8_t idx = fontSizeEnum;
  if (idx >= sizes.size()) idx = sizes.size() - 1;
  const SdCardFontFileInfo* selected = family.findFile(sizes[idx]);
  const uint8_t wantPt = selected->pointSize;
  const std::string& famName = family.name;

  // Additive check: exact family+pointSize already resident? (reader or ui path)
  // No-op, keeps DRAM cost to one size's tables even if both settings point here.
  for (const auto& lf : loaded_) {
    if (lf.familyName == famName && lf.size == wantPt) {
      return true;
    }
  }

  // Same family already loaded but at a *different* size (e.g. reader uses MEDIUM,
  // ui selection or size change now wants LARGE for same family name): drop only
  // that family's previous entry, then load the new size additively.
  bool hadThisFamily = false;
  for (const auto& lf : loaded_) {
    if (lf.familyName == famName) {
      hadThisFamily = true;
      break;
    }
  }
  if (hadThisFamily) {
    unloadFamily(renderer, famName);
  }

  auto* font = new (std::nothrow) SdCardFont();
  if (!font) {
    LOG_ERR("SDMGR", "Failed to allocate SdCardFont for %s", selected->path.c_str());
    return false;
  }

  if (!font->load(selected->path.c_str())) {
    LOG_ERR("SDMGR", "Failed to load %s", selected->path.c_str());
    delete font;
    return false;
  }

  int fontId = computeFontId(font->contentHash(), famName.c_str(), wantPt);
  // Guard against collision with built-in font IDs (astronomically unlikely
  // with FNV-1a hashes, but provides a safety net)
  if (renderer.getFontMap().count(fontId) != 0) {
    LOG_ERR("SDMGR", "Font ID %d collides with existing font, skipping %s", fontId, selected->path.c_str());
    delete font;
    return false;
  }
  renderer.registerSdCardFont(fontId, font);
  loaded_.push_back({font, fontId, wantPt, famName});

  LOG_DBG("SDMGR", "Loaded %s size=%u id=%d styles=%u (sizeEnum=%u)", selected->path.c_str(), wantPt,
          fontId, font->styleCount(), fontSizeEnum);

  EpdFontFamily fontFamily(font->getEpdFont(0), font->getEpdFont(1), font->getEpdFont(2), font->getEpdFont(3));
  renderer.insertFont(fontId, fontFamily);

  // NOTE: do *not* set loadedFamilyName_/loadedPointSize_ here. Those are the
  // "primary/reader" snapshot and are only updated via noteReaderLoad from the
  // reader ensure path (see SdCardFontSystem::ensureLoaded). UI loads (even for
  // a different family) must leave the primary pointing at the reader entry so
  // that ensureLoaded's currentFamily/currentPointSize checks remain valid.
  return true;
}

void SdCardFontManager::unloadAll(GfxRenderer& renderer) {
  // Full nuke for "no SD font wanted at all" or "switching reader family" cases.
  // Leaves zero entries; also clears the primary (reader) snapshot.
  renderer.clearSdCardFonts();
  for (auto& lf : loaded_) {
    renderer.removeFont(lf.fontId);
    delete lf.font;
  }
  loaded_.clear();
  loadedFamilyName_.clear();
  loadedPointSize_ = 0;
}

void SdCardFontManager::unloadFamily(GfxRenderer& renderer, const std::string& familyName) {
  // Targeted unload for one family (used for same-name/diff-size and for UI-only drop).
  // Uses removeFont per ID (which cleans both fontMap and sdCardFonts_ for that ID only).
  // Never calls clearSdCardFonts — that would nuke any sibling family (e.g. reader when
  // dropping UI).
  for (int i = (int)loaded_.size() - 1; i >= 0; --i) {
    if (loaded_[i].familyName == familyName) {
      int id = loaded_[i].fontId;
      renderer.removeFont(id);
      delete loaded_[i].font;
      loaded_.erase(loaded_.begin() + i);
    }
  }
  // If the primary (reader) snapshot pointed at the family we just dropped,
  // pick a remaining entry (if any) as the new primary, or clear.
  if (loadedFamilyName_ == familyName) {
    if (!loaded_.empty()) {
      loadedFamilyName_ = loaded_.back().familyName;
      loadedPointSize_ = loaded_.back().size;
    } else {
      loadedFamilyName_.clear();
      loadedPointSize_ = 0;
    }
  }
}

void SdCardFontManager::unloadAllExcept(GfxRenderer& renderer, const std::string& keepFamilyName) {
  // Collect first (names are stable), then unload one-by-one. Safe even if keep==""
  // (drops everything via per-family remove, without touching clearSdCardFonts).
  std::vector<std::string> toDrop;
  for (const auto& lf : loaded_) {
    if (lf.familyName != keepFamilyName) {
      toDrop.push_back(lf.familyName);
    }
  }
  for (const auto& n : toDrop) {
    unloadFamily(renderer, n);
  }
}

int SdCardFontManager::getFontId(const std::string& familyName) const {
  // Name-based scan over the loaded vector (supports 0, 1 or 2 families).
  // Returns the ID for the requested family whether it was loaded as the
  // "reader" or as the independent "ui" font.
  for (const auto& lf : loaded_) {
    if (lf.familyName == familyName) {
      return lf.fontId;
    }
  }
  return 0;
}
