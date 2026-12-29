#pragma once

#include "activities/Activity.h"
#include "stats/ReadingStats.h"

// Home > Stats: reading time and pages for the latest book and for all books, and recent days,
// worked out from the reading session log. View only: a tap, Back or Confirm returns Home.
class StatsActivity final : public Activity {
 public:
  StatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Stats", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  struct Cell {
    char value[20];
    const char* label;
  };

  // A framed card: a bold title over rows of value-and-label cells.
  void drawCard(int x, int y, int width, int height, const char* title, const Cell* top, int topCount,
                const Cell* bottom, int bottomCount) const;

  readingStats::Summary summary;
  bool readable = true;
  bool clockSet = false;
};
