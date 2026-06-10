#include <gtest/gtest.h>
#include <cstdint>
#include "CjkLayout.h"

TEST(CjkLeadingPunctuation, RecognizesAllTwelvePunctuationMarks) {
  EXPECT_TRUE(isCJKLeadingPunctuation(0x3002));  // 。
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF0C));  // ，
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF01));  // ！
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF1F));  // ？
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF1B));  // ；
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF1A));  // ：
  EXPECT_TRUE(isCJKLeadingPunctuation(0x3001));  // 、
  EXPECT_TRUE(isCJKLeadingPunctuation(0xFF09));  // ）
  EXPECT_TRUE(isCJKLeadingPunctuation(0x301B));  // 】
  EXPECT_TRUE(isCJKLeadingPunctuation(0x300B));  // 》
  EXPECT_TRUE(isCJKLeadingPunctuation(0x201D));  // "
  EXPECT_TRUE(isCJKLeadingPunctuation(0x2019));  // '
}

TEST(CjkLeadingPunctuation, RejectsCjkIdeographs) {
  EXPECT_FALSE(isCJKLeadingPunctuation(0x4E00));  // 一
  EXPECT_FALSE(isCJKLeadingPunctuation(0x6211));  // 我
  EXPECT_FALSE(isCJKLeadingPunctuation(0x9FFF));  // Last BMP CJK
}

TEST(CjkLeadingPunctuation, RejectsLatinAndOther) {
  EXPECT_FALSE(isCJKLeadingPunctuation(0x0041));  // 'A'
  EXPECT_FALSE(isCJKLeadingPunctuation(0x0020));  // ' '
  EXPECT_FALSE(isCJKLeadingPunctuation(0x002C));  // ',' Latin comma
  EXPECT_FALSE(isCJKLeadingPunctuation(0x0000));  // NUL
}

#include "../../lib/GfxRenderer/ViewableMargins.h"

TEST(X3ViewportBoundaries, SelectsX4NumbersForClassic800x480) {
  using namespace viewable_margins;
  int t, r, b, l;

  computeOrientedViewableTRBL(800, 480, Portrait, &t, &r, &b, &l);
  EXPECT_EQ(t, X4_MARGIN_TOP);
  EXPECT_EQ(r, X4_MARGIN_RIGHT);
  EXPECT_EQ(b, X4_MARGIN_BOTTOM);
  EXPECT_EQ(l, X4_MARGIN_LEFT);

  // Landscape CW permutes
  computeOrientedViewableTRBL(800, 480, LandscapeClockwise, &t, &r, &b, &l);
  EXPECT_EQ(t, X4_MARGIN_LEFT);
  EXPECT_EQ(r, X4_MARGIN_TOP);
  EXPECT_EQ(b, X4_MARGIN_RIGHT);
  EXPECT_EQ(l, X4_MARGIN_BOTTOM);
}

TEST(X3ViewportBoundaries, SelectsX3NumbersFor792x528AndDerivesSensibleViewport) {
  using namespace viewable_margins;
  int t, r, b, l;

  // Portrait on X3: logical screenW = panelH = 528 (see GfxRenderer getScreenWidth)
  computeOrientedViewableTRBL(792, 528, Portrait, &t, &r, &b, &l);
  EXPECT_EQ(t, X3_MARGIN_TOP);   // 8
  EXPECT_EQ(r, X3_MARGIN_RIGHT); // 4
  EXPECT_EQ(b, X3_MARGIN_BOTTOM);
  EXPECT_EQ(l, X3_MARGIN_LEFT);

  const int logicalScreenW = 528; // panelH when Portrait
  const int viewportW = logicalScreenW - l - r;
  EXPECT_EQ(viewportW, 528 - 4 - 4); // 520 — sensible, smaller/safer than X4 equivalent
  EXPECT_GT(viewportW, 500);         // still usable

  // Landscape CCW on X3: logical screenW = panelW = 792
  computeOrientedViewableTRBL(792, 528, LandscapeCounterClockwise, &t, &r, &b, &l);
  EXPECT_EQ(t, X3_MARGIN_RIGHT);
  EXPECT_EQ(r, X3_MARGIN_BOTTOM);
  EXPECT_EQ(b, X3_MARGIN_LEFT);
  EXPECT_EQ(l, X3_MARGIN_TOP);

  const int logicalScreenW2 = 792;
  const int viewportW2 = logicalScreenW2 - l - r;
  EXPECT_EQ(viewportW2, 792 - 8 - 4);
}

TEST(X3ViewportBoundaries, X3DetectionWorksOnEitherDimension) {
  using namespace viewable_margins;
  int t, r, b, l;
  // Height==792 (rare but possible after rotation) must also trigger X3
  computeOrientedViewableTRBL(528, 792, Portrait, &t, &r, &b, &l);
  EXPECT_EQ(r, X3_MARGIN_RIGHT);
}
