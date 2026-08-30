#include "family_shell/json_util.h"

#include <windows.h>

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace family_shell {
namespace json_util {
namespace {

typedef rapidjson::Document::ValueType JsonValue;
typedef rapidjson::Document::AllocatorType JsonAllocator;

const char* SkipUtf8Bom(const char* data, size_t* size) {
  if (data && size && *size >= 3 &&
      static_cast<unsigned char>(data[0]) == 0xEF &&
      static_cast<unsigned char>(data[1]) == 0xBB &&
      static_cast<unsigned char>(data[2]) == 0xBF) {
    *size -= 3;
    return data + 3;
  }
  return data;
}

bool ReadBoolMember(const JsonValue& obj, const char* key, bool* out) {
  if (!out || !obj.IsObject() || !obj.HasMember(key)) {
    return false;
  }
  const JsonValue& v = obj[key];
  if (!v.IsBool()) {
    return false;
  }
  *out = v.GetBool();
  return true;
}

bool ReadStringMember(const JsonValue& obj, const char* key, std::string* out) {
  if (!out || !obj.IsObject() || !obj.HasMember(key)) {
    return false;
  }
  const JsonValue& v = obj[key];
  if (!v.IsString()) {
    return false;
  }
  *out = v.GetString();
  return true;
}

bool ParseShortcutArray(const JsonValue& arr, std::vector<ShortcutEntry>* out, std::wstring* error) {
  if (!out) {
    return false;
  }
  out->clear();
  if (!arr.IsArray()) {
    if (error) {
      *error = L"JSON: shortcuts array";
    }
    return false;
  }
  out->reserve(arr.Size());
  for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
    const JsonValue& item = arr[i];
    if (!item.IsObject()) {
      if (error) {
        *error = L"JSON: shortcut object";
      }
      return false;
    }
    ShortcutEntry sc;
    if (item.HasMember("title") && item["title"].IsString()) {
      sc.title = Widen(item["title"].GetString());
    }
    if (item.HasMember("path") && item["path"].IsString()) {
      sc.path = Widen(item["path"].GetString());
    }
    out->push_back(sc);
  }
  return true;
}

JsonValue MakeShortcutObject(const ShortcutEntry& sc, JsonAllocator& alloc) {
  JsonValue obj(rapidjson::kObjectType);
  const std::string title = Narrow(sc.title);
  const std::string path = Narrow(sc.path);
  obj.AddMember("title", JsonValue(title.c_str(), static_cast<rapidjson::SizeType>(title.size()), alloc),
                alloc);
  obj.AddMember("path", JsonValue(path.c_str(), static_cast<rapidjson::SizeType>(path.size()), alloc),
                alloc);
  return obj;
}

JsonValue MakeShortcutArray(const std::vector<ShortcutEntry>& items, JsonAllocator& alloc) {
  JsonValue arr(rapidjson::kArrayType);
  for (size_t i = 0; i < items.size(); ++i) {
    arr.PushBack(MakeShortcutObject(items[i], alloc), alloc);
  }
  return arr;
}

int ParseHhMmToMinutes(const char* s) {
  if (!s || std::strlen(s) < 4) {
    return 0;
  }
  int h = 0;
  int m = 0;
  if (sscanf_s(s, "%d:%d", &h, &m) != 2) {
    return 0;
  }
  if (h < 0) {
    h = 0;
  }
  if (h > 24) {
    h = 24;
  }
  if (m < 0) {
    m = 0;
  }
  if (m > 59) {
    m = 59;
  }
  int total = h * 60 + m;
  if (total > 24 * 60) {
    total = 24 * 60;
  }
  return total;
}

std::string MinutesToHhMm(int minutes) {
  if (minutes < 0) {
    minutes = 0;
  }
  if (minutes > 24 * 60) {
    minutes = 24 * 60;
  }
  char buf[8];
  sprintf_s(buf, "%02d:%02d", minutes / 60, minutes % 60);
  return std::string(buf);
}

void ParseUsageControl(const JsonValue& root, UsageControlConfig* out) {
  if (!out || !root.IsObject()) {
    return;
  }
  ReadStringMember(root, "defaultMeter", &out->defaultMeter);
  if (out->defaultMeter != "foreground" && out->defaultMeter != "process") {
    out->defaultMeter = "foreground";
  }

  if (root.HasMember("policies") && root["policies"].IsArray()) {
    const JsonValue& arr = root["policies"];
    for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const JsonValue& item = arr[i];
      if (!item.IsObject()) {
        continue;
      }
      UsagePolicy p;
      ReadStringMember(item, "id", &p.id);
      if (item.HasMember("name") && item["name"].IsString()) {
        p.name = Widen(item["name"].GetString());
      }
      if (item.HasMember("dailyLimitMinutes") && item["dailyLimitMinutes"].IsInt()) {
        p.dailyLimitMinutes = item["dailyLimitMinutes"].GetInt();
      }
      ReadStringMember(item, "meterMode", &p.meterMode);
      if (item.HasMember("windows") && item["windows"].IsArray()) {
        const JsonValue& wa = item["windows"];
        for (rapidjson::SizeType j = 0; j < wa.Size(); ++j) {
          const JsonValue& w = wa[j];
          if (!w.IsObject()) {
            continue;
          }
          UsageTimeWindow tw;
          if (w.HasMember("start") && w["start"].IsString()) {
            tw.startMinutes = ParseHhMmToMinutes(w["start"].GetString());
          }
          if (w.HasMember("end") && w["end"].IsString()) {
            tw.endMinutes = ParseHhMmToMinutes(w["end"].GetString());
          }
          p.windows.push_back(tw);
        }
      }
      if (!p.id.empty()) {
        out->policies.push_back(p);
      }
    }
  }

  if (root.HasMember("bindings") && root["bindings"].IsArray()) {
    const JsonValue& arr = root["bindings"];
    for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const JsonValue& item = arr[i];
      if (!item.IsObject()) {
        continue;
      }
      UsageBinding b;
      ReadStringMember(item, "appId", &b.appId);
      ReadStringMember(item, "policyId", &b.policyId);
      ReadBoolMember(item, "enabled", &b.enabled);
      if (!b.appId.empty() && !b.policyId.empty()) {
        out->bindings.push_back(b);
      }
    }
  }

  if (root.HasMember("dayStats") && root["dayStats"].IsArray()) {
    const JsonValue& arr = root["dayStats"];
    for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const JsonValue& item = arr[i];
      if (!item.IsObject()) {
        continue;
      }
      UsageDayStat s;
      ReadStringMember(item, "appId", &s.appId);
      ReadStringMember(item, "day", &s.day);
      if (item.HasMember("usedMinutes") && item["usedMinutes"].IsInt()) {
        s.usedMinutes = item["usedMinutes"].GetInt();
      }
      if (item.HasMember("processSeconds") && item["processSeconds"].IsInt()) {
        s.processSeconds = item["processSeconds"].GetInt();
      }
      if (item.HasMember("foregroundSeconds") && item["foregroundSeconds"].IsInt()) {
        s.foregroundSeconds = item["foregroundSeconds"].GetInt();
      }
      if (s.processSeconds <= 0 && s.foregroundSeconds <= 0 && s.usedMinutes > 0) {
        s.processSeconds = s.usedMinutes * 60;
        s.foregroundSeconds = s.usedMinutes * 60;
      }
      if (item.HasMember("bonusMinutes") && item["bonusMinutes"].IsInt()) {
        s.bonusMinutes = item["bonusMinutes"].GetInt();
      }
      if (item.HasMember("tempAccessUntilMinutes") && item["tempAccessUntilMinutes"].IsInt()) {
        s.tempAccessUntilMinutes = item["tempAccessUntilMinutes"].GetInt();
      }
      if (!s.appId.empty() && !s.day.empty()) {
        out->dayStats.push_back(s);
      }
    }
  }

  if (root.HasMember("catalog") && root["catalog"].IsArray()) {
    const JsonValue& arr = root["catalog"];
    for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
      const JsonValue& item = arr[i];
      if (!item.IsObject()) {
        continue;
      }
      UsageCatalogApp a;
      if (item.HasMember("title") && item["title"].IsString()) {
        a.title = Widen(item["title"].GetString());
      }
      if (item.HasMember("path") && item["path"].IsString()) {
        a.path = Widen(item["path"].GetString());
      }
      ReadBoolMember(item, "manual", &a.manual);
      if (!a.path.empty()) {
        out->catalog.push_back(a);
      }
    }
  }
}

JsonValue SerializeUsageControl(const UsageControlConfig& cfg, JsonAllocator& alloc) {
  JsonValue root(rapidjson::kObjectType);
  root.AddMember(
      "defaultMeter",
      JsonValue(cfg.defaultMeter.c_str(),
                static_cast<rapidjson::SizeType>(cfg.defaultMeter.size()), alloc),
      alloc);

  JsonValue policies(rapidjson::kArrayType);
  for (size_t i = 0; i < cfg.policies.size(); ++i) {
    const UsagePolicy& p = cfg.policies[i];
    JsonValue obj(rapidjson::kObjectType);
    obj.AddMember("id",
                  JsonValue(p.id.c_str(), static_cast<rapidjson::SizeType>(p.id.size()), alloc),
                  alloc);
    const std::string name = Narrow(p.name);
    obj.AddMember("name",
                  JsonValue(name.c_str(), static_cast<rapidjson::SizeType>(name.size()), alloc),
                  alloc);
    obj.AddMember("dailyLimitMinutes", p.dailyLimitMinutes, alloc);
    obj.AddMember(
        "meterMode",
        JsonValue(p.meterMode.c_str(), static_cast<rapidjson::SizeType>(p.meterMode.size()),
                  alloc),
        alloc);
    JsonValue wins(rapidjson::kArrayType);
    for (size_t j = 0; j < p.windows.size(); ++j) {
      JsonValue w(rapidjson::kObjectType);
      const std::string s = MinutesToHhMm(p.windows[j].startMinutes);
      const std::string e = MinutesToHhMm(p.windows[j].endMinutes);
      w.AddMember("start",
                  JsonValue(s.c_str(), static_cast<rapidjson::SizeType>(s.size()), alloc),
                  alloc);
      w.AddMember("end",
                  JsonValue(e.c_str(), static_cast<rapidjson::SizeType>(e.size()), alloc),
                  alloc);
      wins.PushBack(w, alloc);
    }
    obj.AddMember("windows", wins, alloc);
    policies.PushBack(obj, alloc);
  }
  root.AddMember("policies", policies, alloc);

  JsonValue bindings(rapidjson::kArrayType);
  for (size_t i = 0; i < cfg.bindings.size(); ++i) {
    const UsageBinding& b = cfg.bindings[i];
    JsonValue obj(rapidjson::kObjectType);
    obj.AddMember(
        "appId",
        JsonValue(b.appId.c_str(), static_cast<rapidjson::SizeType>(b.appId.size()), alloc),
        alloc);
    obj.AddMember(
        "policyId",
        JsonValue(b.policyId.c_str(), static_cast<rapidjson::SizeType>(b.policyId.size()),
                  alloc),
        alloc);
    obj.AddMember("enabled", b.enabled, alloc);
    bindings.PushBack(obj, alloc);
  }
  root.AddMember("bindings", bindings, alloc);

  JsonValue dayStats(rapidjson::kArrayType);
  for (size_t i = 0; i < cfg.dayStats.size(); ++i) {
    const UsageDayStat& s = cfg.dayStats[i];
    JsonValue obj(rapidjson::kObjectType);
    obj.AddMember(
        "appId",
        JsonValue(s.appId.c_str(), static_cast<rapidjson::SizeType>(s.appId.size()), alloc),
        alloc);
    obj.AddMember("day",
                  JsonValue(s.day.c_str(), static_cast<rapidjson::SizeType>(s.day.size()), alloc),
                  alloc);
    obj.AddMember("usedMinutes", s.usedMinutes, alloc);
    obj.AddMember("processSeconds", s.processSeconds, alloc);
    obj.AddMember("foregroundSeconds", s.foregroundSeconds, alloc);
    obj.AddMember("bonusMinutes", s.bonusMinutes, alloc);
    obj.AddMember("tempAccessUntilMinutes", s.tempAccessUntilMinutes, alloc);
    dayStats.PushBack(obj, alloc);
  }
  root.AddMember("dayStats", dayStats, alloc);

  JsonValue catalog(rapidjson::kArrayType);
  for (size_t i = 0; i < cfg.catalog.size(); ++i) {
    const UsageCatalogApp& a = cfg.catalog[i];
    JsonValue obj(rapidjson::kObjectType);
    const std::string title = Narrow(a.title);
    const std::string path = Narrow(a.path);
    obj.AddMember("title",
                  JsonValue(title.c_str(), static_cast<rapidjson::SizeType>(title.size()), alloc),
                  alloc);
    obj.AddMember("path",
                  JsonValue(path.c_str(), static_cast<rapidjson::SizeType>(path.size()), alloc),
                  alloc);
    obj.AddMember("manual", a.manual, alloc);
    catalog.PushBack(obj, alloc);
  }
  root.AddMember("catalog", catalog, alloc);
  return root;
}

}  // namespace

std::string Narrow(const std::wstring& w) {
  if (w.empty()) {
    return std::string();
  }
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                              nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
  return s;
}

std::wstring Widen(const std::string& s) {
  if (s.empty()) {
    return std::wstring();
  }
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
  return w;
}

bool ParseAppConfig(const std::string& json, AppConfig* out, std::wstring* error) {
  if (!out) {
    return false;
  }

  size_t size = json.size();
  const char* data = SkipUtf8Bom(json.data(), &size);

  rapidjson::Document doc;
  doc.Parse(data, size);
  if (doc.HasParseError() || !doc.IsObject()) {
    if (error) {
      *error = L"JSON: parse error";
    }
    return false;
  }

  AppConfig cfg;
  // Missing keys keep AppConfig defaults.
  ReadBoolMember(doc, "hideIcons", &cfg.hideIcons);
  ReadBoolMember(doc, "hideTaskbar", &cfg.hideTaskbar);
  ReadBoolMember(doc, "blackWallpaper", &cfg.blackWallpaper);
  ReadBoolMember(doc, "disableDesktopContext", &cfg.disableDesktopContext);
  ReadBoolMember(doc, "autostart", &cfg.autostart);
  ReadBoolMember(doc, "restoreOnExit", &cfg.restoreOnExit);
  ReadBoolMember(doc, "taskbarShowRunningApps", &cfg.taskbarShowRunningApps);

  std::string taskbarMode;
  if (ReadStringMember(doc, "taskbarMode", &taskbarMode)) {
    cfg.taskbarMode = taskbarMode;
    if (cfg.taskbarMode != "system" && cfg.taskbarMode != "custom") {
      cfg.taskbarMode = "custom";
    }
  }

  ReadStringMember(doc, "passwordSalt", &cfg.passwordSalt);
  ReadStringMember(doc, "passwordHash", &cfg.passwordHash);

  if (doc.HasMember("shortcuts")) {
    if (!ParseShortcutArray(doc["shortcuts"], &cfg.shortcuts, error)) {
      return false;
    }
  }
  if (doc.HasMember("favorites")) {
    if (!ParseShortcutArray(doc["favorites"], &cfg.favorites, error)) {
      return false;
    }
  }
  if (doc.HasMember("taskbarPins")) {
    if (!ParseShortcutArray(doc["taskbarPins"], &cfg.taskbarPins, error)) {
      return false;
    }
  }
  if (doc.HasMember("customApps")) {
    if (!ParseShortcutArray(doc["customApps"], &cfg.customApps, error)) {
      return false;
    }
  }
  if (doc.HasMember("usage") && doc["usage"].IsObject()) {
    ParseUsageControl(doc["usage"], &cfg.usage);
  }
  if (doc.HasMember("taskbarTray") && doc["taskbarTray"].IsObject()) {
    const JsonValue& tray = doc["taskbarTray"];
    ReadBoolMember(tray, "showSettings", &cfg.taskbarTray.showSettings);
    ReadBoolMember(tray, "showApps", &cfg.taskbarTray.showApps);
    ReadBoolMember(tray, "showWindows", &cfg.taskbarTray.showWindows);
    ReadBoolMember(tray, "showDesktop", &cfg.taskbarTray.showDesktop);
    ReadBoolMember(tray, "showWifi", &cfg.taskbarTray.showWifi);
    ReadBoolMember(tray, "showVolume", &cfg.taskbarTray.showVolume);
    ReadBoolMember(tray, "showClock", &cfg.taskbarTray.showClock);
    ReadBoolMember(tray, "showBattery", &cfg.taskbarTray.showBattery);
  }

  *out = cfg;
  return true;
}

std::string SerializeAppConfig(const AppConfig& config) {
  rapidjson::Document doc;
  doc.SetObject();
  JsonAllocator& alloc = doc.GetAllocator();

  doc.AddMember("hideIcons", config.hideIcons, alloc);
  doc.AddMember("hideTaskbar", config.hideTaskbar, alloc);
  doc.AddMember("blackWallpaper", config.blackWallpaper, alloc);
  doc.AddMember("disableDesktopContext", config.disableDesktopContext, alloc);
  doc.AddMember("autostart", config.autostart, alloc);
  doc.AddMember("restoreOnExit", config.restoreOnExit, alloc);
  doc.AddMember("taskbarShowRunningApps", config.taskbarShowRunningApps, alloc);
  doc.AddMember("taskbarMode",
                JsonValue(config.taskbarMode.c_str(),
                          static_cast<rapidjson::SizeType>(config.taskbarMode.size()), alloc),
                alloc);
  doc.AddMember("passwordSalt",
                JsonValue(config.passwordSalt.c_str(),
                          static_cast<rapidjson::SizeType>(config.passwordSalt.size()), alloc),
                alloc);
  doc.AddMember("passwordHash",
                JsonValue(config.passwordHash.c_str(),
                          static_cast<rapidjson::SizeType>(config.passwordHash.size()), alloc),
                alloc);
  doc.AddMember("shortcuts", MakeShortcutArray(config.shortcuts, alloc), alloc);
  doc.AddMember("favorites", MakeShortcutArray(config.favorites, alloc), alloc);
  doc.AddMember("taskbarPins", MakeShortcutArray(config.taskbarPins, alloc), alloc);
  doc.AddMember("customApps", MakeShortcutArray(config.customApps, alloc), alloc);
  doc.AddMember("usage", SerializeUsageControl(config.usage, alloc), alloc);

  JsonValue tray(rapidjson::kObjectType);
  tray.AddMember("showSettings", config.taskbarTray.showSettings, alloc);
  tray.AddMember("showApps", config.taskbarTray.showApps, alloc);
  tray.AddMember("showWindows", config.taskbarTray.showWindows, alloc);
  tray.AddMember("showDesktop", config.taskbarTray.showDesktop, alloc);
  tray.AddMember("showWifi", config.taskbarTray.showWifi, alloc);
  tray.AddMember("showVolume", config.taskbarTray.showVolume, alloc);
  tray.AddMember("showClock", config.taskbarTray.showClock, alloc);
  tray.AddMember("showBattery", config.taskbarTray.showBattery, alloc);
  doc.AddMember("taskbarTray", tray, alloc);

  rapidjson::StringBuffer buffer;
  rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
  writer.SetIndent(' ', 2);
  doc.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

}  // namespace json_util
}  // namespace family_shell
