# CJK System-UI Font Setting — Design Spec

**Date**: 2026-06-04
**Status**: Draft
**Related**: PR #2273 (CJK support), plan at `docs/superpowers/plans/2026-06-04-cjk-support.md`

## Goal

Make the system UI (menus, status bar, dialogs, settings) render Chinese (and other CJK) characters correctly by allowing the user to select an SD-card font for the UI, independent of the reader's font.

## Problem

- The i18n system has Chinese strings (358 keys in `chinese.yaml`).
- The system UI renders with built-in fonts (Noto Serif/Sans/OpenDyslexic/Ubuntu) — all Latin-only.
- Built-in fonts cannot store CJK glyphs (would need >10MB; 16MB flash can't fit a 4-style CJK font set).
- The CJK reader works via SD-card `.cpfont` files in `/.fonts/NotoSansCJK/`. The system UI does NOT use these.

## Design

### New setting: `uiFontFamilyName`

Add a new field to `CrossPointSettings`:

```cpp
char uiFontFamilyName[32] = "";  // SD card font family for system UI; "" = use built-in
```

Stored in JSON via the existing `CrossPointSettings::loadFromJson()` / `saveToJson()` infrastructure.

### Font resolution function: `getUiFontId(int sizeEnum)`

Add a new function:

```cpp
int CrossPointSettings::getUiFontId(int sizeEnum) const {
  if (uiFontFamilyName[0] != '\0' && sdFontIdResolver) {
    int id = sdFontIdResolver(sdFontResolverCtx, uiFontFamilyName, (uint8_t)sizeEnum);
    if (id != 0) return id;
  }
  // Fallback to built-in UI font
  switch (sizeEnum) {
    case 8:  return SMALL_FONT_ID;
    case 10: return UI_10_FONT_ID;
    case 12: return UI_12_FONT_ID;
    default: return UI_12_FONT_ID;
  }
}
```

`sizeEnum` matches the existing UI macro sizes: 8 (small), 10 (regular), 12 (large).

### Replace compile-time font ID macros with runtime calls

The existing macros in `src/fontIds.h`:

```cpp
#define SMALL_FONT_ID 1635686837
#define UI_10_FONT_ID 1234567890
#define UI_12_FONT_ID 9876543210
```

Need to become **inline functions** (preserving the macro name as a function):

```cpp
inline int SMALL_FONT_ID() { return CrossPointSettings::getInstance().getUiFontId(8); }
inline int UI_10_FONT_ID()  { return CrossPointSettings::getInstance().getUiFontId(10); }
inline int UI_12_FONT_ID()  { return CrossPointSettings::getInstance().getUiFontId(12); }
```

All 341 call sites change from `UI_12_FONT_ID` to `UI_12_FONT_ID()` (function call). Mechanical find-replace.

### Size-resolution caveat

The SD-card font system only loads ONE size at a time. The user has installed `NotoSansCJK_14.cpfont`, `_16.cpfont`, `_18.cpfont`. When the UI requests size 8, 10, or 12, the `SdCardFontManager` returns the closest loaded size (likely 14). All UI text would be 14pt.

The user can install more sizes (8, 10, 12) if they want the proper size hierarchy. The font converter supports `--sizes 8,10,12,14,16,18` to generate all sizes from a single TTF.

**Acceptable trade-off**: UI text at 14pt is bigger than the existing 8/10/12pt hierarchy but is readable. Layout in some screens may need scrolling, but the existing `metrics::listRowHeight` etc. are tuned to 10pt — at 14pt, lines may overlap. **Risk: minor layout regression. Mitigation: render text is centered vertically in list rows; overlap is unlikely for single-line labels.**

### Files to modify

| File | Change |
|---|---|
| `src/CrossPointSettings.h` | Add `uiFontFamilyName[32]` field; declare `getUiFontId(int)` |
| `src/CrossPointSettings.cpp` | Initialize `uiFontFamilyName` in constructor; load/save in JSON; implement `getUiFontId()` |
| `src/fontIds.h` | Convert `SMALL_FONT_ID`, `UI_10_FONT_ID`, `UI_12_FONT_ID` from `#define` to `inline` function returning `getUiFontId(N)` |
| All 33 files with 341 call sites | Mechanical `UI_12_FONT_ID` → `UI_12_FONT_ID()` change |
| `src/activities/settings/FontSelectionActivity.cpp` (or new activity) | Add UI for picking `uiFontFamilyName` |
| `src/UITheme.cpp` (if needed) | Notify font system of change when `uiFontFamilyName` updates |

### Settings UI

Add a new settings activity (or extend `FontSelectionActivity`) to let the user pick the UI font family. The picker lists all SD-card font families (same source as the existing reader font picker). Selecting a family sets `SETTINGS.uiFontFamilyName`.

### Data flow on boot

1. `SdCardFontSystem::begin()` runs as today, discovering families from `/.fonts/` and `/fonts/`
2. `UITheme` initializes with the built-in font IDs (as today)
3. When `UI_12_FONT_ID()` is called for the first time, it queries `SETTINGS.getUiFontId(12)` which:
   - If `uiFontFamilyName` is set: asks the SD-card font system for the family at the closest available size
   - Else: returns the built-in `UI_12_FONT_ID` (current behavior)
4. On settings change (user picks a new UI font), the `UITheme` may need to invalidate any cached font IDs

### Error handling

- If `uiFontFamilyName` is set but the family is not found on the SD card, fall back to built-in (same as reader)
- If the SD card is removed mid-session, the next `getUiFontId()` call returns the built-in (the resolver returns 0 when family not found)
- No error logging needed (silent fallback matches existing reader behavior)

## Out of scope

- Multi-size SD-card font loading (architectural change, ~100KB heap cost)
- A separate `uiFontFamily` built-in enum (user just picks "default" via the existing `fontFamily`)
- A UI preview of the selected font
- Font fallback chains (e.g., "use CJK font for CJK chars, Latin font for Latin chars") — current architecture uses ONE font per call

## Test plan

- [ ] Compile `pio run` and `pio run -e gh_release` cleanly
- [ ] `pio check` returns no defects
- [ ] Set `uiFontFamilyName = ""` (default) → system UI uses built-in font (unchanged behavior)
- [ ] Set `uiFontFamilyName = "NotoSansCJK"` → system UI uses CJK SD-card font, Chinese strings render
- [ ] Set `uiFontFamilyName = "DoesNotExist"` → falls back to built-in (no crash)
- [ ] On-device: open Settings → Font → pick "NotoSansCJK" for UI → menus show Chinese
- [ ] On-device: open a CJK book → both system UI and reader show CJK
- [ ] On-device: change UI font back to default → system UI reverts to built-in

## Estimated size

- `CrossPointSettings.{h,cpp}`: ~30 lines
- `fontIds.h`: 3 lines (convert macros to inline functions)
- 341 call-site changes: mechanical, ~10-15 minutes of work
- Settings UI: ~100 lines (new activity or extension)
- **Total: ~150 lines net** (the call-site changes don't add lines, they just add `()`)

## Risks

- **Layout regression**: UI text at 14pt is larger than the existing 8/10/12pt. Some screens may need layout adjustments. Test on device.
- **Performance**: 341 inline function calls per frame. Each call does a string comparison + resolver lookup. ~1-10μs per call. For 20 list items × 30 fps = 600 calls/sec, total <10ms/sec. Negligible.
- **JSON compatibility**: adding a new field to the settings JSON is backward-compatible (older firmware ignores unknown fields).
