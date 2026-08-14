#include "family_shell/json_util.h"

#include <windows.h>

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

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

  rapidjson::StringBuffer buffer;
  rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
  writer.SetIndent(' ', 2);
  doc.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

}  // namespace json_util
}  // namespace family_shell
