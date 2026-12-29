#include "QuickActionsActivity.h"

#include <I18n.h>

#include "components/UITheme.h"

namespace fui = freeink::ui;

void QuickActionsActivity::onEnter() {
  UiListActivity::onEnter();
  actions = quickactions::configured(inReader);
  rowItems.clear();
  rowItems.reserve(actions.size());
  for (size_t i = 0; i < actions.size(); ++i) {
    fui::ListItem item;
    item.label = I18N.get(quickactions::LABELS[actions[i]]);
    item.actionValue = static_cast<int16_t>(i);
    rowItems.push_back(item);
  }
  nav.selected = 0;
}

void QuickActionsActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index >= 0 && index < static_cast<int>(actions.size())) quickactions::pending = actions[index];
  finish();
}

void QuickActionsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems.data();
  props.count = static_cast<uint16_t>(rowItems.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
