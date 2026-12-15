#pragma once
// Tiny dependency-free JSON writer (reports, manifests, schemas).
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace rx {

class JsonWriter {
 public:
  JsonWriter& beginObject() { sep(); s_ += '{'; stack_.push_back(true); return *this; }
  JsonWriter& endObject() { s_ += '}'; stack_.pop_back(); return *this; }
  JsonWriter& beginArray() { sep(); s_ += '['; stack_.push_back(true); return *this; }
  JsonWriter& endArray() { s_ += ']'; stack_.pop_back(); return *this; }
  JsonWriter& key(const std::string& k) { sep(); str(k); s_ += ':'; afterKey_ = true; return *this; }
  JsonWriter& value(const std::string& v) { sep(); str(v); return *this; }
  JsonWriter& value(const char* v) { return value(std::string(v)); }
  JsonWriter& value(std::uint64_t v) { sep(); s_ += std::to_string(v); return *this; }
  JsonWriter& value(std::int64_t v) { sep(); s_ += std::to_string(v); return *this; }
  JsonWriter& value(int v) { return value(static_cast<std::int64_t>(v)); }
  JsonWriter& value(double v) { sep(); char b[40]; std::snprintf(b, sizeof b, "%.6g", v); s_ += b; return *this; }
  JsonWriter& value(bool v) { sep(); s_ += v ? "true" : "false"; return *this; }
  JsonWriter& null() { sep(); s_ += "null"; return *this; }
  template <class T> JsonWriter& kv(const std::string& k, const T& v) { key(k); return value(v); }
  const std::string& str() const { return s_; }

 private:
  void sep() {
    if (afterKey_) { afterKey_ = false; return; }
    if (!stack_.empty()) { if (!stack_.back()) s_ += ','; stack_.back() = false; }
  }
  void str(const std::string& v) {
    s_ += '"';
    for (unsigned char c : v) {
      switch (c) {
        case '"': s_ += "\\\""; break; case '\\': s_ += "\\\\"; break; case '\n': s_ += "\\n"; break;
        case '\r': s_ += "\\r"; break; case '\t': s_ += "\\t"; break;
        default:
          if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); s_ += b; }
          else s_ += static_cast<char>(c);
      }
    }
    s_ += '"';
  }
  std::string s_;
  std::vector<bool> stack_;
  bool afterKey_ = false;
};

}  // namespace rx
