#ifndef _HPP_ONLINE_HTTP_JSON
#define _HPP_ONLINE_HTTP_JSON

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace online {

struct JsonValue {
  enum class Type { Null, Bool, Number, String, Array, Object };

  Type type = Type::Null;
  bool boolVal = false;
  double numVal = 0.0;
  std::string strVal;
  std::vector<JsonValue> arrayVal;
  std::map<std::string, JsonValue> objectVal;

  static JsonValue MakeNull() { return JsonValue{}; }
  static JsonValue MakeBool(bool b) {
    JsonValue v;
    v.type = Type::Bool;
    v.boolVal = b;
    return v;
  }
  static JsonValue MakeNumber(double n) {
    JsonValue v;
    v.type = Type::Number;
    v.numVal = n;
    return v;
  }
  static JsonValue MakeInt(int64_t n) {
    JsonValue v;
    v.type = Type::Number;
    v.numVal = static_cast<double>(n);
    return v;
  }
  static JsonValue MakeString(std::string s) {
    JsonValue v;
    v.type = Type::String;
    v.strVal = std::move(s);
    return v;
  }
  static JsonValue MakeArray() {
    JsonValue v;
    v.type = Type::Array;
    return v;
  }
  static JsonValue MakeObject() {
    JsonValue v;
    v.type = Type::Object;
    return v;
  }

  bool IsNull() const { return type == Type::Null; }
  bool IsBool() const { return type == Type::Bool; }
  bool IsNumber() const { return type == Type::Number; }
  bool IsString() const { return type == Type::String; }
  bool IsArray() const { return type == Type::Array; }
  bool IsObject() const { return type == Type::Object; }

  const JsonValue* Get(const std::string& key) const;
  std::string GetString(const std::string& key, const std::string& def = "") const;
  int64_t GetInt(const std::string& key, int64_t def = 0) const;
  bool GetBool(const std::string& key, bool def = false) const;
};

bool ParseJson(const std::string& text, JsonValue& outValue, std::string* outError = nullptr);
std::string SerializeJson(const JsonValue& value);
std::string EscapeJsonString(const std::string& s);

// Pure C++ SHA-256 returning lowercase 64-char hex digest.
std::string Sha256Hex(const std::string& input);

// Synchronous HTTPS/HTTP request implemented via WinHTTP on Windows.
bool HttpRequest(const std::string& method, const std::string& url, const std::string& body,
                 const std::string& bearerToken, std::string& outResponse, int& outStatusCode,
                 std::string& outError);

}  // namespace online

#endif
