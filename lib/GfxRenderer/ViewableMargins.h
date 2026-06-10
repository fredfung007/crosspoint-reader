// lib/GfxRenderer/ViewableMargins.h
#pragma once
#include <cstdint>

namespace viewable_margins {

// Orientation values kept in sync with GfxRenderer::Orientation (numeric values identical).
enum Orientation {
  Portrait = 0,
  LandscapeClockwise,
  PortraitInverted,
  LandscapeCounterClockwise
};

// X4 (800x480) margins — current production values (GfxRenderer.h:70-73)
static constexpr int X4_MARGIN_TOP = 9;
static constexpr int X4_MARGIN_RIGHT = 3;
static constexpr int X4_MARGIN_BOTTOM = 3;
static constexpr int X4_MARGIN_LEFT = 3;

// X3 (792x528) margins — chosen conservatively for CJK overflow prevention
// (slightly more side margin than X4's 3px to give rounding headroom on the
// denser pixel runs typical of downloadable CJK SdCardFont data).
// Justification: EInkDisplay.h:31-34 (X3_DISPLAY_*), HalDisplay.cpp:15-17,
// GfxRenderer.cpp:84-86 (runtime panel capture), GfxRenderer.cpp:1375 (no X3 branch today).
static constexpr int X3_MARGIN_TOP = 8;
static constexpr int X3_MARGIN_RIGHT = 4;
static constexpr int X3_MARGIN_BOTTOM = 4;
static constexpr int X3_MARGIN_LEFT = 4;

// Pure, dependency-free, directly testable from desktop gtest.
// Detects X3 by the unique panel dimension (792 in either orientation).
// Returns values via out-params for C compatibility with existing call site.
inline void computeOrientedViewableTRBL(uint16_t panelW, uint16_t panelH,
                                        Orientation o,
                                        int* outTop, int* outRight,
                                        int* outBottom, int* outLeft) {
  const bool isX3 = (panelW == 792 || panelH == 792);  // unique to X3_DISPLAY
  const int t = isX3 ? X3_MARGIN_TOP : X4_MARGIN_TOP;
  const int r = isX3 ? X3_MARGIN_RIGHT : X4_MARGIN_RIGHT;
  const int b = isX3 ? X3_MARGIN_BOTTOM : X4_MARGIN_BOTTOM;
  const int l = isX3 ? X3_MARGIN_LEFT : X4_MARGIN_LEFT;

  switch (o) {
    case Portrait:
      *outTop = t; *outRight = r; *outBottom = b; *outLeft = l; break;
    case LandscapeClockwise:
      *outTop = l; *outRight = t; *outBottom = r; *outLeft = b; break;
    case PortraitInverted:
      *outTop = b; *outRight = l; *outBottom = t; *outLeft = r; break;
    case LandscapeCounterClockwise:
      *outTop = r; *outRight = b; *outBottom = l; *outLeft = t; break;
  }
}

} // namespace viewable_margins
