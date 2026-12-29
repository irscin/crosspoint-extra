#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "HomeCoverCache.h"
#include "RecentBooksStore.h"
#include "stats/ReadingStats.h"

struct Rect;

// The "Today" home: date and time, the current book with its reading figures, the books read
// before it, reading totals, and a row of destinations. Portrait, on boards with PSRAM.
// Items are numbered as HomeActivity selects them: the books, then File Browser, Library,
// the slot (if any), To-do, Stats, File transfer, Settings.
class TodayHomeUi {
 public:
  static constexpr int MAX_BOOKS = 5;  // the current one and four more
  static_assert(MAX_BOOKS <= HomeCoverCache::MAX_COVERS);
  enum class SlotTab : uint8_t { NONE, PLUGINS, OPDS };

  explicit TodayHomeUi(GfxRenderer& renderer) : renderer(renderer), coverCache(renderer) {}
  // Whether the screen is tall enough for this layout.
  static bool fits(const GfxRenderer& renderer);

  void begin(const std::vector<RecentBook>& books, SlotTab slotTab);
  void draw(int selected);
  // The item drawn at this point, or -1.
  int itemAt(int x, int y) const;
  // Covers are generated at the size they are drawn; rescaled 1-bit art aliases badly.
  static int thumbHeightFor(size_t index);
  void refreshCoverPaths();
  // True once the minute on screen has passed.
  bool clockChanged();

 private:
  struct Area {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(const int px, const int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  };

  void loadStats();
  void drawDate(int y);
  void drawCurrent(const Area& card, bool selected);
  void drawLibrary(const Area& card, int selected);
  void drawReading(const Area& card);
  void drawDock(int selected);
  void drawStat(int centerX, int y, int width, int valueFont, const char* value, const char* label) const;
  void drawCover(const Area& slot, size_t index, bool selected);
  int menuCount() const { return slotTab == SlotTab::NONE ? 6 : 7; }

  GfxRenderer& renderer;
  HomeCoverCache coverCache;
  const std::vector<RecentBook>* books = nullptr;
  std::array<std::string, MAX_BOOKS> coverPaths;
  std::array<int, MAX_BOOKS> progress{};
  readingStats::Summary summary;
  int32_t today = 0;
  SlotTab slotTab = SlotTab::NONE;
  int64_t shownMinute = 0;
  unsigned long clockCheckedMs = 0;
  Area current, libraryHeading, reading, dock;
  std::array<Area, MAX_BOOKS> covers{};
};
