#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "PrioritiesStore.h"

// Web sync of the To-do list with one Google Tasks list, through a Google Apps Script web app the
// user deploys under their own account (scripts/google-tasks-bridge.gs, docs/web-tasks.md). The
// device never holds a Google login: it calls the script URL with a shared key.
//
// One sync is one or more GETs (only when many check-offs must be split across requests):
//   <url>?key=<key>&list=<list title>&done=<id>.<unix>,<id>.<unix>...
// The script completes each listed task unless it changed on Google after that time, then answers
// with the list's open tasks:
//   {"ok":true,"now":1765800000,"applied":1,"skipped":0,"items":[{"id":"...","title":"...","notes":"..."}]}
//   {"ok":false,"error":"..."}
// Google holds the list: the answer replaces the whole To-do list, so tasks only on the device
// (added over Phone sync) are dropped. Google tasks are kept with an id of "g:" + Google's id.
namespace webtasks {

constexpr const char* CONFIG_FILE = "/.crosspoint/web-tasks.json";
// Google's clock at the last good sync, in Unix seconds: the check time sent for a task checked
// while the device clock was unset.
constexpr const char* STATE_FILE = "/.crosspoint/web-tasks-synced.txt";
constexpr const char* ID_PREFIX = "g:";
// Room for the URL of one request; check-offs beyond it go in the next request.
constexpr size_t MAX_URL = 1800;
// Largest reply taken in: 40 full-length tasks are about 12 KB.
constexpr size_t MAX_REPLY = 16 * 1024;

struct Config {
  std::string url;   // the script's /exec URL, https only
  std::string key;   // the KEY set at the top of the script
  std::string list;  // Google Tasks list title; empty means the default list
};

// {"url":"https://script.google.com/macros/s/.../exec","key":"...","list":"X4"}
bool parseConfig(const std::string& json, Config& out);

struct CheckOff {
  std::string id;  // Google's id, without ID_PREFIX
  uint32_t at = 0;
};

// Google tasks checked on the device. An unknown check time becomes fallbackAt.
std::vector<CheckOff> pendingCheckOffs(const std::vector<PrioritiesStore::Item>& items, uint32_t fallbackAt);

std::string percentEncode(const std::string& text);

// The first maxChars of a reply for the error screen, ASCII only, whitespace runs collapsed.
std::string printablePrefix(const std::string& text, size_t maxChars);

// URL for the check-offs from `begin` on, taking as many as fit MAX_URL (at least one); `next`
// is set to the first one left out. With no check-offs left it is a plain fetch.
std::string buildUrl(const Config& config, const std::vector<CheckOff>& checkOffs, size_t begin, size_t& next);

struct Reply {
  std::string error;  // the script's message when ok is false
  uint32_t now = 0;
  int applied = 0;
  int skipped = 0;
  std::vector<PrioritiesStore::Item> items;  // ids carry ID_PREFIX; at most CAPACITY
};

enum class ReplyStatus { Ok, ScriptError, NotJson };
// NotJson usually means the deployment is not open to "Anyone" (Google sends a sign-in page).
ReplyStatus parseReply(const std::string& body, Reply& out);

}  // namespace webtasks
