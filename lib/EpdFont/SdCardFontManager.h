#pragma once

#include <cstdint>
#include <string>
#include <vector>

class GfxRenderer;
class SdCardFont;
struct SdCardFontFamilyInfo;

class SdCardFontManager {
 public:
  SdCardFontManager() = default;
  ~SdCardFontManager();
  SdCardFontManager(const SdCardFontManager&) = delete;
  SdCardFontManager& operator=(const SdCardFontManager&) = delete;

  // Load the font file matching fontSizeEnum (SMALL=0 .. EXTRA_LARGE=3) by
  // ordinal position in the family's sorted size list. Only one .cpfont file
  // per family is loaded; other sizes remain on disk. Supports up to two
  // concurrent families (reader via ensureLoaded + independent UI via
  // ensureUiFontLoaded) with no unconditional unloadAll. Same family+size
  // requested twice is a cheap no-op. Same family different size unloads only
  // that family's prior entry before loading the new size.
  // Returns true on success.
  bool loadFamily(const SdCardFontFamilyInfo& family, GfxRenderer& renderer, uint8_t fontSizeEnum);

  // Unload everything, unregister from renderer.
  void unloadAll(GfxRenderer& renderer);

  // Unload only entries matching the given family name (used for same-family
  // different-size reloads, and for dropping the independent UI family while
  // leaving the reader family resident).
  void unloadFamily(GfxRenderer& renderer, const std::string& familyName);

  // Unload every loaded family *except* keepFamilyName (if keep is empty, unloads all).
  // Used by ensureUi when uiFontFamilyName is cleared: drop any non-reader SD font
  // without nuking a still-wanted reader family. Does *not* call clearSdCardFonts.
  void unloadAllExcept(GfxRenderer& renderer, const std::string& keepFamilyName);

  // Note the primary (reader) family state. Only the reader ensure path in
  // SdCardFontSystem calls these; independent UI loads leave the primary
  // pointing at the reader family so that ensureLoaded's match/size checks work
  // even when a second UI family is resident in the vector.
  void noteReaderLoad(const std::string& name, uint8_t pt) {
    loadedFamilyName_ = name;
    loadedPointSize_ = pt;
  }
  void noteReaderUnload() {
    loadedFamilyName_.clear();
    loadedPointSize_ = 0;
  }

  // Look up the font ID for a loaded family by name. Supports the reader
  // family, the independent UI family, or both (when names differ). Returns 0
  // if that family is not currently loaded (or never was).
  int getFontId(const std::string& familyName) const;

  // Get name of currently loaded family (empty if none).
  const std::string& currentFamilyName() const { return loadedFamilyName_; };

  // Point size that was actually loaded (closest match to targetPtSize).
  // 0 if nothing loaded.
  uint8_t currentPointSize() const { return loadedPointSize_; };

 private:
  struct LoadedFont {
    SdCardFont* font;  // heap-allocated, owned
    int fontId;
    uint8_t size;
    std::string familyName;  // for multi-family (reader + ui) support; enables name-based getFontId scan
  };
  static int computeFontId(uint32_t contentHash, const char* familyName, uint8_t pointSize);

  std::string loadedFamilyName_;
  uint8_t loadedPointSize_ = 0;
  std::vector<LoadedFont> loaded_;
};
