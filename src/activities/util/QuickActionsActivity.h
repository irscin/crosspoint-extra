#pragma once

#include <vector>

#include "QuickActions.h"
#include "activities/UiListActivity.h"

// The menu a long press of Back opens: the user's configured quick actions. Picking one closes the
// menu and hands the action to main (quickactions::pending), which runs it on the screen underneath.
class QuickActionsActivity final : public UiListActivity {
 public:
  QuickActionsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool inReader)
      : UiListActivity("QuickActions", renderer, mappedInput), inReader(inReader) {}

  void onEnter() override;

 private:
  int listCount() const override { return static_cast<int>(actions.size()); }
  const char* headerTitle() const override { return tr(STR_QUICK_ACTIONS); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;

  const bool inReader;
  std::vector<uint8_t> actions;
  std::vector<freeink::ui::ListItem> rowItems;
};
