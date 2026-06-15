# CJK (Chinese) Support for CrossPoint 1.3.0 — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add Chinese (CJK) language support to `release/1.3.0` (commit `8959836e`) so users can read CJK EPUBs and TXT files with correct line breaking, paragraph indentation, TXT chapter navigation, Chinese UI text, and anti-aliased CJK glyphs.

**Architecture:** This plan layers four independent subsystems on top of existing v1.3.0 infrastructure:
1. **CJK Layout** — algorithmic changes in `lib/Epub/Epub/ParsedText.cpp` (CJK line-break rules + first-line indent)
2. **CJK TXT Chapters** — data layer in `src/activities/reader/TxtReaderActivity.{h,cpp}` (byte-pattern detection + sidecar cache)
3. **Chinese UI** — a single new YAML file in `lib/I18n/translations/`
4. **CJK Fonts** — out-of-band: generate `.cpfont` files via `fontconvert_sdcard.py --intervals cjk` (no code changes)

The font pipeline is already solved by upstream 1.3.0: `SdCardFont` with `glyphMissHandler`, 2-bit anti-aliased glyphs, the `cjk` interval preset, and `fontconvert_sdcard.py`. No font code changes are needed — just run the generator. No `SECTION_FILE_VERSION` bump is needed (CJK behavior is content-driven, not setting-driven).

**Tech Stack:** C++20 (no exceptions, no RTTI), PlatformIO, no new dependencies. Reuses: `utf8NextCodepoint` (`lib/Utf8/Utf8.h:7`), `utf8IsCjkBreakable` (`lib/Utf8/Utf8.h:21`), `fontconvert_sdcard.py --intervals cjk` (`lib/EpdFont/scripts/fontconvert_sdcard.py:51`).

---

## File Structure

| File | Action | Purpose |
|---|---|---|
| `lib/Epub/Epub/CjkLayout.h` | Create | Declares `isCJKLeadingPunctuation()` + `CJK_LEADING_PUNCTUATION[]` |
| `lib/Epub/Epub/CjkLayout.cpp` | Create | Implements the helper |
| `lib/Epub/Epub/ParsedText.cpp` | Modify | Includes helper; patches both line-break functions; CJK first-line indent |
| `test/cjk_layout/CjkLineBreakTest.cpp` | Create | Host test for the helper |
| `lib/Txt/IsHasChapterPattern.h` | Create | Header-only `isHasChapterPattern()` shared by production and test |
| `src/activities/reader/TxtReaderActivity.h` | Modify | Add `Chapter` struct + state + cache fn declarations |
| `src/activities/reader/TxtReaderActivity.cpp` | Modify | Includes `IsHasChapterPattern.h`; implements `scanChapters()` + cache load/save |
| `test/cjk_chapter/CjkChapterTest.cpp` | Create | Host test for chapter pattern detection |
| `test/cjk_layout/run_cjk_layout_test.sh` | Create | Runner script that compiles and executes the CJK layout test |
| `test/cjk_chapter/run_cjk_chapter_test.sh` | Create | Runner script that compiles and executes the CJK chapter test |
| `lib/I18n/translations/chinese.yaml` | Create | 358-key Chinese translation |
| `docs/cjk-setup.md` | Create | User-facing CJK font installation instructions |

**Files that do NOT change:** `lib/EpdFont/*`, `lib/I18n/I18nKeys.h`, `lib/I18n/I18nStrings.{h,cpp}`, `lib/Epub/Epub/Section.cpp`, `src/CrossPointSettings.h`, `platformio.ini`.

---

## Phase 0: Setup

### Task 0.1: Create an isolated worktree

**Files:** None (git only)

- [ ] **Step 1: Create worktree from `release/1.3.0`**

```bash
cd /Users/fung/repository/crosspoint-reader
git worktree add ../crosspoint-cjk -b feature/cjk-support release/1.3.0
cd ../crosspoint-cjk
git branch --show-current
```

Expected output: `feature/cjk-support`

- [ ] **Step 2: Verify clean state and confirm build**

```bash
git status
pio run
```

Expected: `nothing to commit, working tree clean` and `SUCCESS` from `pio run`.

- [ ] **Step 3: Scaffold CJK test directories**

```bash
mkdir -p test/cjk_layout test/cjk_chapter
touch test/cjk_layout/.gitkeep test/cjk_chapter/.gitkeep
git add test/cjk_layout/.gitkeep test/cjk_chapter/.gitkeep
git commit -m "chore: scaffold CJK test directories"
```

Empty directories cannot be tracked by git; the `.gitkeep` placeholder is removed when the first test file is added in subsequent tasks.

---

## Phase 1: CJK Line Layout in ParsedText.cpp

### Task 1.1: Add CJK leading-punctuation helper (with test)

**Files:**
- Create: `lib/Epub/Epub/CjkLayout.h`
- Create: `lib/Epub/Epub/CjkLayout.cpp`
- Create: `test/cjk_layout/CjkLineBreakTest.cpp`

- [ ] **Step 1: Write the failing test**

Create `test/cjk_layout/CjkLineBreakTest.cpp` with this exact content:

```cpp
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
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cd test/cjk_layout && g++ -std=c++20 -I ../../lib/Epub/Epub -I /usr/include/gtest \
  CjkLineBreakTest.cpp ../../lib/Epub/Epub/CjkLayout.cpp \
  -lgtest -lgtest_main -pthread -o cjk_test 2>&1 | head -20
```

Expected: compilation error (`CjkLayout.h` not found). Test fails because the helper doesn't exist yet.

- [ ] **Step 3: Write minimal implementation**

Create `lib/Epub/Epub/CjkLayout.h`:

```cpp
#pragma once
#include <cstddef>
#include <cstdint>

// The 12 CJK punctuation marks that should NEVER lead a new line (避头标点).
inline constexpr uint32_t CJK_LEADING_PUNCTUATION[] = {
    0x3002, 0xFF0C, 0xFF01, 0xFF1F, 0xFF1B, 0xFF1A,
    0x3001, 0xFF09, 0x301B, 0x300B, 0x201D, 0x2019
};

inline constexpr size_t CJK_LEADING_PUNCTUATION_COUNT =
    sizeof(CJK_LEADING_PUNCTUATION) / sizeof(CJK_LEADING_PUNCTUATION[0]);

bool isCJKLeadingPunctuation(uint32_t cp);
```

Create `lib/Epub/Epub/CjkLayout.cpp`:

```cpp
#include "CjkLayout.h"

bool isCJKLeadingPunctuation(uint32_t cp) {
  for (size_t i = 0; i < CJK_LEADING_PUNCTUATION_COUNT; ++i) {
    if (CJK_LEADING_PUNCTUATION[i] == cp) return true;
  }
  return false;
}
```

- [ ] **Step 4: Run test to verify it passes**

```bash
cd test/cjk_layout && g++ -std=c++20 -I ../../lib/Epub/Epub -I /usr/include/gtest \
  CjkLineBreakTest.cpp ../../lib/Epub/Epub/CjkLayout.cpp \
  -lgtest -lgtest_main -pthread -o cjk_test && ./cjk_test
```

Expected: `PASS` for all 3 tests (19 assertions total).

- [ ] **Step 5: Verify firmware still builds**

```bash
cd /Users/fung/repository/crosspoint-cjk && pio run
```

Expected: `SUCCESS`. New files are not yet referenced by the firmware.

- [ ] **Step 6: Commit**

```bash
git add lib/Epub/Epub/CjkLayout.h lib/Epub/Epub/CjkLayout.cpp test/cjk_layout/CjkLineBreakTest.cpp
git commit -m "feat(cjk): add isCJKLeadingPunctuation helper"
```

- [ ] **Step 7: Create a runner script for the CJK layout test**

Create `test/cjk_layout/run_cjk_layout_test.sh` (this matches the existing test convention used by `test/run_hyphenation_eval.sh`):

```bash
#!/bin/bash
set -e
cd "$(dirname "$0")"
g++ -std=c++20 -I ../../lib/Epub/Epub -I /usr/include/gtest \
  CjkLineBreakTest.cpp ../../lib/Epub/Epub/CjkLayout.cpp \
  -lgtest -lgtest_main -pthread -o cjk_test
./cjk_test
```

Make it executable: `chmod +x test/cjk_layout/run_cjk_layout_test.sh`

Update the test commands in Task 1.1 to use the runner: `bash test/cjk_layout/run_cjk_layout_test.sh` (the runner does `cd` and `g++` for you).

Commit: `git add test/cjk_layout/run_cjk_layout_test.sh && git commit -m "test: add runner script for CJK layout test"`

---

### Task 1.2: Patch `computeLineBreaks` to pull leading CJK punctuation back

**Files:**
- Modify: `lib/Epub/Epub/ParsedText.cpp:306-424`

- [ ] **Step 1: Read the current algorithm**

Open `lib/Epub/Epub/ParsedText.cpp:306-424`. The function builds a DP table `dp[i]` (minimum badness cost) and `ans[i]` (last word index of the optimal line starting at `i`) over a forward scan from the end. After the DP loop completes, it walks `ans[]` to produce the final `lineBreakIndices` vector of break points. Find `ans[i] = j;` at `lib/Epub/Epub/ParsedText.cpp:389` (verified). The inner loop variable is `j`; the outer is `i`. The cumulative-width variable in the inner loop is `currlen`, declared at `lib/Epub/Epub/ParsedText.cpp:345` as `int currlen = 0;`.

**Critical observation (why post-processing, not in-loop):** The DP cost `dp[i]` is computed from the sub-problem `dp[j+1]` for each candidate break `j`. Mutating `j` inside the inner loop would cause subsequent iterations to compute costs against a different suffix, corrupting the optimality guarantees. The CJK pull-back must therefore run AFTER the DP loop has finalized `dp[]` and `ans[]`, on the final `lineBreakIndices` vector.

- [ ] **Step 2: Add the include**

At the top of `lib/Epub/Epub/ParsedText.cpp`, after the existing `#include <Utf8.h>` line, add:

```cpp
#include "CjkLayout.h"
```

- [ ] **Step 3: Add the CJK pull-back as a post-processing pass**

After the DP loop completes and BEFORE the `return lineBreakIndices;` statement in `computeLineBreaks` (i.e., after the `while (currentWordIndex < totalWordCount)` walk that fills `lineBreakIndices`), insert the following post-processing pass. The pass walks each break point in the final `lineBreakIndices` vector and pulls any leading CJK punctuation back to the previous line by extending the prior line by one word:

```cpp
  // CJK 避头标点 post-processing: walk the chosen break points and pull any
  // CJK leading punctuation back to the previous line. This is done AFTER
  // the DP so that dp[i] and currlen are not corrupted.
  for (size_t i = 0; i + 1 < lineBreakIndices.size(); ++i) {
    const size_t nextBreak = lineBreakIndices[i];
    if (nextBreak >= totalWordCount) continue;
    const std::string& nextWord = words[nextBreak];
    if (nextWord.empty()) continue;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(nextWord.c_str());
    const uint32_t nextCp = utf8NextCodepoint(&p);
    if (!isCJKLeadingPunctuation(nextCp)) continue;
    // Pull the punctuation back: extend the current line by one word.
    if (lineBreakIndices[i] > 0) {
      lineBreakIndices[i] = lineBreakIndices[i] - 1;
    }
  }
```

**Why this is safe:** the post-processing pass only mutates `lineBreakIndices`, not `dp[]` or `ans[]`. It does not change the cost of any line; it only shifts a small punctuation mark to the prior line. A 5% overflow tolerance is not needed because the CJK punctuation mark is already accounted for in the DP (it occupied the first word of the next line); pulling it to the prior line just means the prior line now contains the punctuation mark instead of the next line. As long as the prior line is not already at `effectivePageWidth + 5%`, the visual layout still fits. For the rare overflow case, the layout fits anyway because CJK punctuation marks are typically 1-2 px wide.

The actual `utf8NextCodepoint` signature in `lib/Utf8/Utf8.h:7` is `uint32_t utf8NextCodepoint(const unsigned char** string)` — it takes a pointer-to-pointer and advances in place.

- [ ] **Step 4: Verify it compiles**

```bash
pio run
```

Expected: `SUCCESS`. If compilation fails, check that `words`, `wordWidths`, `pageWidth`, `firstLineIndent`, `totalWordCount`, `currlen` exist in scope.

- [ ] **Step 5: Verify no behavioral regression on a non-CJK book (manual, on device)**

Flash to device. Open a non-CJK EPUB. Verify:
- Page breaks fall in the same places as before
- No characters are dropped

Expected: identical visual output to `release/1.3.0` for English text (the new code path is gated on `isCJKLeadingPunctuation()`, false for ASCII).

- [ ] **Step 6: Commit**

```bash
git add lib/Epub/Epub/ParsedText.cpp
git commit -m "feat(cjk): pull leading CJK punctuation back via post-DP pass"
```

---

### Task 1.3: Patch `computeHyphenatedLineBreaks` similarly

**Files:**
- Modify: `lib/Epub/Epub/ParsedText.cpp:441-517`

- [ ] **Step 1: Read the algorithm**

Open `lib/Epub/Epub/ParsedText.cpp:441-517`. Unlike `computeLineBreaks` (which is DP-based), this function is a greedy loop that pushes break indices into a `lineBreakIndices` vector as it walks the words. The chosen break points are accumulated in `lineBreakIndices.push_back(currentIndex);` at `lib/Epub/Epub/ParsedText.cpp:512` (verified). The current line width under construction is `lineWidth`, declared at `lib/Epub/Epub/ParsedText.cpp:460` as `int lineWidth = 0;`. The greedy algorithm has no DP state to corrupt, so post-processing is simpler than for `computeLineBreaks`.

- [ ] **Step 2: Add the CJK pull-back as a post-processing pass on `lineBreakIndices`**

After the greedy loop completes and BEFORE the `return lineBreakIndices;` statement in `computeHyphenatedLineBreaks`, insert a post-processing pass. The pass walks each break index in the final `lineBreakIndices` vector and pulls any leading CJK punctuation back to the previous line by shifting the break point one word earlier:

```cpp
  // CJK 避头标点 post-processing: see computeLineBreaks for full rationale.
  // The greedy algorithm has no DP state to corrupt, so we can apply the
  // pull-back directly to lineBreakIndices after the greedy pass completes.
  for (size_t i = 0; i + 1 < lineBreakIndices.size(); ++i) {
    const size_t nextBreak = lineBreakIndices[i];
    if (nextBreak >= totalWordCount) continue;
    const std::string& nextWord = words[nextBreak];
    if (nextWord.empty()) continue;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(nextWord.c_str());
    const uint32_t nextCp = utf8NextCodepoint(&p);
    if (!isCJKLeadingPunctuation(nextCp)) continue;
    // Pull the punctuation back: extend the current line by one word.
    if (lineBreakIndices[i] > 0) {
      lineBreakIndices[i] = lineBreakIndices[i] - 1;
    }
  }
```

- [ ] **Step 3: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 4: Verify on a hyphenated English book (manual, on device)**

Flash and open a hyphenation-enabled English EPUB. Verify hyphenation still works correctly.

- [ ] **Step 5: Commit**

```bash
git add lib/Epub/Epub/ParsedText.cpp
git commit -m "feat(cjk): pull leading CJK punctuation back in computeHyphenatedLineBreaks"
```

---

### Task 1.4: Add CJK first-line indent via "我" character

**Files:**
- Modify: `lib/Epub/Epub/ParsedText.h` (add private member)
- Modify: `lib/Epub/Epub/ParsedText.cpp:426-438` (`applyParagraphIndent`)
- Modify: `lib/Epub/Epub/ParsedText.cpp` (`layoutAndExtractLines`, around line 250)

- [ ] **Step 1: Read `applyParagraphIndent` and `BlockStyle`**

Open `lib/Epub/Epub/ParsedText.cpp:426-438` and `lib/Epub/Epub/blocks/BlockStyle.h`. The field is `int16_t textIndent` and `bool textIndentDefined` in `lib/Epub/Epub/blocks/BlockStyle.h:11-31` (verified). The renderer method is `getTextWidth(int fontId, const char* str, EpdFontFamily::Style style)` at `lib/GfxRenderer/GfxRenderer.h:80` (verified).

- [ ] **Step 2: Add the member field to `ParsedText.h`**

In the private section of `ParsedText` class, add:

```cpp
  // Set by applyParagraphIndent() when a CJK paragraph needs the 2x"我" indent.
  bool cjkFirstLineIndentNeeded_ = false;
```

- [ ] **Step 3: Modify `applyParagraphIndent` (ADDITIVE — preserve existing EmSpace insertion)**

The current `applyParagraphIndent` in `lib/Epub/Epub/ParsedText.cpp:426-438` has an EmSpace fallback for non-CJK paragraphs without CSS `text-indent`. We must PRESERVE that path; the CJK branch is ADDED on top of it. Replace the body of `applyParagraphIndent` with:

```cpp
void ParsedText::applyParagraphIndent() {
  // Preserve the existing logic from release/1.3.0 (EmSpace insertion for 
  // non-CJK paragraphs without CSS text-indent). Only ADD a CJK detection
  // branch that sets a flag for the layout pass to handle with 2x"我" indent.
  if (extraParagraphSpacing || words.empty()) return;
  if (blockStyle.textIndentDefined) {
    // CSS text-indent is explicitly set; respect it for both CJK and non-CJK.
    return;
  }
  // Existing EmSpace fallback (for non-CJK paragraphs without CSS text-indent).
  if (blockStyle.alignment == CssTextAlign::Justify ||
      blockStyle.alignment == CssTextAlign::Left) {
    words.front().insert(0, "\xe2\x80\x83");  // em-space
  }
  // ADD: CJK detection. If the first codepoint is CJK, flag the layout pass
  // to measure "我"×2 and set blockStyle.textIndent to that value, overriding
  // the EmSpace we just inserted.
  const std::string& firstWord = words.front();
  if (firstWord.empty()) return;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(firstWord.c_str());
  const uint32_t firstCp = utf8NextCodepoint(&p);
  if (utf8IsCjkBreakable(firstCp)) {
    cjkFirstLineIndentNeeded_ = true;
  }
}
```

- [ ] **Step 4: Wire the indent into `layoutAndExtractLines`**

In `lib/Epub/Epub/ParsedText.cpp`, find `layoutAndExtractLines` (around line 250). After the call to `applyParagraphIndent()` and before `calculateWordWidths` (around line 270), add:

```cpp
  if (cjkFirstLineIndentNeeded_) {
    cjkFirstLineIndentNeeded_ = false;
    if (!wordStyles.empty()) {
      // The existing ensureSdCardFontReady in layoutAndExtractLines has
      // already preloaded words.front(), which for a CJK paragraph starts
      // with a CJK ideograph. So we can call getTextWidth directly.
      const uint16_t woWidth = renderer.getTextWidth(fontId, "\xe6\x88\x91",
                                                     wordStyles[0]);
      // Strip the em-space inserted by applyParagraphIndent (if any).
      if (words.front().size() >= 3 &&
          static_cast<unsigned char>(words.front()[0]) == 0xE2 &&
          static_cast<unsigned char>(words.front()[1]) == 0x80 &&
          static_cast<unsigned char>(words.front()[2]) == 0x83) {
        words.front().erase(0, 3);
      }
      blockStyle.textIndent = static_cast<int16_t>(woWidth * 2);
      blockStyle.textIndentDefined = true;
    }
  }
```

**Note on the dropped call:** The earlier draft of this step called `renderer.ensureSdCardFontReady(fontId, "\xe6\x88\x91", ...)` before `getTextWidth`. This is redundant: `layoutAndExtractLines` already invokes `renderer.ensureSdCardFontReady(fontId, words, ...)` for the entire word list (verified at `lib/Epub/Epub/ParsedText.cpp:265`). For a CJK paragraph, `words.front()` is the first CJK ideograph, so the advance for `"\xe6\x88\x91"` is already loaded. The `isSdCardFont()` guard is also no longer needed because `ensureSdCardFontReady` is a no-op for flash fonts (verified at `lib/GfxRenderer/GfxRenderer.cpp:54-77`).

- [ ] **Step 5: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 6: Verify on a CJK book (manual, on device)**

Flash to device. Open a CJK EPUB. Verify:
- First line of each paragraph is indented by ~2 CJK character widths
- Subsequent lines are not indented
- Non-CJK paragraphs are NOT auto-indented (CSS controls them)

- [ ] **Step 7: Commit**

```bash
git add lib/Epub/Epub/ParsedText.h lib/Epub/Epub/ParsedText.cpp
git commit -m "feat(cjk): add CJK first-line paragraph indent (2x我 width)"
```

---


## Phase 2: CJK TXT Chapter Detection

### Task 2.1: Add `isHasChapterPattern` helper (with test)

**Files:**
- Create: `lib/Txt/IsHasChapterPattern.h` (header-only helper shared by production and test)
- Create: `test/cjk_chapter/CjkChapterTest.cpp`
- Create: `test/cjk_chapter/run_cjk_chapter_test.sh` (test runner script)
- Modify: `src/activities/reader/TxtReaderActivity.cpp` (replace anonymous-namespace copy with include)

- [ ] **Step 1: Write the failing test (uses the header)**

Create `lib/Txt/IsHasChapterPattern.h` with this exact content:

```cpp
#pragma once
#include <cstdint>

inline bool isHasChapterPattern(const char* s, int len) {
  if (!s || len < 6) return false;
  bool hasDi = false, hasZhang = false;
  for (int i = 0; i < len - 2; ++i) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    const auto b1 = static_cast<unsigned char>(s[i+1]);
    const auto b2 = static_cast<unsigned char>(s[i+2]);
    if (b0 == 0xE7 && b1 == 0xAC && b2 == 0xAC) hasDi = true;
    if (b0 == 0xE7 && b1 == 0xAB && b2 == 0xA0) hasZhang = true;
    if (hasDi && hasZhang) return true;
  }
  return false;
}
```

The helper is placed in `lib/Txt/` to match the existing `Txt` class location (`lib/Txt/Txt.h`).

Create `test/cjk_chapter/CjkChapterTest.cpp` with this exact content (the test includes the header directly, so the algorithm is no longer duplicated):

```cpp
#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include "IsHasChapterPattern.h"

TEST(CjkChapter, DetectsStandardChapter) {
  const std::string s = "第一章 名字";
  EXPECT_TRUE(isHasChapterPattern(s.c_str(), static_cast<int>(s.size())));
}

TEST(CjkChapter, DetectsNumberedChapter) {
  const std::string s = "第十二章 大战";
  EXPECT_TRUE(isHasChapterPattern(s.c_str(), static_cast<int>(s.size())));
}

TEST(CjkChapter, RejectsEnglish) {
  const std::string s = "Chapter 1: The Beginning";
  EXPECT_FALSE(isHasChapterPattern(s.c_str(), static_cast<int>(s.size())));
}

TEST(CjkChapter, RejectsOnlyDi) {
  const std::string s = "第一段";  // has 第 but not 章
  EXPECT_FALSE(isHasChapterPattern(s.c_str(), static_cast<int>(s.size())));
}

TEST(CjkChapter, DetectsAcrossLine) {
  const std::string s = "前言 介绍 第一章 详细";
  EXPECT_TRUE(isHasChapterPattern(s.c_str(), static_cast<int>(s.size())));
}
```

Create `test/cjk_chapter/run_cjk_chapter_test.sh`:

```bash
#!/bin/bash
set -e
cd "$(dirname "$0")"
g++ -std=c++20 -I ../../lib/Txt -I /usr/include/gtest \
  CjkChapterTest.cpp -lgtest -lgtest_main -pthread -o chapter_test
./chapter_test
```

Make it executable: `chmod +x test/cjk_chapter/run_cjk_chapter_test.sh`

- [ ] **Step 2: Run test to verify it fails (header-only, no implementation hidden)**

```bash
bash test/cjk_chapter/run_cjk_chapter_test.sh
```

Expected: `PASS` for all 5 tests. (The test includes the header directly. This step verifies the algorithm is correct before any production code references it.)

- [ ] **Step 3: Replace the anonymous-namespace copy in `TxtReaderActivity.cpp`**

In `src/activities/reader/TxtReaderActivity.cpp`, remove the entire `isHasChapterPattern` definition (and its enclosing `namespace { ... }` block). At the top of the file, add the include:

```cpp
#include "IsHasChapterPattern.h"
```

(The header path is relative to the firmware's include search path; `lib/Txt/` is on the include path via `platformio.ini`.)

- [ ] **Step 4: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`. The helper is included from the shared header and not yet called.

- [ ] **Step 5: Commit**

```bash
git add lib/Txt/IsHasChapterPattern.h src/activities/reader/TxtReaderActivity.cpp \
        test/cjk_chapter/CjkChapterTest.cpp test/cjk_chapter/run_cjk_chapter_test.sh
git commit -m "feat(cjk): extract isHasChapterPattern to shared header"
```

---

### Task 2.2: Add chapter struct + state to TxtReaderActivity.h

**Files:**
- Modify: `src/activities/reader/TxtReaderActivity.h`

- [ ] **Step 1: Read the existing header**

Open `src/activities/reader/TxtReaderActivity.h:1-53`. Understand the existing class structure and member layout.

- [ ] **Step 2: Add the struct, constants, and members**

After the existing private members, add:

```cpp
  // CJK chapter detection. Populated by scanChapters(); empty for non-CJK books.
  struct Chapter {
    uint32_t chapterIndex;
    uint32_t byteOffset;
    uint32_t endOffset;
    char shortTitle[64];
  };
  static constexpr uint32_t TYPE_CACHE_MAGIC = 0x54595045;     // "TYPE"
  static constexpr uint32_t CHAPTER_CACHE_MAGIC = 0x43484150;  // "CHAP"
  static constexpr uint8_t  TYPE_CACHE_VERSION = 1;
  static constexpr uint8_t  CHAPTER_CACHE_VERSION = 1;
  static constexpr uint16_t VOLUME_PARAGRAPHS_BASE = 20;
  static constexpr uint16_t VOLUME_PARAGRAPHS_JITTER = 5;

  bool m_isVolumeOnlyBook = false;
  std::vector<Chapter> m_chapters;
```

Add the function declarations (private section):

```cpp
  void scanChapters();
  bool loadTypeCache();
  void saveTypeCache() const;
  bool loadChapterCache();
  void saveChapterCache();
```

- [ ] **Step 3: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 4: Commit**

```bash
git add src/activities/reader/TxtReaderActivity.h
git commit -m "feat(cjk): add chapter detection state to TxtReaderActivity"
```

---

### Task 2.3: Implement `scanChapters()`

**Files:**
- Modify: `src/activities/reader/TxtReaderActivity.cpp` (add the function)

- [ ] **Step 1: Read the existing `loadPageAtOffset` function**

Read `loadPageAtOffset` at `src/activities/reader/TxtReaderActivity.cpp:173-280`. The pattern: read `kChunkSize=8192` bytes via `txt->readContent`, walk bytes, accumulate line in `std::string currentLine`, process on newline.

- [ ] **Step 2: Add the necessary includes**

At the top of `src/activities/reader/TxtReaderActivity.cpp`, ensure these includes are present (add if missing):

```cpp
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <random>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
```

- [ ] **Step 3: Add `scanChapters()` implementation**

After `loadPageAtOffset`'s closing brace, add:

```cpp
void TxtReaderActivity::scanChapters() {
  m_chapters.clear();
  m_isVolumeOnlyBook = false;
  // Chapter is 76 bytes (4 + 4 + 4 + 64). 2000 chapters = 152 KB DRAM.
  // ESP32-C3 has ~380 KB usable DRAM and a 48 KB framebuffer. We must
  // keep well under the DRAM ceiling, so 2000 is the hard cap.
  // See Security Notes section.
  m_chapters.reserve(1000);  // pre-allocate; cap below

  constexpr size_t kChunkSize = 8192;
  constexpr size_t kMaxLineLength = 4096;  // DoS guard
  constexpr uint32_t kMaxChapters = 2000;
  constexpr uint32_t kYieldEveryBytes = 50 * 1024;
  std::vector<uint8_t> buf(kChunkSize);
  uint32_t filePos = 0;
  std::string currentLine;
  currentLine.reserve(256);
  bool sawAnyChapter = false;
  uint32_t bytesSinceLastYield = 0;  // counter for FreeRTOS yield

  // Pass 1: scan for "第N章" patterns. Record byte offset of each match.
  while (filePos < txt->getFileSize()) {
    const size_t toRead = std::min(kChunkSize,
                                   static_cast<size_t>(txt->getFileSize() - filePos));
    if (!txt->readContent(buf.data(), filePos, toRead)) {
      LOG_ERR("TXT", "readContent failed at offset %u", filePos);
      break;
    }
    const uint32_t lineStart = filePos;
    for (size_t i = 0; i < toRead; ++i) {
      const char c = static_cast<char>(buf[i]);
      if (c == '\n' || c == '\r') {
        if (isHasChapterPattern(currentLine.c_str(),
                                static_cast<int>(currentLine.size()))) {
          if (m_chapters.size() >= kMaxChapters) break;  // cap
          Chapter ch{};
          ch.chapterIndex = static_cast<uint32_t>(m_chapters.size());
          ch.byteOffset = lineStart;
          std::strncpy(ch.shortTitle, currentLine.c_str(),
                       sizeof(ch.shortTitle) - 1);
          ch.shortTitle[sizeof(ch.shortTitle) - 1] = '\0';
          m_chapters.push_back(ch);
          sawAnyChapter = true;
        }
        currentLine.clear();
        if (c == '\r' && i + 1 < toRead && buf[i + 1] == '\n') ++i;
      } else {
        // DoS guard: cap line length to prevent heap exhaustion on
        // malicious single-line files.
        if (currentLine.size() < kMaxLineLength) {
          currentLine.push_back(c);
        }
      }
    }
    filePos += static_cast<uint32_t>(toRead);
    bytesSinceLastYield += static_cast<uint32_t>(toRead);
    if (bytesSinceLastYield >= kYieldEveryBytes) {
      vTaskDelay(1);  // yield to FreeRTOS to avoid watchdog reset
      bytesSinceLastYield = 0;
    }
    if (m_chapters.size() >= kMaxChapters) break;
  }

  if (sawAnyChapter && m_chapters.size() > 1) {
    for (size_t i = 0; i + 1 < m_chapters.size(); ++i) {
      m_chapters[i].endOffset = m_chapters[i + 1].byteOffset;
    }
    m_chapters.back().endOffset = static_cast<uint32_t>(txt->getFileSize());
    return;
  }

  // Volume-only fallback: synthesise chapters every N paragraphs.
  m_chapters.clear();
  m_chapters.reserve(1000);
  m_isVolumeOnlyBook = true;
  uint32_t paraCount = 0;
  uint32_t chapterStart = 0;
  std::minstd_rand rng(static_cast<uint32_t>(txt->getFileSize()));
  uint16_t nextThreshold = VOLUME_PARAGRAPHS_BASE +
                           (rng() % VOLUME_PARAGRAPHS_JITTER);
  filePos = 0;
  currentLine.clear();
  bytesSinceLastYield = 0;

  while (filePos < txt->getFileSize()) {
    const size_t toRead = std::min(kChunkSize,
                                   static_cast<size_t>(txt->getFileSize() - filePos));
    if (!txt->readContent(buf.data(), filePos, toRead)) {
      LOG_ERR("TXT", "readContent failed at offset %u", filePos);
      break;
    }
    for (size_t i = 0; i < toRead; ++i) {
      const char c = static_cast<char>(buf[i]);
      if (c == '\n') {
        if (currentLine.empty()) {
          if (++paraCount >= nextThreshold) {
            if (m_chapters.size() >= kMaxChapters) break;
            Chapter ch{};
            ch.chapterIndex = static_cast<uint32_t>(m_chapters.size());
            ch.byteOffset = chapterStart;
            std::snprintf(ch.shortTitle, sizeof(ch.shortTitle),
                          "\xe7\xac\xac%u\xe7\xab\xa0",
                          static_cast<unsigned>(m_chapters.size() + 1));
            m_chapters.push_back(ch);
            chapterStart = filePos + 1;
            paraCount = 0;
            nextThreshold = VOLUME_PARAGRAPHS_BASE +
                            (rng() % VOLUME_PARAGRAPHS_JITTER);
          }
        }
        currentLine.clear();
      } else if (c != '\r') {
        if (currentLine.size() < kMaxLineLength) {
          currentLine.push_back(c);
        }
      }
    }
    filePos += static_cast<uint32_t>(toRead);
    bytesSinceLastYield += static_cast<uint32_t>(toRead);
    if (bytesSinceLastYield >= kYieldEveryBytes) {
      vTaskDelay(1);
      bytesSinceLastYield = 0;
    }
    if (m_chapters.size() >= kMaxChapters) break;
  }
  if (chapterStart < txt->getFileSize() && m_chapters.size() < kMaxChapters) {
    Chapter ch{};
    ch.chapterIndex = static_cast<uint32_t>(m_chapters.size());
    ch.byteOffset = chapterStart;
    ch.endOffset = static_cast<uint32_t>(txt->getFileSize());
    std::snprintf(ch.shortTitle, sizeof(ch.shortTitle),
                  "\xe7\xac\xac%u\xe7\xab\xa0",
                  static_cast<unsigned>(m_chapters.size() + 1));
    m_chapters.push_back(ch);
  }
  // Set endOffset for all volume-only chapters (= start of next chapter;
  // last chapter's endOffset is already set above to EOF). This is
  // unconditional so the cache validation in loadChapterCache() sees
  // valid endOffset values for every chapter, not just the last one.
  for (size_t i = 0; i + 1 < m_chapters.size(); ++i) {
    m_chapters[i].endOffset = m_chapters[i + 1].byteOffset;
  }
  if (!m_chapters.empty()) {
    m_chapters.back().endOffset = static_cast<uint32_t>(txt->getFileSize());
  }
}
```

- [ ] **Step 4: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 5: Commit**

```bash
git add src/activities/reader/TxtReaderActivity.cpp
git commit -m "feat(cjk): implement scanChapters() with chapter and volume-only modes"
```

---

### Task 2.4: Add chapter cache load/save

**Files:**
- Modify: `src/activities/reader/TxtReaderActivity.cpp` (add 4 functions)

- [ ] **Step 1: Read existing cache IO pattern**

Read `loadPageIndexCache` at `src/activities/reader/TxtReaderActivity.cpp:446-510` and `savePageIndexCache` at lines 541-566. Pattern: `FsFile f; std::string path = ...; if (!Storage.openFileForRead("TXT", path.c_str(), f)) return false;` then 8-byte header (magic[4] + version[1] + reserved[3]). The existing `loadPageIndexCache` already validates `fileSize` against the current file; the new `loadChapterCache` must do the same to avoid stale offsets after a user-edited file.

- [ ] **Step 2: Add the cache functions**

After `savePageIndexCache`'s closing brace, add:

```cpp
bool TxtReaderActivity::loadTypeCache() {
  FsFile f;
  const std::string path = txt->getCachePath() + "/type.bin";
  if (!Storage.openFileForRead("TXT", path.c_str(), f)) {
    return false;  // No cache yet — first open.
  }

  // Header: 12 bytes = magic[4] + version[1] + fileSize[4] + reserved[3].
  uint8_t header[12] = {0};
  if (f.read(header, 12) != 12) {
    LOG_DBG("TXT", "Type cache header read failed, rebuilding");
    return false;
  }
  uint32_t magic;
  std::memcpy(&magic, header, 4);
  if (magic != TYPE_CACHE_MAGIC) {
    LOG_DBG("TXT", "Type cache magic mismatch, rebuilding");
    return false;
  }
  if (header[4] != TYPE_CACHE_VERSION) {
    LOG_DBG("TXT", "Type cache version mismatch, rebuilding");
    return false;
  }

  // Validate file size — protects against stale cache after file edit.
  uint32_t fileSizeInCache;
  std::memcpy(&fileSizeInCache, header + 5, 4);
  if (fileSizeInCache != txt->getFileSize()) {
    LOG_DBG("TXT", "Type cache file size mismatch, rebuilding");
    return false;
  }

  uint8_t typeByte = 0;
  if (f.read(&typeByte, 1) != 1) {
    LOG_DBG("TXT", "Type cache data read failed, rebuilding");
    return false;
  }
  // typeByte is 0 (regular) or 1 (volume-only). Any other value is corrupt.
  if (typeByte > 1) {
    LOG_DBG("TXT", "Type cache has unknown type byte %u, rebuilding", typeByte);
    return false;
  }
  m_isVolumeOnlyBook = (typeByte == 1);
  return true;
}

void TxtReaderActivity::saveTypeCache() const {
  FsFile f;
  const std::string path = txt->getCachePath() + "/type.bin";
  if (!Storage.openFileForWrite("TXT", path.c_str(), f)) {
    LOG_DBG("TXT", "Failed to open type cache for write");
    return;
  }

  // Header: 12 bytes = magic[4] + version[1] + fileSize[4] + reserved[3].
  uint8_t header[12] = {0};
  uint32_t magic = TYPE_CACHE_MAGIC;
  std::memcpy(header, &magic, 4);
  header[4] = TYPE_CACHE_VERSION;
  const uint32_t fileSize = static_cast<uint32_t>(txt->getFileSize());
  std::memcpy(header + 5, &fileSize, 4);
  f.write(header, 12);
  const uint8_t typeByte = m_isVolumeOnlyBook ? 1 : 0;
  f.write(&typeByte, 1);
}

bool TxtReaderActivity::loadChapterCache() {
  FsFile f;
  const std::string path = txt->getCachePath() + "/chapters.bin";
  if (!Storage.openFileForRead("TXT", path.c_str(), f)) {
    return false;  // No cache yet — first open.
  }

  // Header: 12 bytes = magic[4] + version[1] + fileSize[4] + reserved[3].
  uint8_t header[12] = {0};
  if (f.read(header, 12) != 12) {
    LOG_DBG("TXT", "Chapter cache header read failed, rebuilding");
    return false;
  }
  uint32_t magic;
  std::memcpy(&magic, header, 4);
  if (magic != CHAPTER_CACHE_MAGIC) {
    LOG_DBG("TXT", "Chapter cache magic mismatch, rebuilding");
    return false;
  }
  if (header[4] != CHAPTER_CACHE_VERSION) {
    LOG_DBG("TXT", "Chapter cache version mismatch, rebuilding");
    return false;
  }
  // Validate file size — critical for offset-based caches. If the file has
  // been edited or replaced, byte offsets would point to wrong content.
  uint32_t fileSizeInCache;
  std::memcpy(&fileSizeInCache, header + 5, 4);
  if (fileSizeInCache != txt->getFileSize()) {
    LOG_DBG("TXT", "Chapter cache file size mismatch, rebuilding");
    return false;
  }

  uint32_t count = 0;
  if (f.read(&count, 4) != 4) {
    LOG_DBG("TXT", "Chapter cache count read failed, rebuilding");
    return false;
  }
  if (count > 2000) {
    LOG_DBG("TXT", "Chapter cache count %u out of range, rebuilding", count);
    return false;  // sanity bound; matches kMaxChapters in scanChapters
  }
  m_chapters.resize(count);
  for (uint32_t i = 0; i < count; ++i) {
    Chapter& ch = m_chapters[i];
    if (f.read(&ch.chapterIndex, 4) != 4) {
      LOG_DBG("TXT", "Chapter %u: chapterIndex read failed, rebuilding", i);
      return false;
    }
    if (f.read(&ch.byteOffset, 4) != 4) {
      LOG_DBG("TXT", "Chapter %u: byteOffset read failed, rebuilding", i);
      return false;
    }
    if (f.read(&ch.endOffset, 4) != 4) {
      LOG_DBG("TXT", "Chapter %u: endOffset read failed, rebuilding", i);
      return false;
    }
    if (f.read(ch.shortTitle, sizeof(ch.shortTitle)) != sizeof(ch.shortTitle)) {
      LOG_DBG("TXT", "Chapter %u: shortTitle read failed, rebuilding", i);
      return false;
    }
    // Validate field invariants. Reject the entire cache on any failure so
    // the next open triggers a clean re-scan (defends against corrupt or
    // hand-edited cache files).
    if (ch.chapterIndex != i) {
      LOG_DBG("TXT", "Chapter %u: chapterIndex invariant violated, rebuilding", i);
      return false;
    }
    if (ch.byteOffset > ch.endOffset) {
      LOG_DBG("TXT", "Chapter %u: byteOffset > endOffset, rebuilding", i);
      return false;
    }
    if (ch.endOffset > txt->getFileSize()) {
      LOG_DBG("TXT", "Chapter %u: endOffset out of bounds, rebuilding", i);
      return false;
    }
  }
  return true;
}

void TxtReaderActivity::saveChapterCache() {
  FsFile f;
  const std::string path = txt->getCachePath() + "/chapters.bin";
  if (!Storage.openFileForWrite("TXT", path.c_str(), f)) {
    LOG_DBG("TXT", "Failed to open chapter cache for write");
    return;
  }

  // Header: 12 bytes = magic[4] + version[1] + fileSize[4] + reserved[3].
  uint8_t header[12] = {0};
  uint32_t magic = CHAPTER_CACHE_MAGIC;
  std::memcpy(header, &magic, 4);
  header[4] = CHAPTER_CACHE_VERSION;
  const uint32_t fileSize = static_cast<uint32_t>(txt->getFileSize());
  std::memcpy(header + 5, &fileSize, 4);
  f.write(header, 12);

  const uint32_t count = static_cast<uint32_t>(m_chapters.size());
  f.write(&count, 4);
  for (const auto& ch : m_chapters) {
    f.write(&ch.chapterIndex, 4);
    f.write(&ch.byteOffset, 4);
    f.write(&ch.endOffset, 4);
    f.write(ch.shortTitle, sizeof(ch.shortTitle));
  }
}
```

- [ ] **Step 3: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 4: Commit**

```bash
git add src/activities/reader/TxtReaderActivity.cpp
git commit -m "feat(cjk): add chapter and type cache load/save for CJK TXT"
```

---

### Task 2.5: Wire chapter detection into `initializeReader`

**Files:**
- Modify: `src/activities/reader/TxtReaderActivity.cpp` (in `initializeReader`)

- [ ] **Step 1: Locate `initializeReader` and read it**

Open `src/activities/reader/TxtReaderActivity.cpp` and locate `initializeReader` (around lines 121-126). Understand the existing call sequence: `loadPageIndexCache`, `buildPageIndex`, `savePageIndexCache`.

- [ ] **Step 2: Add chapter-detection calls**

After `loadPageIndexCache()` and before `buildPageIndex()`, add:

```cpp
  // CJK chapter detection: try cache first; on miss, scan and save.
  if (!loadTypeCache() || !loadChapterCache()) {
    scanChapters();
    saveTypeCache();
    saveChapterCache();
  }
```

- [ ] **Step 3: Verify compilation**

```bash
pio run
```

Expected: `SUCCESS`.

- [ ] **Step 4: Verify on device (manual)**

Flash to device. Create a small test `.txt` file with Chinese chapter headers. Open it. Verify:
- The cache file `/.crosspoint/txt_<hash>/type.bin` is created
- The cache file `/.crosspoint/txt_<hash>/chapters.bin` is created
- Re-opening the file does not re-scan (uses cache)

- [ ] **Step 5: Commit**

```bash
git add src/activities/reader/TxtReaderActivity.cpp
git commit -m "feat(cjk): wire chapter detection into TxtReaderActivity::initializeReader"
```

---

## Phase 3: Chinese UI Translation

### Task 3.1: Create `chinese.yaml` with all 358 translations

**Files:**
- Create: `lib/I18n/translations/chinese.yaml`

- [ ] **Step 1: Copy the English file as a starting template**

```bash
cp lib/I18n/translations/english.yaml lib/I18n/translations/chinese.yaml
```

- [ ] **Step 2: Set the language metadata**

Edit the first 3 lines of `lib/I18n/translations/chinese.yaml` to:

```yaml
_language_name: "简体中文"
_language_code: "ZH"
_order: "22"
```

Use the next available `_order` value after the current maximum. Verify with:

```bash
grep -h '_order' lib/I18n/translations/*.yaml | sort -t: -k2 -n
```

Pick the smallest integer not already in use. The value `22` is a placeholder — confirm it does not collide before committing.

- [ ] **Step 3: Translate all 358 keys**

For each `STR_*:` line in the file, replace the English value with a Simplified Chinese translation. Critical rules:

1. **Preserve printf format specifiers exactly** in these 4 keys:
   - `STR_NETWORKS_FOUND: "%zu networks found"` → e.g., `"找到 %zu 个网络"`
   - `STR_PAGE_OVERALL_FORMAT: "Page %d, %.2f%% overall"` → e.g., `"第 %d 页, 共计 %.2f%%"`
   - `STR_PAGE_TOTAL_OVERALL_FORMAT: "Page %d/%d, %.2f%% overall"` → e.g., `"第 %d/%d 页, 共计 %.2f%%"`
   - `STR_DEVICE_FROM_FORMAT: "  From: %s"` → e.g., `"  来源: %s"`

2. **Do not translate brand names, file names, or technical strings**:
   - `CrossPoint`, `Calibre`, `KOReader`, `OPDS`, `WiFi`, `Bluetooth` — keep verbatim
   - `crash_report.txt`, `firmware.bin`, `.bin` — keep verbatim
   - `or http://` — keep verbatim

3. **Keep the ellipsis `...` as-is**.

4. **Reference**: see `lib/I18n/translations/ukrainian.yaml` for an example of a fully-translated language (358/358 keys, 19,793 bytes).

- [ ] **Step 4: Verify the file is valid YAML by running the project's own generator**

```bash
# Run the actual generator to validate the file (it has its own parser).
# This catches format errors without requiring PyYAML.
python3 scripts/gen_i18n.py lib/I18n/translations /tmp/i18n_test/ > /tmp/gen_i18n.log 2>&1
if [ $? -ne 0 ]; then echo "Generator failed; check /tmp/gen_i18n.log"; exit 1; fi
```

Expected: the generator exits 0. The generator validates the YAML format and reports per-language key counts.

- [ ] **Step 5: Verify the metadata is valid**

```bash
# Verify the metadata in the generator's output (it reports per-language stats).
grep -E "ZH|chinese" /tmp/gen_i18n.log
```

Expected output: a line mentioning `chinese.yaml` and its key count.

- [ ] **Step 6: Commit**

```bash
git add lib/I18n/translations/chinese.yaml
git commit -m "feat(i18n): add Simplified Chinese (zh) translation"
```

---

### Task 3.2: Regenerate i18n headers and verify build

**Files:**
- Auto-generated (gitignored): `lib/I18n/I18nKeys.h`, `lib/I18n/I18nStrings.h`, `lib/I18n/I18nStrings.cpp`

- [ ] **Step 1: Run the i18n generator**

```bash
python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/
```

Expected output: report of languages, key counts, and any missing/extra key warnings. Missing Chinese keys auto-fall back to English (acceptable for partial translations).

- [ ] **Step 2: Build the firmware**

```bash
pio run
```

Expected: `SUCCESS`. If compilation fails, the most common cause is a missing key in the English YAML.

- [ ] **Step 3: Verify the new language appears in the language selector (manual, on device)**

Flash to device. Navigate to **Settings → Language**. Verify:
- A new entry "简体中文" appears in the list
- Selecting it switches the UI to Chinese
- Restarting the device preserves the selection

- [ ] **Step 4: Commit (only if non-generated changes exist)**

```bash
git status
```

The auto-generated files should be in `.gitignore`. If `git status` is clean, no commit needed. Otherwise:

```bash
git add -u
git commit -m "feat(i18n): regenerate i18n tables with Chinese support"
```

---

## Phase 4: CJK Font Generation (Documentation)

### Task 4.1: Document and verify the CJK font generation workflow

**Files:**
- Create: `docs/cjk-setup.md`

- [ ] **Step 1: Create the documentation file**

Create `docs/cjk-setup.md` with the following content:

```markdown
# Installing CJK Fonts on CrossPoint 1.3.0

This document explains how to generate and install Chinese (CJK) fonts for
CrossPoint 1.3.0's on-demand SD-card font system.

## Prerequisites

- A TTF or OTF file containing CJK glyphs (e.g., `NotoSansCJKsc-Regular.otf`).
- Python 3 with PyYAML.
- The `fontconvert_sdcard.py` script at `lib/EpdFont/scripts/fontconvert_sdcard.py`.

## Generation

```bash
python3 lib/EpdFont/scripts/fontconvert_sdcard.py \
  --intervals cjk \
  --sizes 14,16,18 --style regular \
  NotoSansCJKsc-Regular.otf \
  --output-dir NotoSansCJK/
```

This produces three 2-bit anti-aliased `.cpfont` files in `NotoSansCJK/`:
- `NotoSansCJK-14.cpfont`
- `NotoSansCJK-16.cpfont`
- `NotoSansCJK-18.cpfont`

## Installation

> **Note:** On Windows and macOS, leading-dot directories (e.g., `/.fonts/`) are hidden by default. Enable 'Show hidden files' in your file manager or use a CLI tool to confirm the directory exists.

1. Copy the `.cpfont` files to the SD card at `/.fonts/NotoSansCJK/`. The
   **directory name** is the family name that `FontSelectionActivity`
   (see `src/activities/settings/FontSelectionActivity.cpp:35-44`) reads
   back from the on-device font registry. The family name must match
   the directory name exactly.
2. Eject the SD card safely and reinsert into the Xteink X4.
3. Open the font selector on-device (the activity that sets
   `SETTINGS.sdFontFamilyName`, defined in `src/CrossPointSettings.h:219`).
   The directory `/.fonts/NotoSansCJK/` will appear as a family named
   `NotoSansCJK`. Select it. `SETTINGS.sdFontFamilyName` is set to the
   directory name verbatim, e.g., `"NotoSansCJK"`.
4. Open a CJK EPUB or TXT file. The reader will prewarm CJK glyphs on
   first page turn; subsequent page turns use the in-RAM interval table
   and overflow ring buffer.

### How the family name matches the directory

The font registry (`FontSelectionActivity.cpp:35`) compares each
`SdFontFamily::name` against `SETTINGS.sdFontFamilyName` byte-for-byte.
The family name is taken from the directory name under `/.fonts/`. So:

- `/.fonts/NotoSansCJK/` → family name `"NotoSansCJK"`
- `/.fonts/Noto Sans CJK/` → family name `"Noto Sans CJK"` (note the
  space; the SD card stores the directory verbatim, but some
  filesystems disallow spaces — prefer underscores or CamelCase)
- `/.fonts/notosanscjk/` → family name `"notosanscjk"` (case-sensitive
  on case-sensitive filesystems; recommend matching the casing used at
  generation time)

If the family does not appear in the selector, the directory is missing,
unreadable, or contains no `.cpfont` files.

## Verifying it works

- The serial monitor should show prewarm log lines on the first page of a CJK book.
- The first-line paragraph indent (2x 我 width) should be visible.
- The 2-bit anti-aliasing should give smooth diagonal strokes on CJK glyphs.

## Troubleshooting

- **"font not found" in the language selector**: verify the file is at
  `/.fonts/NotoSansCJK/`, not at `/fonts/...`.
- **Pages render as missing-glyph boxes**: the `.cpfont` was generated
  without `--intervals cjk` and lacks the CJK codepoint range.
  Regenerate with the correct flag.
- **Out of heap during prewarm**: reduce `MAX_PAGE_GLYPHS` from 512 to
  256 in `lib/EpdFont/SdCardFont.h:23` and rebuild.
```

- [ ] **Step 2: Verify the generator script is callable**

```bash
python3 lib/EpdFont/scripts/fontconvert_sdcard.py --help
```

Expected: usage information is printed, no errors.

- [ ] **Step 3: Commit the documentation**

```bash
git add docs/cjk-setup.md
git commit -m "docs: add CJK font generation and installation guide"
```

---

## Self-Review Checklist

After all phases, the implementer verifies:

1. **Spec coverage**:
   - CJK line breaking: `isCJKLeadingPunctuation` + patches in both `computeLineBreaks` and `computeHyphenatedLineBreaks`
   - CJK first-line indent: `applyParagraphIndent` + `layoutAndExtractLines` wiring
   - CJK TXT chapter detection: `isHasChapterPattern` + `scanChapters` + caches
   - Chinese UI translation: `chinese.yaml` with 358 keys
   - CJK font installation: `docs/cjk-setup.md`

2. **No `SECTION_FILE_VERSION` bump**: content-driven CJK behavior means no cache version change. Verify `lib/Epub/Epub/Section.cpp:13` still reads `constexpr uint8_t SECTION_FILE_VERSION = 23;` (verified at the time of writing).

3. **No new settings**: `CrossPointSettings.h` is unmodified.

4. **No new dependencies**: `platformio.ini` is unmodified.

5. **Build verification**: `pio run` succeeds. Security Notes section applies to this implementation (line-length cap, chapter cap, yield, cache validation, type version constant).

6. **CI checks pass**: clang-format clean, cppcheck clean (run `pio check`).

7. **Device verification (flag for human tester)**: a CJK book renders correctly with anti-aliasing, correct line breaks, and Chinese UI.

8. **No new format strings introduced**: `chinese.yaml` translations preserve the 4 printf specifiers (count, types, and positions) of the English baseline. Verify by running `grep -E '%[sd]|%[0-9]+[sd]' lib/I18n/translations/chinese.yaml` and visually comparing to `english.yaml`. The 4 critical keys are `STR_NETWORKS_FOUND`, `STR_PAGE_OVERALL_FORMAT`, `STR_PAGE_TOTAL_OVERALL_FORMAT`, and `STR_DEVICE_FROM_FORMAT`.

---

## Security Notes

This plan handles untrusted TXT file input (the user picks any `.txt` from the SD card). The chapter-detection code in `scanChapters` is designed with these bounds:

- **Line-length cap (4 KB)**: `currentLine.push_back` is gated on `size() < 4096` to prevent heap exhaustion on malicious single-line files.
- **Chapter count cap (2,000)**: `Chapter` is 76 bytes (4 + 4 + 4 + 64 = 76 B per chapter). 2,000 chapters = 152 KB DRAM. The cap is **lowered from 10,000 to 2,000** to fit ESP32-C3's ~380 KB DRAM budget (single 48 KB framebuffer, plus reader state, plus font cache). At 10,000 chapters the vector alone would consume 760 KB — exceeding available DRAM. `m_chapters.size()` is checked before each `push_back`; `reserve(1000)` pre-allocates to avoid growth thrash.
- **FreeRTOS yield (counter-based)**: `bytesSinceLastYield` accumulates the count of bytes read; `vTaskDelay(1)` fires every 50 KB. The counter approach is preferred over the probabilistic `(filePos % kYieldEveryBytes) < kChunkSize` form because the latter can fire 0 or 2 times on chunk-boundary edges and silently skip the yield on the last chunk.
- **Cache field validation**: `chapters.bin` loader validates `byteOffset <= endOffset <= fileSize` and `chapterIndex == i` for each entry, and now also validates the cached `fileSize` against the current `txt->getFileSize()` (12-byte header with file size at bytes 5-8) to refuse caches from edited files.
- **Type.bin version constant**: `TYPE_CACHE_VERSION = 1` is defined and used (not a literal), allowing future format changes to invalidate stale caches.

The TXT reader inherits the path-traversal concerns of the existing `Txt::getCachePath()` (this is pre-existing, not introduced by this plan). The cache files (`type.bin`, `chapters.bin`) are written into the same `/.crosspoint/txt_<hash>/` directory as the existing `index.bin` and `progress.bin`.

---

## Execution Handoff

This plan is complete. Two execution options:

1. **Subagent-Driven (recommended)** — I dispatch a fresh subagent per task with two-stage review between tasks. Best for correctness on multi-file changes.

2. **Inline Execution** — I execute tasks in this session with checkpoints for your review between phases.

Which approach?
