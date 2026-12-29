#include "WebTaskSync.h"

#include <ArduinoJson.h>

#include <cstdio>

namespace webtasks {

namespace {
bool startsWith(const std::string& text, const char* prefix) {
  const std::string p = prefix;
  return text.compare(0, p.size(), p) == 0;
}

// Google task ids are URL-safe base64; anything else would break the done= list.
bool plainId(const std::string& id) {
  if (id.empty()) return false;
  for (const char c : id) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!ok) return false;
  }
  return true;
}
}  // namespace

bool parseConfig(const std::string& json, Config& out) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  Config config;
  config.url = doc["url"] | "";
  config.key = doc["key"] | "";
  config.list = doc["list"] | "";
  if (!startsWith(config.url, "https://") || config.key.empty()) return false;
  if (config.url.find('?') != std::string::npos || config.url.find('#') != std::string::npos) return false;
  out = std::move(config);
  return true;
}

std::vector<CheckOff> pendingCheckOffs(const std::vector<PrioritiesStore::Item>& items, const uint32_t fallbackAt) {
  std::vector<CheckOff> out;
  for (const auto& item : items) {
    if (!item.done || !startsWith(item.id, ID_PREFIX)) continue;
    CheckOff checkOff;
    checkOff.id = item.id.substr(std::string(ID_PREFIX).size());
    if (!plainId(checkOff.id)) continue;
    checkOff.at = item.doneAt ? item.doneAt : fallbackAt;
    out.push_back(std::move(checkOff));
  }
  return out;
}

std::string percentEncode(const std::string& text) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0x0F];
    }
  }
  return out;
}

std::string printablePrefix(const std::string& text, const size_t maxChars) {
  std::string out;
  for (const char ch : text) {
    if (out.size() >= maxChars) break;
    const auto c = static_cast<unsigned char>(ch);
    const char shown = c >= 33 && c < 127 ? static_cast<char>(c) : ' ';
    if (shown == ' ' && (out.empty() || out.back() == ' ')) continue;
    out += shown;
  }
  if (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string buildUrl(const Config& config, const std::vector<CheckOff>& checkOffs, const size_t begin, size_t& next) {
  std::string url = config.url + "?key=" + percentEncode(config.key);
  if (!config.list.empty()) url += "&list=" + percentEncode(config.list);
  next = begin;
  if (begin >= checkOffs.size()) return url;
  url += "&done=";
  for (size_t i = begin; i < checkOffs.size(); ++i) {
    char at[12];
    snprintf(at, sizeof(at), "%lu", static_cast<unsigned long>(checkOffs[i].at));
    const std::string entry = (i == begin ? "" : ",") + checkOffs[i].id + "." + at;
    if (i > begin && url.size() + entry.size() > MAX_URL) break;
    url += entry;
    next = i + 1;
  }
  return url;
}

ReplyStatus parseReply(const std::string& body, Reply& out) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["ok"].is<bool>()) return ReplyStatus::NotJson;
  out = Reply{};
  if (!doc["ok"].as<bool>()) {
    out.error = doc["error"] | "";
    return ReplyStatus::ScriptError;
  }
  if (!doc["items"].is<JsonArrayConst>()) return ReplyStatus::NotJson;
  out.now = doc["now"] | 0u;
  out.applied = doc["applied"] | 0;
  out.skipped = doc["skipped"] | 0;
  for (JsonObjectConst entry : doc["items"].as<JsonArrayConst>()) {
    if (out.items.size() >= PrioritiesStore::CAPACITY) break;
    const std::string id = entry["id"] | "";
    PrioritiesStore::Item item;
    item.title = entry["title"] | "";
    // Blank titles would make the store refuse the whole list.
    if (!plainId(id) || item.title.find_first_not_of(" \t\r\n") == std::string::npos) continue;
    item.id = ID_PREFIX + id;
    item.note = entry["notes"] | "";
    out.items.push_back(std::move(item));
  }
  return ReplyStatus::Ok;
}

}  // namespace webtasks
