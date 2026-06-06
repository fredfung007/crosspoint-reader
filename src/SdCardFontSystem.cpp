#include "SdCardFontSystem.h"

#include <GfxRenderer.h>
#include <Logging.h>

#include "CrossPointSettings.h"

static uint8_t fontSizeEnumFromSettings() {
  uint8_t e = SETTINGS.fontSize;
  if (e >= CrossPointSettings::FONT_SIZE_COUNT) e = 1;  // default to MEDIUM
  return e;
}

void SdCardFontSystem::begin(GfxRenderer& renderer) {
  registry_.discover();

  // Register this system as the SD font ID resolver in settings.
  // Uses a static trampoline since CrossPointSettings stores a plain function pointer.
  SETTINGS.sdFontIdResolver = [](void* ctx, const char* familyName, uint8_t fontSizeEnum) -> int {
    return static_cast<SdCardFontSystem*>(ctx)->resolveFontId(familyName, fontSizeEnum);
  };
  SETTINGS.sdFontResolverCtx = this;

  // If user has a saved SD font selection, load it (reader path — notes primary)
  if (SETTINGS.sdFontFamilyName[0] != '\0') {
    const auto* family = registry_.findFamily(SETTINGS.sdFontFamilyName);
    if (family) {
      uint8_t sizeEnum = fontSizeEnumFromSettings();
      auto sizes = family->availableSizes();
      uint8_t idx = sizeEnum;
      if (idx >= sizes.size()) idx = sizes.size() ? sizes.size() - 1 : 0;
      uint8_t pt = sizes.empty() ? 0 : sizes[idx];
      if (manager_.loadFamily(*family, renderer, sizeEnum)) {
        LOG_DBG("SDFS", "Loaded SD card font family: %s", SETTINGS.sdFontFamilyName);
        manager_.noteReaderLoad(SETTINGS.sdFontFamilyName, pt);
      } else {
        LOG_ERR("SDFS", "Failed to load SD font family: %s (clearing)", SETTINGS.sdFontFamilyName);
        SETTINGS.sdFontFamilyName[0] = '\0';
        manager_.noteReaderUnload();
      }
    } else {
      LOG_DBG("SDFS", "SD font family not found on card: %s (clearing)", SETTINGS.sdFontFamilyName);
      SETTINGS.sdFontFamilyName[0] = '\0';
      manager_.noteReaderUnload();
    }
  }

  // Independent UI font (may be same as or different from reader family).
  // Loaded additively; loadFamily early-returns if exact name+size already present.
  if (SETTINGS.uiFontFamilyName[0] != '\0') {
    const auto* family = registry_.findFamily(SETTINGS.uiFontFamilyName);
    if (family) {
      if (manager_.loadFamily(*family, renderer, fontSizeEnumFromSettings())) {
        LOG_DBG("SDFS", "Loaded SD UI font family: %s", SETTINGS.uiFontFamilyName);
      } else {
        LOG_ERR("SDFS", "Failed to load SD UI font family: %s (clearing)", SETTINGS.uiFontFamilyName);
        SETTINGS.uiFontFamilyName[0] = '\0';
      }
    } else {
      LOG_DBG("SDFS", "SD UI font family not found on card: %s (clearing)", SETTINGS.uiFontFamilyName);
      SETTINGS.uiFontFamilyName[0] = '\0';
    }
  }

  LOG_DBG("SDFS", "SD font system ready (%d families discovered)", registry_.getFamilyCount());
}

void SdCardFontSystem::ensureLoaded(GfxRenderer& renderer) {
  // If the web server (or another task) installed/deleted fonts, re-discover.
  // Track whether we just re-discovered so we can force a reload below even
  // when the wanted family/size still maps to the same point size — the file
  // contents on disk may have changed (e.g. user re-uploaded a new build).
  const bool registryWasDirty = registryDirty_.exchange(false, std::memory_order_acquire);
  if (registryWasDirty) {
    LOG_DBG("SDFS", "Registry dirty — re-discovering fonts");
    registry_.discover();
  }

  const char* wantedFamily = SETTINGS.sdFontFamilyName;
  const std::string& currentFamily = manager_.currentFamilyName();
  const uint8_t sizeEnum = fontSizeEnumFromSettings();

  if (wantedFamily[0] == '\0') {
    if (!currentFamily.empty()) {
      manager_.unloadAll(renderer);
      manager_.noteReaderUnload();
    }
    // Reconcile independent UI font even when reader has no SD font.
    ensureUiFontLoaded(renderer);
    return;
  }

  // Always resolve the on-disk family + target point size for the reader
  // decision (hoisted so wantedPt is available for noteReaderLoad on all paths).
  const auto* family = registry_.findFamily(wantedFamily);
  if (!family) {
    LOG_DBG("SDFS", "SD font family not found: %s (clearing)", wantedFamily);
    if (!currentFamily.empty()) {
      manager_.unloadAll(renderer);
      manager_.noteReaderUnload();
    }
    SETTINGS.sdFontFamilyName[0] = '\0';
    manager_.noteReaderUnload();
    ensureUiFontLoaded(renderer);
    return;
  }

  auto sizes = family->availableSizes();
  uint8_t idx = sizeEnum;
  if (idx >= sizes.size()) idx = sizes.size() ? sizes.size() - 1 : 0;
  uint8_t wantedPt = sizes.empty() ? 0 : sizes[idx];

  // Reload if family changed OR if the user-selected size maps to a
  // different file than what's currently loaded OR if the registry was
  // just rediscovered (file may have been replaced on disk).
  bool familyMatches = (currentFamily == wantedFamily);
  if (familyMatches) {
    if (!registryWasDirty && wantedPt == manager_.currentPointSize()) return;
    LOG_DBG("SDFS", "Reloading %s: size %u -> %u (enum %u)%s", wantedFamily, manager_.currentPointSize(), wantedPt,
            sizeEnum, registryWasDirty ? " [registry dirty]" : "");
  }

  if (!currentFamily.empty()) {
    manager_.unloadAll(renderer);
    manager_.noteReaderUnload();
  }

  if (manager_.loadFamily(*family, renderer, sizeEnum)) {
    LOG_DBG("SDFS", "Loaded SD font family: %s", wantedFamily);
    manager_.noteReaderLoad(wantedFamily, wantedPt);
  } else {
    LOG_ERR("SDFS", "Failed to load SD font family: %s (clearing)", wantedFamily);
    SETTINGS.sdFontFamilyName[0] = '\0';
    manager_.noteReaderUnload();
  }

  // After any reader reconciliation, also ensure the independent UI font is in
  // the desired state (cheap: loadFamily early-outs on exact name+size match;
  // unloadAllExcept only touches non-reader entries).
  ensureUiFontLoaded(renderer);
}

int SdCardFontSystem::resolveFontId(const char* familyName, uint8_t /*fontSizeEnum*/) const {
  // Manager may have 0, 1 or 2 families loaded (reader + independent ui).
  // getFontId now does a name-based scan over the vector and will find the
  // entry regardless of whether it was loaded via ensureLoaded (reader) or
  // ensureUiFontLoaded. The sizeEnum is implicit (the one corresponding to
  // the reader's fontSize choice for that family).
  // ensureLoaded/ensureUi must have been called for the desired family before resolve.
  return manager_.getFontId(familyName);
}

void SdCardFontSystem::ensureUiFontLoaded(GfxRenderer& renderer) {
  // Re-discover if web upload/delete marked the registry dirty (symmetric with ensureLoaded).
  // The atomic exchange makes a second call (e.g. from ensureLoaded tail) a no-op.
  refreshIfDirty();

  const char* wanted = SETTINGS.uiFontFamilyName;
  if (wanted[0] == '\0') {
    // Drop any SD font that is *not* the current reader family. If reader also
    // has no SD family (keep==""), this unloads everything.
    std::string keep = SETTINGS.sdFontFamilyName;
    manager_.unloadAllExcept(renderer, keep);
    return;
  }

  const auto* family = registry_.findFamily(wanted);
  if (!family) {
    LOG_DBG("SDFS", "UI font family not found on card: %s (clearing)", wanted);
    SETTINGS.uiFontFamilyName[0] = '\0';
    // Make sure any stale ui entry is gone (keep only the reader if any).
    std::string keep = SETTINGS.sdFontFamilyName;
    manager_.unloadAllExcept(renderer, keep);
    return;
  }

  // Reuse the reader's size enum choice for the UI family (simple, consistent;
  // the family's available sizes will clamp). This is the size the UI will get
  // for this family (e.g. 14pt if enum=1 and that's the closest the family has).
  uint8_t sizeEnum = fontSizeEnumFromSettings();
  if (manager_.loadFamily(*family, renderer, sizeEnum)) {
    LOG_DBG("SDFS", "Loaded SD UI font family: %s", wanted);
  } else {
    LOG_ERR("SDFS", "Failed to load SD UI font family: %s (clearing)", wanted);
    SETTINGS.uiFontFamilyName[0] = '\0';
  }
}
