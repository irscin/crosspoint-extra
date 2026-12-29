#include "WebTaskSyncActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <cstdio>
#include <cstdlib>

#include "MappedInputManager.h"
#include "PrioritiesStore.h"
#include "SdCardFontSystem.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "util/WebTaskSync.h"

namespace {
uint32_t readLastSync() {
  std::string text;
  if (!Storage.readFileToString("WTASK", webtasks::STATE_FILE, 16, text)) return 0;
  return static_cast<uint32_t>(strtoul(text.c_str(), nullptr, 10));
}
}  // namespace

void WebTaskSyncActivity::onEnter() {
  Activity::onEnter();
  // Without a config there is nothing to talk to: say so before touching the radio.
  std::string json;
  webtasks::Config config;
  if (!Storage.readFileToString("WTASK", webtasks::CONFIG_FILE, 2048, json) || !webtasks::parseConfig(json, config)) {
    fail(tr(STR_WEB_SYNC_NO_CONFIG));
    return;
  }
  radioClaimed = true;
  WiFi.mode(WIFI_STA);
  // Auto-connects to a saved network and sets the clock, so check-off times are right next time.
  startActivityForResult(makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void WebTaskSyncActivity::onExit() {
  Activity::onExit();
  if (radioClaimed) {
    // Free the LWIP/TLS fragmentation like the other Wi-Fi screens do.
    if (WiFi.getMode() != WIFI_MODE_NULL) {
      WiFi.disconnect(false);
      delay(30);
      silentRestartToTodo();
    }
  }
}

void WebTaskSyncActivity::onWifiSelectionComplete(const bool connected) {
  if (!connected) {
    finish();
    return;
  }
  {
    RenderLock lock(*this);
    state = State::Syncing;
  }
  requestUpdateAndWait();
  {
    // The app restarts on the way out, so nothing released here needs to come back.
    RenderLock lock(*this);
    const uint32_t before = ESP.getFreeHeap();
    sdFontSystem.releaseForStorage(renderer);
    if (auto* cache = renderer.getFontCacheManager()) cache->releaseSdFontCaches();
    LOG_INF("WTASK", "Released heap %u -> %u largest=%u", before, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  }
  sync();
  requestUpdate();
}

void WebTaskSyncActivity::fail(const char* text, std::string why) {
  RenderLock lock(*this);
  failure = text;
  detail = std::move(why);
  state = State::Failed;
  resultShownMs = millis();
  requestUpdate();
}

void WebTaskSyncActivity::sync() {
  std::string json;
  webtasks::Config config;
  if (!Storage.readFileToString("WTASK", webtasks::CONFIG_FILE, 2048, json) || !webtasks::parseConfig(json, config)) {
    fail(tr(STR_WEB_SYNC_NO_CONFIG));
    return;
  }
  // No serial log on X4 builds: the failure screen says where it stopped, with free memory.
  const auto diagnosis = [](const char* stage) {
    char text[64];
    snprintf(text, sizeof(text), "%s (%uK/%uK)", stage, static_cast<unsigned>(ESP.getFreeHeap() / 1024),
             static_cast<unsigned>(ESP.getMaxAllocHeap() / 1024));
    return std::string(text);
  };
  if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP || ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
    LOG_ERR("WTASK", "Low heap for TLS: %u/%u", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    fail(tr(STR_WEB_SYNC_NETWORK_FAILED), diagnosis("low memory"));
    return;
  }

  PRIORITIES_STORE.load();
  const auto checkOffs = webtasks::pendingCheckOffs(PRIORITIES_STORE.items(), readLastSync());
  webtasks::Reply reply;
  int sentApplied = 0;
  int sentSkipped = 0;
  size_t begin = 0;
  do {
    size_t next = begin;
    // The URL carries the key: never log it.
    const std::string url = webtasks::buildUrl(config, checkOffs, begin, next);
    // Own buffer: the bridge's reply tops out near 12 KB (40 tasks), and growing it only while a
    // block that size is free keeps the TLS buffers' room. Anything bigger is not the bridge.
    std::string body;
    bool tooBig = false;
    const auto fetch = [&url, &body, &tooBig] {
      return HttpDownloader::fetchUrl(url, [&body, &tooBig](const uint8_t* data, const size_t len) {
        const size_t need = body.size() + len;
        if (need > webtasks::MAX_REPLY) {
          tooBig = true;
          return false;
        }
        if (need > body.capacity()) {
          size_t grow = body.capacity() < 1024 ? 1024 : body.capacity() * 2;
          if (grow < need) grow = need;
          if (grow > webtasks::MAX_REPLY) grow = webtasks::MAX_REPLY;
          if (ESP.getMaxAllocHeap() < grow + 4096) return false;
          body.reserve(grow);
        }
        body.append(reinterpret_cast<const char*>(data), len);
        return true;
      });
    };
    bool fetched = fetch();
    // Nothing came back at all, as happens on weak Wi-Fi: ask once more. The script skips a
    // check-off it has already applied, so sending the request again is safe.
    if (!fetched && body.empty() && !tooBig) {
      LOG_INF("WTASK", "No answer, trying again");
      fetched = fetch();
    }
    if (!fetched) {
      char stage[48];
      if (tooBig)
        snprintf(stage, sizeof(stage), "reply over %uK", static_cast<unsigned>(webtasks::MAX_REPLY / 1024));
      else if (body.empty())
        snprintf(stage, sizeof(stage), "request failed");
      else
        snprintf(stage, sizeof(stage), "cut at %u bytes", static_cast<unsigned>(body.size()));
      std::string why = diagnosis(stage);
      // What arrived says who answered: a sign-in page means the deployment is not open to Anyone.
      if (!body.empty()) why += ": " + webtasks::printablePrefix(body, 28);
      fail(tr(STR_WEB_SYNC_NETWORK_FAILED), why);
      return;
    }
    const auto status = webtasks::parseReply(body, reply);
    if (status == webtasks::ReplyStatus::NotJson) {
      LOG_ERR("WTASK", "Reply is not the bridge's JSON (%u bytes)", static_cast<unsigned>(body.size()));
      fail(tr(STR_WEB_SYNC_BAD_REPLY), webtasks::printablePrefix(body, 40));
      return;
    }
    if (status == webtasks::ReplyStatus::ScriptError) {
      fail(tr(STR_WEB_SYNC_SCRIPT_ERROR), reply.error);
      return;
    }
    sentApplied += reply.applied;
    sentSkipped += reply.skipped;
    begin = next;
  } while (begin < checkOffs.size());

  // Google holds the list now: its open tasks replace the device's.
  if (PRIORITIES_STORE.replaceAll(reply.items) != PrioritiesStore::EditResult::Ok) {
    fail(tr(STR_WEB_SYNC_SAVE_FAILED));
    return;
  }
  if (reply.now) Storage.writeFile(webtasks::STATE_FILE, String(static_cast<unsigned long>(reply.now)));
  LOG_INF("WTASK", "Synced %u tasks, %d check-offs applied, %d skipped", static_cast<unsigned>(reply.items.size()),
          sentApplied, sentSkipped);

  RenderLock lock(*this);
  taskCount = static_cast<int>(reply.items.size());
  applied = sentApplied;
  skipped = sentSkipped;
  state = State::Done;
  resultShownMs = millis();
}

void WebTaskSyncActivity::loop() {
  if (state != State::Done && state != State::Failed) return;
  int x = 0;
  int y = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y) ||
      millis() - resultShownMs > RESULT_TIMEOUT_MS) {
    // Back to the To-do list; after a Wi-Fi run the app restarts on the way out instead.
    activityManager.goToTodo();
  }
}

void WebTaskSyncActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, tr(STR_WEB_SYNC));

  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  int y = renderer.getScreenHeight() / 3;
  char line[160];
  switch (state) {
    case State::Connecting:
      renderer.drawCenteredText(UI_12_FONT_ID, y, tr(STR_WEB_SYNC_CONNECTING), true, EpdFontFamily::BOLD);
      break;
    case State::Syncing:
      renderer.drawCenteredText(UI_12_FONT_ID, y, tr(STR_WEB_SYNC_SYNCING), true, EpdFontFamily::BOLD);
      break;
    case State::Done:
      snprintf(line, sizeof(line), tr(STR_WEB_SYNC_DONE_FORMAT), taskCount);
      renderer.drawCenteredText(UI_12_FONT_ID, y, line, true, EpdFontFamily::BOLD);
      if (applied > 0) {
        y += 2 * lineHeight;
        snprintf(line, sizeof(line), tr(STR_WEB_SYNC_APPLIED_FORMAT), applied);
        renderer.drawCenteredText(UI_12_FONT_ID, y, line, true, EpdFontFamily::REGULAR);
      }
      if (skipped > 0) {
        y += 2 * lineHeight;
        snprintf(line, sizeof(line), tr(STR_WEB_SYNC_SKIPPED_FORMAT), skipped);
        renderer.drawCenteredText(UI_12_FONT_ID, y, line, true, EpdFontFamily::REGULAR);
      }
      break;
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, y, failure ? failure : "", true, EpdFontFamily::BOLD);
      if (!detail.empty()) {
        y += 2 * lineHeight;
        renderer.drawCenteredText(UI_12_FONT_ID, y, detail.c_str(), true, EpdFontFamily::REGULAR);
      }
      break;
  }

  if (state == State::Done || state == State::Failed) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}
